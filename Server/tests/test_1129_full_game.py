# 11/29: 메인 루프 3단계(게임 진행) 연결 확인 - 숲·얼음·도시 한 판씩 규칙대로 끝까지 (김형민)
#   숲  (방 1): 이동·막힘, 물풍선 설치 → 피해서 생존, 상대는 자기 물풍선에 맞아 탈락 → 승리 / 두 번째 판
#   얼음(방 2): 하트 3 → 2 → 1 → 0, 세 번째 피격에 탈락 → 승리
#   도시(방 3): 가만히 30초 → 기차 출발·도착, 아이템 떨어짐, 두 사람 시간이 같이 0 → 무승부
# 세 방이 동시에 돌아가므로 방끼리 패킷이 섞이지 않는지도 같이 본다. 약 35초 걸린다.
import struct, threading, time
from net import *

T.update(MOVE=19, ATTACK=20, ATTACK_R=21, EXPLODE=22, BLOCK_BREAK=23, ITEM_SPAWN=24, ITEM_GET=25,
         HIT=26, TRAIN=28)
MAP_FOREST, MAP_CITY, MAP_ICE = 1, 2, 3
IN_NONE, IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT = range(5)
OVER_NORMAL, HIT_BOMB, ITEM_CLOCK = 0, 0, 4
GAME_TYPES = {T[k] for k in ("MOVE", "ATTACK_R", "EXPLODE", "BLOCK_BREAK", "ITEM_SPAWN", "ITEM_GET",
                             "HIT", "STAGE", "TRAIN", "GAME_OVER")}


class Rec:
    """소켓 하나의 S2C 패킷을 받은 시각과 함께 계속 쌓아 둔다 (스레드)"""

    def __init__(self, s, name):
        self.s, self.name, self.pk, self.lock = s, name, [], threading.Lock()
        self.id = s.my_id
        s.settimeout(None)
        threading.Thread(target=self._run, daemon=True).start()

    def _run(self):
        try:
            while True:
                t, b = recv_pkt(self.s)
                with self.lock:
                    self.pk.append((time.time(), t, b))
        except (ConnectionError, OSError):
            pass

    def mark(self):
        with self.lock:
            return len(self.pk)

    def since(self, i=0):
        with self.lock:
            return self.pk[i:]

    def wait(self, t, frm=0, secs=3.0, pred=None):
        """frm번째 이후로 type t(이고 pred(body)가 참)인 첫 패킷 → (번호, 시각, body). 없으면 None"""
        end = time.time() + secs
        while True:
            with self.lock:
                for i in range(frm, len(self.pk)):
                    ts, tt, b = self.pk[i]
                    if tt == t and (pred is None or pred(b)):
                        return i, ts, b
            if time.time() > end:
                return None
            time.sleep(0.005)

    def send(self, t, body=b""):
        self.s.sendall(pkt(t, body))


def move(b):
    i, x, y, dx, dy, d, sp = struct.unpack("<i5Bf", b)
    return dict(id=i, x=x, y=y, dx=dx, dy=dy, dir=d, speed=sp)


def stage(b):
    """S2C_StageState → {세션 ID: (apple, appleBox, heart, timeLeft, alive)}"""
    out = {}
    for i in range(4):
        pid, apple, box, heart, left, alive = struct.unpack_from("<iBBBh?", b, i * 10)
        if pid != -1:
            out[pid] = (apple, box, heart, left, alive)
    return out


def attack(b):
    return dict(zip(("bomb", "owner", "x", "y", "reach"), struct.unpack("<iiBBB", b)))


def explode(b):
    return dict(zip(("bomb", "left", "right", "up", "down"), struct.unpack("<iBBBB", b)))


def hit(b):
    return dict(zip(("victim", "attacker", "cause"), struct.unpack("<iiB", b)))


def setup(names, room, map_id):
    """접속·로그인 → 차례로 입장(첫 사람 방장·자리 0) → 맵 선택 → 전원 레디 → 시작. GameStart·MapInfo까지 확인"""
    recs = [Rec(player(n), n) for n in names]
    for r in recs:
        r.send(T["JOIN"], bytes([room]))
        assert r.wait(T["ENTER"], secs=3), r.name
    recs[0].send(T["SELECT_MAP"], bytes([map_id]))
    time.sleep(0.1)
    for r in recs:
        r.send(T["READY"], b"\x01")
    time.sleep(0.2)
    recs[0].send(T["START"])
    ok = True
    for r in recs:
        g = r.wait(T["GAME_START"], secs=3)
        m = r.wait(T["MAP_INFO"], secs=3)
        ok = ok and g is not None and m is not None and g[2][0] == map_id
    return recs, ok


def tap(r, d, hold=0.06):
    """방향키를 잠깐 눌렀다 뗀다 (출발한 칸은 끝까지 간다: 한 칸 이동)"""
    r.send(T["INPUT"], bytes([d]))
    time.sleep(hold)
    r.send(T["INPUT"], bytes([IN_NONE]))


def moves_of(r, pid, frm):
    return [move(b) for _, t, b in r.since(frm) if t == T["MOVE"] and move(b)["id"] == pid]


print("[11/29] game loop: forest / ice / city played to the end over the network")
srv = Server("server_1129")
check("server starts", "running" in srv.text())

# ---------------------------------------------------------------- 도시 (방 3): 먼저 시작해 두고 30초 동안 둔다
city, ok = setup(["cityA", "cityB"], 3, MAP_CITY)
city_t0 = time.time()
check("city: game starts (GameStart + MapInfo, map 2)", ok)

# ---------------------------------------------------------------- 숲 (방 1)
(fa, fb), ok = setup(["forestA", "forestB"], 1, MAP_FOREST)
check("forest: game starts (GameStart + MapInfo, map 1)", ok)
st = fa.wait(T["STAGE"], secs=2)
s0 = stage(st[2]) if st else {}
check("forest: first StageState = both alive, no apples",
      s0.get(fa.id, (0,) * 4 + (False,))[4] and s0.get(fb.id, (0,) * 4 + (False,))[4]
      and s0[fa.id][0] == 0 and s0[fb.id][0] == 0, str(s0))

# 막힘: (0,0)에서 위(맵 끝)·아래(사과상자 (0,1))는 못 간다 → 방향만 바꾸는 S2C_Move (목적지 = 지금 칸)
i0 = fb.mark()
tap(fa, IN_UP)
time.sleep(0.1)
tap(fa, IN_DOWN)
time.sleep(0.15)
ms = moves_of(fb, fa.id, i0)
check("forest: blocked by map edge and apple box -> turn-only S2C_Move (dest = own tile), seen by the other player",
      [(m["dx"], m["dy"], m["dir"]) for m in ms] == [(0, 0, IN_UP), (0, 0, IN_DOWN)], str(ms))

# 물풍선 설치 → 오른쪽 (1,0)으로 (2,0은 블록이라 멈춤) → 아래 (1,1): 사거리 1 밖
i0 = fa.mark()
j0 = fb.mark()
fa.send(T["ATTACK"])
a1 = fb.wait(T["ATTACK_R"], j0, secs=1)
atk = attack(a1[2]) if a1 else {}
check("forest: C2S_Attack -> S2C_Attack to the room (bomb 0, owner A, at (0,0), reach 1)",
      atk == dict(bomb=0, owner=fa.id, x=0, y=0, reach=1), str(atk))
fa.send(T["INPUT"], bytes([IN_RIGHT]))
time.sleep(0.25)
fa.send(T["INPUT"], bytes([IN_NONE]))
time.sleep(0.05)
tap(fa, IN_DOWN)
time.sleep(0.15)
ms = moves_of(fa, fa.id, i0)
check("forest: A walks off its own bomb: (0,0)->(1,0), stops at the block, then ->(1,1)",
      len(ms) >= 2 and (ms[0]["dx"], ms[0]["dy"]) == (1, 0) and (ms[1]["x"], ms[1]["y"], ms[1]["dx"], ms[1]["dy"]) == (1, 0, 1, 1)
      and ms[0]["speed"] == 1.0, str(ms))
ex = fa.wait(T["EXPLODE"], i0, secs=2)
dt = ex[1] - a1[1] if ex and a1 else -1
check("forest: S2C_Explode about 1 s after the bomb (fuse 20 x 50 ms)", 0.85 <= dt <= 1.3, f"{dt:.3f}s")
check("forest: flame reach = right 1 only (edge up/left, apple box below)",
      ex and explode(ex[2]) == dict(bomb=0, left=0, right=1, up=0, down=0), str(explode(ex[2]) if ex else None))
time.sleep(0.7)   # 물줄기 10틱(500 ms)이 끝날 때까지
got = [t for _, t, _ in fa.since(ex[0])] if ex else []
check("forest: A dodged -> no S2C_Hit, no GameOver", T["HIT"] not in got and T["GAME_OVER"] not in got, str(got))

# B는 제자리에서 자기 물풍선에 맞는다: 사과 0, 상자 0 → 탈락 → A 승리
i0 = fa.mark()
fb.send(T["ATTACK"])
a2 = fa.wait(T["ATTACK_R"], i0, secs=1)
check("forest: B's bomb is bomb 1 at (19,0)",
      a2 and attack(a2[2]) == dict(bomb=1, owner=fb.id, x=19, y=0, reach=1), str(attack(a2[2]) if a2 else None))
go = fa.wait(T["GAME_OVER"], i0, secs=2.5)
seq = [(t, b) for _, t, b in fa.since(i0)]
types = [t for t, _ in seq]
hits = [hit(b) for t, b in seq if t == T["HIT"]]
stages = [stage(b) for t, b in seq if t == T["STAGE"]]
check("forest: B hit by its own bomb (victim B, attacker B, bomb)",
      hits == [dict(victim=fb.id, attacker=fb.id, cause=HIT_BOMB)], str(hits))
check("forest: StageState shows B eliminated, A alive",
      stages and stages[-1][fb.id][4] is False and stages[-1][fa.id][4] is True, str(stages))
check("forest: order Attack -> Explode -> Hit -> GameOver",
      go is not None and types.index(T["ATTACK_R"]) < types.index(T["EXPLODE"]) < types.index(T["HIT"]) < types.index(T["GAME_OVER"]),
      str(types))
check("forest: GameOver winner = A, OVER_NORMAL (both players get it)",
      go and game_over(go[2]) == (fa.id, OVER_NORMAL)
      and fb.wait(T["GAME_OVER"], secs=1, pred=lambda b: game_over(b) == (fa.id, OVER_NORMAL)) is not None,
      str(game_over(go[2]) if go else None))
check("forest: GameOver ends ~1 s after B's bomb (rule elimination, not a leave)",
      go and a2 and 0.85 <= go[1] - a2[1] <= 1.4, f"{(go[1] - a2[1]) if go and a2 else -1:.3f}s")

# 게임이 끝난 뒤의 공격은 받지 않는다 (ST_ROOM)
i0 = fa.mark()
fa.send(T["ATTACK"])
time.sleep(0.3)
check("forest: Attack after GameOver is ignored (state check, no S2C_Attack)",
      T["ATTACK_R"] not in [t for _, t, _ in fa.since(i0)] and f"[{fa.id}] not allowed, type 20" in srv.text())

# 같은 방 두 번째 판: 판이 새로 만들어지고 (물풍선 번호 0부터), 이동도 다시 된다
for r in (fa, fb):
    r.send(T["READY"], b"\x01")
time.sleep(0.2)
i0 = fa.mark()
fa.send(T["START"])
ok = fa.wait(T["MAP_INFO"], i0, secs=2) is not None
time.sleep(0.1)
fa.send(T["ATTACK"])
a3 = fa.wait(T["ATTACK_R"], i0, secs=1)
tap(fa, IN_RIGHT)
m3 = fa.wait(T["MOVE"], i0, secs=1, pred=lambda b: move(b)["id"] == fa.id)
check("forest: second game in the same room -> new board (bomb 0 again at (0,0)) and A moves again",
      ok and a3 and attack(a3[2])["bomb"] == 0 and (attack(a3[2])["x"], attack(a3[2])["y"]) == (0, 0)
      and m3 and (move(m3[2])["dx"], move(m3[2])["dy"]) == (1, 0),
      f"{attack(a3[2]) if a3 else None} {move(m3[2]) if m3 else None}")
fb.s.close()   # 물풍선이 남은 채로 나가도 게임이 끝나고 서버는 계속 돈다
go = fa.wait(T["GAME_OVER"], i0, secs=2)
check("forest: B leaves with a bomb ticking -> A wins (others left)", go and game_over(go[2]) == (fa.id, 1))

# ---------------------------------------------------------------- 얼음 (방 2)
(ia, ib), ok = setup(["iceA", "iceB"], 2, MAP_ICE)
check("ice: game starts (GameStart + MapInfo, map 3)", ok)
st = ia.wait(T["STAGE"], secs=2)
s0 = stage(st[2]) if st else {}
check("ice: first StageState = 3 hearts each", s0.get(ia.id, (0, 0, 0))[2] == 3 and s0.get(ib.id, (0, 0, 0))[2] == 3, str(s0))
hearts, i0 = [], ia.mark()
for n in range(3):
    j = ia.mark()
    ib.send(T["ATTACK"])
    h = ia.wait(T["HIT"], j, secs=2, pred=lambda b: hit(b)["victim"] == ib.id)
    if not h:
        break
    s = ia.wait(T["STAGE"], j, secs=1)
    hearts.append(stage(s[2])[ib.id][2] if s else None)
    time.sleep(0.6)   # 물줄기가 사라진 뒤에 다음 물풍선 (물줄기 위에 놓으면 바로 터진다)
check("ice: B loses one heart per hit: 3 -> 2 -> 1 -> 0", hearts == [2, 1, 0], str(hearts))
go = ia.wait(T["GAME_OVER"], i0, secs=1)
last = [stage(b) for _, t, b in ia.since(i0) if t == T["STAGE"]][-1:]
check("ice: third hit eliminates B; A still has 3 hearts",
      last and last[0][ib.id][4] is False and last[0][ia.id][2] == 3 and last[0][ia.id][4] is True, str(last))
check("ice: GameOver winner = A, OVER_NORMAL", go and game_over(go[2]) == (ia.id, OVER_NORMAL),
      str(game_over(go[2]) if go else None))

# ---------------------------------------------------------------- 도시 (방 3): 30초 끝까지
ca, cb = city
go = ca.wait(T["GAME_OVER"], secs=max(1.0, 36 - (time.time() - city_t0)))
pk = ca.since()
dur = go[1] - city_t0 if go else -1
stages = [stage(b) for _, t, b in pk if t == T["STAGE"]]
trains = [(round(ts - city_t0, 1), b[0]) for ts, t, b in pk if t == T["TRAIN"]]
spawns = [round(ts - city_t0, 1) for ts, t, b in pk if t == T["ITEM_SPAWN"]]
clocks = [struct.unpack("<i", b[:4])[0] for _, t, b in pk if t == T["ITEM_GET"] and b[6] == ITEM_CLOCK]
check("city: first StageState = 30 s each", stages and stages[0][ca.id][3] == 30 and stages[0][cb.id][3] == 30,
      str(stages[:1]))
secs_a = [s[ca.id][3] for s in stages]
check("city: StageState about once a second, time going down 30 -> 0",
      25 <= len(stages) <= 40 and secs_a == sorted(secs_a, reverse=True) and secs_a[-1] == 0,
      f"{len(stages)} packets, {secs_a}")
check("city: train leaves after ~10 s and arrives ~4 s later (S2C_Train true, false)",
      len(trains) >= 2 and trains[0][1] == 1 and trains[1][1] == 0 and 9 <= trains[0][0] <= 11.5
      and 3.5 <= trains[1][0] - trains[0][0] <= 5.5, str(trains))
check("city: train drops items while passing (S2C_ItemSpawn)", len(spawns) >= 1 and 11 <= spawns[0] <= 13.5, str(spawns))
check("city: nobody stands on the tracks -> no train hit", T["HIT"] not in [t for _, t, _ in pk])
if not clocks:
    check("city: both run out of time in the same step -> draw (winnerId -1, OVER_NORMAL) after ~30 s",
          go and game_over(go[2]) == (-1, OVER_NORMAL) and 29 <= dur <= 32,
          f"{game_over(go[2]) if go else None}, {dur:.1f}s")
    check("city: final StageState = both eliminated with 0 s",
          stages and all(stages[-1][p][3] == 0 and stages[-1][p][4] is False for p in (ca.id, cb.id)), str(stages[-1:]))
else:   # 기차가 떨어뜨린 시계가 마침 서 있는 칸에 떨어져 먹은 경우: 시간이 더 많은 사람이 이긴다
    print(f"  (a clock item landed on a player's tile: {clocks})")
    check("city: the player who got the clock outlives the other", go and game_over(go[2])[0] == clocks[0],
          f"{game_over(go[2]) if go else None}")
other = [t for _, t, _ in pk if t in GAME_TYPES and t not in (T["STAGE"], T["TRAIN"], T["ITEM_SPAWN"], T["ITEM_GET"], T["GAME_OVER"])]
check("rooms don't leak: the city players never saw forest/ice moves, bombs or hits", other == [], str(other))

log = srv.stop()
check("server log: three rule-based game overs (forest, ice, city)",
      log.count("game over: winner id") + log.count("game over: draw") - log.count("(others left)") == 3, "")
print("(server log: tests/logs/server_1129.log)")
raise SystemExit(summary(srv))
