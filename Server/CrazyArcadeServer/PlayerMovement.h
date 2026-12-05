#pragma once
#include <functional>
#include "protocol.h"

// 서버 쪽 플레이어 이동
// 12/5 (김형민) 칸 단위 이동 → 실수 좌표 이동 (실제 크레이지 아케이드처럼 누르는 동안만 움직이고 떼면 그 자리에 선다)
//   - 몸은 한 칸 크기의 네모. 앞쪽 칸이 막혀 있으면 그 앞에서 멈춘다
//   - 칸 사이에 0.3칸 이내로 걸쳐 있으면 열린 칸 쪽으로 미끄러진다 (모서리 보정)
//     → 클라 오프라인 이동(Player::Move/Slide, 김동연)과 같은 규칙과 값
//   - 속도는 예전과 같다: 12ms마다 speed/8칸 (속도 1.0 = 96ms에 한 칸)
//   - 물풍선·피격·아이템·사과상자 판정은 몸 가운데에서 가장 가까운 칸 (x, y)

struct ServerPlayer {
    int   sessionId = -1;            // -1 = 빈 자리
    int   x = 0, y = 0;              // 몸 가운데에서 가장 가까운 칸 (x = 열, y = 행)
    float px = 0, py = 0;            // 실제 위치 (칸 단위, 정수 = 칸 가운데)
    float speed = 1.0f;              // 1.0 ~ 1.5 (아이템)
    unsigned char dir = IN_DOWN;     // 바라보는 방향
    unsigned char inputDir = IN_NONE;   // 클라가 누르고 있는 방향
    bool  alive = false;
};

class PlayerMovement {
public:
    void Clear();
    // 게임 시작할 때 자리마다 부른다
    void Spawn(int slot, int sessionId, int x, int y);

    // 누르고 있는 방향, IN_NONE이면 뗌
    void SetInput(int slot, unsigned char dir);
    // 탈락하면 그 자리에서 멈춘다
    void Eliminate(int slot);

    // 12ms마다 부른다. canWalk(row, col): 그 칸에 들어갈 수 있는지
    void Step(const std::function<bool(int, int)>& canWalk,
              const std::function<void(const S2C_Move&)>& onMove);

    // Step과 같고 canWalk가 출발 칸도 받는다 (fromRow, fromCol, toRow, toCol) — GameWorld::CanMoveTo용.
    // 출발 칸 = 지금 몸이 걸쳐 있는 칸 중 들어가려는 칸 바로 옆 칸
    // 위치나 방향이 바뀐 사람만 S2C_Move (멈추면 마지막 위치를 한 번 더 보내지 않아도 이미 보낸 것이 마지막 위치)
    void StepFrom(const std::function<bool(int, int, int, int)>& canWalk,
                  const std::function<void(const S2C_Move&)>& onMove);

    // 11/29 (김형민): 롤러 아이템으로 바뀐 속도 (1.0~1.5)
    void SetSpeed(int slot, float speed);

    const ServerPlayer& Get(int slot) const { return m_players[slot]; }

private:
    void MakeMovePacket(int slot, S2C_Move& out) const;
    // dir 쪽으로 distance만큼. 막혔으면 그 앞에서 멈추고 모서리 보정
    static void MoveOne(ServerPlayer& p, unsigned char dir, float distance,
                        const std::function<bool(int, int, int, int)>& canWalk);

    ServerPlayer m_players[MAX_ROOM_PLAYER];
};
