#pragma once
#include "Common.h"
#include "protocol.h"
#include <deque>

// 서버 패킷을 받아 클라 상태에 반영한다
class GameClient {
public:
    // 매 프레임 패킷 처리
    static void Update();
    // 안내 문구 그리기
    static void RenderOverlay(HDC hdc);

    // 화면 가운데에 몇 초간 안내 문구
    static void ShowNotice(const std::wstring& text);

    // 내 정보
    static void SetLoginInfo(const std::wstring& name, const std::wstring& serverIp);
    static const std::wstring& MyName() { return sMyName; }
    static const std::wstring& ServerIp() { return sServerIp; }
    // C2S_Login에 넣을 UTF-8 닉네임
    static std::string MyNameUtf8();

    // 로그인
    enum class LoginState { None, Waiting, LoggedIn, Failed };
    // C2S_Login을 보내고 응답을 기다리기 시작
    static void RequestLogin();
    static LoginState GetLoginState() { return sLoginState; }
    static ULONGLONG LoginRequestedAt() { return sLoginRequestedAt; }
    // 연결이 끊기거나 로그인 화면을 떠날 때
    static void ResetLogin();
    static int MyId() { return sMyId; }
    static int Wins() { return sWins; }
    static int Losses() { return sLosses; }

    // 로비 방 목록
    struct RoomView {
        int            id = 0;              // 1~8
        MAP_ID         map = MAP_FOREST;
        int            players = 0;         // 0~MAX_ROOM_PLAYER
        ROOM_STATE_NET state = ROOM_EMPTY;
        std::wstring   host;
    };
    // 방 목록 요청
    static void RequestRoomList();
    static const RoomView& Room(int index) { return sRooms[index]; }   // index 0~MAX_ROOM-1
    static bool HasRoomList() { return sHasRoomList; }
    // 이전 목록 지우기
    static void ClearRoomList();

    // 서버 없이 로비 미리보기 (F8)
    static void StartLobbyPreview();
    static void EndLobbyPreview() { sLobbyPreview = false; }
    static bool IsLobbyPreview() { return sLobbyPreview; }

    // 방 입장, 방 상태
    struct RoomPlayerView {
        bool         exist = false;   // false = 빈 자리
        int          id = -1;
        std::wstring name;
        int          color = 0;       // 0~6
        bool         ready = false;
    };
    struct RoomState {
        int            roomId = 0;
        MAP_ID         map = MAP_FOREST;
        int            hostSlot = 0;
        RoomPlayerView players[MAX_ROOM_PLAYER];
    };
    enum class JoinState { None, Waiting, Joined, Failed };
    // 방 입장 요청
    static void RequestJoinRoom(int roomId);
    static JoinState GetJoinState() { return sJoinState; }
    static const std::wstring& JoinFailReason() { return sJoinFailReason; }
    // 실패 안내를 한 번 보여 준 뒤 None으로
    static void ClearJoinFailure() { if (sJoinState == JoinState::Failed) sJoinState = JoinState::None; }
    static const RoomState& CurrentRoom() { return sRoom; }
    static int MySlot() { return sMySlot; }
    static bool AmIHost() { return sMySlot >= 0 && sRoom.hostSlot == sMySlot; }
    // 방 나가기
    static void LeaveRoom();
    // 결과는 S2C_RoomInfo로 온다
    static void SelectMap(MAP_ID map);   // 방장만. 바꾸면 모두의 준비가 풀린다
    static void SelectColor(int color);  // 0~6, 다른 사람이 쓰는 색은 안 됨
    static void SetReady(bool ready);
    static void StartGame();             // 방장만

    // 게임 시작 정보
    struct StartPlayerView {
        bool         exist = false;   // false = 빈 자리
        int          id = -1;
        std::wstring name;            // 대기방 정보에서 찾은 닉네임
        int          col = 0, row = 0;  // 시작 칸
        int          color = 0;
        bool         left = false;     // 12/4: 게임 중에 나감 (S2C_PlayerLeave)
    };
    struct GameStartInfo {
        MAP_ID          map = MAP_FOREST;
        int             mySlot = -1;
        StartPlayerView players[MAX_ROOM_PLAYER];
    };
    // 게임 중인지
    static bool IsInGame() { return sInGame; }
    static const GameStartInfo& GameStart() { return sGameStart; }

    // 채팅 (12/5 서버 연동: 로비는 로비 전원, 방은 같은 방 사람에게)
    enum class ChatChannel { Lobby, Room };
    struct ChatLine { std::wstring text; COLORREF color; };
    static void AddChat(ChatChannel channel, const std::wstring& text, COLORREF color);
    static const std::vector<ChatLine>& Chat(ChatChannel channel);
    static void ClearChat(ChatChannel channel);
    // 서버로 보낸다. 화면에는 서버가 돌려준 줄(OnChat)만 쌓는다. F8 미리보기·연결 전에는 내 화면에만
    static void SendChat(ChatChannel channel, const std::wstring& text);
    // 12/5 (김동연) 로그인한 사람 전원의 닉네임 (로비 접속자 목록)
    static const std::vector<std::wstring>& OnlineUsers() { return sOnlineUsers; }

    // 서버 패킷 처리
    static void OnEcho(const S2C_Echo* p);
    static void OnLoginResult(const S2C_LoginResult* p);
    // 12/5 채팅: 서버가 돌려준 줄만 채팅 칸에 쌓는다 (내가 보낸 것도)
    static void OnChat(const S2C_Chat* p);
    static void OnOnlineUsers(const S2C_OnlineUsers* p);
    static void OnRoomList(const S2C_RoomList* p);
    static void OnRoomEnterResult(const S2C_RoomEnterResult* p);
    static void OnRoomInfo(const S2C_RoomInfo* p);
    static void OnPlayerLeave(const S2C_PlayerLeave* p);
    static void OnMapInfo(const S2C_MapInfo* packet);
    static void OnBlockBreak(const S2C_BlockBreak* packet);
    /* 수정 - 2026-11-24 */
    static void OnItemGet(const S2C_ItemGet* packet);
    /* 수정 - 2026-11-26 */
    static void OnHit(const S2C_Hit* packet);
    /* 수정 - 2026-11-28 */
    static void OnTrain(const S2C_Train* packet);
    /* 수정 - 2026-12-01 */
    static void OnItemSpawn(const S2C_ItemSpawn* packet);
    static void OnExplode(const S2C_Explode* packet);
    static void OnAttack(const S2C_Attack* packet);
    static void OnGameStart(const S2C_GameStart* p);

    // 서버가 보낸 이동
    struct MoveView {
        float x = 0, y = 0;           // 서버 위치 (칸 단위 실수, 12/5)
        int   dir = IN_DOWN;          // INPUT_DIR
        float speed = 1.0f;
    };
    static void OnMove(const S2C_Move* p);
    // 받은 순서대로 하나씩 꺼내 준다 (12/5: 한 프레임에 여러 개 와도 버리지 않는다)
    static bool TakeMove(int slot, MoveView& out);

    // 스테이지 상태 (사과·사과상자·하트·시간·생존)
    struct StageView {
        int  apple = 0, appleBox = 0, heart = 0;
        int  timeLeft = 0;
        bool alive = true;
    };
    static void OnStageState(const S2C_StageState* p);
    static const StageView& Stage(int slot) { return sStage[slot]; }
    static bool HasStageState() { return sHasStage; }

    // 11/24 게임 결과 (S2C_GameOver). 받으면 게임 화면이 입력을 멈추고 결과 화면을 띄운다
    struct GameOverInfo {
        bool received = false;
        int  winnerId = -1;          // 무승부면 -1
        int  reason = OVER_NORMAL;   // OVER_NORMAL / OVER_OTHERS_LEFT
        // 12/1 결과 화면 전적: 판이 끝난 뒤 내 전적과 그 직전 전적 (차이로 +1승 / +1패 표시)
        int  win = 0, lose = 0;
        int  prevWin = 0, prevLose = 0;
    };
    static void OnGameOver(const S2C_GameOver* p);
    static bool HasGameOver() { return sGameOver.received; }
    static const GameOverInfo& GameOver() { return sGameOver; }
    // 11/25 결과 화면을 닫고 대기방으로 돌아갈 때: 이번 판 정보를 지운다.
    // 방 정보(레디 해제 포함)는 서버가 게임 끝에 보낸 S2C_RoomInfo가 이미 반영돼 있다
    static void FinishGame();

private:
    static void BuildPreviewRoom(int roomId);
    static void UpdateEchoTest();
    static void RenderEchoTest(HDC hdc);

    static std::wstring sMyName;
    static std::wstring sServerIp;

    static LoginState sLoginState;
    static ULONGLONG sLoginRequestedAt;
    static int sMyId;
    static int sWins;
    static int sLosses;

    static RoomView sRooms[MAX_ROOM];
    static bool sHasRoomList;
    static bool sLobbyPreview;

    static JoinState sJoinState;
    static std::wstring sJoinFailReason;
    static RoomState sRoom;
    static int sMySlot;

    static bool sInGame;
    static GameStartInfo sGameStart;

    static std::deque<MoveView> sMoves[MAX_ROOM_PLAYER];

    static StageView sStage[MAX_ROOM_PLAYER];
    static bool sHasStage;

    static GameOverInfo sGameOver;

    static std::vector<ChatLine> sLobbyChat;
    static std::vector<ChatLine> sRoomChat;
    static std::vector<std::wstring> sOnlineUsers;

    static std::wstring sNotice;
    static ULONGLONG sNoticeUntil;

    // 에코 테스트 (F5, F6)
    static bool sEchoTestVisible;
    static int sEchoSent;
    static int sEchoReceived;
    static std::wstring sEchoStatus;
    static std::wstring sLastEcho;
};
