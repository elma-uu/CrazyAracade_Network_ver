# 12/5: 채팅 동기화 (김형민)
#   C2S_Chat(30) → 서버가 보낸 사람의 상태로 받을 사람을 정해 S2C_Chat(31)으로 돌려준다
#     로비 → 로비에 있는 모두(나 포함) / 대기방 → 그 방 사람만 / 게임 중 → 받지 않음
#   서버가 막는 것: 깨진 UTF-8, 빈 줄(공백만), 제어 문자(→ 공백), 도배(3초에 5줄, 넘치면 본인에게 안내 한 번)
import struct, time
from net import *

CHAT_LOBBY, CHAT_ROOM, CHAT_NOTICE = 0, 1, 2
MAX_CHAT = 192


def say(r, data):
    """C2S_Chat: message 192바이트 (모자라면 0으로 채움, 넘치면 자름)"""
    if isinstance(data, str):
        data = data.encode("utf-8")
    r.send(T["CHAT"], data[:MAX_CHAT].ljust(MAX_CHAT, b"\0"))


def chat(b):
    ch, pid, name, msg = struct.unpack("<Bi16s192s", b)
    return dict(channel=ch, id=pid, name=name.split(b"\0")[0].decode("utf-8", "replace"),
                msg=msg.split(b"\0")[0].decode("utf-8", "replace"), raw=msg)


def chats(r, frm):
    return [chat(b) for _, t, b in r.since(frm) if t == T["CHAT_R"]]


def marks(*rs):
    return [r.mark() for r in rs]


print("[12/5] chat sync (lobby / room / in game, sanitize, spam limit)")
srv = Server("server_1205_chat")
check("server starts", "running" in srv.text())

a, b, c, d = (Rec(player(n), n) for n in ("alice", "bob", "carol", "dave"))

# 1) 로비: 보낸 사람 포함 로비 전원에게, 크기 216 = 3 + 1 + 4 + 16 + 192
m = marks(a, b, c, d)
say(a, "안녕하세요 lobby")
got = [r.wait(T["CHAT_R"], i, secs=2) for r, i in zip((a, b, c, d), m)]
check("lobby chat reaches everyone in the lobby, the sender too", all(got), str([g is not None for g in got]))
first = chat(got[0][2]) if got[0] else {}
check("S2C_Chat = channel LOBBY, sender id and name, same text",
      first.get("channel") == CHAT_LOBBY and first.get("id") == a.id and first.get("name") == "alice"
      and first.get("msg") == "안녕하세요 lobby", str(first))
check("S2C_Chat is 216 bytes (3 + 1 + 4 + 16 + 192)", got[0] and 3 + len(got[0][2]) == 216)

# 2) 대기방: bob·carol은 방 1, dave는 방 2, alice는 로비
for r, room in ((b, 1), (c, 1), (d, 2)):
    r.send(T["JOIN"], bytes([room]))
    assert r.wait(T["ENTER"], secs=3), r.name
time.sleep(0.2)
m = marks(a, b, c, d)
say(b, "방 1 채팅")
rb = b.wait(T["CHAT_R"], m[1], secs=2)
rc = c.wait(T["CHAT_R"], m[2], secs=2)
time.sleep(0.3)
check("room chat reaches both players of room 1 (channel ROOM)",
      rb and rc and chat(rb[2])["channel"] == CHAT_ROOM and chat(rc[2])["msg"] == "방 1 채팅"
      and chat(rc[2])["id"] == b.id)
check("room chat does not leak to the lobby or to room 2",
      not chats(a, m[0]) and not chats(d, m[3]), f"lobby {chats(a, m[0])} room2 {chats(d, m[3])}")

m = marks(a, b, c, d)
say(a, "로비만")
a.wait(T["CHAT_R"], m[0], secs=2)
time.sleep(0.3)
check("lobby chat does not reach players in rooms",
      len(chats(a, m[0])) == 1 and not chats(b, m[1]) and not chats(c, m[2]) and not chats(d, m[3]))

# 3) 문자열 정리 (방 2의 dave 혼자: 다른 사람에게 영향 없음)
m = d.mark()
say(d, b"  line1\nline2\t\x7f end  ")
g = d.wait(T["CHAT_R"], m, secs=2)
check("control chars -> space, leading/trailing spaces trimmed", g and chat(g[2])["msg"] == "line1 line2   end",
      repr(g and chat(g[2])["msg"]))

m = d.mark()
say(d, b"     ")
say(d, b"\n\t  \r")
say(d, b"\xff\xfe bad")          # UTF-8에 없는 바이트
say(d, b"\xc0\xaf")              # 너무 긴 인코딩 ('/')
say(d, b"abc\xea\xb0")           # 한글 3바이트 중 2바이트만
say(d, "ok")
g = d.wait(T["CHAT_R"], m, secs=2)
got = chats(d, m)
check("empty / space-only / invalid UTF-8 lines are dropped (only the last valid one comes back)",
      len(got) == 1 and got[0]["msg"] == "ok", str([x["msg"] for x in got]))

m = d.mark()
d.send(T["CHAT"], b"x" * MAX_CHAT)   # '\0' 없이 192바이트 꽉 채움 → 서버가 191바이트로 끊는다
g = d.wait(T["CHAT_R"], m, secs=2)
check("message with no terminator is cut to 191 bytes", g and chat(g[2])["msg"] == "x" * (MAX_CHAT - 1),
      str(g and len(chat(g[2])["msg"])))

# 4) 도배 제한: 새 사람 erin(로비)이 3초 안에 7줄 → 5줄만 나가고, 안내는 erin에게만 한 번
time.sleep(3.1)   # dave의 구간과 상관없이, erin은 새 세션이라 구간이 새로 시작된다
e = Rec(player("erin"), "erin")
m = marks(a, e)
for i in range(7):
    say(e, f"spam {i}")
time.sleep(0.6)
got_e, got_a = chats(e, m[1]), chats(a, m[0])
normal = [x["msg"] for x in got_e if x["channel"] == CHAT_LOBBY]
notice = [x for x in got_e if x["channel"] == CHAT_NOTICE]
check("spam: first 5 lines go out, lines 6-7 are dropped", normal == [f"spam {i}" for i in range(5)], str(normal))
check("spam: one notice (channel NOTICE, id -1) to the sender only",
      len(notice) == 1 and notice[0]["id"] == -1 and notice[0]["msg"]
      and not [x for x in got_a if x["channel"] == CHAT_NOTICE], str(notice))
check("other lobby players see the same 5 lines", [x["msg"] for x in got_a] == normal, str([x["msg"] for x in got_a]))
time.sleep(3.1)
m = e.mark()
say(e, "다시")
g = e.wait(T["CHAT_R"], m, secs=2)
check("after 3 seconds the sender can chat again", g and chat(g[2])["msg"] == "다시")

# 5) 게임 중에는 채팅을 받지 않는다 (접속은 유지)
b.send(T["READY"], b"\x01")
c.send(T["READY"], b"\x01")
time.sleep(0.2)
mb = b.mark()
b.send(T["START"])
check("room 1 game starts", b.wait(T["GAME_START"], mb, secs=3) is not None)
time.sleep(0.2)
m = marks(b, c)
say(c, "게임 중")
time.sleep(0.5)
check("chat during a game is ignored (nobody gets it)", not chats(b, m[0]) and not chats(c, m[1]))
m = b.mark()
for d_ in (IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT):   # 어느 쪽이든 한 칸은 열려 있다
    tap(c, d_, 0.15)
check("server logs it as not allowed and keeps the connection (carol can still move)",
      "not allowed, type 30 (state" in srv.text() and b.wait(T["MOVE"], m, secs=2, pred=lambda x: move(x)["id"] == c.id))

# 6) 크기가 틀린 C2S_Chat은 잘못된 패킷 → 끊는다 (다른 패킷과 같은 규칙)
m = a.mark()
a.send(T["CHAT"], b"hi\0")
time.sleep(0.5)
check("C2S_Chat with the wrong size -> server closes that connection",
      "bad size for type 30" in srv.text(), srv.text()[-300:])

for r in (b, c, d, e):
    r.s.close()
time.sleep(0.2)
check("no [error] in the server log", "[error]" not in srv.text())
srv.stop()
raise SystemExit(summary(srv))
