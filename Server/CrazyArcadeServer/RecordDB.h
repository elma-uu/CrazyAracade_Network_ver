#pragma once
#include <filesystem>
#include <string>
#include <unordered_map>

// 닉네임별 승/패 (계획서 5장)
struct RECORD { unsigned short win = 0, lose = 0; };

// 서버 PC의 records.txt (한 줄에 "닉네임 승 패", 예: hyungmin 12 7)
// - 서버가 시작할 때 Load로 한 번 읽어 메모리에 두고, 바뀔 때마다 Save로 파일 전체를 다시 쓴다
// - Save는 임시 파일(records.txt.tmp)에 다 쓴 뒤 원래 파일과 바꿔치기한다.
//   저장 도중 서버가 꺼져도 records.txt는 이전 내용 그대로 남는다
// - 서버가 단일 스레드라 락은 필요 없다
// - 닉네임은 로그인에서 공백·제어 문자를 막아 두었으므로 공백으로 칸을 나눌 수 있다
class RecordDB {
public:
    // path가 비어 있으면 서버 exe가 있는 폴더의 records.txt
    // 파일이 아직 없으면 빈 전적으로 시작한다 (true). 형식이 틀린 줄은 로그를 남기고 건너뛴다
    bool Load(const std::filesystem::path& path = {});

    // 지금 전적 전체를 Load한 경로에 저장 (닉네임 순). 실패하면 원래 파일은 그대로 두고 false
    bool Save() const;

    // 없는 닉네임이면 0승 0패
    RECORD Get(const std::string& name) const;

    // 한 판 결과 반영 (65535에서 멈춘다). 파일 저장은 Save를 따로 부른다
    void AddResult(const std::string& name, bool win);

    size_t Size() const { return m_records.size(); }
    const std::filesystem::path& Path() const { return m_path; }

    // 서버 exe 폴더의 records.txt
    static std::filesystem::path DefaultPath();

private:
    std::filesystem::path m_path;
    std::unordered_map<std::string, RECORD> m_records;
};

extern RecordDB g_recordDB;
