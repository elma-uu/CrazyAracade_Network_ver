#include "PlayerMovement.h"
#include <cmath>

namespace {
    // 12ms마다 speed/8칸 (예전 칸 단위 이동과 같은 빠르기)
    const float MOVE_PER_STEP = 1.0f / 8.0f;

    // 12/5 실수 좌표 이동 (클라 Player.cpp의 오프라인 이동과 같은 값)
    const float kEdgeEps    = 0.0001f;
    // 12/5 (김동연) 0.3 → 0.7: 열린 길에 몸이 0.3칸 이상 걸쳐 있으면 그 길로 밀어 넣는다
    //   (0.3이면 골목 앞에서 조금만 일찍 눌러도 그 자리에 멈춰서 키가 씹힌 것처럼 느껴졌다)
    const float kSlideRange = 0.7f;
    const float kSlideSpeed = 1.0f;   // 미끄러지는 빠르기 (걷는 속도에 곱함)

    // 위치 p(칸 가운데 = 정수)의 몸(한 칸 크기)이 걸치는 첫 칸·마지막 칸
    int FirstTile(float p) { return static_cast<int>(std::floor(p + kEdgeEps)); }
    int LastTile(float p)  { return static_cast<int>(std::floor(p + 1.0f - kEdgeEps)); }
    // 몸 가운데에서 가장 가까운 칸
    int Nearest(float p)   { return static_cast<int>(std::floor(p + 0.5f)); }

    float MoveToward(float cur, float target, float step)
    {
        if (cur < target) return (cur + step > target) ? target : cur + step;
        return (cur - step < target) ? target : cur - step;
    }

    // 옆 축 위치 side에서 몸이 걸친 두 줄(floor, floor+1) 중 미끄러져 들어갈 줄. 없으면 kNoLane
    constexpr int kNoLane = -1000;
    template <class Open>
    int SlideLane(float side, float range, Open laneOpen)
    {
        const int   lo = static_cast<int>(std::floor(side));
        const float toLo = side - lo, toHi = (lo + 1) - side;
        if (toLo == 0.0f) return kNoLane;   // 칸에 딱 맞게 서 있으면 보정할 것이 없다
        const int first  = (toLo <= toHi) ? lo : lo + 1;   // 가까운 줄부터
        const int second = (toLo <= toHi) ? lo + 1 : lo;
        if (std::fabs(side - first) <= range && laneOpen(first)) return first;
        if (std::fabs(side - second) <= range && laneOpen(second)) return second;
        return kNoLane;
    }
}

void PlayerMovement::Clear()
{
    for (int i = 0; i < MAX_ROOM_PLAYER; i++)
        m_players[i] = ServerPlayer();
}

void PlayerMovement::Spawn(int slot, int sessionId, int x, int y)
{
    if (slot < 0 || slot >= MAX_ROOM_PLAYER) return;

    ServerPlayer& p = m_players[slot];
    p = ServerPlayer();
    p.sessionId = sessionId;
    p.x = x;
    p.y = y;
    p.px = (float)x;
    p.py = (float)y;
    p.alive = true;
}

void PlayerMovement::SetInput(int slot, unsigned char dir)
{
    if (slot < 0 || slot >= MAX_ROOM_PLAYER) return;
    if (dir > IN_RIGHT) return;   // 이상한 값은 무시
    if (m_players[slot].sessionId == -1) return;

    m_players[slot].inputDir = dir;
}

void PlayerMovement::Eliminate(int slot)
{
    if (slot < 0 || slot >= MAX_ROOM_PLAYER) return;

    ServerPlayer& p = m_players[slot];
    p.alive = false;
    p.inputDir = IN_NONE;
}

void PlayerMovement::MakeMovePacket(int slot, S2C_Move& out) const
{
    const ServerPlayer& p = m_players[slot];
    out = S2C_Move();
    out.size = sizeof(out);
    out.type = S2C_MOVE;
    out.id = p.sessionId;
    out.x = p.px;
    out.y = p.py;
    out.dir = p.dir;
    out.speed = p.speed;
}

void PlayerMovement::Step(const std::function<bool(int, int)>& canWalk,
                          const std::function<void(const S2C_Move&)>& onMove)
{
    StepFrom([&canWalk](int, int, int toRow, int toCol) { return canWalk(toRow, toCol); }, onMove);
}

void PlayerMovement::SetSpeed(int slot, float speed)
{
    if (slot < 0 || slot >= MAX_ROOM_PLAYER) return;
    m_players[slot].speed = speed < 1.0f ? 1.0f : (speed > 1.5f ? 1.5f : speed);
}

// 클라 Player::Move·Slide(김동연)를 서버로 옮긴 것. main = 가는 방향 축, side = 옆 축
void PlayerMovement::MoveOne(ServerPlayer& p, unsigned char dir, float distance,
                             const std::function<bool(int, int, int, int)>& canWalk)
{
    const bool horizontal = (dir == IN_LEFT || dir == IN_RIGHT);
    const int  sign = (dir == IN_RIGHT || dir == IN_DOWN) ? 1 : -1;
    float& main = horizontal ? p.px : p.py;
    float& side = horizontal ? p.py : p.px;

    // 칸 (main 축 m, side 축 s)에 from(main 축)에서 들어갈 수 있는지
    auto open = [&](int from, int m, int s) {
        return horizontal ? canWalk(s, from, s, m) : canWalk(from, s, m, s);
    };

    const int mainLo = FirstTile(main), mainHi = LastTile(main);
    const int sideLo = FirstTile(side), sideHi = LastTile(side);
    const int ahead = (sign > 0) ? mainHi + 1 : mainLo - 1;   // 몸 바로 앞 칸
    const int from  = (sign > 0) ? mainHi : mainLo;

    bool aheadOpen = true;
    for (int s = sideLo; s <= sideHi && aheadOpen; ++s)
        aheadOpen = open(from, ahead, s);

    float target = main + sign * distance;
    if (!aheadOpen) {
        // 앞 칸에 닿는 곳까지만 (이미 그 너머면 뒤로 밀지 않는다)
        const float limit = (sign > 0) ? ahead - 1.0f : ahead + 1.0f;
        if (sign > 0 && target > limit) target = (limit > main) ? limit : main;
        if (sign < 0 && target < limit) target = (limit < main) ? limit : main;

        // 모서리 보정: 몸이 걸친 두 줄 중 앞이 열린 줄이 kSlideRange 안에 있으면 그쪽으로 미끄러진다
        //   (둘 다 열려 있으면 가까운 쪽)
        const int lane = SlideLane(side, kSlideRange, [&](int s) { return open(from, ahead, s); });
        if (lane != kNoLane)
            side = MoveToward(side, static_cast<float>(lane), distance * kSlideSpeed);
    }
    main = target;
}

void PlayerMovement::StepFrom(const std::function<bool(int, int, int, int)>& canWalk,
                              const std::function<void(const S2C_Move&)>& onMove)
{
    for (int i = 0; i < MAX_ROOM_PLAYER; i++) {
        ServerPlayer& p = m_players[i];
        if (p.sessionId == -1 || !p.alive) continue;
        if (p.inputDir == IN_NONE) continue;   // 떼면 그 자리에 선다

        const bool  turned = (p.dir != p.inputDir);
        const float beforeX = p.px, beforeY = p.py;
        p.dir = p.inputDir;
        MoveOne(p, p.dir, p.speed * MOVE_PER_STEP, canWalk);

        p.x = Nearest(p.px);
        p.y = Nearest(p.py);

        // 위치나 방향이 바뀌었을 때만 (막힌 쪽을 누르면 방향만 바뀐 것을 한 번)
        if (turned || p.px != beforeX || p.py != beforeY) {
            S2C_Move m;
            MakeMovePacket(i, m);
            onMove(m);
        }
    }
}
