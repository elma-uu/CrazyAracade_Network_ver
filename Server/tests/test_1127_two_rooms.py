# 11/27: 4인 방 2개를 동시에 진행 (김형민)
# 방 1(숲)·방 2(얼음)에 4명씩 → 동시에 시작 → 번갈아 한 명씩 나가 마지막 1명이 승리 →
# 두 방이 서로 섞이지 않는지, 끝난 뒤 다시 4명이 모여 두 번째 판을 시작할 수 있는지 확인한다.
# (규칙에 따른 탈락은 게임 루프가 연결된 뒤에 시험할 수 있어서, 여기서는 나가기로 판을 끝낸다)
import socket, struct, time
from net import *

OVER_OTHERS_LEFT = 1
CORNERS = [(0, 0), (19, 0), (0, 19), (19, 19)]


def types(packets):
    return [t for t, _ in packets]


print("[11/27] two 4-player rooms at the same time")
srv = Server("server_1127")
check("server starts", "running" in srv.text())

watch = player("watch")
rooms = {1: [player(f"r1p{i}") for i in range(4)], 2: [player(f"r2p{i}") for i in range(4)]}
maps = {1: 1, 2: 3}   # 숲, 얼음

for r, ps in rooms.items():
    for s in ps:
        check(f"room {r}: {s.my_id} joins", join(s, r))
    host = ps[0]
    host.sendall(pkt(T["SELECT_MAP"], bytes([maps[r]])))
time.sleep(0.2)
for r, ps in rooms.items():
    for k, s in enumerate(ps):                      # 자리 k → 색 6-k (기본 색 0~3과 겹치지 않게)
        s.sendall(pkt(11, bytes([6 - k])))
time.sleep(0.2)
for ps in rooms.values():
    for s in ps:
        s.sendall(pkt(T["READY"], b"\x01"))
time.sleep(0.3)
for s in [watch] + rooms[1] + rooms[2]:
    drain(s, 0.1)

rooms[1][0].sendall(pkt(T["START"]))               # 두 방장이 거의 동시에 시작
rooms[2][0].sendall(pkt(T["START"]))
for r, ps in rooms.items():
    starts = [wait_for(s, T["GAME_START"])[0] for s in ps]
    infos = [wait_for(s, T["MAP_INFO"])[0] for s in ps]
    check(f"room {r}: all 4 get GameStart for map {maps[r]} with their own slot 0..3",
          all(b[0] == maps[r] for b in starts) and [b[1] for b in starts] == [0, 1, 2, 3])
    pl = [struct.unpack_from("<iBBB", starts[0], 2 + k * 7) for k in range(4)]
    check(f"room {r}: four corners, picked colors 6..3",
          all((p[1], p[2]) == CORNERS[k] and p[3] == 6 - k for k, p in enumerate(pl)), str(pl))
    check(f"room {r}: all 4 got the same map", len(set(infos)) == 1 and infos[0][0] == maps[r])
time.sleep(0.2)
for s in rooms[1] + rooms[2]:
    drain(s, 0.1)
watch.sendall(pkt(T["ROOM_LIST"]))
lst, _ = wait_for(watch, T["ROOM_LIST_R"])
st = [struct.unpack_from("<BBBB", lst, i * 20) for i in range(2)]
check("lobby: both rooms PLAYING with 4 players", all(x[2] == 4 and x[3] == 2 for x in st), str(st))

# 번갈아 한 명씩 나가기: 1방 3명, 2방 3명. 남는 사람은 각 방의 마지막 자리(3번)
order = [(1, 0), (2, 1), (1, 1), (2, 0), (1, 2), (2, 2)]
for n, (r, k) in enumerate(order):
    other = 2 if r == 1 else 1
    leaver = rooms[r][k]
    leaver.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, RST)
    leaver.close()
    stay = [s for i, s in enumerate(rooms[r]) if i != k and s.fileno() != -1]
    # 12/3: 고정 시간 대신 알림(PlayerLeave → RoomInfo)이 올 때까지 기다린다 (PC가 바쁠 때 늦게 와도 통과하도록).
    # GameOver는 같은 루프에서 그 뒤에 오므로 조금 더 받는다
    _, skipped = wait_for(stay[0], T["ROOM_INFO"], 3)
    got_same = skipped + [T["ROOM_INFO"]] + types(drain(stay[0], 0.3))
    for s in stay[1:]:                       # 같은 방 나머지 사람의 알림도 비워 둔다
        wait_for(s, T["ROOM_INFO"], 3)
        drain(s, 0.1)
    got_other = [types(drain(s, 0.1)) for s in rooms[other] if s.fileno() != -1]
    last_in_room = (k == 2)
    want_over = T["GAME_OVER"] in got_same
    check(f"step {n + 1}: room {r} slot {k} drops -> room {r} gets PlayerLeave"
          + (" and GameOver" if last_in_room else ", no GameOver yet"),
          T["PLAYER_LEAVE"] in got_same and want_over == last_in_room, str(got_same))
    check(f"step {n + 1}: room {other} gets nothing from room {r}", all(g == [] for g in got_other), str(got_other))

# 두 방 모두 3번 자리가 이겨서 대기 상태로
drain(watch, 0.3)                            # 나갈 때마다 받은 지난 목록은 버린다
watch.sendall(pkt(T["ROOM_LIST"]))
lst, _ = wait_for(watch, T["ROOM_LIST_R"])
st = [struct.unpack_from("<BBBB", lst, i * 20) for i in range(2)]
check("lobby: both rooms back to WAITING with 1 player (the winners)", all(x[2] == 1 and x[3] == 1 for x in st), str(st))
check("server log: two games over (others left)", srv.text().count("(others left)") == 2)

# 두 번째 판: 남은 승자(방장) + 새로 3명씩
for r in (1, 2):
    winner = rooms[r][3]
    newcomers = [player(f"r{r}n{i}") for i in range(3)]
    for s in newcomers:
        join(s, r)
    for s in [winner] + newcomers:
        s.sendall(pkt(T["READY"], b"\x01"))
    time.sleep(0.3)
    winner.sendall(pkt(T["START"]))
    got = [wait_for(s, T["GAME_START"])[0][0] for s in [winner] + newcomers]
    check(f"room {r}: second round with 4 players starts (winner is host now)", len(got) == 4)
    rooms[r] = [winner] + newcomers

for s in [watch] + rooms[1] + rooms[2]:
    s.close()
time.sleep(0.3)
check("server still alive", srv.p.poll() is None)
code = summary(srv)
srv.stop()
raise SystemExit(code)
