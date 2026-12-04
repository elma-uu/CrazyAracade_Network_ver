#include "RecordDB.h"
#include <WinSock2.h>   // windows.h보다 먼저 (Server.h 등과 같은 순서)
#include <Windows.h>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

RecordDB g_recordDB;

namespace {
    constexpr unsigned long kMaxCount = 65535;   // unsigned short (S2C_LoginResult·S2C_GameOver의 win/lose)

    // "닉네임 승 패" 한 줄 해석. 닉네임은 공백 없는 UTF-8, 승·패는 0~65535 정수
    bool ParseLine(const std::string& line, std::string& name, RECORD& rec)
    {
        std::istringstream in(line);
        std::string winText, loseText, extra;
        if (!(in >> name >> winText >> loseText) || (in >> extra))
            return false;

        auto toCount = [](const std::string& text, unsigned short& out) {
            if (text.empty() || text.size() > 5) return false;
            for (char c : text)
                if (c < '0' || c > '9') return false;
            unsigned long v = std::stoul(text);
            if (v > kMaxCount) return false;
            out = static_cast<unsigned short>(v);
            return true;
        };
        return toCount(winText, rec.win) && toCount(loseText, rec.lose);
    }
}

std::filesystem::path RecordDB::DefaultPath()
{
    wchar_t exe[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (len == 0 || len >= MAX_PATH)
        return L"records.txt";   // exe 경로를 못 얻으면 현재 폴더
    return std::filesystem::path(exe).parent_path() / L"records.txt";
}

bool RecordDB::Load(const std::filesystem::path& path)
{
    m_path = path.empty() ? DefaultPath() : path;
    m_records.clear();

    std::ifstream in(m_path, std::ios::binary);
    if (!in) {
        std::cout << "[record] no records file yet, starting empty: " << m_path.u8string() << std::endl;
        return true;
    }

    std::string line;
    int lineNo = 0, skipped = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        if (!line.empty() && line.back() == '\r')   // 메모장으로 고친 파일 (CRLF)
            line.pop_back();
        if (line.empty())
            continue;

        std::string name;
        RECORD rec;
        if (!ParseLine(line, name, rec)) {
            std::cout << "[record] line " << lineNo << " skipped (expected \"name win lose\")" << std::endl;
            ++skipped;
            continue;
        }
        m_records[name] = rec;   // 같은 닉네임이 또 나오면 뒤의 것
    }

    std::cout << "[record] loaded " << m_records.size() << " records from " << m_path.u8string()
              << (skipped ? " (" + std::to_string(skipped) + " bad lines skipped)" : std::string()) << std::endl;
    return true;
}

bool RecordDB::Save() const
{
    if (m_path.empty()) {
        std::cout << "[record] save skipped: Load was not called" << std::endl;
        return false;
    }

    // 닉네임 순으로 (파일을 사람이 읽기 쉽게, 저장할 때마다 순서가 같게)
    std::vector<std::pair<std::string, RECORD>> rows(m_records.begin(), m_records.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

    std::filesystem::path tmp = m_path;
    tmp += L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            std::cout << "[record] save failed: cannot open " << tmp.u8string() << std::endl;
            return false;
        }
        for (const auto& [name, rec] : rows)
            out << name << ' ' << rec.win << ' ' << rec.lose << '\n';
        out.flush();
        if (!out) {
            std::cout << "[record] save failed while writing " << tmp.u8string() << std::endl;
            return false;
        }
    }

    // 다 쓴 임시 파일로 바꿔치기 (원래 파일이 있으면 덮어쓴다)
    if (!MoveFileExW(tmp.c_str(), m_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::cout << "[record] save failed: cannot replace " << m_path.u8string()
                  << " (error " << GetLastError() << ")" << std::endl;
        return false;
    }
    return true;
}

RECORD RecordDB::Get(const std::string& name) const
{
    auto it = m_records.find(name);
    return it == m_records.end() ? RECORD{} : it->second;
}

void RecordDB::AddResult(const std::string& name, bool win)
{
    RECORD& rec = m_records[name];
    unsigned short& count = win ? rec.win : rec.lose;
    if (count < kMaxCount)
        ++count;
}
