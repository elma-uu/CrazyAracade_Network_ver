#include "Room.h"
#include "Session.h"
#include "RecordDB.h"
#include <cstring>
#include <exception>
#include <iostream>
#include <string>

namespace {
    // 12/3 클라이언트가 반복할 수 있는 방 로그(거절·맵 변경)도 그 세션의 반복 로그 제한을 따른다
    bool NoisyLogOk(int sessionId)
    {
        if (sessionId < 0 || sessionId >= MAX_USER) return true;
        return g_sessions[sessionId].AllowNoisyLog();
    }
}

RoomManager g_roomManager;

// ---------------------------------------------------------------- Room

void Room::Init(int id)
{
    m_id = id;
}

bool Room::Enter(int sessionId, int& outSlot, unsigned char& failReason)
{
    if (int slot = FindSlot(sessionId); slot != -1) {   // 이미 이 방에 있음
        outSlot = slot;
        return true;
    }
    if (m_state == RS_PLAYING) {
        failReason = ENTER_PLAYING;
        return false;
    }

    int slot = -1;
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        if (m_members[i] == -1) { slot = i; break; }
    }
    if (slot == -1) {
        failReason = ENTER_FULL;
        return false;
    }

    m_members[slot]    = sessionId;
    m_color[slot]      = static_cast<unsigned char>(slot);   // 기본 색상은 자리 번호
    m_ready[slot]      = false;
    m_enterOrder[slot] = m_nextOrder++;

    if (m_state == RS_EMPTY) {          // 빈 방에 처음 들어온 사람이 방장
        m_state    = RS_WAITING;
        m_hostSlot = slot;
    }

    outSlot = slot;
    return true;
}

void Room::Leave(int sessionId)
{
    int slot = FindSlot(sessionId);
    if (slot == -1)
        return;

    // 11/26 게임 중에 나가면 탈락: 서버 이동을 멈추고, 이번 루프 끝에 승자 판정
    const bool inGame = (m_state == RS_PLAYING);
    if (inGame) {
        m_move.Eliminate(slot);
        RequestGameOverCheck();
        std::cout << "[room " << m_id << "] id " << sessionId << " left during the game" << std::endl;

        // 11/30 게임 중에 나가면 1패를 바로 기록한다 (판이 끝날 때는 이미 방에 없으므로)
        if (m_inGame[slot]) {
            const char* name = g_sessions[sessionId].GetName();
            g_recordDB.AddResult(name, false);
            g_recordDB.Save();
            const RECORD r = g_recordDB.Get(name);
            std::cout << "[record] " << name << " +1 lose (left) -> " << r.win << "W " << r.lose << "L" << std::endl;
        }
    }

    m_members[slot] = -1;
    m_ready[slot]   = false;

    if (GetPlayerCount() == 0) {        // 마지막 사람이 나감 → 빈 방으로 초기화
        m_state     = RS_EMPTY;
        m_hostSlot  = -1;
        m_mapId     = MAP_FOREST;
        m_nextOrder = 0;
        return;
    }

    if (slot == m_hostSlot) {           // 방장이 나감 → 가장 먼저 들어온 사람에게 위임
        int next = -1;
        for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
            if (m_members[i] == -1) continue;
            if (next == -1 || m_enterOrder[i] < m_enterOrder[next])
                next = i;
        }
        m_hostSlot = next;
        std::cout << "[room " << m_id << "] host -> slot " << next
                  << " (id " << m_members[next] << ")" << std::endl;
    }

    // 남은 사람들에게: 누가 나갔는지 + 지금 방장 자리 → 바뀐 방 정보
    S2C_PlayerLeave leave{};
    leave.size        = sizeof(leave);
    leave.type        = S2C_PLAYER_LEAVE;
    leave.id          = sessionId;
    leave.newHostSlot = static_cast<unsigned char>(m_hostSlot);
    Broadcast(&leave);
    SendRoomInfo();
}

bool Room::IsHost(int sessionId) const
{
    return m_hostSlot != -1 && m_members[m_hostSlot] == sessionId;
}

int Room::FindSlot(int sessionId) const
{
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i)
        if (m_members[i] == sessionId)
            return i;
    return -1;
}

int Room::GetPlayerCount() const
{
    int count = 0;
    for (int id : m_members)
        if (id != -1)
            ++count;
    return count;
}

void Room::Broadcast(const void* packet, int exceptId)
{
    for (int id : m_members)
        if (id != -1 && id != exceptId)
            g_sessions[id].SendPacket(packet);
}

void Room::SendRoomInfo()
{
    S2C_RoomInfo info;
    FillRoomInfo(info);
    Broadcast(&info);
}

bool Room::SelectMap(int sessionId, int mapId)
{
    const char* reason = nullptr;
    if (m_state != RS_WAITING)                         reason = "not waiting";
    else if (!IsHost(sessionId))                       reason = "not host";
    else if (mapId < MAP_FOREST || mapId > MAP_ICE)    reason = "invalid map";

    if (reason) {
        if (NoisyLogOk(sessionId)) std::cout << "[room " << m_id << "] select map rejected (id " << sessionId << "): "
                  << reason << std::endl;
        return false;
    }
    if (mapId == m_mapId)
        return true;

    m_mapId = mapId;
    // 맵이 바뀌면 전원 레디 해제
    for (bool& ready : m_ready)
        ready = false;
    if (NoisyLogOk(sessionId)) std::cout << "[room " << m_id << "] map -> " << mapId << " (ready cleared)" << std::endl;
    return true;
}

bool Room::SetColor(int slot, int color)
{
    constexpr int kColorCount = 7;   // 0~6

    const char* reason = nullptr;
    if (m_state != RS_WAITING)                                          reason = "not waiting";
    else if (slot < 0 || slot >= MAX_ROOM_PLAYER || m_members[slot] == -1) reason = "invalid slot";
    else if (color < 0 || color >= kColorCount)                         reason = "invalid color";
    else {
        for (int i = 0; i < MAX_ROOM_PLAYER; ++i)
            if (i != slot && m_members[i] != -1 && m_color[i] == color) { reason = "color in use"; break; }
    }

    if (reason) {
        const int who = (slot >= 0 && slot < MAX_ROOM_PLAYER) ? m_members[slot] : -1;
        if (NoisyLogOk(who)) std::cout << "[room " << m_id << "] select color " << color << " rejected (slot " << slot
                  << "): " << reason << std::endl;
        return false;
    }
    m_color[slot] = static_cast<unsigned char>(color);
    return true;
}

void Room::SetReady(int slot, bool ready)
{
    if (slot < 0 || slot >= MAX_ROOM_PLAYER || m_members[slot] == -1)
        return;
    m_ready[slot] = ready;
}

bool Room::CanStart() const
{
    int count = 0;
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        if (m_members[i] == -1) continue;   // 빈 자리
        if (!m_ready[i]) return false;      // 레디 안 한 사람 있음 (방장 포함)
        ++count;
    }
    return count >= 2;                      // 혼자서는 시작 불가
}

// SESSION::OnStartGame에서 호출. 클라 화면에서도 막지만 서버가 한 번 더 확인한다.
bool Room::RequestStart(int sessionId)
{
    const char* reason = nullptr;
    if (m_state != RS_WAITING)      reason = "not waiting";
    else if (!IsHost(sessionId))    reason = "not host";
    else if (GetPlayerCount() < 2)  reason = "need 2+ players";
    else if (!CanStart())           reason = "not everyone is ready";

    if (reason) {
        if (NoisyLogOk(sessionId)) std::cout << "[room " << m_id << "] start rejected (id " << sessionId << "): "
                  << reason << std::endl;
        return false;
    }

    std::cout << "[room " << m_id << "] start approved by host " << sessionId
              << " (" << GetPlayerCount() << " players)" << std::endl;
    return StartGame();
}

// 순서 (계획서 3.5 / 2.5 순서도 ②):
// 1) GameWorld 판 준비 (원본 init_board_*, 네 모서리와 옆 칸은 비워 둠)
// 2) RS_PLAYING — 이때부터 이 방에는 입장 불가(ENTER_PLAYING), 로비 목록에도 "게임 중"
// 3) S2C_GameStart: 받는 사람마다 mySlot이 다르고, 받은 세션은 ST_INGAME (SendGameStart, 김동연)
// 4) S2C_MapInfo: 장애물·종류만 보내고 아이템 위치는 숨김 (BuildMapInfo, 민규동)
bool Room::StartGame()
{
    if (!m_world.InitBoard(static_cast<MAP_ID>(m_mapId))) {
        std::cout << "[room " << m_id << "] start failed: cannot build map " << m_mapId << std::endl;
        return false;
    }
    m_state = RS_PLAYING;
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i)
        m_inGame[i] = (m_members[i] != -1);   // 이번 판 참가자 (11/26)
    m_gameOverCheck = false;

    SendGameStart();

    // 11/29 게임 진행 준비: 능력치 기본값(사거리 1, 물풍선 2개, 속도 1.0), 피격 판정 상태, 시간 기준
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        m_stats[i] = ItemOwner{};
        m_stats[i].slot = i;
        m_hitPlayers[i] = HitPlayer{};
    }
    SyncHitPlayers();
    m_prevMs = 0;   // 첫 Update에서 시작 시각을 잡는다

    S2C_MapInfo map{};
    m_world.BuildMapInfo(map);
    Broadcast(&map);

    std::cout << "[room " << m_id << "] game started (map " << m_mapId << ")" << std::endl;
    g_roomManager.BroadcastRoomListToLobby();   // 로비 목록에 "게임 중"으로
    return true;
}

void Room::EndGame(int winnerSlot, unsigned char reason)
{
    if (m_state != RS_PLAYING) {
        std::cout << "[room " << m_id << "] end game ignored: not playing" << std::endl;
        return;
    }

    // 이긴 사람의 세션 ID (무승부·빈 자리면 -1)
    int winnerId = -1;
    if (winnerSlot >= 0 && winnerSlot < MAX_ROOM_PLAYER)
        winnerId = m_members[winnerSlot];

    // 1) 전적 기록 (11/30): 방에 남아 있는 이번 판 참가자 중 이긴 사람 1승, 나머지 1패 → 파일 저장
    //    무승부면 아무도 기록하지 않는다. 게임 중에 나간 사람은 Leave에서 이미 1패를 기록했다
    if (winnerId != -1) {
        for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
            if (m_members[i] == -1 || !m_inGame[i]) continue;
            const char* name = g_sessions[m_members[i]].GetName();
            g_recordDB.AddResult(name, i == winnerSlot);
            const RECORD r = g_recordDB.Get(name);
            std::cout << "[record] " << name << (i == winnerSlot ? " +1 win" : " +1 lose")
                      << " -> " << r.win << "W " << r.lose << "L" << std::endl;
        }
        g_recordDB.Save();
    }

    // 2) 결과 알림. win·lose는 받는 사람의 바뀐 전적이므로 사람마다 따로 채운다
    S2C_GameOver over{};
    over.size     = sizeof(over);
    over.type     = S2C_GAME_OVER;
    over.winnerId = winnerId;
    over.reason   = static_cast<OVER_REASON>(reason);
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        if (m_members[i] == -1) continue;
        SESSION& s = g_sessions[m_members[i]];
        const RECORD r = g_recordDB.Get(s.GetName());
        over.win  = r.win;
        over.lose = r.lose;
        s.SendPacket(&over);
        s.ReturnToRoom();          // ST_INGAME → ST_ROOM (방·자리는 그대로)
    }

    // 3) 방을 대기 상태로: 다시 시작하려면 전원 레디부터
    m_state = RS_WAITING;
    for (bool& ready : m_ready)
        ready = false;
    m_move.Clear();

    std::cout << "[room " << m_id << "] game over: "
              << (winnerId == -1 ? std::string("draw") : "winner id " + std::to_string(winnerId))
              << (reason == OVER_OTHERS_LEFT ? " (others left)" : "") << std::endl;

    SendRoomInfo();                             // 레디가 풀린 방 정보
    g_roomManager.BroadcastRoomListToLobby();   // 로비 목록에 다시 "대기 중"으로
}

// ---------------------------------------------------------------- 11/29 게임 진행 연결 (김형민)

void Room::Update(long long nowMs)
{
    if (m_state != RS_PLAYING) return;
    if (m_prevMs == 0) {           // 시작 직후 첫 호출: 기준 시각만 잡는다
        m_prevMs = nowMs;
        return;
    }
    long long elapsed = nowMs - m_prevMs;
    m_prevMs = nowMs;
    if (elapsed <= 0) return;
    if (elapsed > 250) elapsed = 250;   // 서버가 잠깐 멈췄다 돌아와도 한 번에 너무 많이 진행하지 않게

    SyncHitPlayers();
    m_world.Advance(*this, static_cast<std::uint64_t>(elapsed),
        [this] {   // 12ms마다: 이동 → 피격 판정용 위치 갱신 → 가장 가까운 칸의 아이템
            StepMovement([this](int fromRow, int fromCol, int row, int col) {
                return m_world.CanMoveTo(fromRow, fromCol, row, col);
            });
            SyncHitPlayers();
            PickUpItems();
        },
        m_hitPlayers,
        [this](const S2C_Hit& hit) { ApplyHit(hit); },    // 물풍선·기차 피격 → 스테이지 규칙
        [this](const ServerBomb& bomb) {                   // 12/8 숲: 사과나무를 맞힌 물풍선 주인에게 사과 1개
            const int slot = FindSlot(bomb.ownerId);
            if (slot == -1) return;                        // 물풍선 주인이 이미 나감
            m_stage.AddApples(slot, 1);                    // 탈락한 사람은 StageState가 무시한다
            ApplyStageChange();                            // 바뀌었으면 S2C_StageState
        });

    StepStageTimer(static_cast<int>(elapsed));   // 도시: 시간 감소 (다른 맵은 아무 일도 없음)
}

void Room::SyncHitPlayers()
{
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        HitPlayer& h = m_hitPlayers[i];
        const ServerPlayer& sp = m_move.Get(i);
        if (m_members[i] == -1 || sp.sessionId == -1) {   // 빈 자리 / 게임 중에 나감
            h.id = -1;
            h.alive = false;
            continue;
        }
        h.id = sp.sessionId;
        // 판정 칸은 몸 가운데에서 가장 가까운 칸 (12/5 실수 좌표 이동, 무적 틱은 GameWorld가 관리)
        h.row = sp.y;
        h.col = sp.x;
        h.alive = sp.alive && m_stage.IsAlive(i);
    }
}

void Room::PickUpItems()
{
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        if (m_hitPlayers[i].id < 0 || !m_hitPlayers[i].alive) continue;
        const ServerPlayer& sp = m_move.Get(i);
        ItemOwner& o = m_stats[i];
        o.slot  = i;
        o.row   = sp.y;    // 몸 가운데에서 가장 가까운 칸 (12/5)
        o.col   = sp.x;
        o.alive = true;
        o.apples = m_stage.Get(i).apple;
        const int timeBefore = o.timeLeftMs = m_stage.Get(i).timeLeftMs;

        if (!m_world.PickUpItem(*this, m_hitPlayers[i].id, o))   // 성공하면 S2C_ItemGet 방 전체
            continue;
        m_move.SetSpeed(i, o.speed);                              // 롤러
        if (o.timeLeftMs > timeBefore) {                          // 도시 시계: 시간은 StageState 한 곳에서
            m_stage.AddTime(i, o.timeLeftMs - timeBefore);
            ApplyStageChange();
        }
    }
}

void Room::ApplyHit(const S2C_Hit& hit)
{
    const int victim = FindSlot(hit.victimId);
    if (victim == -1) return;
    if (hit.cause == HIT_TRAIN) {
        OnPlayerTrainHit(victim);                     // 기차는 attackerId가 -1
    } else {
        OnPlayerHit(victim, FindSlot(hit.attackerId)); // 때린 사람이 이미 나갔으면 -1
    }
}

bool Room::PlaceBomb(int slot, const C2S_Attack& request)
{
    if (m_state != RS_PLAYING || slot < 0 || slot >= MAX_ROOM_PLAYER || m_members[slot] == -1)
        return false;
    SyncHitPlayers();
    BombOwner o = m_stats[slot];                      // 사거리·물풍선 개수
    o.slot   = slot;
    o.row    = m_hitPlayers[slot].row;                 // 몸 가운데에서 가장 가까운 칸 (12/5)
    o.col    = m_hitPlayers[slot].col;
    o.alive  = m_hitPlayers[slot].alive;
    o.apples = m_stage.Get(slot).apple;               // 숲: 들고 있는 사과만큼 개수가 줄어든다
    return m_world.OnAttack(*this, m_members[slot], request, o);
}

int Room::CheckWinner() const
{
    int alive = 0, last = -1;
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        if (m_members[i] == -1) continue;     // 게임 중에 나감
        if (!m_stage.IsAlive(i)) continue;    // 스테이지 규칙으로 탈락
        ++alive;
        last = i;
    }
    if (alive == 0) return -2;                // 마지막 사람들이 함께 탈락 → 무승부
    if (alive == 1) return last;
    return -1;
}

void Room::CheckGameOver()
{
    if (!m_gameOverCheck) return;
    m_gameOverCheck = false;
    if (m_state != RS_PLAYING) return;

    const int winner = CheckWinner();
    if (winner == -1) return;                 // 아직 2명 이상 생존

    // 이긴 사람 말고 이번 판 참가자가 모두 방을 나갔으면 OVER_OTHERS_LEFT
    // (방에 남아 있는 사람이 있다면 규칙으로 탈락한 것이므로 OVER_NORMAL)
    unsigned char reason = OVER_NORMAL;
    if (winner >= 0) {
        bool othersAllLeft = true;
        for (int i = 0; i < MAX_ROOM_PLAYER; ++i)
            if (i != winner && m_inGame[i] && m_members[i] != -1)
                othersAllLeft = false;
        if (othersAllLeft)
            reason = OVER_OTHERS_LEFT;
    }
    EndGame(winner, reason);
}

void Room::GetStartTile(int slot, int& x, int& y)
{
    static constexpr int kCorners[MAX_ROOM_PLAYER][2] = {
        { 0, 0 }, { MAP_TILES - 1, 0 }, { 0, MAP_TILES - 1 }, { MAP_TILES - 1, MAP_TILES - 1 },
    };
    const int i = (slot >= 0 && slot < MAX_ROOM_PLAYER) ? slot : 0;
    x = kCorners[i][0];
    y = kCorners[i][1];
}

void Room::SendGameStart()
{
    S2C_GameStart p{};
    p.size  = sizeof(p);
    p.type  = S2C_GAME_START;
    p.mapId = static_cast<MAP_ID>(m_mapId);

    m_move.Clear();
    m_stage.Init(m_mapId);
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        START_PLAYER& sp = p.players[i];
        if (m_members[i] == -1) {   // 빈 자리
            sp.id = -1;
            continue;
        }
        int x = 0, y = 0;
        GetStartTile(i, x, y);
        m_move.Spawn(i, m_members[i], x, y);
        m_stage.AddPlayer(i, m_members[i]);
        sp.id    = m_members[i];
        sp.x     = static_cast<unsigned char>(x);
        sp.y     = static_cast<unsigned char>(y);
        sp.color = m_color[i];
    }

    // mySlot만 바꿔서 보낸다
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        if (m_members[i] == -1) continue;
        p.mySlot = static_cast<unsigned char>(i);
        SESSION& s = g_sessions[m_members[i]];
        s.SendPacket(&p);
        s.EnterGame();
    }
    std::cout << "[room " << m_id << "] S2C_GameStart sent (map " << m_mapId << ", "
              << GetPlayerCount() << " players)" << std::endl;

    // 시작 상태도 보낸다
    SendStageState();
}

void Room::StepMovement(const std::function<bool(int, int, int, int)>& canWalk)
{
    if (m_state != RS_PLAYING) return;
    // 위치·방향이 바뀐 사람만 S2C_Move (12/5 실수 좌표)
    m_move.StepFrom(canWalk, [this](const S2C_Move& m) { Broadcast(&m); });

    // 사과상자 옆이면 사과를 넣는다
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        const ServerPlayer& sp = m_move.Get(i);
        if (sp.sessionId == -1) continue;
        m_stage.DepositApples(i, sp.x, sp.y);
    }
    if (m_stage.IsChanged())
        SendStageState();
}

void Room::OnPlayerHit(int victimSlot, int attackerSlot)
{
    if (m_state != RS_PLAYING) return;
    if (victimSlot < 0 || victimSlot >= MAX_ROOM_PLAYER) return;

    m_stage.OnHit(victimSlot, attackerSlot);
    ApplyStageChange();
}

void Room::OnPlayerTrainHit(int victimSlot)
{
    if (m_state != RS_PLAYING) return;
    if (victimSlot < 0 || victimSlot >= MAX_ROOM_PLAYER) return;

    m_stage.OnTrainHit(victimSlot);
    ApplyStageChange();
}

void Room::StepStageTimer(int elapsedMs)
{
    if (m_state != RS_PLAYING) return;

    m_stage.StepTimer(elapsedMs);
    ApplyStageChange();
}

void Room::ApplyStageChange()
{
    if (!m_stage.IsChanged()) return;

    // 탈락한 사람은 서버 이동도 멈춘다
    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        if (m_stage.Get(i).sessionId == -1) continue;
        if (!m_stage.IsAlive(i)) m_move.Eliminate(i);
    }
    SendStageState();
    RequestGameOverCheck();   // 11/26 규칙으로 탈락했을 수 있으니 이번 루프 끝에 승자 판정 (김형민)
}

void Room::SendStageState()
{
    S2C_StageState s;
    m_stage.Fill(s);
    Broadcast(&s);
    m_stage.ClearChanged();
}

void Room::FillRoomInfo(S2C_RoomInfo& out) const
{
    out = {};
    out.size     = sizeof(out);
    out.type     = S2C_ROOM_INFO;
    out.roomId   = static_cast<unsigned char>(m_id);
    out.mapId    = static_cast<MAP_ID>(m_mapId);
    out.hostSlot = static_cast<unsigned char>(m_hostSlot);   // 빈 방이면 0xFF (보낼 일은 없음)

    for (int i = 0; i < MAX_ROOM_PLAYER; ++i) {
        ROOM_PLAYER& p = out.players[i];
        if (m_members[i] == -1) {        // 빈 자리: exist = false, id = -1
            p.id = -1;
            continue;
        }
        p.exist = true;
        p.id    = m_members[i];
        p.color = m_color[i];
        p.ready = m_ready[i];
        memcpy(p.name, g_sessions[m_members[i]].GetName(), MAX_NAME_LEN);
    }
}

// ---------------------------------------------------------------- RoomManager

RoomManager::RoomManager()
{
    for (int i = 0; i < MAX_ROOM; ++i)
        m_rooms[i].Init(i + 1);          // 방 번호는 1~8
}

bool RoomManager::JoinRoom(int sessionId, int roomId, int& outSlot, unsigned char& failReason)
{
    failReason = ENTER_OK;
    if (!IsValidRoomId(roomId))
        return false;
    if (int current = FindRoomOf(sessionId); current != -1 && current != roomId)
        return false;                    // 다른 방에 있으면 먼저 나와야 한다
    return Get(roomId).Enter(sessionId, outSlot, failReason);
}

void RoomManager::LeaveRoom(int sessionId)
{
    if (int roomId = FindRoomOf(sessionId); roomId != -1)
        Get(roomId).Leave(sessionId);
}

int RoomManager::FindRoomOf(int sessionId) const
{
    for (const Room& r : m_rooms)
        if (r.FindSlot(sessionId) != -1)
            return r.GetId();
    return -1;
}

bool RoomManager::CheckConsistency() const
{
    bool ok = true;
    auto fail = [&ok](int roomId, const char* what, int id) {
        std::cout << "[check] room " << roomId << ": " << what << " (id " << id << ")" << std::endl;
        ok = false;
    };

    bool inRoom[MAX_USER]{};
    for (const Room& r : m_rooms) {
        const int count = r.GetPlayerCount();
        if ((count == 0) != (r.GetState() == RS_EMPTY))
            fail(r.GetId(), "state does not match player count", count);
        if (count == 0 && r.GetHostSlot() != -1)
            fail(r.GetId(), "empty room still has a host slot", r.GetHostSlot());
        if (count > 0 && (r.GetHostSlot() < 0 || r.GetHostSlot() >= MAX_ROOM_PLAYER
                          || r.GetMember(r.GetHostSlot()) == -1))
            fail(r.GetId(), "host slot is empty", r.GetHostSlot());

        for (int slot = 0; slot < MAX_ROOM_PLAYER; ++slot) {
            const int id = r.GetMember(slot);
            if (id == -1) continue;
            if (id < 0 || id >= MAX_USER) { fail(r.GetId(), "bad session id in a slot", id); continue; }
            if (inRoom[id]) fail(r.GetId(), "session is in two places", id);
            inRoom[id] = true;

            const SESSION& s = g_sessions[id];
            if (s.GetState() != ST_ROOM && s.GetState() != ST_INGAME)
                fail(r.GetId(), "member session is not in a room state (left or disconnected?)", id);
            else if (s.GetRoomId() != r.GetId() || s.GetSlot() != slot)
                fail(r.GetId(), "member session points to another room/slot", id);
            else if ((s.GetState() == ST_INGAME) != (r.GetState() == RS_PLAYING))
                fail(r.GetId(), "member game state does not match room state", id);
        }
    }

    for (int id = 0; id < MAX_USER; ++id) {
        const SESSION& s = g_sessions[id];
        const bool roomState = s.GetState() == ST_ROOM || s.GetState() == ST_INGAME;
        if (roomState && !inRoom[id])
            fail(s.GetRoomId(), "session thinks it is in a room but no room has it", id);
        if (!roomState && s.GetRoomId() != -1)
            fail(s.GetRoomId(), "session outside rooms still has a room id", id);
    }
    return ok;
}

void RoomManager::BroadcastRoomListToLobby()
{
    m_roomListDirty = true;
}

void RoomManager::Update(long long nowMs)
{
    for (Room& r : m_rooms) {
        // 12/3 한 방의 게임 진행에서 예외가 나도 서버와 다른 방은 계속 돈다.
        // 그 판은 더 진행할 수 없으므로 무승부로 끝내고 참가자를 대기방으로 돌려보낸다
        try {
            r.Update(nowMs);   // 게임 중이 아니면 Room::Update가 바로 돌아간다
        } catch (const std::exception& e) {
            std::cout << "[error] room " << r.GetId() << " game update failed: " << e.what()
                      << " -> game ended as a draw" << std::endl;
            try { r.EndGame(-2, OVER_NORMAL); } catch (...) {}
        }
    }
}

void RoomManager::CheckGameOvers()
{
    for (Room& r : m_rooms)
        r.CheckGameOver();
}

void RoomManager::FlushRoomList()
{
    if (!m_roomListDirty)
        return;
    m_roomListDirty = false;

    S2C_RoomList list;
    FillRoomList(list);
    for (SESSION& s : g_sessions)
        if (s.GetState() == ST_LOBBY)   // 방·게임 중이거나 끊긴 세션은 받지 않는다
            s.SendPacket(&list);
}

void RoomManager::FillRoomList(S2C_RoomList& out) const
{
    out = {};
    out.size = sizeof(out);
    out.type = S2C_ROOM_LIST;

    for (int i = 0; i < MAX_ROOM; ++i) {
        const Room&   r = m_rooms[i];
        ROOM_SUMMARY& s = out.rooms[i];

        s.roomId      = static_cast<unsigned char>(r.GetId());
        s.mapId       = static_cast<MAP_ID>(r.GetMapId());
        s.playerCount = static_cast<unsigned char>(r.GetPlayerCount());
        s.state       = r.GetState() == RS_EMPTY   ? ROOM_EMPTY
                      : r.GetState() == RS_WAITING ? ROOM_WAITING
                                                   : ROOM_PLAYING;

        if (r.GetHostSlot() != -1) {
            int hostId = r.GetMember(r.GetHostSlot());
            memcpy(s.hostName, g_sessions[hostId].GetName(), MAX_NAME_LEN);
        }
    }
}
