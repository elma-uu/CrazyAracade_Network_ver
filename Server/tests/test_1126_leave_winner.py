# 11/26: 게임 중에 나가면 탈락, 마지막 생존자가 승리 (S2C_GameOver, OVER_OTHERS_LEFT) (김형민)
import socket, struct, time
from net import *

OVER_NORMAL, OVER_OTHERS_LEFT = 0, 1
print("[11/26] in-game leave -> elimination and winner")
srv = Server("server_1126")
check("server starts", "running" in srv.text())

watch = player("watch")

# --- 2 players: the other one drops -> I win, reason OTHERS_LEFT ---
a, b = player("alpha"), player("bravo")
start_game(a, [a, b], room=1)
drain(watch)
b.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, RST); b.close()
body, skipped = wait_for(a, T["GAME_OVER"])
check("bravo drops mid-game -> alpha gets PlayerLeave/RoomInfo then S2C_GameOver",
      skipped[:2] == [T["PLAYER_LEAVE"], T["ROOM_INFO"]], str(skipped))
check("...winner = alpha, reason OVER_OTHERS_LEFT", game_over(body) == (a.my_id, OVER_OTHERS_LEFT), str(game_over(body)))
b2, _ = wait_for(a, T["ROOM_INFO"])
ready_flags = [struct.unpack_from("<i16sB??", b2, 3 + i * 23)[3] for i in range(4)]
check("...followed by RoomInfo with ready cleared", not any(ready_flags))
lst, _ = wait_for(watch, T["ROOM_LIST_R"])
check("lobby sees room 1 WAITING with 1 player", lst[2] == 1 and lst[3] == 1, str(tuple(lst[:4])))
a.sendall(pkt(T["READY"], b"\x01"))
r, _ = wait_for(a, T["ROOM_INFO"])
check("alpha is back in the room and can ready again", struct.unpack_from("<i16sB??", r, 3)[3] is True)
check("server log: game over (others left)", "(others left)" in srv.text())

# --- 3 players in room 2: one leaves (game continues), then another leaves (game ends) ---
p1, p2, p3 = player("p1"), player("p2"), player("p3")
start_game(p1, [p1, p2, p3], room=2)
p3.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, RST); p3.close()
time.sleep(0.4)
got = [t for t, _ in drain(p1, 0.4)]
check("3 players, one leaves -> PlayerLeave but no GameOver (2 still alive)",
      T["PLAYER_LEAVE"] in got and T["GAME_OVER"] not in got, str(got))
p2.close()
body, _ = wait_for(p1, T["GAME_OVER"])
check("second one leaves -> p1 wins with OVER_OTHERS_LEFT", game_over(body) == (p1.my_id, OVER_OTHERS_LEFT), str(game_over(body)))

# --- host leaves a 2-player game: the other wins and becomes host ---
h, g = player("host2"), player("guest2")
start_game(h, [h, g], room=3)
h.close()
body, skipped = wait_for(g, T["GAME_OVER"])
check("host leaves mid-game -> guest wins", game_over(body)[0] == g.my_id)
info, _ = wait_for(g, T["ROOM_INFO"])
check("...and guest is now host of the waiting room", info[2] == 1, f"hostSlot={info[2]}")

# --- everyone leaves a game -> room just empties, no game over sent anywhere ---
x, y = player("x"), player("y")
start_game(x, [x, y], room=4)
x.close(); y.close()
time.sleep(0.4)
watch.sendall(pkt(T["ROOM_LIST"]))
lst, _ = wait_for(watch, T["ROOM_LIST_R"])
r4 = struct.unpack_from("<BBBB", lst, 3 * 20)
check("all players of a game leave -> room 4 EMPTY", r4[2] == 0 and r4[3] == 0, str(r4))

for s in (a, p1, g, watch):
    s.close()
time.sleep(0.3)
check("server still alive", srv.p.poll() is None)
code = summary(srv)
srv.stop()
raise SystemExit(code)
