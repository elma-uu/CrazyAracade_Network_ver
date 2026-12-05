# 12/2: 클라이언트 8개 · 방 2개 안정성 테스트 (김형민)
#   봇 8명이 방 4·5에 4명씩 들어가 세 판을 연속으로 한다 (방 4: 숲 → 얼음 → 도시, 방 5: 얼음 → 도시 → 숲).
#   봇은 50 ms마다 방향을 아무렇게나 바꾸고 가끔 물풍선을 놓는다 (탈락한 뒤에도 계속 보낸다).
#   40초가 지나도 안 끝나면 제자리에서 물풍선만 놓아 판을 끝낸다.
#   방 5의 두 번째 판에서는 한 명이 게임 중에 끊기고, 새로 온 사람이 게임 중인 방에 들어가려다 거절된 뒤
#   판이 끝나면 들어와 세 번째 판을 한다.
# 확인: 모든 판이 GameOver로 끝남, 같은 방 전원이 같은 승자를 받음, 방끼리 패킷이 섞이지 않음,
#       패킷 크기가 protocol.h와 같음, 전적 파일이 판 결과와 맞음, 의도하지 않은 끊김·에러·[check] 없음,
#       서버 메모리가 계속 늘지 않음. 약 2~3분 걸린다.
import ctypes, ctypes.wintypes as wt, random, struct, threading, time
from net import *

SEED = int(os.environ.get("CA_SEED", time.time()))
ROUNDS = int(os.environ.get("CA_ROUNDS", 3))   # 방마다 판 수 (오래 돌려 보려면 CA_ROUNDS=20)
random.seed(SEED)
print(f"[12/2] stability: 8 clients, 2 rooms, {ROUNDS} games each (seed {SEED}, CA_SEED로 재현)")

# protocol.h의 S2C 패킷 크기 (헤더 3바이트 포함)
S2C_SIZE = {4: 12, 6: 163, 8: 7, 9: 98, 15: 8, 16: 33, 17: 804, 19: 20, 21: 14, 22: 11, 23: 6,
            24: 22, 25: 16, 26: 12, 27: 43, 28: 4, 29: 12, 31: 216, 32: 516}
GAME_SOFT_LIMIT, GAME_HARD_LIMIT = 40, 90


# ---------------------------------------------------------------- 서버 프로세스 메모리·CPU (psapi)
class PMC(ctypes.Structure):
    _fields_ = [("cb", wt.DWORD), ("PageFaultCount", wt.DWORD), ("PeakWorkingSetSize", ctypes.c_size_t),
                ("WorkingSetSize", ctypes.c_size_t), ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
                ("QuotaPagedPoolUsage", ctypes.c_size_t), ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
                ("QuotaNonPagedPoolUsage", ctypes.c_size_t), ("PagefileUsage", ctypes.c_size_t),
                ("PeakPagefileUsage", ctypes.c_size_t), ("PrivateUsage", ctypes.c_size_t)]


def proc_stats(popen):
    """(사용 중인 private 메모리 MB, 지금까지 쓴 CPU 초)"""
    h = int(popen._handle)
    pmc = PMC()
    pmc.cb = ctypes.sizeof(PMC)
    ctypes.windll.psapi.GetProcessMemoryInfo(h, ctypes.byref(pmc), pmc.cb)
    c, e, k, u = wt.FILETIME(), wt.FILETIME(), wt.FILETIME(), wt.FILETIME()
    ctypes.windll.kernel32.GetProcessTimes(h, ctypes.byref(c), ctypes.byref(e), ctypes.byref(k), ctypes.byref(u))
    ft = lambda f: (f.dwHighDateTime << 32 | f.dwLowDateTime) / 1e7
    return pmc.PrivateUsage / 2 ** 20, ft(k) + ft(u)


# ---------------------------------------------------------------- 결과 모으기 (방 스레드 두 개가 같이 쓴다)
lock = threading.Lock()
names = {}                      # 세션 ID → 닉네임 (재사용될 수 있어 판마다 기록)
expected = {}                   # 닉네임 → [승, 패]
problems = []                   # 실패 내용
games = []                      # (방, 판, 맵, 승자 이름, 걸린 초, 끝낸 방식)
all_bots = []                   # 접속한 봇 전부 (패킷 크기 검사용)


def problem(msg):
    with lock:
        problems.append(msg)
    print("  !! " + msg)


def add(name, win):
    with lock:
        w = expected.setdefault(name, [0, 0])
        w[0 if win else 1] += 1


def bot(name):
    r = Rec(player(name), name)
    with lock:
        names[r.id] = name
        all_bots.append(r)
    return r


def enter(r, room):
    j = r.mark()
    r.send(T["JOIN"], bytes([room]))
    got = r.wait(T["ENTER"], j, secs=3)
    return got and got[2][0] == 1, got[2][3] if got else None


def start(recs, room, map_id):
    """방에 이미 있는 recs (첫째가 방장): 맵 선택 → 전원 레디 → 시작. 시작 시각 반환"""
    host = recs[0]
    host.send(T["SELECT_MAP"], bytes([map_id]))
    time.sleep(0.15)
    for r in recs:
        r.send(T["READY"], b"\x01")
    time.sleep(0.3)
    marks = [r.mark() for r in recs]
    host.send(T["START"])
    for r, m in zip(recs, marks):
        if not r.wait(T["MAP_INFO"], m, secs=3):
            problem(f"room {room}: {r.name} got no MapInfo")
    return marks


def play(recs, room, rnd, map_id, leave_at=None, late=None):
    """한 판을 끝까지. leave_at초에 recs[-1]이 끊기고, late가 게임 중인 방에 들어가려다 거절되는지 본다"""
    marks = start(recs, room, map_id)
    ids = {r.id for r in recs}
    t0 = time.time()
    alive, gone, finisher, last_bomb = list(recs), None, False, 0
    over = None
    while over is None:
        now = time.time() - t0
        if now > GAME_HARD_LIMIT:
            problem(f"room {room} game {rnd}: no GameOver after {GAME_HARD_LIMIT}s")
            break
        if leave_at is not None and gone is None and now > leave_at:
            gone = recs[-1]
            gone.s.close()
            alive.remove(gone)
            if late is not None:
                ok, reason = enter(late, room)
                if ok or reason != 2:
                    problem(f"room {room}: joining a playing room should fail with ENTER_PLAYING, got {ok}, {reason}")
        if now > GAME_SOFT_LIMIT and not finisher:
            finisher = True
            for r in alive:
                r.send(T["INPUT"], bytes([IN_NONE]))
        for r in alive:
            if finisher:
                if time.time() - last_bomb > 1.6:
                    r.send(T["ATTACK"])
            else:
                if random.random() < 0.3:
                    r.send(T["INPUT"], bytes([random.choice((IN_NONE, IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_NONE))]))
                if random.random() < 0.06:
                    r.send(T["ATTACK"])
        if finisher and time.time() - last_bomb > 1.6:
            last_bomb = time.time()
        g = alive[0].wait(T["GAME_OVER"], marks[recs.index(alive[0])], secs=0.05)
        if g:
            over = g
    dur = time.time() - t0
    if over is None:
        return
    winner = game_over(over[2])[0]
    # 같은 방 전원이 같은 결과를 받았는지
    for r in alive:
        g = r.wait(T["GAME_OVER"], marks[recs.index(r)], secs=2)
        if not g or game_over(g[2])[0] != winner:
            problem(f"room {room} game {rnd}: {r.name} got a different/no GameOver")
    if winner != -1 and winner not in {r.id for r in alive}:
        problem(f"room {room} game {rnd}: winner {winner} is not a player still in the room")
    # 기대 전적: 이긴 사람 1승, 나머지 참가자 1패 (끊긴 사람은 무승부여도 1패), 무승부는 기록 없음
    for r in recs:
        if r is gone:
            add(r.name, False)
        elif winner != -1:
            add(r.name, r.id == winner)
    # 방끼리 섞이지 않았는지: 이 판 동안 받은 인게임 패킷의 플레이어 ID는 모두 이 방 사람
    for r in recs:
        for ts, t, b in r.since(marks[recs.index(r)]):
            pid = None
            if t in (T["MOVE"], T["ITEM_GET"]):
                pid = struct.unpack_from("<i", b)[0]
            elif t == T["ATTACK_R"]:
                pid = struct.unpack_from("<i", b, 4)[0]
            elif t == T["HIT"]:
                pid = struct.unpack_from("<i", b)[0]
            if pid is not None and pid not in ids:
                problem(f"room {room} game {rnd}: {r.name} saw packet type {t} of player {pid} from another room")
                break
    how = "finisher" if finisher else "random play"
    with lock:
        games.append((room, rnd, map_id, names.get(winner, "draw"), round(dur, 1), how))
    print(f"  room {room} game {rnd} (map {map_id}): winner {names.get(winner, 'draw')}, {dur:.1f}s, {how}"
          + (f", {gone.name} left mid-game" if gone else ""))
    time.sleep(0.5)
    return gone


def room_thread(room, recs, maps, leave_round=None):
    try:
        for r in recs:
            ok, _ = enter(r, room)
            if not ok:
                problem(f"room {room}: {r.name} could not enter")
        for rnd, m in enumerate(maps, 1):
            if rnd == leave_round:
                late = bot("late9")
                gone = play(recs, room, rnd, m, leave_at=3.0, late=late)
                if gone:
                    recs = [r for r in recs if r is not gone]
                ok, _ = enter(late, room)
                if not ok:
                    problem(f"room {room}: late9 could not enter after the game ended")
                recs = recs + [late]
            else:
                play(recs, room, rnd, m)
    except Exception as e:
        problem(f"room {room} thread crashed: {e!r}")


write_records(None)   # 빈 전적에서 시작
srv = Server("server_1202")
check("server starts", "running" in srv.text())
mem0, cpu0 = proc_stats(srv.p)
wall0 = time.time()

recs = [bot(f"bot{i}") for i in range(1, 9)]
check("8 clients log in", len(recs) == 8 and len({r.id for r in recs}) == 8)

cycle = lambda first: [[MAP_FOREST, MAP_ICE, MAP_CITY][(first + i) % 3] for i in range(ROUNDS)]
th = [threading.Thread(target=room_thread, args=(4, recs[:4], cycle(0))),
      threading.Thread(target=room_thread, args=(5, recs[4:], cycle(1), 2))]
mem_after_first = None
for t in th:
    t.start()
while any(t.is_alive() for t in th):
    time.sleep(0.5)
    if mem_after_first is None and len(games) >= 2:
        mem_after_first = proc_stats(srv.p)[0]
for t in th:
    t.join()
mem1, cpu1 = proc_stats(srv.p)
wall = time.time() - wall0

check(f"{2 * ROUNDS} games played to the end ({ROUNDS} per room)", len(games) == 2 * ROUNDS, str(games))
check("no problems seen by the room drivers (same winner for all, rooms don't leak, late join refused)",
      not problems, "; ".join(problems[:5]))
bad = []
for r in all_bots:
    for _, t, b in r.since():
        if S2C_SIZE.get(t) != 3 + len(b):
            bad.append((r.name, t, 3 + len(b)))
check("every received packet has the size protocol.h says", not bad, str(bad[:5]))
rec_file = read_records()
want = {k: tuple(v) for k, v in expected.items()}
check("records.txt matches every game result (win/lose per name)", rec_file == want, f"file {rec_file} vs {want}")
log = srv.text()
check("server: exactly one disconnect so far (the planned mid-game leave)", log.count("disconnected") == 1,
      str(log.count("disconnected")))
# 게임 중에 끊긴 봇은 받지 않은 데이터가 남은 채로 닫혀 RST가 간다. 12/3부터 서버는 이것을 [error]가 아니라
# "disconnected (connection reset)"으로 남긴다
errors = [l for l in log.splitlines() if "[error]" in l]
check("server: no errors, bad packets or send-queue overflow (the planned leave is a 'connection reset')",
      not errors and "bad packet" not in log and "bad size" not in log and "overflow" not in log, str(errors[:3]))
check("server process still running", srv.p.poll() is None)
growth = mem1 - (mem_after_first or mem0)
print(f"  server memory {mem0:.1f} MB -> {mem1:.1f} MB, CPU {cpu1 - cpu0:.1f}s over {wall:.0f}s "
      f"({(cpu1 - cpu0) / wall * 100:.1f}% of one core)")
check("server memory does not keep growing (< 2 MB after the first games)", growth < 2, f"{growth:.2f} MB")

for r in recs:
    r.s.close()
time.sleep(0.5)
srv.stop()
raise SystemExit(summary(srv))
