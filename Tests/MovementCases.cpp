// 서버 이동과 클라 보간이 같은 칸에 도착하는지 확인
// 빌드:
//   cl /nologo /utf-8 /EHsc /std:c++17 /I Common Tests\MovementCases.cpp Server\CrazyArcadeServer\PlayerMovement.cpp Server\GameWorld.cpp
//   MovementCases.exe
#include "../Server/CrazyArcadeServer/PlayerMovement.h"
#include "../Server/GameWorld.h"
#include "../Client/CrazyArcade/NetInterp.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <deque>

static int failed = 0;
static void check(const char* id, bool passed)
{
    printf("%s %s\n", id, passed ? "PASS" : "FAIL");
    if (!passed) failed++;
}

// 테스트용 맵: blocked[row][col] = true면 못 감
static bool blocked[MAP_TILES][MAP_TILES];
static bool CanWalk(int row, int col)
{
    if (row < 0 || row >= MAP_TILES || col < 0 || col >= MAP_TILES) return false;
    return !blocked[row][col];
}
static void ClearMap()
{
    for (int r = 0; r < MAP_TILES; r++)
        for (int c = 0; c < MAP_TILES; c++)
            blocked[r][c] = false;
}

// 클라 보간: Player가 쓰는 NetInterp 그대로 (12/3)
struct ClientPlayer {
    float px = 0, py = 0;
    NetInterp net;
    void SetNetMove(const S2C_Move& m) { net.SetMove(px, py, m.x, m.y, m.destX, m.destY, m.speed); }
    void Update(float dt) { net.Update(px, py, dt); }
};

// 12/2까지의 보간 (받을 때마다 출발 칸으로 옮김). 지연 테스트에서 비교용
struct OldSnapClient {
    float px = 0, py = 0, destX = 0, destY = 0, speed = 1.0f;
    void SetNetMove(const S2C_Move& m)
    {
        px = m.x; py = m.y;
        destX = m.destX; destY = m.destY;
        speed = m.speed;
    }
    static float Toward(float cur, float target, float step)
    {
        if (cur < target) return (cur + step > target) ? target : cur + step;
        return (cur - step < target) ? target : cur - step;
    }
    void Update(float dt)
    {
        float step = speed * (1000.0f / 96.0f) * dt;
        px = Toward(px, destX, step);
        py = Toward(py, destY, step);
    }
};

// 지연 시뮬레이션 결과
struct LagResult {
    int   finalX = 0, finalY = 0;     // 서버 최종 칸
    float clientX = 0, clientY = 0;   // 클라 최종 위치
    float maxJump = 0;                // 한 프레임(16ms)에 움직인 최대 거리
    float maxBehind = 0;              // 서버보다 뒤처진 최대 거리
    int   stallFrames = 0;            // 서버는 움직이는데 클라가 멈춰 있던 프레임 수
};

// 서버 12ms / 클라 16ms. 패킷은 delayMs(보낸 시각) 뒤에 도착하되 TCP처럼 순서는 유지
// 입력: 오른쪽 → 아래 → 왼쪽 → 뗌
template<class Client, class DelayFn>
static LagResult RunWithLag(DelayFn delayMs)
{
    ClearMap();
    PlayerMovement mv;
    mv.Spawn(0, 7, 0, 0);
    Client cl;
    struct InFlight { int arrive; S2C_Move m; };
    std::deque<InFlight> wire;
    int lastArrive = 0, serverMs = 0;
    auto onMove = [&](const S2C_Move& m) {
        int arrive = serverMs + delayMs(serverMs);
        if (arrive < lastArrive) arrive = lastArrive;   // 순서 유지
        lastArrive = arrive;
        wire.push_back({ arrive, m });
    };

    LagResult r;
    float prevX = 0, prevY = 0;
    for (int clientMs = 0; clientMs <= 3000; clientMs += 16) {
        unsigned char dir = IN_NONE;
        if (clientMs < 600) dir = IN_RIGHT;
        else if (clientMs < 1000) dir = IN_DOWN;
        else if (clientMs < 1500) dir = IN_LEFT;
        mv.SetInput(0, dir);
        float serverBefore = mv.Get(0).px + mv.Get(0).py;
        while (serverMs + 12 <= clientMs) {
            mv.Step(CanWalk, onMove);
            serverMs += 12;
        }
        bool serverMoving = (mv.Get(0).px + mv.Get(0).py) != serverBefore;
        while (!wire.empty() && wire.front().arrive <= clientMs) {
            cl.SetNetMove(wire.front().m);
            wire.pop_front();
        }
        cl.Update(0.016f);

        float jump = std::fabs(cl.px - prevX) + std::fabs(cl.py - prevY);
        if (jump > r.maxJump) r.maxJump = jump;
        if (serverMoving && clientMs > 400 && clientMs < 1500 && jump == 0.0f) ++r.stallFrames;
        float behind = std::fabs(cl.px - mv.Get(0).px) + std::fabs(cl.py - mv.Get(0).py);
        if (behind > r.maxBehind) r.maxBehind = behind;
        prevX = cl.px; prevY = cl.py;
    }
    r.finalX = mv.Get(0).x; r.finalY = mv.Get(0).y;
    r.clientX = cl.px; r.clientY = cl.py;
    return r;
}

// 들쭉날쭉한 지연 (30~150ms, 같은 씨앗이면 같은 값)
struct Jitter {
    unsigned seed;
    int lo, hi;
    int operator()(int) { seed = seed * 1103515245u + 12345u; return lo + static_cast<int>((seed >> 16) % (hi - lo + 1)); }
};

int main()
{
    std::vector<S2C_Move> sent;
    auto onMove = [&](const S2C_Move& m) { sent.push_back(m); };

    // MOVE-01 가만히 있으면 아무것도 안 보냄
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        sent.clear();
        for (int i = 0; i < 20; i++) mv.Step(CanWalk, onMove);
        check("MOVE-01", sent.empty() && mv.Get(0).x == 0 && mv.Get(0).y == 0);
    }

    // MOVE-02 오른쪽을 누르면 첫 스텝에 S2C_Move 하나 (0,0 → 1,0)
    // MOVE-03 속도 1.0이면 8스텝(96ms)에 한 칸 도착
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_RIGHT);
        sent.clear();
        mv.Step(CanWalk, onMove);
        bool ok = sent.size() == 1 && sent[0].type == S2C_MOVE && sent[0].size == sizeof(S2C_Move)
            && sent[0].id == 7 && sent[0].x == 0 && sent[0].y == 0
            && sent[0].destX == 1 && sent[0].destY == 0 && sent[0].dir == IN_RIGHT;
        check("MOVE-02", ok);

        for (int i = 0; i < 6; i++) mv.Step(CanWalk, onMove);
        bool notYet = mv.Get(0).x == 0;          // 7스텝째는 아직
        mv.Step(CanWalk, onMove);
        check("MOVE-03", notYet && mv.Get(0).x == 1 && sent.size() == 1);
    }

    // MOVE-04 계속 누르고 있으면 칸마다 한 번씩만 보냄 (5칸 = 5개)
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_RIGHT);
        sent.clear();
        for (int i = 0; i < 40; i++) mv.Step(CanWalk, onMove);   // 40스텝 = 5칸
        bool ok = sent.size() == 5 && mv.Get(0).x == 5;
        for (size_t k = 0; k < sent.size(); k++)
            ok = ok && sent[k].x == (int)k && sent[k].destX == (int)k + 1;
        check("MOVE-04", ok);
    }

    // MOVE-05 칸 중간에 손을 떼도 그 칸까지는 가고 멈춤
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_DOWN);
        sent.clear();
        for (int i = 0; i < 3; i++) mv.Step(CanWalk, onMove);
        mv.SetInput(0, IN_NONE);
        for (int i = 0; i < 20; i++) mv.Step(CanWalk, onMove);
        check("MOVE-05", mv.Get(0).y == 1 && mv.Get(0).x == 0 && sent.size() == 1);
    }

    // MOVE-06 벽 쪽으로 누르면 못 가고, 방향만 바뀐 걸 한 번만 알림
    {
        ClearMap();
        blocked[0][1] = true;               // (0,0) 오른쪽이 막힘
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);               // 처음 방향은 아래
        mv.SetInput(0, IN_RIGHT);
        sent.clear();
        for (int i = 0; i < 20; i++) mv.Step(CanWalk, onMove);
        bool ok = mv.Get(0).x == 0 && sent.size() == 1
            && sent[0].destX == 0 && sent[0].destY == 0 && sent[0].dir == IN_RIGHT;
        check("MOVE-06", ok);
    }

    // MOVE-07 맵 밖으로는 못 나감 (왼쪽 위 모서리에서 위·왼쪽)
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_UP);
        for (int i = 0; i < 20; i++) mv.Step(CanWalk, onMove);
        mv.SetInput(0, IN_LEFT);
        for (int i = 0; i < 20; i++) mv.Step(CanWalk, onMove);
        check("MOVE-07", mv.Get(0).x == 0 && mv.Get(0).y == 0);
    }

    // MOVE-08 이상한 방향 값·빈 자리 입력은 무시
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, 9);
        mv.SetInput(2, IN_RIGHT);            // 아무도 없는 자리
        sent.clear();
        for (int i = 0; i < 20; i++) mv.Step(CanWalk, onMove);
        check("MOVE-08", sent.empty() && mv.Get(0).inputDir == IN_NONE && mv.Get(2).sessionId == -1);
    }

    // MOVE-09 숲 맵에서 오른쪽으로 계속 가도 장애물 칸에는 안 들어감
    {
        GameWorld world;
        world.InitBoard(MAP_FOREST);
        auto canWalk = [&](int row, int col) { return world.IsWalkable(row, col); };
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_RIGHT);
        bool ok = true;
        for (int i = 0; i < 400; i++) {
            mv.Step(canWalk, onMove);
            ok = ok && world.IsWalkable(mv.Get(0).y, mv.Get(0).x)
                    && world.IsWalkable(mv.Get(0).destY, mv.Get(0).destX);
        }
        check("MOVE-09", ok);
    }

    // SYNC-01 서버 12ms 스텝 / 클라 16ms 프레임으로 돌려도 클라가 서버와 같은 칸에 도착
    // SYNC-02 움직이는 동안 클라와 서버 위치 차이는 한 칸 미만
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        ClientPlayer cl;
        sent.clear();

        int serverMs = 0;
        bool closeEnough = true;
        for (int clientMs = 0; clientMs <= 1500; clientMs += 16) {
            // 입력: 0~280ms 오른쪽, 300~480ms 아래, 그 뒤 뗌
            unsigned char dir = IN_NONE;
            if (clientMs < 280) dir = IN_RIGHT;
            else if (clientMs >= 300 && clientMs < 480) dir = IN_DOWN;
            mv.SetInput(0, dir);

            while (serverMs + 12 <= clientMs) {        // 서버는 12ms마다
                mv.Step(CanWalk, onMove);
                serverMs += 12;
            }
            for (const S2C_Move& m : sent) cl.SetNetMove(m);   // 클라가 받음 (같은 프레임에 반영)
            sent.clear();
            cl.Update(0.016f);

            float dx = std::fabs(cl.px - mv.Get(0).px), dy = std::fabs(cl.py - mv.Get(0).py);
            closeEnough = closeEnough && dx < 1.0f && dy < 1.0f;
        }
        const ServerPlayer& s = mv.Get(0);
        printf("  server tile (%d,%d)  client (%.2f,%.2f)\n", s.x, s.y, cl.px, cl.py);
        check("SYNC-01", s.x == s.destX && s.y == s.destY && cl.px == (float)s.x && cl.py == (float)s.y);
        check("SYNC-02", closeEnough);
    }

    // ---- 12/3 이동 지연 테스트·보간 보정 ----
    // 한 프레임 정상 이동 = 1.0 × 10.42칸/초 × 0.016초 = 0.167칸, 따라잡기 1.3배면 0.217칸
    {
        // LAG-01 고정 100ms 지연: 같은 칸에 도착, 튐 없음
        LagResult r = RunWithLag<ClientPlayer>([](int) { return 100; });
        printf("  LAG-01 100ms: final (%d,%d) client (%.2f,%.2f) maxJump %.3f maxBehind %.2f\n",
               r.finalX, r.finalY, r.clientX, r.clientY, r.maxJump, r.maxBehind);
        check("LAG-01", r.clientX == (float)r.finalX && r.clientY == (float)r.finalY && r.maxJump < 0.23f);

        // LAG-02 30~150ms 들쭉날쭉: 예전 방식은 튀고, 지금은 한 프레임 0.23칸 미만으로 부드럽게
        LagResult oldR = RunWithLag<OldSnapClient>(Jitter{ 7, 30, 150 });
        LagResult newR = RunWithLag<ClientPlayer>(Jitter{ 7, 30, 150 });
        printf("  LAG-02 jitter: old maxJump %.3f stall %d / new maxJump %.3f stall %d maxBehind %.2f\n",
               oldR.maxJump, oldR.stallFrames, newR.maxJump, newR.stallFrames, newR.maxBehind);
        check("LAG-02", newR.clientX == (float)newR.finalX && newR.clientY == (float)newR.finalY
                        && newR.maxJump < 0.23f && newR.maxJump < oldR.maxJump);

        // LAG-03 들쭉날쭉해도 뒤처짐은 (최대 지연 150ms만큼 + 한 칸) 안쪽
        check("LAG-03", newR.maxBehind < 150.0f / 96.0f + 1.0f);

        // LAG-04 따라잡기: 멈춰 있는 프레임이 예전보다 많지 않음
        check("LAG-04", newR.stallFrames <= oldR.stallFrames);

        // LAG-05 1초 끊겼다 몰려옴: 너무 멀어지면 출발 칸으로 옮기고 결국 같은 칸
        LagResult spike = RunWithLag<ClientPlayer>([](int sentMs) { return (sentMs > 300 && sentMs < 1300) ? 1000 : 50; });
        printf("  LAG-05 spike: final (%d,%d) client (%.2f,%.2f) maxJump %.3f\n",
               spike.finalX, spike.finalY, spike.clientX, spike.clientY, spike.maxJump);
        check("LAG-05", spike.clientX == (float)spike.finalX && spike.clientY == (float)spike.finalY);
    }
    {
        // LAG-06 모서리: 오른쪽으로 가던 중(2.6, 0)에 "3,0 → 3,1" 이 오면 (3,0)을 지나 아래로 (대각선 없음)
        NetInterp n;
        float px = 2.6f, py = 0.0f;
        n.Reset(px, py);
        n.SetMove(px, py, 3, 0, 3, 1, 1.0f);
        bool noDiagonal = true;
        for (int i = 0; i < 20; ++i) {
            n.Update(px, py, 0.016f);
            if (px < 3.0f && py > 0.0f) noDiagonal = false;
        }
        check("LAG-06", noDiagonal && px == 3.0f && py == 1.0f);
    }

    printf("failed: %d\n", failed);
    return failed;
}
