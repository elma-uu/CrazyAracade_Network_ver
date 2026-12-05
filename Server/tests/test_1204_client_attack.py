# 12/4: 클라이언트 C2S_Attack 송신 (김형민) · 12/5: 클라이언트 채팅 송신도 같은 프로브로
#   Self-Check 중에 클라이언트가 C2S_Attack을 보내지 않는 것을 찾아 NetworkManager::SendAttack을 추가하고
#   온라인 스테이지에서 Space·Enter를 누르면 보내게 했다. 여기서는 실제 클라 NetworkManager.cpp로 만든
#   프로브(client_attack_probe.cpp)가 실제 서버에 접속해 물풍선을 놓는지 본다. 방장은 파이썬 클라이언트
#   (키 입력 → SendAttack 연결은 화면이 필요해 12/6 실제 클라 테스트에서 확인)
import os, struct, subprocess, sys, time
from net import *

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
OUT = os.path.join(HERE, "logs", "client_attack_probe")
EXE = os.path.join(OUT, "client_attack_probe.exe")


def build_probe():
    os.makedirs(OUT, exist_ok=True)
    vswhere = os.path.join(os.environ["ProgramFiles(x86)"], "Microsoft Visual Studio", "Installer", "vswhere.exe")
    vs = subprocess.run([vswhere, "-latest", "-property", "installationPath"], capture_output=True, text=True).stdout.strip()
    bat = os.path.join(OUT, "build.bat")
    with open(bat, "w", encoding="utf-8") as f:
        f.write(f'@call "{vs}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul\n'
                f'cl /nologo /EHsc /std:c++17 /utf-8 /W3 '
                f'/I "{ROOT}\\Client\\CrazyArcade" /I "{ROOT}\\Common" '
                f'"{HERE}\\client_attack_probe.cpp" "{ROOT}\\Client\\CrazyArcade\\NetworkManager.cpp" '
                f'/Fo"{OUT}\\\\" /Fe"{EXE}" ws2_32.lib user32.lib\n')
    # cl은 콘솔 코드 페이지(한글 Windows는 cp949)로 출력한다. 콘솔에 못 찍는 글자가 있어도 테스트가 죽지 않게 바꿔서 찍는다
    r = subprocess.run(["cmd", "/c", bat], capture_output=True, text=True, encoding="oem", errors="replace")
    if r.returncode != 0:
        enc = sys.stdout.encoding or "utf-8"
        print(r.stdout[-3000:].encode(enc, "replace").decode(enc))
    return r.returncode == 0


print("[12/4] client sends C2S_Attack (real client NetworkManager.cpp against the server)")
check("probe builds from the client's NetworkManager.cpp", build_probe())
srv = Server("server_1204_attack")
check("server starts", "running" in srv.text())

host = player("host")
join(host, 1)
probe = subprocess.Popen([EXE], stdout=subprocess.PIPE, text=True)

# 프로브가 들어와 레디할 때까지
ready = False
end = time.time() + 5
while time.time() < end and not ready:
    try:
        t, b = recv_pkt(host)
    except OSError:
        continue
    if t == T["ROOM_INFO"]:
        guest = struct.unpack_from("<i16sB??", b, 3 + 23)
        ready = guest[4] and guest[3]
check("probe logs in, joins room 1 and readies", ready)

host.sendall(pkt(T["READY"], b"\x01"))
time.sleep(0.2)
host.sendall(pkt(T["START"]))
attack_seen = None
host_types = []
end = time.time() + 3
while time.time() < end and attack_seen is None:
    try:
        t, b = recv_pkt(host)
    except OSError:
        continue
    host_types.append(t)
    if t == T["ATTACK_R"]:
        attack_seen = attack(b)

out, _ = probe.communicate(timeout=15)
lines = {}
for line in out.splitlines():
    k, *v = line.split()
    lines.setdefault(k, []).append([int(x) for x in v])
print("  probe:", " | ".join(out.split("\n")))

my_id = lines.get("LOGIN", [[-1]])[0][0]
start = lines.get("START", [[-1, -1, -1]])[0]
atk = lines.get("ATTACK", [])
check("probe gets GameStart (slot 1)", start[0] == 1, str(start))
check("SendAttack -> server answers S2C_Attack to the sender, owner = me, on my start tile",
      len(atk) == 1 and atk[0][0] == my_id and atk[0][1:3] == start[1:3], f"{atk} start={start}")
check("the other player (host) also gets that S2C_Attack", attack_seen is not None and attack_seen["owner"] == my_id,
      f"{attack_seen} host got types {host_types}")
check("second SendAttack on the same tile -> no second bomb", lines.get("SECOND", [[-1]])[0][0] == 0,
      str(lines.get("SECOND")))
check("probe finished", "DONE" in lines and probe.returncode == 0, str(probe.returncode))
# 12/5 채팅: 같은 프로브가 로비에서 NetworkManager::SendChat
check("client SendChat (Korean) -> S2C_Chat back to the lobby with my id, name and the same text",
      lines.get("CHAT1", [[0]])[0][0] == 1, str(lines.get("CHAT1")))
check("client cuts a 300-byte Korean line on a character boundary -> server accepts it (valid UTF-8, <= 191 bytes)",
      lines.get("CHAT2", [[0, 0]])[0][0] == 1, str(lines.get("CHAT2")))
check("no [error] in the server log", "[error]" not in srv.text())

host.close()
srv.stop()
raise SystemExit(summary(srv))
