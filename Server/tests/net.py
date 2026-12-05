# 서버 테스트 공용 도우미 (김형민)
# 서버를 127.0.0.1:9000으로 띄우고, 테스트가 클라이언트 역할을 한다.
# 서버 exe: Server/x64/Debug/CrazyArcadeServer.exe (환경 변수 CA_SERVER_EXE로 바꿀 수 있다)
# 서버 로그는 tests/logs/ 에 남는다 (Debug 서버는 방·세션 기록이 어긋나면 "[check]"를 찍는다)
# 11/30부터 서버가 게임 결과를 exe 폴더의 records.txt에 쓰므로, 테스트가 끝나면 원래 내용으로 되돌린다
import atexit, os, socket, struct, subprocess, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
EXE = os.environ.get("CA_SERVER_EXE", os.path.join(HERE, "..", "x64", "Debug", "CrazyArcadeServer.exe"))
LOG_DIR = os.path.join(HERE, "logs")
HOST, PORT = "127.0.0.1", 9000
RST = b"\x01\x00\x00\x00\x00\x00\x00\x00"   # SO_LINGER {1, 0}: close()가 RST를 보낸다 (강제 끊김)
T = dict(LOGIN=3, LOGIN_RESULT=4, ROOM_LIST=5, ROOM_LIST_R=6, JOIN=7, ENTER=8, ROOM_INFO=9, SELECT_MAP=10, SELECT_COLOR=11,
         READY=12, START=13, LEAVE=14, PLAYER_LEAVE=15, GAME_START=16, MAP_INFO=17, INPUT=18, STAGE=27, GAME_OVER=29)
RECORDS = os.path.join(os.path.dirname(os.path.abspath(EXE)), "records.txt")
_records_before = open(RECORDS, "rb").read() if os.path.exists(RECORDS) else None   # 테스트 전 전적 파일
_procs, RESULTS = [], []


def restore_records():
    """records.txt를 테스트 시작 전 상태로 (없었으면 지운다)"""
    if _records_before is None:
        if os.path.exists(RECORDS):
            os.remove(RECORDS)
    else:
        with open(RECORDS, "wb") as f:
            f.write(_records_before)


def write_records(text):
    """서버를 띄우기 전에 전적 파일 내용을 정해 둔다 (None이면 파일 없음)"""
    if text is None:
        if os.path.exists(RECORDS):
            os.remove(RECORDS)
    else:
        with open(RECORDS, "wb") as f:
            f.write(text.encode("utf-8"))


def read_records():
    """records.txt → {닉네임: (승, 패)}"""
    if not os.path.exists(RECORDS):
        return {}
    out = {}
    for line in open(RECORDS, encoding="utf-8").read().splitlines():
        name, win, lose = line.split()
        out[name] = (int(win), int(lose))
    return out


@atexit.register
def _cleanup():
    for p in _procs:
        if p.poll() is None:
            p.kill()
    for p in _procs:
        p.wait()
    restore_records()


class Server:
    def __init__(self, tag="server"):
        os.makedirs(LOG_DIR, exist_ok=True)
        self.log_path = os.path.join(LOG_DIR, f"{tag}.log")
        self.log = open(self.log_path, "wb")
        self.p = subprocess.Popen([EXE, str(PORT), HOST], stdout=self.log, stderr=subprocess.STDOUT,
                                  creationflags=subprocess.CREATE_NO_WINDOW)
        _procs.append(self.p)
        end = time.time() + 5
        while time.time() < end and "running" not in self.text():
            time.sleep(0.05)

    def text(self):
        if not self.log.closed:
            self.log.flush()
        return open(self.log_path, "rb").read().decode("utf-8", "replace")

    def stop(self):
        if self.p.poll() is None:
            self.p.kill()
        self.p.wait()
        self.log.close()
        return self.text()


def check(name, cond, detail=""):
    RESULTS.append(bool(cond))
    print(("  PASS " if cond else "  FAIL ") + name + (f"  -- {detail}" if detail and not cond else ""))


def pkt(t, body=b""):
    return struct.pack("<HB", 3 + len(body), t) + body


def recv_exact(s, n):
    d = b""
    while len(d) < n:
        c = s.recv(n - len(d))
        if not c:
            raise ConnectionError("closed")
        d += c
    return d


def recv_pkt(s):
    size, t = struct.unpack("<HB", recv_exact(s, 3))
    return t, recv_exact(s, size - 3)


def drain(s, wait=0.3):
    """wait초 안에 도착한 패킷을 모두 읽어 [(type, body)]로 돌려준다"""
    out = []
    old = s.gettimeout()
    s.settimeout(wait)
    try:
        while True:
            out.append(recv_pkt(s))
    except (socket.timeout, ConnectionError, OSError):
        pass
    finally:
        s.settimeout(old)
    return out


def wait_for(s, t, secs=3.0):
    """type t가 올 때까지 다른 패킷은 건너뛴다. (body, 건너뛴 type 목록)"""
    end = time.time() + secs
    skipped = []
    s.settimeout(secs)
    while time.time() < end:
        tt, b = recv_pkt(s)
        if tt == t:
            return b, skipped
        skipped.append(tt)
    raise TimeoutError(t)


class Sock(socket.socket):
    """세션 ID(my_id)를 들고 다니는 소켓"""


def player(name):
    """접속 + 로그인한 클라이언트"""
    s = Sock(socket.AF_INET, socket.SOCK_STREAM)
    s.settimeout(3)
    s.connect((HOST, PORT))
    s.sendall(pkt(T["LOGIN"], name.encode("utf-8").ljust(16, b"\0")))
    t, b = recv_pkt(s)
    assert t == T["LOGIN_RESULT"] and b[0] == 1, name
    s.my_id, s.win, s.lose = struct.unpack_from("<iHH", b, 1)   # 11/30: 로그인할 때 받은 전적
    wait_for(s, 32)   # 12/5: 로그인 직후 오는 로비 접속자 목록(S2C_OnlineUsers)까지 받는다
    return s


def join(s, room):
    s.sendall(pkt(T["JOIN"], bytes([room])))
    b, _ = wait_for(s, T["ENTER"])
    return b[0] == 1


def start_game(host, players, room=1):
    """players가 room에 들어가 전원 레디 → host가 시작. GameStart·MapInfo까지 받은 뒤 나머지는 비운다"""
    for s in players:
        join(s, room)
    for s in players:
        s.sendall(pkt(T["READY"], b"\x01"))
    time.sleep(0.2)
    host.sendall(pkt(T["START"]))
    for s in players:
        wait_for(s, T["GAME_START"])
        wait_for(s, T["MAP_INFO"])
    time.sleep(0.1)
    for s in players:
        drain(s, 0.1)


def game_over(body):
    """S2C_GameOver → (winnerId, reason)"""
    winner, reason, win, lose = struct.unpack("<iBHH", body)
    return winner, reason


def over_record(body):
    """S2C_GameOver → 받는 사람의 바뀐 전적 (win, lose)"""
    return struct.unpack("<iBHH", body)[2:]


def summary(server=None):
    if server:
        check("no [check] consistency errors in the server log", "[check]" not in server.text())
    print(f"\n{sum(RESULTS)}/{len(RESULTS)} checks passed")
    return 0 if all(RESULTS) else 1


# ---------------------------------------------------------------- 게임 진행 (11/29부터)
T.update(MOVE=19, ATTACK=20, ATTACK_R=21, EXPLODE=22, BLOCK_BREAK=23, ITEM_SPAWN=24, ITEM_GET=25,
         HIT=26, TRAIN=28)
T.update(CHAT=30, CHAT_R=31)   # 12/5 채팅
MAP_FOREST, MAP_CITY, MAP_ICE = 1, 2, 3
IN_NONE, IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT = range(5)
OVER_NORMAL, HIT_BOMB, ITEM_CLOCK = 0, 0, 4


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
    """S2C_Move (12/5 실수 좌표): x, y는 칸 단위 실수, tx·ty는 몸 가운데에서 가장 가까운 칸"""
    i, x, y, d, sp = struct.unpack("<iffBf", b)
    return dict(id=i, x=x, y=y, tx=int(x + 0.5), ty=int(y + 0.5), dir=d, speed=sp)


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
    """방향키를 잠깐 눌렀다 뗀다 (12/5 실수 좌표: 누른 시간만큼만 가고 떼면 그 자리에 선다)"""
    r.send(T["INPUT"], bytes([d]))
    time.sleep(hold)
    r.send(T["INPUT"], bytes([IN_NONE]))


def moves_of(r, pid, frm):
    return [move(b) for _, t, b in r.since(frm) if t == T["MOVE"] and move(b)["id"] == pid]
