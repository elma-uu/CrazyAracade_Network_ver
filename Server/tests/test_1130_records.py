# 11/30: 로그인 전적 전송 · EndGame 전적 기록 (김형민)
#   - 로그인하면 S2C_LoginResult에 그 닉네임의 승/패 (처음 보는 닉네임은 0/0)
#   - 판이 끝나면 이긴 사람 1승, 진 사람 1패 → records.txt 저장, S2C_GameOver에 받는 사람의 바뀐 전적
#   - 게임 중에 나가면 그 자리에서 1패, 무승부는 기록 없음
#   - 서버를 다시 켜도 전적이 남아 있다
# exe 폴더의 records.txt는 테스트 동안만 바꾸고 끝나면 되돌린다 (net.py). 도시 무승부 때문에 약 40초 걸린다.
import time
from net import *

print("[11/30] records: login result, game over, leave, draw, restart")
write_records("alpha 5 2\nzulu 1 1\n")
srv = Server("server_1130a")
check("server loads 2 records", "[record] loaded 2 records" in srv.text())

# --- 로그인 전적 ---
(a, b), ok = setup(["alpha", "bravo"], 1, MAP_FOREST)
check("login: alpha (in the file) gets 5W 2L, new name bravo gets 0W 0L",
      (a.s.win, a.s.lose) == (5, 2) and (b.s.win, b.s.lose) == (0, 0), f"{a.s.win, a.s.lose} {b.s.win, b.s.lose}")
check("forest game starts", ok)

# --- 규칙으로 끝난 판: bravo가 자기 물풍선에 맞아 탈락 → alpha 승 ---
i, j = a.mark(), b.mark()
b.send(T["ATTACK"])
ga = a.wait(T["GAME_OVER"], i, secs=3)
gb = b.wait(T["GAME_OVER"], j, secs=1)
check("alpha wins -> alpha's GameOver carries 6W 2L", ga and game_over(ga[2])[0] == a.id and over_record(ga[2]) == (6, 2),
      str(over_record(ga[2]) if ga else None))
check("...bravo's GameOver carries its own record 0W 1L", gb and over_record(gb[2]) == (0, 1),
      str(over_record(gb[2]) if gb else None))
check("records.txt saved: alpha 6 2, bravo 0 1, zulu untouched",
      read_records() == {"alpha": (6, 2), "bravo": (0, 1), "zulu": (1, 1)}, str(read_records()))
check("no leftover records.txt.tmp", not os.path.exists(RECORDS + ".tmp"))

# --- 게임 중에 나감: alpha 1패 바로 기록 → bravo 승 (others left) ---
for r in (a, b):
    r.send(T["READY"], b"\x01")
time.sleep(0.2)
j = b.mark()
a.send(T["START"])
b.wait(T["MAP_INFO"], j, secs=2)
time.sleep(0.1)
a.s.close()
gb = b.wait(T["GAME_OVER"], j, secs=2)
check("alpha leaves mid-game -> bravo wins (others left) with 1W 1L",
      gb and game_over(gb[2]) == (b.id, 1) and over_record(gb[2]) == (1, 1), str(over_record(gb[2]) if gb else None))
check("records.txt: alpha 6 3 (loss for leaving), bravo 1 1",
      read_records() == {"alpha": (6, 3), "bravo": (1, 1), "zulu": (1, 1)}, str(read_records()))
check("server log: alpha +1 lose (left)", "alpha +1 lose (left)" in srv.text())

# --- 무승부: 도시에서 두 사람 시간이 함께 0 → 아무도 기록되지 않음 ---
(c, z), ok = setup(["charlie", "zulu"], 2, MAP_CITY)
check("login: zulu gets 1W 1L from the file", (z.s.win, z.s.lose) == (1, 1))
before = read_records()
gc = c.wait(T["GAME_OVER"], secs=36)
gz = z.wait(T["GAME_OVER"], secs=1)
clock = any(t == T["ITEM_GET"] and b_[6] == ITEM_CLOCK for _, t, b_ in c.since())
if not clock:
    check("city draw -> GameOver winner -1, records unchanged in the packet (charlie 0/0, zulu 1/1)",
          gc and gz and game_over(gc[2])[0] == -1 and over_record(gc[2]) == (0, 0) and over_record(gz[2]) == (1, 1),
          f"{over_record(gc[2]) if gc else None} {over_record(gz[2]) if gz else None}")
    check("...and records.txt unchanged", read_records() == before, str(read_records()))
else:   # 시계를 먹어 무승부가 아니게 된 드문 경우: 이긴 사람 1승, 진 사람 1패
    print("  (a clock item decided the city game; checking win/lose instead of draw)")
    w = game_over(gc[2])[0]
    rec = read_records()
    check("city decided by a clock -> winner +1W, loser +1L",
          rec.get("charlie") == ((1, 0) if w == c.id else (0, 1)) and rec.get("zulu") == ((2, 1) if w == z.id else (1, 2)),
          str(rec))
log = srv.stop()
check("no [check] errors (first server)", "[check]" not in log)

# --- 서버를 다시 켜도 전적이 남아 있다 ---
saved = read_records()
srv = Server("server_1130b")
a2, b2 = player("alpha"), player("bravo")
check("after restart: alpha logs in with 6W 3L, bravo with 1W 1L",
      (a2.win, a2.lose) == saved["alpha"] == (6, 3) and (b2.win, b2.lose) == saved["bravo"] == (1, 1),
      f"{a2.win, a2.lose} {b2.win, b2.lose}")
check(f"server loaded {len(saved)} records", f"[record] loaded {len(saved)} records" in srv.text())
srv.stop()
raise SystemExit(summary(srv))
