#pragma once
#include <WinSock2.h>
#include <array>
#include <string>
#include <vector>
#include "protocol.h"

enum SESSION_STATE {
    ST_FREE, ST_CONNECTED, ST_LOBBY, ST_ROOM, ST_INGAME
};

// 접속한 클라이언트 한 명
class SESSION {
public:
    // accept 직후: ST_CONNECTED, 버퍼 초기화
    void Init(int id, SOCKET sock);

    // closesocket, 버퍼·큐 비움, ST_FREE (다른 클라이언트가 재사용)
    // 직접 부르지 말고 Server::Disconnect를 거칠 것
    void Reset();

    // 논블로킹 recv + 패킷 재조립 (false = 접속 종료)
    bool DoRecv();

    // 패킷 하나 처리 (재조립이 끝난 완성 패킷만 들어온다)
    // false = 크기가 맞지 않는 잘못된 패킷 → 접속 종료
    // 지금 상태에서 받을 수 없는 패킷은 처리하지 않고 로그만 남긴다 (IsAllowed)
    bool ProcessPacket(unsigned char* packet);

    // 지금 상태에서 받을 수 있는 C2S 패킷인지 (계획서 3.4 표)
    //   접속 직후: Echo, Login / 로비: RoomList, JoinRoom
    //   방: SelectMap, SelectColor, Ready, StartGame, LeaveRoom / 게임 중: Input, Attack
    //   12/5 채팅(C2S_Chat)은 로비·방에서
    // 방장만 보낼 수 있는 SelectMap·StartGame의 방장 검사는 Room에서 한다
    bool IsAllowed(unsigned char type) const;

    // size만큼 송신 큐에 복사 (실제 전송은 메인 루프 끝의 FlushSend)
    void SendPacket(const void* packet);

    // 큐를 send, 보낸 만큼만 큐에서 제거 (false = 접속 종료)
    bool FlushSend();

    // 송신 헬퍼
    void SendLoginResult(bool success);
    void SendRoomEnterResult(bool success, int roomId, int slot, unsigned char failReason);
    void SendRoomList();   // 로비 진입·새로고침·방 상태 변경 시

    // ST_ROOM에서 ST_INGAME으로
    void EnterGame();

    // 게임이 끝나면 ST_INGAME에서 ST_ROOM으로 (Room::EndGame에서 호출). 다시 레디·시작할 수 있다
    void ReturnToRoom();

    bool InUse() const { return m_state != ST_FREE; }
    int  GetId() const { return m_id; }
    SESSION_STATE GetState() const { return m_state; }
    const char* GetName() const { return m_name; }   // 로그인 전이면 ""
    int  GetRoomId() const { return m_roomId; }       // -1 = 로비
    int  GetSlot() const { return m_slot; }           // 방 안 자리 0~3, 로비면 -1

    // 로그인을 마친 세션인지 (S2C_LoginResult 성공 후 ST_LOBBY 이상)
    bool IsLoggedIn() const { return m_state >= ST_LOBBY; }

    // 12/3 끊긴 이유 ("closed by client", "connection reset", "bad packet size" ...).
    // 처음 정해진 이유만 남기고, Server::Disconnect가 "disconnected (이유)" 한 줄로 찍는다
    void SetCloseReason(const char* reason) { if (m_closeReason.empty()) m_closeReason = reason; }
    const std::string& CloseReason() const { return m_closeReason; }

    // 12/3 클라이언트가 얼마든지 반복할 수 있는 로그(무시한 패킷, 거절, 레디·맵 변경 등)는
    // 세션마다 5초에 10줄까지만 찍는다. false면 찍지 말 것 (건너뛴 줄 수는 세어 두었다가 알린다).
    // 패킷을 쏟아붓는 클라이언트 하나 때문에 콘솔 출력이 메인 루프를 붙잡지 않게 한다
    bool AllowNoisyLog();
    int  SkippedLogs() const { return m_skippedTotal; }

private:
    // C2S 핸들러 (ProcessPacket에서 호출)
    void OnEcho(const C2S_Echo* p);
    void OnLogin(const C2S_Login* p);
    void OnRoomList(const C2S_RoomList* p);       // 로비 방 목록 요청
    void OnJoinRoom(const C2S_JoinRoom* p);       // 로비에서 방 선택
    void OnLeaveRoom(const C2S_LeaveRoom* p);     // 방 → 로비
    void OnSelectMap(const C2S_SelectMap* p);     // 방장만
    void OnSelectColor(const C2S_SelectColor* p);
    void OnReady(const C2S_Ready* p);             // 레디 토글
    void OnStartGame(const C2S_StartGame* p);     // 방장만
    void OnInput(const C2S_Input* p);             // 게임 중 방향키
    void OnAttack(const C2S_Attack* p);           // 게임 중 물풍선 설치 (11/29 연결)
    void OnChat(const C2S_Chat* p);               // 12/5 로비 → 로비 전원, 방 → 그 방 사람

    int           m_id = -1;
    SOCKET        m_socket = INVALID_SOCKET;
    SESSION_STATE m_state = ST_FREE;
    char          m_name[MAX_NAME_LEN]{};   // UTF-8 닉네임, 로그인 전에는 ""
    int           m_roomId = -1;            // -1 = 로비
    int           m_slot = -1;              // 방 안 자리 0~3

    // 받다 만 패킷 조각을 보관하는 버퍼
    unsigned char m_recvBuf[RECV_BUF_SIZE]{};
    int           m_prevRemain = 0;

    // 아직 못 보낸 데이터 (논블로킹 send의 부분 전송 대비)
    std::vector<unsigned char> m_sendQueue;

    // 12/3 끊긴 이유 · 반복 로그 제한
    std::string        m_closeReason;
    unsigned long long m_logWindowStart = 0;   // 지금 5초 구간이 시작된 시각 (GetTickCount64)
    int                m_windowLogs = 0;       // 이번 구간에 찍은 줄
    int                m_windowSkipped = 0;    // 이번 구간에 건너뛴 줄
    int                m_skippedTotal = 0;     // 접속한 뒤로 건너뛴 줄

    // 12/5 채팅 도배 제한: 3초에 5줄까지
    unsigned long long m_chatWindowStart = 0;
    int                m_chatCount = 0;
    bool               m_chatWarned = false;   // 이번 구간에 "너무 빨라요" 안내를 이미 보냈는지
};

// 접속자 전체 (배열 번호 = 세션 ID, 최대 MAX_USER명). 정의는 Server.cpp
extern std::array<SESSION, MAX_USER> g_sessions;
// 12/5 로비에 있는 사람 전원에게 접속자 목록 (로그인·로그아웃 때)
void BroadcastOnlineUsers();
