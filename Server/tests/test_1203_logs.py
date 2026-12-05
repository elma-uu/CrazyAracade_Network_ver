# 12/3: 서버 예외·로그 정리 (김형민)
#   - 모든 로그 줄 앞에 시각 (HH:MM:SS.mmm)
#   - 끊김은 이유와 함께 한 줄: closed by client / connection reset / bad packet. 상대가 끊은 RST는 [error]가 아님
#   - 클라이언트가 얼마든지 반복할 수 있는 로그(무시한 패킷·거절·맵 변경)는 세션마다 5초에 10줄까지,
#     건너뛴 줄 수는 다음 구간과 끊길 때 알린다. 그동안에도 서버는 다른 클라이언트에 바로 응답한다
import re, socket, struct, time
from net import *

print("[12/3] server logs: timestamps, disconnect reasons, repeated-log limit")
srv = Server("server_1203")
check("server starts", "running" in srv.text())


def lines_of(sid, text):
    return [l for l in srv.text().splitlines() if f"[{sid}] " in l and text in l]


# --- 끊긴 이유 ---
a = player("alpha")
a.close()   # 보통 종료 (FIN)
b = player("bravo")
b.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, RST)
b.close()   # 강제 종료 (RST)
e = player("echo")
e.sendall(struct.pack("<HB", 2000, 1))   # 말이 안 되는 size
f = player("foxtrot")
f.sendall(struct.pack("<HB", 10, T["LOGIN"]) + b"x" * 7)   # 종류는 맞는데 크기가 다름
time.sleep(0.5)
check("normal close -> 'disconnected (closed by client)'", lines_of(a.my_id, "disconnected (closed by client)"),
      str(lines_of(a.my_id, "disconnected")))
check("forced close (RST) -> 'disconnected (connection reset)'", lines_of(b.my_id, "disconnected (connection reset)"),
      str(lines_of(b.my_id, "disconnected")))
check("invalid size field -> 'disconnected (bad packet)'", lines_of(e.my_id, "disconnected (bad packet)"),
      str(lines_of(e.my_id, "disconnected")))
check("wrong size for the type -> 'disconnected (bad packet)'", lines_of(f.my_id, "disconnected (bad packet)"),
      str(lines_of(f.my_id, "disconnected")))
check("a client reset is not logged as [error]", "[error]" not in srv.text(), srv.text()[-500:])

# --- 반복 로그 제한: 로비에서 C2S_Attack 2000개 (상태가 맞지 않아 무시되는 패킷) ---
c = player("charlie")
watch = player("watch")
t0 = time.time()
c.sendall(pkt(T["ATTACK"]) * 2000)
time.sleep(0.3)
d = player("delta")   # 쏟아지는 동안에도 다른 사람은 바로 로그인된다
login_ms = (time.time() - t0) * 1000
c.sendall(pkt(T["ROOM_LIST"]))
got, _ = wait_for(c, T["ROOM_LIST_R"], 2)
check("2000 ignored packets -> only 10 'not allowed' log lines", len(lines_of(c.my_id, "not allowed")) == 10,
      str(len(lines_of(c.my_id, "not allowed"))))
check("...the flooding client stays connected and still gets answers", got is not None)
check("...and another client logs in meanwhile", d.my_id >= 0, f"{login_ms:.0f} ms")
time.sleep(5.2)   # 다음 5초 구간
c.sendall(pkt(T["ATTACK"]))
time.sleep(0.3)
skipped = lines_of(c.my_id, "similar log lines skipped")
check("next 5 s window: '(1990 similar log lines skipped)', then logging resumes",
      skipped and "(1990 similar" in skipped[0] and len(lines_of(c.my_id, "not allowed")) == 11, str(skipped))
c.close()
time.sleep(0.3)
check("disconnect line reports the total skipped",
      lines_of(c.my_id, "disconnected (closed by client, 1990 repeated log lines were skipped)"),
      str(lines_of(c.my_id, "disconnected")))

# --- 방 로그도 같은 제한: 방장이 맵을 300번 바꿈 ---
join(d, 1)
for i in range(300):
    d.sendall(pkt(T["SELECT_MAP"], bytes([2 + i % 2])))
time.sleep(0.5)
maps = [l for l in srv.text().splitlines() if "[room 1] map ->" in l]
check("host switching maps 300 times -> at most 10 'map ->' lines", 1 <= len(maps) <= 10, str(len(maps)))

# --- 모든 줄에 시각 ---
log = srv.stop()
plain = [l for l in log.splitlines() if l.strip() and not re.match(r"\d\d:\d\d:\d\d\.\d{3} ", l)]
check("every log line starts with HH:MM:SS.mmm", not plain, str(plain[:3]))
raise SystemExit(summary(srv))
