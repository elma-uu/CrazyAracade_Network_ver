// 11/28: RecordDB (records.txt Load·Save) 단위 테스트 (김형민)
// 빌드·실행: run_cpp_test.bat test_1128_recorddb   (Visual Studio 2022 C++ 필요)
#include "RecordDB.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

static int g_fail = 0, g_total = 0;
#define CHECK(name, cond) do { bool _c = (cond); ++g_total; std::printf("  %s %s\n", _c ? "PASS" : "FAIL", name); if (!_c) ++g_fail; } while (0)

namespace fs = std::filesystem;

static std::string ReadAll(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss; ss << in.rdbuf();
    return ss.str();
}

static void WriteAll(const fs::path& p, const std::string& text)
{
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
}

int main()
{
    std::printf("[11/28] RecordDB\n");
    const fs::path dir = fs::temp_directory_path() / L"ca_recorddb_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const fs::path file = dir / L"records.txt";
    const std::string kor = u8"형민";   // UTF-8 닉네임

    // 1) 파일이 없으면 빈 전적으로 시작
    RecordDB db;
    CHECK("missing file -> Load ok, 0 records", db.Load(file) && db.Size() == 0);
    CHECK("unknown name -> 0 win 0 lose", db.Get("nobody").win == 0 && db.Get("nobody").lose == 0);

    // 2) 결과 반영 → 저장 → 파일 내용
    db.AddResult("alice", true); db.AddResult("alice", true); db.AddResult("alice", false);
    db.AddResult("bob", false);
    db.AddResult(kor, true);
    CHECK("AddResult counts", db.Get("alice").win == 2 && db.Get("alice").lose == 1 && db.Get(kor).win == 1);
    CHECK("Save ok", db.Save());
    CHECK("file is \"name win lose\" per line, sorted by name",
          ReadAll(file) == "alice 2 1\nbob 0 1\n" + kor + " 1 0\n");
    CHECK("no .tmp file left after save", !fs::exists(dir / L"records.txt.tmp"));

    // 3) 다시 읽기 (서버를 다시 켠 것과 같다)
    RecordDB db2;
    db2.Load(file);
    CHECK("reload -> same 3 records", db2.Size() == 3 && db2.Get("alice").win == 2 && db2.Get("bob").lose == 1
                                      && db2.Get(kor).win == 1);

    // 4) 형식이 틀린 줄은 건너뛰고 나머지는 읽는다 (메모장 CRLF 포함)
    WriteAll(file, "ok 3 4\r\nonlyname\r\nx a b\r\n\r\nneg -1 2\r\nbig 70000 1\r\nthree 1 2 3\r\nlast 5 6");
    RecordDB db3;
    std::printf("    (expected 'line N skipped' lines below)\n");
    db3.Load(file);
    CHECK("bad lines skipped, good ones loaded (ok, last)", db3.Size() == 2 && db3.Get("ok").win == 3
                                                            && db3.Get("ok").lose == 4 && db3.Get("last").lose == 6);

    // 5) 65535에서 멈춘다 (unsigned short)
    WriteAll(file, "max 65535 0\n");
    RecordDB db4;
    db4.Load(file);
    db4.AddResult("max", true);
    CHECK("win count stops at 65535", db4.Get("max").win == 65535);

    // 6) 지난번 저장 중에 꺼져 .tmp가 남아 있어도 다음 저장은 정상
    WriteAll(dir / L"records.txt.tmp", "garbage from a crash");
    db4.AddResult("max", false);
    CHECK("save over a leftover .tmp works", db4.Save() && ReadAll(file) == "max 65535 1\n"
                                             && !fs::exists(dir / L"records.txt.tmp"));

    // 7) 저장에 실패해도 원래 파일은 그대로 (.tmp 자리에 폴더가 있어 임시 파일을 못 만드는 경우)
    const std::string before = ReadAll(file);
    fs::create_directory(dir / L"records.txt.tmp");
    db4.AddResult("max", false);
    std::printf("    (expected a 'save failed' line below)\n");
    CHECK("failed save returns false", !db4.Save());
    CHECK("...and records.txt keeps its previous content", ReadAll(file) == before);
    fs::remove(dir / L"records.txt.tmp");

    // 8) Load 없이 Save하면 아무 파일도 건드리지 않는다
    RecordDB empty;
    CHECK("Save without Load -> false", !empty.Save());

    fs::remove_all(dir);
    std::printf("\n%d/%d checks passed\n", g_total - g_fail, g_total);
    return g_fail ? 1 : 0;
}
