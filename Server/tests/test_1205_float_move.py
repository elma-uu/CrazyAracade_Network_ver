# 12/5: 실수 좌표 이동 (김형민)
#   칸 단위 이동(누르면 다음 칸까지 감) → 실제 게임처럼 누르는 동안만 움직이고 떼면 그 자리에 선다.
#   서버는 12ms마다 위치가 바뀐 사람의 S2C_Move(실수 x, y)를 방 전원에게 보낸다. 속도는 예전과 같다(12ms에 1/8칸).
#   물풍선은 몸 가운데에서 가장 가까운 칸에 놓인다.
import time
from net import *

print("[12/5] float movement: stop mid-tile, 1/8 tile per 12 ms, bomb on the nearest tile")
srv = Server("server_1205")
check("server starts", "running" in srv.text())

# 숲 (0,0)에서 시작. 오른쪽 (1,0)은 빈 칸, (2,0)은 블록 (test_1129와 같은 맵)
(fa, fb), ok = setup(["floatA", "floatB"], 1, MAP_FOREST)
check("forest game starts", ok)
time.sleep(0.2)


def hold_until(r, d, reach_x):
    """d 방향을 누르고 있다가 서버 위치가 reach_x 이상이 되면 뗀다. 그동안 받은 내 S2C_Move"""
    i0 = r.mark()
    r.send(T["INPUT"], bytes([d]))
    end = time.time() + 2
    while time.time() < end:
        ms = moves_of(r, r.id, i0)
        if ms and ms[-1]["x"] >= reach_x:
            break
        time.sleep(0.002)
    r.send(T["INPUT"], bytes([IN_NONE]))
    time.sleep(0.15)
    return i0


def last_pos(r, frm):
    ms = moves_of(r, fa.id, frm)
    return (ms[-1]["x"], ms[-1]["y"]) if ms else None


# --- 1. 조금만 누르고 떼기 ---
i0 = hold_until(fa, IN_RIGHT, 0.25)
j0 = fb.mark()
ms = moves_of(fa, fa.id, i0)
xs = [m["x"] for m in ms]
check("moving right: one S2C_Move per 12 ms step, each 1/8 tile further (speed 1.0 = same as before)",
      len(xs) >= 2 and xs[0] == 0.125 and all(abs(b - a - 0.125) < 1e-6 for a, b in zip(xs, xs[1:]))
      and all(m["y"] == 0 for m in ms), str(xs))
x1 = xs[-1] if xs else -1
check("released -> stops where it is, between tiles (not snapped to a tile)", x1 % 1.0 != 0, str(x1))
time.sleep(0.3)
check("after stopping no more S2C_Move", not moves_of(fb, fa.id, j0))
check("the other player saw the same final position", last_pos(fb, i0) == (x1, 0.0), f"{last_pos(fb, i0)} vs {x1}")

# --- 2. 물풍선은 몸 가운데에서 가장 가까운 칸 ---
k0 = fb.mark()
fa.send(T["ATTACK"])
a1 = fb.wait(T["ATTACK_R"], k0, secs=1)
tile1 = int(x1 + 0.5)
check(f"bomb at the nearest tile: x={x1} -> column {tile1}",
      a1 and (attack(a1[2])["x"], attack(a1[2])["y"]) == (tile1, 0), str(attack(a1[2]) if a1 else None))

# --- 3. 더 가서 0.5칸을 넘기면 다음 칸 ---
i1 = hold_until(fa, IN_RIGHT, 0.75)
x2 = last_pos(fa, i1)[0] if last_pos(fa, i1) else -1
tile2 = int(x2 + 0.5)
k1 = fb.mark()
fa.send(T["ATTACK"])
a2 = fb.wait(T["ATTACK_R"], k1, secs=0.5)
if tile2 != tile1:
    check(f"past the middle: x={x2} -> next column {tile2}",
          a2 and (attack(a2[2])["x"], attack(a2[2])["y"]) == (tile2, 0), str(attack(a2[2]) if a2 else None))
else:
    check(f"same nearest column {tile2} as the first bomb -> no second bomb on that tile", a2 is None)

# --- 4. 블록 앞에서는 딱 붙어 멈춤 ---
i2 = hold_until(fa, IN_RIGHT, 9)          # (2,0) 블록 → 9까지는 못 감, 2초 동안 누름
ms = moves_of(fa, fa.id, i2)
# 3번에서 손을 늦게 떼 이미 1.0에 붙어 있었으면 S2C_Move가 하나도 안 온다 (그것도 통과)
xs4 = [m["x"] for m in ms] or [x2]
check("walking into the block at (2,0) -> stops touching it at x = 1.0 exactly",
      max(xs4) == 1.0 and xs4[-1] == 1.0, str(xs4[-3:]))

# --- 5. (12/5 김동연) 골목 앞에서 조금 일찍 꺾어도 들어간다 ---
#   숲 시작 근처: (0,1)은 블록, (1,1)은 빈 칸. 오른쪽으로 0.375칸 간 뒤 아래를 누르면
#   예전(모서리 보정 0.3칸)에는 그 자리에 멈춰서 키가 씹힌 것처럼 보였다. 이제 1열로 밀려 내려간다
(ca, cb), ok2 = setup(["cornerA", "cornerB"], 2, MAP_FOREST)
time.sleep(0.2)
i3 = ca.mark()
ca.send(T["INPUT"], bytes([IN_RIGHT]))
end = time.time() + 1
while time.time() < end:
    ms = moves_of(ca, ca.id, i3)
    if ms and ms[-1]["x"] >= 0.375:
        break
    time.sleep(0.001)
ca.send(T["INPUT"], bytes([IN_DOWN]))
time.sleep(0.4)
ca.send(T["INPUT"], bytes([IN_NONE]))
time.sleep(0.15)
ms = moves_of(ca, ca.id, i3)
xs_before = [m["x"] for m in ms if m["y"] == 0]
end_pos = (ms[-1]["x"], ms[-1]["y"]) if ms else None
check("press DOWN 0.375+ tile before the opening at column 1 -> slides into it and goes down",
      ok2 and end_pos and end_pos[0] == 1.0 and end_pos[1] > 0.5, f"{end_pos}, x before turning {xs_before[-1:]}")

srv.stop()
raise SystemExit(summary(srv))
