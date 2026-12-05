# 12/4: 계획서 1·2·3.4장의 로그인·방 규칙 (Self-Check List 근거) (김형민)
#   닉네임 규칙·중복, 33번째 접속 거부, 정원 4명, 시작 조건(2명 이상 + 방장 포함 전원 레디, 방장만),
#   방장만 맵 선택 + 맵이 바뀌면 전원 레디 해제, 색 0~6·중복 금지, 방 나가기 → 로비, 잘못된 방 번호
import socket, struct, time
from net import *

print("[12/4] login / room rules from the plan")
srv = Server("server_1204")
check("server starts", "running" in srv.text())


def login_raw(name_bytes):
    s = Sock(socket.AF_INET, socket.SOCK_STREAM)
    s.settimeout(3)
    s.connect((HOST, PORT))
    s.sendall(pkt(T["LOGIN"], name_bytes.ljust(16, b"\0")[:16]))
    t, b = recv_pkt(s)
    return s, b[0] == 1


def room_info(body):
    """S2C_RoomInfo → (맵, 방장 자리, [(id, color, ready, exist)])"""
    players = []
    for i in range(4):
        pid, name, color, ready, exist = struct.unpack_from("<i16sB??", body, 3 + i * 23)
        players.append((pid, color, ready, exist))
    return body[1], body[2], players


def last_info(s, secs=0.4):
    infos = [b for t, b in drain(s, secs) if t == T["ROOM_INFO"]]
    return room_info(infos[-1]) if infos else None


# --- 닉네임 ---
a = player("alpha")
s, ok = login_raw("alpha".encode())
check("same nickname while 'alpha' is online -> login fails", not ok)
s.close()
for bad, why in ((b"", "empty"), (b"al pha", "space"), (b"x" * 16, "16 bytes, no room for '\\0'")):
    s, ok = login_raw(bad)
    check(f"nickname rejected: {why}", not ok)
    s.close()
s, ok = login_raw("김형민".encode("utf-8"))
check("Korean UTF-8 nickname (9 bytes) is accepted", ok)
s.close()

# --- 방 번호·정원 ---
a.sendall(pkt(T["JOIN"], bytes([9])))
time.sleep(0.3)
check("room 9 (only 1~8 exist) -> ignored, still in the lobby",
      T["ENTER"] not in [t for t, _ in drain(a, 0.2)] and "invalid room 9" in srv.text())
four = [a] + [player(f"p{i}") for i in range(2, 5)]
check("4 players enter room 1", all(join(s, 1) for s in four))
e = player("fifth")
e.sendall(pkt(T["JOIN"], bytes([1])))
body, _ = wait_for(e, T["ENTER"])
check("5th player -> S2C_RoomEnterResult fail, reason ENTER_FULL", body[0] == 0 and body[3] == 1, str(tuple(body)))
for s in four[2:]:
    s.sendall(pkt(T["LEAVE"]))
time.sleep(0.3)
check("C2S_LeaveRoom -> back to the lobby, can join another room", join(four[2], 2))
for s in four:
    drain(s, 0.1)

# --- 시작 조건 (방 1: 방장 alpha, 손님 p2) ---
host, guest = four[0], four[1]
host.sendall(pkt(T["START"]))
time.sleep(0.3)
check("host starts while nobody is ready -> no GameStart", T["GAME_START"] not in [t for t, _ in drain(host, 0.2)])
guest.sendall(pkt(T["READY"], b"\x01"))
time.sleep(0.2)
host.sendall(pkt(T["START"]))
time.sleep(0.3)
check("guest ready, host not ready -> no GameStart (host must be ready too)",
      T["GAME_START"] not in [t for t, _ in drain(host, 0.2)] and "not everyone is ready" in srv.text())
host.sendall(pkt(T["READY"], b"\x01"))
time.sleep(0.2)
guest.sendall(pkt(T["START"]))
time.sleep(0.3)
check("everyone ready but the guest presses start -> ignored (host only)",
      T["GAME_START"] not in [t for t, _ in drain(guest, 0.2)] and "not host" in srv.text())
drain(host, 0.1)

# --- 맵: 방장만, 바뀌면 전원 레디 해제 ---
guest.sendall(pkt(T["SELECT_MAP"], bytes([3])))
time.sleep(0.3)
info = last_info(host)
check("guest selects a map -> ignored (map stays forest)", info is None or info[0] == 1, str(info))
host.sendall(pkt(T["SELECT_MAP"], bytes([3])))
info = last_info(host)
check("host selects ice -> RoomInfo map 3 and every ready flag cleared",
      info and info[0] == 3 and not any(p[2] for p in info[2] if p[3]), str(info))

# --- 색: 0~6, 남이 쓰는 색은 안 됨 ---
host.sendall(pkt(T["SELECT_COLOR"], bytes([5])))
info = last_info(host)
check("host picks color 5", info and info[2][0][1] == 5, str(info))
guest.sendall(pkt(T["SELECT_COLOR"], bytes([5])))
time.sleep(0.3)
info = last_info(host)
check("guest picks color 5 (in use) -> rejected", (info is None or info[2][1][1] != 5) and "color in use" in srv.text(), str(info))
guest.sendall(pkt(T["SELECT_COLOR"], bytes([7])))
time.sleep(0.3)
check("color 7 (only 0~6) -> rejected", "invalid color" in srv.text())

# --- 혼자서는 시작 불가 ---
solo = four[2]          # 방 2에 혼자
solo.sendall(pkt(T["READY"], b"\x01"))
time.sleep(0.2)
solo.sendall(pkt(T["START"]))
time.sleep(0.3)
check("alone in a room, ready, start -> no GameStart (needs 2+)",
      T["GAME_START"] not in [t for t, _ in drain(solo, 0.2)] and "need 2+ players" in srv.text())

# --- 2명 + 전원 레디 + 방장 → 시작 ---
guest.sendall(pkt(T["READY"], b"\x01"))
host.sendall(pkt(T["READY"], b"\x01"))
time.sleep(0.2)
host.sendall(pkt(T["START"]))
b1, _ = wait_for(host, T["GAME_START"])
b2, _ = wait_for(guest, T["GAME_START"])
check("2 players, both ready, host starts -> both get GameStart (map 3, own slot)", b1[0] == 3 and b1[1] == 0 and b2[1] == 1)

# --- 33번째 접속은 바로 끊긴다 (MAX_USER 32) ---
others = []
while True:
    try:
        s = socket.create_connection((HOST, PORT), timeout=2)
    except OSError:
        break
    others.append(s)
    if len(others) > 40:
        break
time.sleep(0.5)
alive = 0
for s in others:
    s.settimeout(0.2)
    try:
        alive += s.recv(1) != b""          # 서버가 끊었으면 b"" (또는 RST)
    except socket.timeout:
        alive += 1                         # 아직 연결됨 (보낼 것이 없어 조용함)
    except OSError:
        pass
in_use = len(four) + 1     # alpha, p2~p4, fifth (닉네임 검사용 접속은 이미 닫음)
check("connections beyond 32 users are closed right away ('full' in the log)",
      "full (32 users)" in srv.text() and alive + in_use == 32, f"{alive} extra stayed, {in_use} already in use")
for s in others:
    s.close()

srv.stop()
raise SystemExit(summary(srv))
