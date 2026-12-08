#include "Session.h"
#include "Room.h"
#include "Server.h"
#include "RecordDB.h"
#include "SocketOptions.h"
#include <cstring>
#include <iostream>
#include <string>

void SESSION::Init(int id, SOCKET sock)
{
    m_id = id;
    m_socket = sock;
    m_state = ST_CONNECTED;
    m_name[0] = '\0';
    m_roomId = -1;
    m_slot = -1;
    m_prevRemain = 0;
    m_sendQueue.clear();
    m_closeReason.clear();
    m_logWindowStart = 0;
    m_windowLogs = m_windowSkipped = m_skippedTotal = 0;
    m_chatWindowStart = 0;
    m_chatCount = 0;
    m_chatWarned = false;
}

// 다음 접속자가 이 자리를 그대로 쓰므로, 이전 접속자의 흔적을 모두 지운다.
// (받다 만 조각이 남으면 새 접속자의 첫 패킷 앞에 붙고, 못 보낸 데이터가 남으면 새 접속자에게 간다)
void SESSION::Reset()
{
    if (m_socket != INVALID_SOCKET) {
        closesocket(m_socket);
        m_socket = INVALID_SOCKET;
    }
    m_name[0] = '\0';              // 나간 사람의 닉네임은 다시 쓸 수 있게 된다
    m_roomId = -1;
    m_slot = -1;
    m_prevRemain = 0;
    m_sendQueue.clear();
    m_sendQueue.shrink_to_fit();   // 큐가 크게 자랐던 자리의 메모리도 돌려준다
    m_closeReason.clear();
    m_logWindowStart = 0;
    m_windowLogs = m_windowSkipped = m_skippedTotal = 0;
    m_chatWindowStart = 0;
    m_chatCount = 0;
    m_chatWarned = false;
    m_state = ST_FREE;
}

namespace {
    constexpr unsigned long long kLogWindowMs  = 5000;   // 반복 로그 제한 구간
    constexpr int                kLogsPerWindow = 10;    // 구간마다 찍는 줄 수

    // 상대가 연결을 끊은 경우 (RST). 클라이언트가 받지 않은 데이터를 남긴 채 닫거나 강제 종료하면
    // 이렇게 온다. 서버 문제가 아니므로 [error]가 아니라 끊긴 이유로만 남긴다
    bool IsPeerReset(int err)
    {
        return err == WSAECONNRESET || err == WSAECONNABORTED || err == WSAESHUTDOWN;
    }
}

bool SESSION::AllowNoisyLog()
{
    const unsigned long long now = GetTickCount64();
    if (now - m_logWindowStart >= kLogWindowMs) {   // 새 구간: 지난 구간에 건너뛴 줄이 있으면 알린다
        if (m_windowSkipped > 0)
            std::cout << "[" << m_id << "] (" << m_windowSkipped << " similar log lines skipped)" << std::endl;
        m_logWindowStart = now;
        m_windowLogs = 0;
        m_windowSkipped = 0;
    }
    if (m_windowLogs < kLogsPerWindow) {
        ++m_windowLogs;
        return true;
    }
    ++m_windowSkipped;
    ++m_skippedTotal;
    return false;
}

// 논블로킹 send는 일부만 보내거나 WSAEWOULDBLOCK을 돌려줄 수 있어서
// 바로 보내지 않고 세션마다 있는 송신 큐에 쌓아 둔다.
void SESSION::SendPacket(const void* packet)
{
    auto p    = static_cast<const unsigned char*>(packet);
    int  size = reinterpret_cast<const PACKET_HEADER*>(p)->size;
    m_sendQueue.insert(m_sendQueue.end(), p, p + size);
}

bool SESSION::FlushSend()
{
    while (!m_sendQueue.empty()) {
        auto data = reinterpret_cast<const char*>(m_sendQueue.data());
        int  ret  = send(m_socket, data, static_cast<int>(m_sendQueue.size()), 0);

        if (ret == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err != WSAEWOULDBLOCK) {   // 진짜 에러 → 접속 종료
                if (IsPeerReset(err)) {
                    SetCloseReason("connection reset");
                } else if (SocketOptions::IsPeerLost(err)) {   // 12/8 B-01: 응답 없이 사라짐
                    SetCloseReason("connection lost (no response)");
                } else {
                    std::cout << "[" << m_id << "] ";
                    PrintSocketError("send", err);
                    SetCloseReason("send error");
                }
                return false;
            }
            break;                         // 지금은 못 보냄 → 다음 루프에서
        }

        // 실제로 보낸 만큼만 큐에서 지운다
        m_sendQueue.erase(m_sendQueue.begin(), m_sendQueue.begin() + ret);
    }

    // 큐가 64KB를 넘으면 데이터를 받지 못하는 클라이언트로 보고 끊는다
    if (m_sendQueue.size() > static_cast<size_t>(MAX_SEND_QUEUE)) {
        std::cout << "[" << m_id << "] send queue overflow ("
                  << m_sendQueue.size() << " bytes)" << std::endl;
        SetCloseReason("send queue overflow");
        return false;
    }
    return true;
}

// 한 루프에서 세션 하나가 recv할 수 있는 최대 횟수 (최대 4 × 4KB = 16KB).
// 쉬지 않고 보내는 클라이언트 하나 때문에 메인 루프가 그 세션에 갇혀
// 다른 세션의 처리와 FlushSend가 멈추는 것을 막는다. 남은 데이터는 다음 루프에서 받는다.
constexpr int MAX_RECV_PER_LOOP = 4;

// TCP는 보낸 단위 그대로 오지 않는다 (여러 패킷이 한 번에 / 한 패킷이 여러 번에).
// 받은 데이터를 m_recvBuf에 모아 두고, 맨 앞 헤더의 size만큼 다 모였을 때만 처리한다.
bool SESSION::DoRecv()
{
    for (int i = 0; i < MAX_RECV_PER_LOOP; ++i) {
        // 지난번에 남은 조각 뒤에 이어서 받는다
        char* buf   = reinterpret_cast<char*>(m_recvBuf) + m_prevRemain;
        int   space = RECV_BUF_SIZE - m_prevRemain;
        int   ret   = recv(m_socket, buf, space, 0);

        if (ret == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK)   // 지금은 받을 데이터 없음 (정상)
                return true;
            if (IsPeerReset(err)) {      // 상대가 강제로 끊음 (12/3: 에러가 아니라 끊긴 이유로)
                SetCloseReason("connection reset");
            } else if (SocketOptions::IsPeerLost(err)) {   // 12/8 B-01: keepalive·재전송 시간 초과
                SetCloseReason("connection lost (no response)");
            } else {
                std::cout << "[" << m_id << "] ";
                PrintSocketError("recv", err);
                SetCloseReason("recv error");
            }
            return false;
        }
        if (ret == 0) {                  // 상대가 연결 종료 (closesocket·프로그램 종료)
            SetCloseReason("closed by client");
            return false;
        }

        unsigned char* packet_start = m_recvBuf;
        int remain_data = m_prevRemain + ret;

        // 헤더(3바이트)가 다 왔는지부터 확인
        while (remain_data >= static_cast<int>(sizeof(PACKET_HEADER))) {
            auto header = reinterpret_cast<PACKET_HEADER*>(packet_start);
            int packet_size = header->size;

            // 말이 안 되는 size → 잘못된 패킷, 접속 종료
            if (packet_size < static_cast<int>(sizeof(PACKET_HEADER)) ||
                packet_size > MAX_PACKET_SIZE) {
                std::cout << "[" << m_id << "] bad packet size " << packet_size << std::endl;
                SetCloseReason("bad packet");
                return false;
            }

            // 패킷이 아직 덜 옴 → 다음 recv에서 이어 붙임
            if (packet_size > remain_data)
                break;

            if (!ProcessPacket(packet_start))   // 잘못된 패킷 → 접속 종료
                return false;
#ifdef _DEBUG
            g_roomManager.CheckConsistency();   // 패킷 처리 뒤 방·세션 기록이 맞는지 (Debug 빌드만)
#endif
            packet_start += packet_size;
            remain_data  -= packet_size;
        }

        // 남은 조각을 버퍼 앞으로 옮겨 둔다
        m_prevRemain = remain_data;
        if (remain_data > 0)
            memmove(m_recvBuf, packet_start, remain_data);
    }
    return true;   // 이번 루프 몫은 다 받음
}

namespace {
    const char* StateName(SESSION_STATE state)
    {
        switch (state) {
        case ST_FREE:      return "FREE";
        case ST_CONNECTED: return "CONNECTED";
        case ST_LOBBY:     return "LOBBY";
        case ST_ROOM:      return "ROOM";
        case ST_INGAME:    return "INGAME";
        }
        return "?";
    }
}

bool SESSION::IsAllowed(unsigned char type) const
{
    switch (m_state) {
    case ST_CONNECTED:
        return type == C2S_ECHO || type == C2S_LOGIN;
    case ST_LOBBY:
        return type == C2S_ROOM_LIST || type == C2S_JOIN_ROOM || type == C2S_CHAT;
    case ST_ROOM:
        return type == C2S_SELECT_MAP || type == C2S_SELECT_COLOR || type == C2S_READY
            || type == C2S_START_GAME || type == C2S_LEAVE_ROOM || type == C2S_CHAT;
    case ST_INGAME:
        return type == C2S_INPUT || type == C2S_ATTACK;
    default:
        return false;   // ST_FREE: 받을 패킷 없음
    }
}

bool SESSION::ProcessPacket(unsigned char* packet)
{
    auto header = reinterpret_cast<PACKET_HEADER*>(packet);

    // 종류는 맞는데 크기가 다르면 struct 밖의 버퍼를 읽게 된다 → 잘못된 패킷
    int expected = GetPacketSize(header->type);
    if (expected == 0) {
        // 모르는 종류 → 로그만 남기고 무시
        if (AllowNoisyLog())
            std::cout << "[" << m_id << "] unknown packet type=" << static_cast<int>(header->type)
                      << " size=" << header->size << std::endl;
        return true;
    }
    if (header->size != expected) {
        std::cout << "[" << m_id << "] bad size for type " << static_cast<int>(header->type)
                  << ": " << header->size << " (expected " << expected << ")" << std::endl;
        SetCloseReason("bad packet");
        return false;
    }

    // 지금 상태에서 받을 수 없는 패킷 → 로그만 남기고 무시 (예: 로비에서 온 C2S_Attack)
    // 모양은 정상이므로 접속은 끊지 않는다
    if (!IsAllowed(header->type)) {
        if (AllowNoisyLog())
            std::cout << "[" << m_id << "] not allowed, type " << static_cast<int>(header->type)
                      << " (state " << StateName(m_state) << ")" << std::endl;
        return true;
    }

    switch (header->type) {
    case C2S_ECHO:
        OnEcho(reinterpret_cast<C2S_Echo*>(packet));
        break;
    case C2S_LOGIN:
        OnLogin(reinterpret_cast<C2S_Login*>(packet));
        break;
    case C2S_ROOM_LIST:
        OnRoomList(reinterpret_cast<C2S_RoomList*>(packet));
        break;
    case C2S_JOIN_ROOM:
        OnJoinRoom(reinterpret_cast<C2S_JoinRoom*>(packet));
        break;
    case C2S_LEAVE_ROOM:
        OnLeaveRoom(reinterpret_cast<C2S_LeaveRoom*>(packet));
        break;
    case C2S_SELECT_MAP:
        OnSelectMap(reinterpret_cast<C2S_SelectMap*>(packet));
        break;
    case C2S_SELECT_COLOR:
        OnSelectColor(reinterpret_cast<C2S_SelectColor*>(packet));
        break;
    case C2S_READY:
        OnReady(reinterpret_cast<C2S_Ready*>(packet));
        break;
    case C2S_START_GAME:
        OnStartGame(reinterpret_cast<C2S_StartGame*>(packet));
        break;
    case C2S_INPUT:
        OnInput(reinterpret_cast<C2S_Input*>(packet));
        break;
    case C2S_ATTACK:
        OnAttack(reinterpret_cast<C2S_Attack*>(packet));
        break;
    case C2S_CHAT:
        OnChat(reinterpret_cast<C2S_Chat*>(packet));
        break;
    default:
        // 아직 처리하지 않는 패킷 → 로그만 남기고 무시
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] unhandled packet type=" << static_cast<int>(header->type)
                  << " size=" << header->size << std::endl;
        break;
    }
    return true;
}

// 1단계 에코: 받은 문자열을 그대로 돌려준다
void SESSION::OnEcho(const C2S_Echo* p)
{
    S2C_Echo reply{};
    reply.size = sizeof(reply);
    reply.type = S2C_ECHO;
    memcpy(reply.message, p->message, sizeof(reply.message));
    SendPacket(&reply);

    // 로그 출력용 복사본: 클라가 '\0' 없이 64바이트를 꽉 채워 보내도 안전하게
    char text[sizeof(p->message) + 1]{};
    memcpy(text, p->message, sizeof(p->message));
    if (AllowNoisyLog()) std::cout << "[" << m_id << "] echo: " << text << std::endl;
}

namespace {
    // 닉네임 검사. 문제가 없으면 nullptr, 있으면 실패 이유를 돌려준다.
    // - '\0'이 16바이트 안에 있어야 한다 (UTF-8 15바이트까지, 한글 5글자)
    // - 빈 이름 불가
    // - 공백·제어 문자 불가 (전적 파일이 "닉네임 승 패"를 공백으로 구분하기 때문)
    const char* CheckName(const char (&name)[MAX_NAME_LEN])
    {
        size_t len = strnlen(name, MAX_NAME_LEN);
        if (len == MAX_NAME_LEN) return "too long";
        if (len == 0)            return "empty";
        for (size_t i = 0; i < len; ++i) {
            unsigned char c = static_cast<unsigned char>(name[i]);
            if (c <= 0x20 || c == 0x7F) return "space or control character";
        }
        return nullptr;
    }

    // 다른 세션이 이미 같은 닉네임으로 로그인해 있는지 (대소문자 구분, 바이트 그대로 비교)
    bool IsNameInUse(const char* name, int exceptId)
    {
        for (const SESSION& s : g_sessions) {
            if (s.GetId() == exceptId || !s.IsLoggedIn())
                continue;
            if (strcmp(s.GetName(), name) == 0)
                return true;
        }
        return false;
    }
}

// 로그인: 닉네임 검사 → 중복 검사 → 닉네임 저장 → S2C_LoginResult → 로비(ST_LOBBY)
// 실패하면 ST_CONNECTED 그대로 두어 다른 닉네임으로 다시 시도할 수 있게 한다.
void SESSION::OnLogin(const C2S_Login* p)
{
    if (m_state != ST_CONNECTED) {
        // 이미 로비 이후 상태 → 응답 없이 무시
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] login ignored: already logged in as "
                  << m_name << std::endl;
        return;
    }

    if (const char* reason = CheckName(p->name)) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] login failed: " << reason << std::endl;
        SendLoginResult(false);
        return;
    }

    if (IsNameInUse(p->name, m_id)) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] login failed: duplicate name " << p->name << std::endl;
        SendLoginResult(false);
        return;
    }

    memcpy(m_name, p->name, MAX_NAME_LEN);   // CheckName에서 '\0'이 있는 것을 확인함
    m_state = ST_LOBBY;
    SendLoginResult(true);
    BroadcastOnlineUsers();   // 12/5 (김동연) 나를 포함한 접속자 목록을 로비 전원에게
    const RECORD r = g_recordDB.Get(m_name);
    std::cout << "[" << m_id << "] login ok: " << m_name << " (" << r.win << "W " << r.lose
              << "L) -> lobby" << std::endl;
}

// ---------------------------------------------------------------- 12/5 로비 접속자 목록 (김동연)

namespace {
    // 로그인한 사람 전원(로비·방·게임 중)의 닉네임
    S2C_OnlineUsers MakeOnlineUsers()
    {
        S2C_OnlineUsers p{};
        p.size = sizeof(p);
        p.type = S2C_ONLINE_USERS;
        for (const SESSION& s : g_sessions) {
            if (s.IsLoggedIn()) strcpy_s(p.names[p.count++], s.GetName());
        }
        return p;
    }
}

void BroadcastOnlineUsers()
{
    const auto p = MakeOnlineUsers();
    for (SESSION& s : g_sessions) {
        if (s.GetState() == ST_LOBBY) s.SendPacket(&p);
    }
}

void SESSION::SendLoginResult(bool success)
{
    S2C_LoginResult p{};
    p.size    = sizeof(p);
    p.type    = S2C_LOGIN_RESULT;
    p.success = success;
    p.id      = success ? m_id : -1;
    // 11/30: 로그인하면 이 닉네임의 전적 (처음 보는 닉네임이면 0승 0패)
    if (success) {
        const RECORD r = g_recordDB.Get(m_name);
        p.win  = r.win;
        p.lose = r.lose;
    }
    SendPacket(&p);
}

// 로비 방 목록 요청
void SESSION::OnRoomList(const C2S_RoomList*)
{
    if (m_state != ST_LOBBY) {
        // 로비가 아니면 무시
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] room list ignored: not in lobby" << std::endl;
        return;
    }
    SendRoomList();
}

void SESSION::SendRoomList()
{
    S2C_RoomList p;
    g_roomManager.FillRoomList(p);   // 방 1~8의 맵·인원·상태·방장 이름
    SendPacket(&p);
}

void SESSION::EnterGame()
{
    if (m_state != ST_ROOM) {
        std::cout << "[" << m_id << "] enter game ignored: not in a room" << std::endl;
        return;
    }
    m_state = ST_INGAME;
}

void SESSION::ReturnToRoom()
{
    if (m_state != ST_INGAME)
        return;
    m_state = ST_ROOM;   // 방 번호·자리는 그대로
}

// 로비에서 방 선택 → 입장 결과. 성공하면 ST_ROOM, 방 안 전원(나 포함)에게 S2C_RoomInfo
// (로비 방 목록 갱신은 11/18)
void SESSION::OnJoinRoom(const C2S_JoinRoom* p)
{
    if (m_state != ST_LOBBY) {
        // 로그인 전이거나 이미 방/게임 중 → 응답 없이 무시
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] join room ignored: not in lobby" << std::endl;
        return;
    }

    int roomId = p->roomId;
    if (!RoomManager::IsValidRoomId(roomId)) {
        // 클라 화면에는 1~8번만 있으므로 그 밖의 번호는 잘못된 요청 → 무시
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] join room ignored: invalid room " << roomId << std::endl;
        return;
    }

    int slot = -1;
    unsigned char failReason = ENTER_OK;
    if (!g_roomManager.JoinRoom(m_id, roomId, slot, failReason)) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] join room " << roomId << " failed: "
                  << (failReason == ENTER_PLAYING ? "playing" : "full") << std::endl;
        SendRoomEnterResult(false, roomId, -1, failReason);
        return;
    }

    m_roomId = roomId;
    m_slot   = slot;
    m_state  = ST_ROOM;
    SendRoomEnterResult(true, roomId, slot, ENTER_OK);   // 입장 결과가 RoomInfo보다 먼저 간다

    Room& room = g_roomManager.Get(roomId);
    room.SendRoomInfo();
    std::cout << "[" << m_id << "] joined room " << roomId << " slot " << slot
              << (room.IsHost(m_id) ? " (host)" : "") << std::endl;

    // 로비에 남은 사람들의 방 목록 갱신 (나는 이미 ST_ROOM이라 받지 않는다)
    g_roomManager.BroadcastRoomListToLobby();
}

// 방에서 나가기 → 로비. 남은 사람에게 알리는 것(S2C_PlayerLeave, S2C_RoomInfo)과
// 방장 위임은 Room::Leave가 한다. 나간 본인에게는 따로 응답하지 않는다.
// (게임 중 나가기는 접속 종료로만 처리 → 11/26)
void SESSION::OnLeaveRoom(const C2S_LeaveRoom*)
{
    if (m_state != ST_ROOM) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] leave room ignored: not in a room" << std::endl;
        return;
    }

    int roomId = m_roomId;
    g_roomManager.LeaveRoom(m_id);
    m_roomId = -1;
    m_slot   = -1;
    m_state  = ST_LOBBY;
    const auto online = MakeOnlineUsers();   // 방에 있던 동안 바뀌었을 수 있으니 로비로 돌아올 때 한 번
    SendPacket(&online);
    std::cout << "[" << m_id << "] left room " << roomId << " -> lobby" << std::endl;

    // 로비 전원(방금 로비로 돌아온 나 포함)에게 바뀐 방 목록
    g_roomManager.BroadcastRoomListToLobby();
}

// 방장의 맵 선택
void SESSION::OnSelectMap(const C2S_SelectMap* p)
{
    if (m_state != ST_ROOM) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] select map ignored: not in a room" << std::endl;
        return;
    }
    Room& room = g_roomManager.Get(m_roomId);
    int before = room.GetMapId();
    if (room.SelectMap(m_id, p->mapId) && room.GetMapId() != before) {
        room.SendRoomInfo();
        g_roomManager.BroadcastRoomListToLobby();   // 로비 목록의 맵 아이콘 갱신 (11/18 김형민)
    }
}

// 거부되면 요청한 사람에게만 방 상태를 다시 보낸다
void SESSION::OnSelectColor(const C2S_SelectColor* p)
{
    if (m_state != ST_ROOM) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] select color ignored: not in a room" << std::endl;
        return;
    }
    Room& room = g_roomManager.Get(m_roomId);
    if (room.SetColor(m_slot, p->color)) {
        room.SendRoomInfo();
    } else {
        S2C_RoomInfo info;
        room.FillRoomInfo(info);
        SendPacket(&info);
    }
}

// 레디 켜기/끄기
void SESSION::OnReady(const C2S_Ready* p)
{
    if (m_state != ST_ROOM) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] ready ignored: not in a room" << std::endl;
        return;
    }
    Room& room = g_roomManager.Get(m_roomId);
    if (room.GetState() != RS_WAITING) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] ready ignored: room " << m_roomId << " not waiting" << std::endl;
        return;
    }
    bool ready = p->ready;   // 0/1로 정리
    if (room.IsReady(m_slot) == ready)
        return;              // 바뀐 것 없음
    room.SetReady(m_slot, ready);
    room.SendRoomInfo();
    if (AllowNoisyLog()) std::cout << "[" << m_id << "] ready " << (ready ? "on" : "off") << std::endl;
}

// 방장의 시작 요청. 방장이 아니거나 조건(2명 이상, 방장 포함 전원 레디)이 안 되면
// 응답 없이 무시하고 로그만 남긴다 (Room::RequestStart)
void SESSION::OnStartGame(const C2S_StartGame*)
{
    if (m_state != ST_ROOM) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] start ignored: not in a room" << std::endl;
        return;
    }
    g_roomManager.Get(m_roomId).RequestStart(m_id);
}

// 게임 중 방향키 입력
void SESSION::OnInput(const C2S_Input* p)
{
    if (m_state != ST_INGAME) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] input ignored: not in game" << std::endl;
        return;
    }
    g_roomManager.Get(m_roomId).Movement().SetInput(m_slot, p->dir);
}

// 11/29 (김형민): 물풍선 설치. 위치·사거리·개수는 서버가 알고 있는 값으로 (계획서 4.3 OnAttack)
// 성공하면 GameWorld::OnAttack이 S2C_Attack을 방 전체에 보낸다. 안 되면 (개수 초과·같은 칸 등) 무시
void SESSION::OnAttack(const C2S_Attack* p)
{
    if (m_state != ST_INGAME) return;   // IsAllowed가 이미 막지만 한 번 더
    g_roomManager.Get(m_roomId).PlaceBomb(m_slot, *p);
}

// ---------------------------------------------------------------- 12/5 채팅 (김형민)

namespace {
    constexpr unsigned long long kChatWindowMs  = 3000;   // 도배 제한 구간
    constexpr int                kChatPerWindow = 5;      // 구간마다 보낼 수 있는 줄

    // 올바른 UTF-8인지 (깨진 바이트를 다른 사람 화면에 그대로 퍼뜨리지 않게)
    bool IsValidUtf8(const unsigned char* s, size_t len)
    {
        size_t i = 0;
        while (i < len) {
            const unsigned char c = s[i];
            size_t extra;
            if (c < 0x80) extra = 0;
            else if (c >= 0xC2 && c <= 0xDF) extra = 1;
            else if (c >= 0xE0 && c <= 0xEF) extra = 2;
            else if (c >= 0xF0 && c <= 0xF4) extra = 3;
            else return false;
            if (extra > 0 && i + extra >= len) return false;   // 뒤따르는 바이트가 모자람
            for (size_t k = 1; k <= extra; ++k)
                if ((s[i + k] & 0xC0) != 0x80) return false;
            i += extra + 1;
        }
        return true;
    }

    void SendNotice(SESSION& to, const char* text)
    {
        S2C_Chat n{};
        n.size    = sizeof(n);
        n.type    = S2C_CHAT;
        n.channel = CHAT_NOTICE;
        n.id      = -1;
        strncpy_s(n.message, text, _TRUNCATE);
        to.SendPacket(&n);
    }
}

// 받는 사람은 보낸 사람의 지금 상태로 정한다: 로비 → 로비 전원, 방(대기 중) → 그 방 사람 (자기 자신 포함)
// 보낸 사람 화면에도 서버가 돌려준 것만 찍으므로 모든 화면의 채팅 순서가 같다
void SESSION::OnChat(const C2S_Chat* p)
{
    if (m_state != ST_LOBBY && m_state != ST_ROOM) return;   // IsAllowed가 이미 막지만 한 번 더

    // 1) 도배 제한: 3초에 5줄. 넘치면 버리고, 구간마다 한 번만 본인에게 안내
    const unsigned long long now = GetTickCount64();
    if (now - m_chatWindowStart >= kChatWindowMs) {
        m_chatWindowStart = now;
        m_chatCount = 0;
        m_chatWarned = false;
    }
    if (m_chatCount >= kChatPerWindow) {
        if (!m_chatWarned) {
            m_chatWarned = true;
            SendNotice(*this, u8"채팅을 너무 빨리 보내고 있어요. 잠시 뒤에 다시 보내 주세요.");
        }
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] chat dropped (too fast)" << std::endl;
        return;
    }

    // 2) 문자열 정리: '\0'이 없으면 잘라서 끝을 만들고, 깨진 UTF-8은 버린다.
    //    제어 문자(줄바꿈 등)는 공백으로, 앞뒤 공백은 지운다. 남는 것이 없으면 보내지 않는다
    S2C_Chat out{};
    out.size = sizeof(out);
    out.type = S2C_CHAT;
    out.id   = m_id;
    std::memcpy(out.name, m_name, sizeof(out.name));
    std::memcpy(out.message, p->message, sizeof(out.message));
    out.message[MAX_CHAT_LEN - 1] = '\0';
    size_t len = std::strlen(out.message);
    if (!IsValidUtf8(reinterpret_cast<const unsigned char*>(out.message), len)) {
        if (AllowNoisyLog()) std::cout << "[" << m_id << "] chat ignored: invalid UTF-8" << std::endl;
        return;
    }
    for (size_t i = 0; i < len; ++i)
        if (static_cast<unsigned char>(out.message[i]) < 0x20 || out.message[i] == 0x7F) out.message[i] = ' ';
    size_t begin = 0;
    while (begin < len && out.message[begin] == ' ') ++begin;
    while (len > begin && out.message[len - 1] == ' ') --len;
    if (len == begin) return;   // 빈 줄
    std::memmove(out.message, out.message + begin, len - begin);
    std::memset(out.message + (len - begin), 0, MAX_CHAT_LEN - (len - begin));
    ++m_chatCount;

    // 3) 보내기
    if (m_state == ST_LOBBY) {
        out.channel = CHAT_LOBBY;
        for (SESSION& s : g_sessions)
            if (s.GetState() == ST_LOBBY) s.SendPacket(&out);
    } else {
        out.channel = CHAT_ROOM;
        g_roomManager.Get(m_roomId).Broadcast(&out);
    }
    if (AllowNoisyLog())
        std::cout << "[" << m_id << "] chat " << (m_state == ST_LOBBY ? "lobby" : "room " + std::to_string(m_roomId))
                  << ": " << out.message << std::endl;
}

void SESSION::SendRoomEnterResult(bool success, int roomId, int slot, unsigned char failReason)
{
    S2C_RoomEnterResult p{};
    p.size       = sizeof(p);
    p.type       = S2C_ROOM_ENTER_RESULT;
    p.success    = success;
    p.roomId     = static_cast<unsigned char>(roomId);
    p.slot       = success ? static_cast<unsigned char>(slot) : 0xFF;   // 실패면 0xFF
    p.failReason = static_cast<ENTER_FAIL>(failReason);
    SendPacket(&p);
}
