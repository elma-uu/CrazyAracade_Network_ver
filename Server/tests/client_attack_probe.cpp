// 12/4 (김형민) 클라이언트 C2S_Attack 송신 확인용 프로브
//   실제 클라이언트 NetworkManager.cpp를 그대로 링크하고, GameClient는 받은 패킷만 기록하는 대역으로 바꾼다.
//   (화면·사운드 없이 "클라 송신 코드 → 실제 서버 → 클라 수신" 경로만 본다)
//   test_1204_client_attack.py가 빌드·실행한다. 출력 한 줄 = "KEY 값..." 을 파이썬이 읽는다
#include "NetworkManager.h"
#include "GameClient.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
    bool gLogin = false, gEntered = false, gStarted = false, gMap = false;
    int gMyId = -1, gSlot = -1;
    S2C_GameStart gStart{};
    std::vector<S2C_Attack> gAttacks;
    std::vector<S2C_Chat> gChats;   // 12/5

    bool PollChats(size_t want, ULONGLONG ms)
    {
        const ULONGLONG end = GetTickCount64() + ms;
        while (gChats.size() < want && GetTickCount64() < end && NetworkManager::IsConnected()) {
            NetworkManager::Poll();
            Sleep(5);
        }
        return gChats.size() >= want;
    }

    bool PollUntil(bool& flag, ULONGLONG ms)
    {
        const ULONGLONG end = GetTickCount64() + ms;
        while (!flag && GetTickCount64() < end && NetworkManager::IsConnected()) {
            NetworkManager::Poll();
            Sleep(5);
        }
        return flag;
    }

    void PollFor(ULONGLONG ms)
    {
        const ULONGLONG end = GetTickCount64() + ms;
        while (GetTickCount64() < end && NetworkManager::IsConnected()) {
            NetworkManager::Poll();
            Sleep(5);
        }
    }
}

// --- GameClient 대역: NetworkManager가 부르는 것만 ---
void GameClient::OnEcho(const S2C_Echo*) {}
void GameClient::OnLoginResult(const S2C_LoginResult* p) { gLogin = p->success; gMyId = p->id; }
void GameClient::OnOnlineUsers(const S2C_OnlineUsers*) {}   // 12/5 동연 접속자 목록
void GameClient::OnRoomList(const S2C_RoomList*) {}
void GameClient::OnRoomEnterResult(const S2C_RoomEnterResult* p) { gEntered = p->success; gSlot = p->slot; }
void GameClient::OnRoomInfo(const S2C_RoomInfo*) {}
void GameClient::OnPlayerLeave(const S2C_PlayerLeave*) {}
void GameClient::OnMapInfo(const S2C_MapInfo*) { gMap = true; }
void GameClient::OnBlockBreak(const S2C_BlockBreak*) {}
void GameClient::OnItemGet(const S2C_ItemGet*) {}
void GameClient::OnHit(const S2C_Hit*) {}
void GameClient::OnTrain(const S2C_Train*) {}
void GameClient::OnItemSpawn(const S2C_ItemSpawn*) {}
void GameClient::OnExplode(const S2C_Explode*) {}
void GameClient::OnAttack(const S2C_Attack* p) { gAttacks.push_back(*p); }
void GameClient::OnGameStart(const S2C_GameStart* p) { gStart = *p; gStarted = true; }
void GameClient::OnMove(const S2C_Move*) {}
void GameClient::OnStageState(const S2C_StageState*) {}
void GameClient::OnGameOver(const S2C_GameOver*) {}
void GameClient::OnChat(const S2C_Chat* p) { gChats.push_back(*p); }

int main()
{
    if (!NetworkManager::Connect("127.0.0.1", 9000)) { std::puts("ERROR connect"); return 1; }
    NetworkManager::SendLogin("probe");
    if (!PollUntil(gLogin, 3000)) { std::puts("ERROR login"); return 1; }
    std::printf("LOGIN %d\n", gMyId);

    // 12/5 채팅: 로비에서 SendChat → 서버가 로비 전원(나 포함)에게 S2C_Chat
    //   1) 한글 한 줄이 그대로 돌아오는지  2) 아주 긴 한글 줄은 글자 중간이 아닌 곳에서 잘려 서버가 받아 주는지
    {
        const std::string hello = u8"안녕하세요 probe";
        NetworkManager::SendChat(hello);
        const bool got = PollChats(1, 2000);
        std::printf("CHAT1 %d\n", got && gChats[0].channel == CHAT_LOBBY && gChats[0].id == gMyId
                                       && hello == gChats[0].message && std::string("probe") == gChats[0].name);
        std::string longText;
        for (int i = 0; i < 100; ++i) longText += u8"가";   // 300바이트 → 191바이트 안쪽 글자 경계에서 자름
        NetworkManager::SendChat(longText);
        const bool got2 = PollChats(2, 2000);
        const size_t n = got2 ? std::strlen(gChats[1].message) : 0;
        std::printf("CHAT2 %d %zu\n", got2 && n % 3 == 0 && n <= MAX_CHAT_LEN - 1 && longText.compare(0, n, gChats[1].message) == 0, n);
        std::fflush(stdout);
    }

    NetworkManager::SendJoinRoom(1);
    if (!PollUntil(gEntered, 3000)) { std::puts("ERROR join"); return 1; }
    NetworkManager::SendReady(true);
    std::printf("READY %d\n", gSlot);
    std::fflush(stdout);

    // 방장(파이썬)이 시작할 때까지
    if (!PollUntil(gStarted, 10000) || !PollUntil(gMap, 3000)) { std::puts("ERROR start"); return 1; }
    const START_PLAYER& me = gStart.players[gStart.mySlot];
    std::printf("START %d %d %d\n", gStart.mySlot, me.x, me.y);

    // 1) Space 한 번 = C2S_Attack 한 번 → 서버가 내 칸에 물풍선을 놓고 S2C_Attack을 돌려준다
    NetworkManager::SendAttack();
    PollFor(500);
    for (const auto& a : gAttacks)
        std::printf("ATTACK %d %d %d %d\n", a.ownerId, a.x, a.y, a.reach);

    // 2) 같은 칸에서 한 번 더 → 서버가 거른다 (물풍선 1개, 같은 칸)
    const size_t before = gAttacks.size();
    NetworkManager::SendAttack();
    PollFor(500);
    std::printf("SECOND %zu\n", gAttacks.size() - before);

    NetworkManager::Shutdown();
    std::puts("DONE");
    return 0;
}
