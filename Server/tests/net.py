# 서버 테스트 공용 도우미 (김형민)
# 서버를 127.0.0.1:9000으로 띄우고, 테스트가 클라이언트 역할을 한다.
# 서버 exe: Server/x64/Debug/CrazyArcadeServer.exe (환경 변수 CA_SERVER_EXE로 바꿀 수 있다)
# 서버 로그는 tests/logs/ 에 남는다 (Debug 서버는 방·세션 기록이 어긋나면 "[check]"를 찍는다)
import atexit, os, socket, struct, subprocess, time

HERE = os.path.dirname(os.path.abspath(__file__))
EXE = os.environ.get("CA_SERVER_EXE", os.path.join(HERE, "..", "x64", "Debug", "CrazyArcadeServer.exe"))
LOG_DIR = os.path.join(HERE, "logs")
HOST, PORT = "127.0.0.1", 9000
RST = b"\x01\x00\x00\x00\x00\x00\x00\x00"   # SO_LINGER {1, 0}: close()가 RST를 보낸다 (강제 끊김)
T = dict(LOGIN=3, LOGIN_RESULT=4, ROOM_LIST=5, ROOM_LIST_R=6, JOIN=7, ENTER=8, ROOM_INFO=9, SELECT_MAP=10,
         READY=12, START=13, LEAVE=14, PLAYER_LEAVE=15, GAME_START=16, MAP_INFO=17, INPUT=18, STAGE=27, GAME_OVER=29)
_procs, RESULTS = [], []


@atexit.register
def _cleanup():
    for p in _procs:
        if p.poll() is None:
            p.kill()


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
    s.my_id = struct.unpack_from("<i", b, 1)[0]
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


def summary(server=None):
    if server:
        check("no [check] consistency errors in the server log", "[check]" not in server.text())
    print(f"\n{sum(RESULTS)}/{len(RESULTS)} checks passed")
    return 0 if all(RESULTS) else 1
