# 12/8: 숲 사과나무 (김형민)
#   원본 규칙: 물줄기가 사과나무에 막히면 그 물풍선을 놓은 사람이 사과 1개를 얻는다 (나무는 그대로 남는다).
#   12/8 전까지는 서버가 사과나무에서 물줄기를 멈추기만 하고 아무도 사과를 받지 못했다 (SelfCheckList U-02).
#   B가 (19,0)에서 출발해 블록을 하나 부수고 (11,1)까지 가서, 바로 왼쪽 사과나무 (10,1)를 맞힌다.
#   좌표는 (x=열, y=행). 숲 맵 0~4행:
#     y=0  0 0 1 1 0 1 0 0 0 0 0 0 0 0 1 0 1 1 0 0
#     y=1  0 0 0 1 0 0 0 0 0 2 2 0 0 0 0 0 1 0 0 3   (2 = 사과나무, 3 = B의 사과상자)
#     y=2  1 0 0 0 0 0 1 0 0 2 2 0 0 1 0 0 0 0 0 1
#     y=3  0 0 0 1 1 1 1 0 0 0 0 0 0 1 1 1 1 0 0 0
#     y=4  0 0 1 1 1 1 1 1 1 0 0 1 1 1 1 1 1 1 0 0
#   이동은 실수 좌표라, 막히는 곳까지 걷거나 모서리 보정(한쪽 줄만 막히면 열린 줄로 미끄러짐)으로 줄을 맞춘다.
import time
from net import *

print("[12/8] forest apple tree: the bomb owner gets 1 apple when the flame stops at a tree")
srv = Server("server_1208")
check("server starts", "running" in srv.text())

(fa, fb), ok = setup(["appleA", "appleB"], 1, MAP_FOREST)
check("forest game starts", ok)
time.sleep(0.2)


def pos(r):
    ms = moves_of(r, r.id, 0)
    return (ms[-1]["x"], ms[-1]["y"]) if ms else None


def tile(p):
    return (int(p[0] + 0.5), int(p[1] + 0.5)) if p else None


def hold(r, d, until=None, secs=3.0):
    """d 방향을 누르고, until(x, y)가 참이 되거나 더 못 가면(0.15초 동안 새 S2C_Move 없음) 뗀다"""
    i0 = r.mark()
    r.send(T["INPUT"], bytes([d]))
    end, last_n, last_t = time.time() + secs, 0, time.time()
    while time.time() < end:
        ms = moves_of(r, r.id, i0)
        if len(ms) != last_n:
            last_n, last_t = len(ms), time.time()
        if ms and until and until(ms[-1]["x"], ms[-1]["y"]):
            break
        if time.time() - last_t > 0.15:
            break
        time.sleep(0.005)
    r.send(T["INPUT"], bytes([IN_NONE]))
    time.sleep(0.08)
    return pos(r)


def apple_of(b, pid):
    return stage(b).get(pid, (-1,))[0]


def escape_from_11_1(r):
    """(11,1)에 놓은 물풍선 피하기: 아래로 (11,4) 블록까지 → (11,3), 오른쪽으로 (13,3) 블록까지 → (12,3)
    (12,3)은 사거리가 늘어도 십자 밖이다"""
    hold(r, IN_DOWN)
    return hold(r, IN_RIGHT)


# 1) (19,0) → 왼쪽 (17,0) 블록에 막혀 (18,0) → 아래로 반 칸 → 왼쪽: (17,0) 블록 때문에 1행으로 미끄러지고 (16,1) 블록에 막혀 (17,1)
hold(fb, IN_LEFT)
hold(fb, IN_DOWN, until=lambda x, y: y >= 0.5)
p = hold(fb, IN_LEFT)
check("B walks to (17,1), next to the block at (16,1)", p == (17.0, 1.0), str(p))

# 2) 물풍선으로 (16,1) 블록을 부수고, 오른쪽 (19,1) 사과상자에 막혀 (18,1) → 아래 (18,2)로 피한다 (십자 밖)
i0, j0 = fb.mark(), fa.mark()
fb.send(T["ATTACK"])
a = fb.wait(T["ATTACK_R"], i0, secs=1)
hold(fb, IN_RIGHT)
p = hold(fb, IN_DOWN, until=lambda x, y: y >= 1.75)
ex = fb.wait(T["EXPLODE"], i0, secs=2)
bb = [struct.unpack("<BBB", b)[:2] for _, t, b in fb.since(i0) if t == T["BLOCK_BREAK"]]
check("bomb at (17,1) breaks the block (16,1), B waits at (18,2)",
      a is not None and (attack(a[2])["x"], attack(a[2])["y"]) == (17, 1) and ex is not None and (16, 1) in bb
      and tile(p) == (18, 2), f"attack {a and attack(a[2])}, breaks {bb}, B {p}")
time.sleep(0.6)   # 물줄기 10틱(0.5초)이 끝날 때까지
got = [stage(b) for _, t, b in fa.since(j0) if t == T["STAGE"]]
check("breaking a block gives no apple", all(s[fb.id][0] == 0 for s in got), str(got))

# 3) 위로 (1행과 2행에 걸치게) → 왼쪽: (13,2) 블록에서 1행으로 미끄러지고, (10,1)·(10,2) 사과나무에 막혀 (11,1)
hold(fb, IN_UP, until=lambda x, y: y <= 1.5)
p = hold(fb, IN_LEFT)
check("B walks left along row 1 and stops at (11,1), next to the apple tree (10,1)", p == (11.0, 1.0), str(p))

# 4) 물풍선 → 피한다
i0, j0 = fb.mark(), fa.mark()
fb.send(T["ATTACK"])
a = fb.wait(T["ATTACK_R"], i0, secs=1)
p = escape_from_11_1(fb)
ex = fb.wait(T["EXPLODE"], i0, secs=2)
e = explode(ex[2]) if ex else {}
check("bomb at (11,1) explodes, the left flame stops at the tree (left 0), B safe at (12,3)",
      a is not None and (attack(a[2])["x"], attack(a[2])["y"]) == (11, 1) and e.get("left") == 0 and p == (12.0, 3.0),
      f"attack {a and attack(a[2])}, explode {e}, B {p}")
st = fa.wait(T["STAGE"], j0, secs=1, pred=lambda b: apple_of(b, fb.id) == 1)
check("S2C_StageState to the room: B apple 1, A apple 0 (seen by A)",
      st is not None and st[1] - ex[1] < 0.1 and apple_of(st[2], fa.id) == 0,
      str(st and stage(st[2])))
check("B gets the same StageState", fb.wait(T["STAGE"], i0, secs=1, pred=lambda b: apple_of(b, fb.id) == 1) is not None)
time.sleep(0.6)
hits = [hit(b) for _, t, b in fb.since(i0) if t == T["HIT"]]
check("nobody was hit", hits == [], str(hits))

# 5) 나무는 그대로 남는다: 왼쪽 → 위로 (1행 쪽) → 왼쪽은 다시 (10,1)·(10,2) 나무에 막혀 x = 11
hold(fb, IN_LEFT, until=lambda x, y: x <= 11.25)
hold(fb, IN_UP, until=lambda x, y: y <= 1.375)
p = hold(fb, IN_LEFT)
check("the apple tree stays (B is blocked at x = 11 on row 1 again)", p and p[0] == 11.0 and tile(p) == (11, 1), str(p))

# 6) 한 번 더 맞히면 2개 (사과 1개를 들고 있어 물풍선은 1개까지: 앞의 것은 이미 터짐)
i0, j0 = fb.mark(), fa.mark()
fb.send(T["ATTACK"])
a = fb.wait(T["ATTACK_R"], i0, secs=1)
escape_from_11_1(fb)
st = fa.wait(T["STAGE"], j0, secs=2, pred=lambda b: apple_of(b, fb.id) == 2)
check("second bomb on the tree -> B apple 2", a is not None and st is not None,
      str([stage(b) for _, t, b in fa.since(j0) if t == T["STAGE"]]))

srv.stop()
check("server log has no errors", "[error]" not in srv.text())
raise SystemExit(summary(srv))
