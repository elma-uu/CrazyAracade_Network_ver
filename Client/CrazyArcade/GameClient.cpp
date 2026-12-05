#include "GameClient.h"
#include "SceneManager.h"
#include "NetworkManager.h"
#include "Input.h"
#include "Gfx.h"
#include "AudioManager.h"
#include "StageSound.h"
#include <cstdio>

std::wstring GameClient::sMyName;
std::wstring GameClient::sServerIp = L"127.0.0.1";
GameClient::LoginState GameClient::sLoginState = GameClient::LoginState::None;
ULONGLONG GameClient::sLoginRequestedAt = 0;
int GameClient::sMyId = -1;
int GameClient::sWins = 0;
int GameClient::sLosses = 0;
GameClient::RoomView GameClient::sRooms[MAX_ROOM];
bool GameClient::sHasRoomList = false;
bool GameClient::sLobbyPreview = false;
GameClient::JoinState GameClient::sJoinState = GameClient::JoinState::None;
std::wstring GameClient::sJoinFailReason;
GameClient::RoomState GameClient::sRoom;
int GameClient::sMySlot = -1;
bool GameClient::sInGame = false;
GameClient::GameStartInfo GameClient::sGameStart;
GameClient::GameOverInfo GameClient::sGameOver;
std::deque<GameClient::MoveView> GameClient::sMoves[MAX_ROOM_PLAYER];
GameClient::StageView GameClient::sStage[MAX_ROOM_PLAYER];
bool GameClient::sHasStage = false;
std::vector<GameClient::ChatLine> GameClient::sLobbyChat;
std::vector<GameClient::ChatLine> GameClient::sRoomChat;
std::vector<std::wstring> GameClient::sOnlineUsers;
std::wstring GameClient::sNotice;
ULONGLONG GameClient::sNoticeUntil = 0;
bool GameClient::sEchoTestVisible = false;
int GameClient::sEchoSent = 0;
int GameClient::sEchoReceived = 0;
std::wstring GameClient::sEchoStatus;
std::wstring GameClient::sLastEcho;

namespace {
    constexpr ULONGLONG kNoticeMs = 3000;
    constexpr int kColorCount = 7;   // 색 0~6

    // UTF-8 이름을 화면용 wstring으로 바꾼다
    std::wstring Utf8NameToWide(const char* name, size_t maxLen)
    {
        int bytes = static_cast<int>(strnlen(name, maxLen));
        if (bytes == 0) return {};
        int chars = MultiByteToWideChar(CP_UTF8, 0, name, bytes, nullptr, 0);
        std::wstring wide(chars, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, name, bytes, wide.data(), chars);
        return wide;
    }
}

void GameClient::Update()
{
    UpdateEchoTest();

    // 서버 패킷을 먼저 처리한다
    NetworkManager::Poll();
    if (NetworkManager::ConsumeConnectionLost()) {
        // 12/4: 게임 중이면 게임 화면이 끊김 안내를 띄우고, 확인하면 StageScene이 ResetLogin
        // (여기서 바로 지우면 안내 뒤의 카드·닉네임이 먼저 사라진다)
        if (sInGame) return;
        ResetLogin();
        ShowNotice(L"연결 끊김: " + NetworkManager::LastError());
    }
}

void GameClient::RenderOverlay(HDC hdc)
{
    RenderEchoTest(hdc);
    if (GetTickCount64() < sNoticeUntil) Gfx::DrawNoticeBar(hdc, sNotice);
}

void GameClient::ShowNotice(const std::wstring& text)
{
    sNotice = text;
    sNoticeUntil = GetTickCount64() + kNoticeMs;
}

void GameClient::SetLoginInfo(const std::wstring& name, const std::wstring& serverIp)
{
    sMyName = name;
    sServerIp = serverIp;
}

std::string GameClient::MyNameUtf8()
{
    if (sMyName.empty()) return {};
    int bytes = WideCharToMultiByte(CP_UTF8, 0, sMyName.c_str(), static_cast<int>(sMyName.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(bytes, '\0');
    WideCharToMultiByte(CP_UTF8, 0, sMyName.c_str(), static_cast<int>(sMyName.size()), utf8.data(), bytes, nullptr, nullptr);
    return utf8;
}

void GameClient::RequestLogin()
{
    NetworkManager::SendLogin(MyNameUtf8());
    sLoginState = LoginState::Waiting;
    sLoginRequestedAt = GetTickCount64();
}

void GameClient::ResetLogin()
{
    sLoginState = LoginState::None;
    sMyId = -1;
    sWins = sLosses = 0;   // 이전 전적 지우기
    // 방 상태도 비운다
    sRoom = RoomState{};
    sMySlot = -1;
    sJoinState = JoinState::None;
    sInGame = false;
    sGameStart = GameStartInfo{};
    sGameOver = GameOverInfo{};
    ClearChat(ChatChannel::Room);
    ClearChat(ChatChannel::Lobby);   // 로그아웃하면 로비 채팅도 비운다
    sOnlineUsers.clear();
}

void GameClient::OnLoginResult(const S2C_LoginResult* p)
{
    // 요청하지 않은 응답은 무시
    if (sLoginState != LoginState::Waiting) return;

    if (!p->success) {
        sLoginState = LoginState::Failed;
        return;
    }
    sLoginState = LoginState::LoggedIn;
    sMyId = p->id;
    sWins = p->win;
    sLosses = p->lose;
}

void GameClient::RequestRoomList()
{
    NetworkManager::SendRoomList();
}

void GameClient::ClearRoomList()
{
    for (int i = 0; i < MAX_ROOM; ++i) {
        sRooms[i] = RoomView{};
        sRooms[i].id = i + 1;
    }
    sHasRoomList = false;
}

void GameClient::StartLobbyPreview()
{
    sLobbyPreview = true;
    if (sMyName.empty()) sMyName = L"미리보기";
    sWins = 12;
    sLosses = 7;

    struct Sample { MAP_ID map; int players; ROOM_STATE_NET state; const wchar_t* host; };
    static const Sample samples[MAX_ROOM] = {
        { MAP_FOREST, 4, ROOM_WAITING, L"지은" },
        { MAP_ICE,    4, ROOM_PLAYING, L"규동" },
        { MAP_CITY,   1, ROOM_WAITING, L"민수" },
        { MAP_FOREST, 2, ROOM_WAITING, L"형민" },
        { MAP_FOREST, 0, ROOM_EMPTY,   L"" },
        { MAP_ICE,    3, ROOM_PLAYING, L"서연" },
        { MAP_FOREST, 0, ROOM_EMPTY,   L"" },
        { MAP_CITY,   2, ROOM_WAITING, L"하늘" },
    };
    for (int i = 0; i < MAX_ROOM; ++i) {
        sRooms[i] = { i + 1, samples[i].map, samples[i].players, samples[i].state, samples[i].host };
    }
    sHasRoomList = true;
}

void GameClient::OnRoomList(const S2C_RoomList* p)
{
    for (int i = 0; i < MAX_ROOM; ++i) {
        const ROOM_SUMMARY& s = p->rooms[i];
        RoomView& r = sRooms[i];
        r.id = s.roomId;
        r.map = s.mapId;
        r.players = std::min<int>(s.playerCount, MAX_ROOM_PLAYER);
        r.state = s.state;
        r.host = Utf8NameToWide(s.hostName, sizeof(s.hostName));
    }
    sHasRoomList = true;
}

void GameClient::AddChat(ChatChannel channel, const std::wstring& text, COLORREF color)
{
    std::vector<ChatLine>& log = (channel == ChatChannel::Lobby) ? sLobbyChat : sRoomChat;
    log.push_back({ text, color });
    constexpr size_t kMaxLines = 200;   // 오래된 줄부터 버린다
    if (log.size() > kMaxLines) log.erase(log.begin(), log.begin() + (log.size() - kMaxLines));
}

const std::vector<GameClient::ChatLine>& GameClient::Chat(ChatChannel channel)
{
    return (channel == ChatChannel::Lobby) ? sLobbyChat : sRoomChat;
}

// 12/5 (김형민) 서버로 보내고, 화면에는 서버가 돌려준 S2C_Chat이 왔을 때 찍는다 (OnChat)
// → 보낸 사람과 받은 사람의 채팅 순서가 같다. 서버 없이 보는 로비 미리보기(F8)에서만 바로 찍는다
void GameClient::SendChat(ChatChannel channel, const std::wstring& text)
{
    if (text.empty() || text.size() > MAX_CHAT_CHARS) return;
    if (sLobbyPreview || !NetworkManager::IsConnected()) {
        AddChat(channel, sMyName + L" : " + text, RGB(255, 255, 255));
        return;
    }
    if (sLoginState != LoginState::LoggedIn) return;
    // 받는 사람(로비 전원 / 같은 방)은 서버가 내 상태로 정하므로 channel은 보내지 않는다
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(bytes, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(), bytes, nullptr, nullptr);
    NetworkManager::SendChat(utf8);
}

void GameClient::OnChat(const S2C_Chat* p)
{
    if (sLoginState != LoginState::LoggedIn) return;
    const std::wstring message = Utf8NameToWide(p->message, sizeof(p->message));
    if (message.empty()) return;

    if (p->channel == CHAT_NOTICE) {   // 서버 안내 (도배 제한 등): 지금 보고 있는 채팅 칸에
        AddChat(sJoinState == JoinState::Joined ? ChatChannel::Room : ChatChannel::Lobby, message, RGB(255, 150, 150));
        return;
    }
    if (p->channel != CHAT_LOBBY && p->channel != CHAT_ROOM) return;
    if (p->channel == CHAT_ROOM && sJoinState != JoinState::Joined) return;

    const std::wstring name = Utf8NameToWide(p->name, sizeof(p->name));
    const COLORREF color = (p->id == sMyId) ? RGB(255, 235, 140) : RGB(255, 255, 255);   // 내 말은 노란색
    AddChat(p->channel == CHAT_LOBBY ? ChatChannel::Lobby : ChatChannel::Room, name + L" : " + message, color);
}

// 12/5 로비 접속자 목록
void GameClient::OnOnlineUsers(const S2C_OnlineUsers* p)
{
    if (sLoginState != LoginState::LoggedIn || p->count > MAX_USER) return;
    sOnlineUsers.clear();
    for (int i = 0; i < p->count; ++i)
        sOnlineUsers.push_back(Utf8NameToWide(p->names[i], sizeof(p->names[i])));
}

void GameClient::ClearChat(ChatChannel channel)
{
    ((channel == ChatChannel::Lobby) ? sLobbyChat : sRoomChat).clear();
}

void GameClient::RequestJoinRoom(int roomId)
{
    sJoinFailReason.clear();
    if (sLobbyPreview) { BuildPreviewRoom(roomId); return; }
    sJoinState = JoinState::Waiting;
    NetworkManager::SendJoinRoom(roomId);
}

void GameClient::BuildPreviewRoom(int roomId)
{
    // 미리보기용 가짜 방 상태
    const RoomView& r = sRooms[std::clamp(roomId - 1, 0, MAX_ROOM - 1)];
    sRoom = RoomState{};
    sRoom.roomId = roomId;
    sRoom.map = (r.players > 0) ? r.map : MAP_FOREST;
    sRoom.hostSlot = 0;

    static const wchar_t* const others[] = { L"규동", L"형민", L"서연", L"민수", L"하늘", L"지은" };
    int slot = 0, other = 0;
    for (int i = 0; i < r.players && slot < MAX_ROOM_PLAYER - 1; ++i, ++slot) {
        RoomPlayerView& p = sRoom.players[slot];
        p.exist = true;
        p.id = 1000 + slot;
        if (i == 0) {
            p.name = r.host;   // 첫 자리가 방장
        } else {
            while (r.host == others[other % 6]) ++other;
            p.name = others[other++ % 6];
        }
        p.color = (slot * 3) % kColorCount;   // 서로 다른 색
        p.ready = (i != 0) && (i % 2 == 1);  // 방장 빼고 일부만 준비
    }

    // 빈자리에 나를 넣고 안 쓰는 색을 준다
    RoomPlayerView& me = sRoom.players[slot];
    me.exist = true;
    me.id = (sMyId >= 0) ? sMyId : 1;
    me.name = sMyName;
    for (int color = 0; color < kColorCount; ++color) {
        bool used = false;
        for (int i = 0; i < slot; ++i) used |= sRoom.players[i].color == color;
        if (!used) { me.color = color; break; }
    }
    sMySlot = slot;
    sJoinState = JoinState::Joined;
    ClearChat(ChatChannel::Room);
}

void GameClient::LeaveRoom()
{
    if (sJoinState == JoinState::Joined) NetworkManager::SendLeaveRoom();
    sRoom = RoomState{};
    sMySlot = -1;
    sJoinState = JoinState::None;
    sInGame = false;
    sGameStart = GameStartInfo{};
    sGameOver = GameOverInfo{};
    ClearChat(ChatChannel::Room);   // 방 채팅은 그 방에 있는 동안만
}

void GameClient::SelectMap(MAP_ID map)
{
    if (!AmIHost()) return;
    if (!sLobbyPreview) { NetworkManager::SendSelectMap(map); return; }
    sRoom.map = map;
    for (RoomPlayerView& p : sRoom.players) p.ready = false;   // 맵이 바뀌면 준비 해제
}

void GameClient::SelectColor(int color)
{
    if (sMySlot < 0 || color < 0 || color >= kColorCount) return;
    if (!sLobbyPreview) { NetworkManager::SendSelectColor(color); return; }
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i)
        if (i != sMySlot && sRoom.players[i].exist && sRoom.players[i].color == color) return;
    sRoom.players[sMySlot].color = color;
}

void GameClient::SetReady(bool ready)
{
    if (sMySlot < 0 || AmIHost()) return;
    if (!sLobbyPreview) { NetworkManager::SendReady(ready); return; }
    sRoom.players[sMySlot].ready = ready;
}

void GameClient::StartGame()
{
    if (!AmIHost()) return;
    if (!sLobbyPreview) {
        // 서버는 방장도 레디해야 시작하므로 레디를 먼저 보낸다
        NetworkManager::SendReady(true);
        NetworkManager::SendStartGame();
        return;
    }
    ShowNotice(L"미리보기에서는 게임을 시작하지 않아요");
}

void GameClient::OnRoomEnterResult(const S2C_RoomEnterResult* p)
{
    if (sJoinState != JoinState::Waiting) return;   // 요청하지 않은 응답
    if (!p->success) {
        sJoinState = JoinState::Failed;
        sJoinFailReason = (p->failReason == ENTER_PLAYING) ? L"이미 게임 중인 방이에요"
            : (p->failReason == ENTER_FULL) ? L"방이 꽉 찼어요" : L"방에 들어가지 못했어요";
        return;
    }
    sJoinState = JoinState::Joined;
    ClearChat(ChatChannel::Room);
    sRoom = RoomState{};
    sRoom.roomId = p->roomId;
    sMySlot = p->slot;
    // 나머지는 S2C_RoomInfo로 채워진다
}

void GameClient::OnRoomInfo(const S2C_RoomInfo* p)
{
    if (sJoinState != JoinState::Joined) return;
    sRoom.roomId = p->roomId;
    sRoom.map = p->mapId;
    sRoom.hostSlot = p->hostSlot;
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        const ROOM_PLAYER& s = p->players[i];
        RoomPlayerView& v = sRoom.players[i];
        v.exist = s.exist;
        v.id = s.id;
        v.name = Utf8NameToWide(s.name, sizeof(s.name));
        v.color = s.color;
        v.ready = s.ready;
    }
}

void GameClient::OnPlayerLeave(const S2C_PlayerLeave* p)
{
    if (sJoinState != JoinState::Joined) return;
    // 12/4: 게임 중이면 카드에 "나감" (탈락과 구분)
    // 11/25: 게임이 끝나 결과 화면을 보는 중에 나간 사람은 대기방에서 나간 것이므로 제외
    if (sInGame && !sGameOver.received) {
        for (StartPlayerView& v : sGameStart.players) {
            if (!v.exist || v.id != p->id || v.left) continue;
            v.left = true;
            ShowNotice(v.name + L" 님이 게임에서 나갔어요");
        }
    }
    for (RoomPlayerView& v : sRoom.players)
        if (v.exist && v.id == p->id) v = RoomPlayerView{};
    sRoom.hostSlot = p->newHostSlot;
}

void GameClient::OnGameStart(const S2C_GameStart* p)
{
    // 방에 있을 때만 받는다
    if (sJoinState != JoinState::Joined) return;
    if (p->mapId < MAP_FOREST || p->mapId > MAP_ICE || p->mySlot >= MAX_ROOM_PLAYER) {
        OutputDebugStringA("[net] S2C_GameStart: 잘못된 맵/자리, 무시\n");
        return;
    }

    sGameStart = GameStartInfo{};
    sGameOver = GameOverInfo{};   // 지난 판 결과가 남지 않게
    sGameStart.map = p->mapId;
    sGameStart.mySlot = p->mySlot;
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        const START_PLAYER& s = p->players[i];
        if (s.id < 0) continue;   // 빈 자리
        StartPlayerView& v = sGameStart.players[i];
        v.exist = true;
        v.id = s.id;
        v.col = std::min<int>(s.x, MAP_TILES - 1);
        v.row = std::min<int>(s.y, MAP_TILES - 1);
        v.color = std::min<int>(s.color, kColorCount - 1);
        for (const RoomPlayerView& rp : sRoom.players)   // 닉네임은 방 정보에서
            if (rp.exist && rp.id == s.id) v.name = rp.name;
    }
    sMySlot = p->mySlot;
    sInGame = true;
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        sMoves[i].clear();   // 지난 판 이동이 남지 않게
        sStage[i] = StageView();
    }
    sHasStage = false;

    // 바로 뒤에 오는 S2C_MapInfo를 받을 수 있게 지금 스테이지 전환을 예약한다.
    // (RoomScene도 다음 프레임에 같은 전환을 부르지만, ChangeScene이 같은 씬 예약은 무시하므로
    //  받아 둔 맵 정보가 지워지지 않는다)
    switch (p->mapId) {
    case MAP_CITY: SceneManager::ChangeScene(SceneType::City); break;
    case MAP_ICE: SceneManager::ChangeScene(SceneType::Ice); break;
    default: SceneManager::ChangeScene(SceneType::Forest); break;
    }
}

// id를 자리 번호로 바꿔 저장해 둔다
void GameClient::OnMove(const S2C_Move* p)
{
    if (!sInGame) return;
    // 12/5 실수 좌표: 맵 안(0 ~ 19)이 아니거나 NaN이면 버린다 (NaN은 비교가 모두 false)
    if (!(p->x >= 0.0f && p->x <= MAP_TILES - 1 && p->y >= 0.0f && p->y <= MAP_TILES - 1)) return;

    int slot = -1;
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i)
        if (sGameStart.players[i].exist && sGameStart.players[i].id == p->id) slot = i;
    if (slot == -1) return;   // 모르는 사람

    MoveView m;
    m.x = p->x;
    m.y = p->y;
    m.dir = p->dir;
    m.speed = p->speed;
    // NetInterp가 받은 위치를 차례로 지나가므로 모두 넘긴다. 게임 화면이 아직 안 꺼내 가면 오래된 것부터 버린다
    if (sMoves[slot].size() >= 256) sMoves[slot].pop_front();
    sMoves[slot].push_back(m);
}

bool GameClient::TakeMove(int slot, MoveView& out)
{
    if (slot < 0 || slot >= MAX_ROOM_PLAYER || sMoves[slot].empty()) return false;
    out = sMoves[slot].front();
    sMoves[slot].pop_front();
    return true;
}

// 서버가 보낸 스테이지 상태. id로 자리를 찾아 저장 (HUD가 그린다)
// 12/2: 바뀐 값으로 효과음 (탈락 Die, 내 사과·상자·시간 증가 Acting). 첫 상태는 시작 값이라 소리 없음
// 11/24 게임 결과. 결과 화면은 StageScene이 그리고, 확인하면 대기방으로 돌아간다 (11/25)
void GameClient::OnGameOver(const S2C_GameOver* p)
{
    if (!sInGame || sGameOver.received) return;   // 게임 중에 한 번만
    sGameOver.received = true;
    sGameOver.winnerId = p->winnerId;
    sGameOver.reason = p->reason;
    // 받는 사람의 바뀐 전적 (11/30부터 서버 records.txt 값). 결과 화면은 직전 값과 비교해 변화를 보여 준다 (12/1)
    sGameOver.prevWin = sWins;
    sGameOver.prevLose = sLosses;
    sGameOver.win = p->win;
    sGameOver.lose = p->lose;
    sWins = p->win;      // 로비 "내 정보"도 이 값으로 바뀐다
    sLosses = p->lose;
}

void GameClient::FinishGame()
{
    sInGame = false;   // RoomScene이 다시 게임 화면으로 보내지 않도록 먼저
    sGameStart = GameStartInfo{};
    sGameOver = GameOverInfo{};
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        sMoves[i].clear();
        sStage[i] = StageView();
    }
    sHasStage = false;
}

void GameClient::OnStageState(const S2C_StageState* p)
{
    if (!sInGame) return;

    StageSound::Effect effect = StageSound::Effect::None;
    auto snapshot = [](const StageView& v) {
        StageSound::Snapshot s;
        s.apple = v.apple; s.appleBox = v.appleBox; s.heart = v.heart;
        s.timeLeft = v.timeLeft; s.alive = v.alive;
        return s;
    };

    for (int k = 0; k < MAX_ROOM_PLAYER; ++k) {
        const STAGE_PLAYER& s = p->players[k];
        if (s.id < 0) continue;

        int slot = -1;
        for (int i = 0; i < MAX_ROOM_PLAYER; ++i)
            if (sGameStart.players[i].exist && sGameStart.players[i].id == s.id) slot = i;
        if (slot == -1) continue;

        StageView& v = sStage[slot];
        StageSound::Snapshot before = snapshot(v);
        v.apple = s.apple;
        v.appleBox = s.appleBox;
        v.heart = s.heart;
        v.timeLeft = s.timeLeft;
        v.alive = s.alive;

        if (sHasStage)
            effect = StageSound::Merge(effect, StageSound::Pick(before, snapshot(v), slot == sGameStart.mySlot));
    }
    sHasStage = true;

    if (const char* file = StageSound::FileOf(effect))
        Audio::PlayEffect(file);
}

void GameClient::OnEcho(const S2C_Echo* p)
{
    std::string msg(p->message, strnlen(p->message, sizeof(p->message)));
    sLastEcho.assign(msg.begin(), msg.end());   // 에코 테스트 문자열은 ASCII
    ++sEchoReceived;
}

void GameClient::UpdateEchoTest()
{
    if (Input::GetKeyDown(VK_F5)) {
        sEchoTestVisible = true;
        sEchoSent = sEchoReceived = 0;
        sLastEcho.clear();
        if (NetworkManager::Connect("127.0.0.1", SERVER_PORT)) {
            sEchoStatus = L"접속 성공";
        } else {
            sEchoStatus = L"접속 실패";
            ShowNotice(L"접속 실패: " + NetworkManager::LastError());
        }
    }
    if (Input::GetKeyDown(VK_F6) && NetworkManager::IsConnected()) {
        char msg[64];
        sprintf_s(msg, "echo test #%d", ++sEchoSent);
        NetworkManager::SendEcho(msg);
    }
}

void GameClient::RenderEchoTest(HDC hdc)
{
    if (!sEchoTestVisible) return;
    Gfx::DrawSmallText(hdc, 10, 10, L"[F5] 접속  [F6] 에코  |  " + sEchoStatus +
        (NetworkManager::IsConnected() ? L" (연결됨)" : L" (연결 안 됨)"));
    Gfx::DrawSmallText(hdc, 10, 36, L"보냄 " + std::to_wstring(sEchoSent) +
        L" / 받음 " + std::to_wstring(sEchoReceived) + L"  마지막: " + sLastEcho);
}

void GameClient::OnMapInfo(const S2C_MapInfo* packet)
{
    if (!sInGame || packet->mapId != sGameStart.map) return;
    SceneManager::OnMapInfo(*packet);
}

void GameClient::OnAttack(const S2C_Attack* packet)
{
    if (!sInGame) return;
    SceneManager::OnAttack(*packet);
}

void GameClient::OnExplode(const S2C_Explode* packet)
{
    if (sInGame) SceneManager::OnExplode(*packet);
}

void GameClient::OnBlockBreak(const S2C_BlockBreak* packet)
{
    if (sInGame) SceneManager::OnBlockBreak(*packet);
}


/* 수정 - 2026-11-24 */
void GameClient::OnItemGet(const S2C_ItemGet* packet)
{
    if (sInGame) SceneManager::OnItemGet(*packet);
}


/* 수정 - 2026-11-26 */
void GameClient::OnHit(const S2C_Hit* packet)
{
    if (sInGame) SceneManager::OnHit(*packet);
}


/* 수정 - 2026-11-28 */
void GameClient::OnTrain(const S2C_Train* packet)
{
    if (sInGame) SceneManager::OnTrain(*packet);
}


/* 수정 - 2026-12-01 */
void GameClient::OnItemSpawn(const S2C_ItemSpawn* packet)
{
    if (sInGame) SceneManager::OnItemSpawn(*packet);
}
