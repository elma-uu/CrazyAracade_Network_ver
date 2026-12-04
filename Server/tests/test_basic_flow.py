# 기본 흐름 점검 (김형민): 로그인 → 방 입장 → 레디 → 시작(GameStart → StageState → MapInfo) → 게임 중 끊김
# 규동 님 DummyClient(DummyClient/bin/Release/DummyClient.exe)가 빌드돼 있으면 에코 5가지도 함께 돌린다
import os, socket, subprocess, struct, time
from net import *

print("[basic] login -> room -> ready -> start -> in-game disconnect")
srv = Server("server_basic")
check("server starts", "running" in srv.text())

dummy = os.path.join(HERE, "..", "..", "DummyClient", "bin", "Release", "DummyClient.exe")
if os.path.exists(dummy):
    for mode in (["normal", "hi"], ["byte", "split"], ["bundle"], ["bad-small"], ["bad-large"]):
        r = subprocess.run([dummy, HOST, *mode], capture_output=True, timeout=30)
        check(f"DummyClient {mode[0]} (민규동)", r.returncode == 0)
else:
    print("  (DummyClient not built, echo checks skipped)")

a, b = player("alpha"), player("bravo")
check("two players log in", a.my_id >= 0 and b.my_id >= 0)
for s in (a, b):
    check("join room 1", join(s, 1))
a.sendall(pkt(T["SELECT_MAP"], b"\x01"))
time.sleep(0.2)
for s in (a, b):
    s.sendall(pkt(T["READY"], b"\x01"))
time.sleep(0.3)
a.sendall(pkt(T["START"]))
for s in (a, b):
    gs, _ = wait_for(s, T["GAME_START"])
    mi, before = wait_for(s, T["MAP_INFO"])
    check("GameStart then MapInfo (only StageState between)", gs[0] == 1 and len(mi) + 3 == 804
          and all(t == T["STAGE"] for t in before), str(before))
b.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, RST)
b.close()
body, _ = wait_for(a, T["GAME_OVER"])
check("bravo drops -> alpha wins", game_over(body)[0] == a.my_id)
a.close()
time.sleep(0.3)
check("server still alive", srv.p.poll() is None)
code = summary(srv)
srv.stop()
raise SystemExit(code)
