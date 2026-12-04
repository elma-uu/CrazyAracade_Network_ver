# 11/28: 서버가 시작할 때 exe 폴더의 records.txt를 읽는지 (김형민)
# 테스트 동안만 exe 폴더의 records.txt를 바꾸고, 끝나면 원래대로 돌려놓는다
import os, shutil
from net import *

print("[11/28] server loads records.txt on start")
records = os.path.join(os.path.dirname(os.path.abspath(EXE)), "records.txt")
backup = records + ".testbackup"
had_file = os.path.exists(records)
if had_file:
    shutil.copyfile(records, backup)

try:
    # 1) 파일이 없을 때
    if os.path.exists(records):
        os.remove(records)
    srv = Server("server_1128a")
    check("no records.txt -> server starts with empty records", "no records file yet" in srv.text(), srv.text()[-300:])
    srv.stop()

    # 2) 파일이 있을 때 (한 줄은 형식이 틀림)
    with open(records, "wb") as f:
        f.write("hyungmin 12 7\n동연 3 1\nbroken line\n".encode("utf-8"))
    srv = Server("server_1128b")
    log = srv.text()
    check("records.txt with 2 good lines -> 'loaded 2 records'", "[record] loaded 2 records" in log, log[-400:])
    check("the bad line is reported", "line 3 skipped" in log)
    a = player("alpha")
    check("server still works normally after loading", a.my_id >= 0)
    a.close()
    code = summary(srv)
    srv.stop()
finally:
    if had_file:
        shutil.move(backup, records)
    elif os.path.exists(records):
        os.remove(records)

raise SystemExit(code)
