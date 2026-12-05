// 서버 이동과 클라 보간이 같은 곳에 도착하는지 확인
// 12/5 (김형민) 칸 단위 이동 → 실수 좌표 이동으로 바꾸면서 다시 씀 (원래 11/22·12/3 김동연)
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
static void Steps(PlayerMovement& mv, int n, const std::function<void(const S2C_Move&)>& onMove)
{
    for (int i = 0; i < n; i++) mv.Step(CanWalk, onMove);
}
// 몸(한 칸 크기)이 걸친 칸이 모두 갈 수 있는 칸인지
template<class Walk>
static bool BodyInOpenTiles(const ServerPlayer& p, Walk walk)
{
    const float e = 0.0001f;
    for (int r = (int)std::floor(p.py + e); r <= (int)std::floor(p.py + 1 - e); r++)
        for (int c = (int)std::floor(p.px + e); c <= (int)std::floor(p.px + 1 - e); c++)
            if (!walk(r, c)) return false;
    return true;
}

// 클라 보간: Player가 쓰는 NetInterp 그대로
struct ClientPlayer {
    float px = 0, py = 0;
    NetInterp net;
    void SetNetMove(const S2C_Move& m) { net.SetMove(px, py, m.x, m.y, m.speed); }
    void Update(float dt) { net.Update(px, py, dt); }
};

// 비교용: 받은 위치로 바로 옮기기 (보간 없음)
struct SnapClient {
    float px = 0, py = 0;
    void SetNetMove(const S2C_Move& m) { px = m.x; py = m.y; }
    void Update(float) {}
};

// 지연 시뮬레이션 결과
struct LagResult {
    float finalX = 0, finalY = 0;     // 서버 최종 위치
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
    r.finalX = mv.Get(0).px; r.finalY = mv.Get(0).py;
    r.clientX = cl.px; r.clientY = cl.py;
    return r;
}

// 들쭉날쭉한 지연 (같은 씨앗이면 같은 값)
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
        Steps(mv, 20, onMove);
        check("MOVE-01", sent.empty() && mv.Get(0).px == 0.0f && mv.Get(0).py == 0.0f);
    }

    // MOVE-02 오른쪽을 누르면 첫 스텝에 1/8칸 가고 S2C_Move 하나 (실수 좌표)
    // MOVE-03 속도 1.0이면 8스텝(96ms)에 정확히 한 칸, 스텝마다 하나씩 보냄
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_RIGHT);
        sent.clear();
        mv.Step(CanWalk, onMove);
        bool ok = sent.size() == 1 && sent[0].type == S2C_MOVE && sent[0].size == sizeof(S2C_Move)
            && sent[0].id == 7 && sent[0].x == 0.125f && sent[0].y == 0.0f
            && sent[0].dir == IN_RIGHT && sent[0].speed == 1.0f;
        check("MOVE-02", ok);

        Steps(mv, 7, onMove);
        check("MOVE-03", mv.Get(0).px == 1.0f && mv.Get(0).x == 1 && sent.size() == 8 && sent.back().x == 1.0f);
    }

    // MOVE-04 칸 중간에서 손을 떼면 그 자리에 선다 (예전처럼 다음 칸까지 가지 않음), 그 뒤로는 보내지 않음
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_DOWN);
        sent.clear();
        Steps(mv, 3, onMove);
        mv.SetInput(0, IN_NONE);
        Steps(mv, 20, onMove);
        check("MOVE-04", mv.Get(0).py == 0.375f && mv.Get(0).y == 0 && sent.size() == 3);
    }

    // MOVE-05 가장 가까운 칸: 0.5칸을 넘으면 다음 칸 (물풍선·피격·아이템 판정 칸)
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_RIGHT);
        Steps(mv, 3, onMove);
        bool at0 = mv.Get(0).x == 0;          // 0.375
        Steps(mv, 1, onMove);
        bool at1 = mv.Get(0).x == 1;          // 0.5 → 1 (반올림)
        Steps(mv, 36, onMove);
        check("MOVE-05", at0 && at1 && mv.Get(0).px == 5.0f && mv.Get(0).x == 5);
    }

    // MOVE-06 벽 쪽으로 누르면 못 가고, 방향만 바뀐 걸 한 번만 알림
    {
        ClearMap();
        blocked[0][1] = true;               // (0,0) 오른쪽이 막힘
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);               // 처음 방향은 아래
        mv.SetInput(0, IN_RIGHT);
        sent.clear();
        Steps(mv, 20, onMove);
        bool ok = mv.Get(0).px == 0.0f && sent.size() == 1
            && sent[0].x == 0.0f && sent[0].y == 0.0f && sent[0].dir == IN_RIGHT;
        check("MOVE-06", ok);
    }

    // MOVE-07 맵 밖으로는 못 나감 (왼쪽 위 모서리에서 위·왼쪽)
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_UP);
        Steps(mv, 20, onMove);
        mv.SetInput(0, IN_LEFT);
        Steps(mv, 20, onMove);
        check("MOVE-07", mv.Get(0).px == 0.0f && mv.Get(0).py == 0.0f);
    }

    // MOVE-08 이상한 방향 값·빈 자리 입력은 무시
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, 9);
        mv.SetInput(2, IN_RIGHT);            // 아무도 없는 자리
        sent.clear();
        Steps(mv, 20, onMove);
        check("MOVE-08", sent.empty() && mv.Get(0).inputDir == IN_NONE && mv.Get(2).sessionId == -1);
    }

    // MOVE-09 숲 맵에서 오른쪽·아래로 계속 가도 몸이 장애물 칸에 걸치지 않음
    {
        GameWorld world;
        world.InitBoard(MAP_FOREST);
        auto canWalk = [&](int row, int col) { return world.IsWalkable(row, col); };
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        bool ok = true;
        for (int i = 0; i < 400; i++) {
            mv.SetInput(0, (i / 25) % 2 ? IN_DOWN : IN_RIGHT);
            mv.Step(canWalk, onMove);
            ok = ok && BodyInOpenTiles(mv.Get(0), canWalk);
        }
        check("MOVE-09", ok);
    }

    // MOVE-10 벽 앞까지는 실수 좌표로 가서 딱 붙어 멈춤 (2.0 = 3번 칸 바로 앞)
    {
        ClearMap();
        blocked[0][3] = true;
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        mv.SetInput(0, IN_RIGHT);
        Steps(mv, 40, onMove);
        check("MOVE-10", mv.Get(0).px == 2.0f && mv.Get(0).x == 2);
    }

    // MOVE-11 모서리 보정: 옆으로 0.25칸 걸친 채 아래로 누르면, 열린 칸 쪽으로 미끄러져 들어감
    // MOVE-12 (12/5 김동연 수정) 0.375칸 걸쳐 있어도 열린 줄이 0.7칸 안이면 미끄러져 들어감
    //         예전(0.3)에는 그 자리에 멈춰서 골목 앞에서 키가 씹힌 것처럼 느껴졌다
    // MOVE-12b 가까운 줄은 막혔고 먼 줄(0.625칸)만 열려 있어도 그쪽으로 들어감
    // MOVE-12c 열린 줄까지 0.7칸보다 멀면(몸이 0.3칸 미만으로 걸침) 멈춤
    {
        ClearMap();
        blocked[1][2] = true;               // (1,0) 아래: 1열은 열림, 2열은 막힘
        PlayerMovement mv;
        mv.Spawn(0, 7, 1, 0);
        mv.SetInput(0, IN_RIGHT);
        Steps(mv, 2, onMove);               // 1.25
        mv.SetInput(0, IN_DOWN);
        Steps(mv, 20, onMove);
        check("MOVE-11", mv.Get(0).px == 1.0f && mv.Get(0).py > 1.0f);

        PlayerMovement m2;
        m2.Spawn(0, 7, 1, 0);
        m2.SetInput(0, IN_RIGHT);
        Steps(m2, 3, onMove);               // 1.375 (0.375칸 걸침)
        m2.SetInput(0, IN_DOWN);
        Steps(m2, 20, onMove);
        check("MOVE-12", m2.Get(0).px == 1.0f && m2.Get(0).py > 1.0f);

        // 1열은 막히고 2열만 열림, x = 1.375 → 2열까지 0.625칸
        ClearMap();
        blocked[1][1] = true;
        PlayerMovement m3;
        m3.Spawn(0, 7, 1, 0);
        m3.SetInput(0, IN_RIGHT);
        Steps(m3, 3, onMove);               // 1.375
        m3.SetInput(0, IN_DOWN);
        Steps(m3, 20, onMove);
        check("MOVE-12b", m3.Get(0).px == 2.0f && m3.Get(0).py > 1.0f);

        // 2열만 열림, x = 1.25 → 2열까지 0.75칸 (몸이 0.25칸만 걸침)
        PlayerMovement m4;
        m4.Spawn(0, 7, 1, 0);
        m4.SetInput(0, IN_RIGHT);
        Steps(m4, 2, onMove);               // 1.25
        m4.SetInput(0, IN_DOWN);
        Steps(m4, 20, onMove);
        check("MOVE-12c", m4.Get(0).px == 1.25f && m4.Get(0).py == 0.0f);
    }

    // MOVE-13 물풍선: 서 있던 물풍선 칸에서는 빠져나갈 수 있고, 다 빠져나간 뒤에는 다시 못 들어감
    //   canWalk(출발 칸, 들어갈 칸)은 GameWorld::CanMoveTo와 같은 규칙: 물풍선 칸은 그 칸에서 출발할 때만
    {
        ClearMap();
        const int bombRow = 0, bombCol = 0;
        auto canWalk = [&](int fr, int fc, int r, int c) {
            if (!CanWalk(r, c)) return false;
            if (r == bombRow && c == bombCol) return fr == r && fc == c;
            return true;
        };
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);               // 물풍선 위에서 시작
        mv.SetInput(0, IN_RIGHT);
        for (int i = 0; i < 4; i++) mv.StepFrom(canWalk, onMove);   // 0.5: 아직 걸쳐 있음
        mv.SetInput(0, IN_LEFT);
        for (int i = 0; i < 2; i++) mv.StepFrom(canWalk, onMove);   // 걸친 채로는 되돌아갈 수 있음
        bool backOk = mv.Get(0).px == 0.25f;
        mv.SetInput(0, IN_RIGHT);
        for (int i = 0; i < 16; i++) mv.StepFrom(canWalk, onMove);  // 2.25: 완전히 빠져나감
        mv.SetInput(0, IN_LEFT);
        for (int i = 0; i < 20; i++) mv.StepFrom(canWalk, onMove);  // 1.0에서 막힘
        check("MOVE-13", backOk && mv.Get(0).px == 1.0f);
    }

    // SYNC-01 서버 12ms 스텝 / 클라 16ms 프레임으로 돌려도 클라가 서버와 같은 곳(실수 좌표)에 멈춤
    // SYNC-02 움직이는 동안 클라와 서버 위치 차이는 반 칸 미만
    // SYNC-03 모서리에서 꺾을 때 클라가 대각선으로 크게 자르지 않음 (0.2칸 이내)
    {
        ClearMap();
        PlayerMovement mv;
        mv.Spawn(0, 7, 0, 0);
        ClientPlayer cl;
        sent.clear();

        int serverMs = 0;
        bool closeEnough = true;
        float cornerX = -1, minXAfterTurn = 99;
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
            if (clientMs >= 300 && cornerX < 0) cornerX = mv.Get(0).px;
            for (const S2C_Move& m : sent) cl.SetNetMove(m);   // 클라가 받음 (같은 프레임에 반영)
            sent.clear();
            cl.Update(0.016f);
            if (cl.py > 0.01f && cl.px < minXAfterTurn) minXAfterTurn = cl.px;

            float dx = std::fabs(cl.px - mv.Get(0).px), dy = std::fabs(cl.py - mv.Get(0).py);
            closeEnough = closeEnough && dx < 0.5f && dy < 0.5f;
        }
        const ServerPlayer& s = mv.Get(0);
        printf("  server (%.3f,%.3f)  client (%.3f,%.3f)  corner x %.3f, client min x after turn %.3f\n",
               s.px, s.py, cl.px, cl.py, cornerX, minXAfterTurn);
        check("SYNC-01", cl.px == s.px && cl.py == s.py);
        check("SYNC-02", closeEnough);
        check("SYNC-03", minXAfterTurn >= cornerX - 0.2f);
    }

    // ---- 지연 (12/3 김동연 테스트를 실수 좌표 이동에 맞춤) ----
    // 한 프레임 정상 이동 = 1.0 × 10.42칸/초 × 0.016초 = 0.167칸, 따라잡기 1.3배면 0.217칸
    {
        // LAG-01 고정 100ms 지연: 같은 곳에 멈춤, 튐 없음
        LagResult r = RunWithLag<ClientPlayer>([](int) { return 100; });
        printf("  LAG-01 100ms: final (%.3f,%.3f) client (%.3f,%.3f) maxJump %.3f maxBehind %.2f\n",
               r.finalX, r.finalY, r.clientX, r.clientY, r.maxJump, r.maxBehind);
        check("LAG-01", r.clientX == r.finalX && r.clientY == r.finalY && r.maxJump < 0.23f);

        // LAG-02 30~150ms 들쭉날쭉: 받은 위치로 바로 옮기면 튀고, 따라가면 한 프레임 0.23칸 미만
        LagResult snapR = RunWithLag<SnapClient>(Jitter{ 7, 30, 150 });
        LagResult newR = RunWithLag<ClientPlayer>(Jitter{ 7, 30, 150 });
        printf("  LAG-02 jitter: snap maxJump %.3f stall %d / interp maxJump %.3f stall %d maxBehind %.2f\n",
               snapR.maxJump, snapR.stallFrames, newR.maxJump, newR.stallFrames, newR.maxBehind);
        check("LAG-02", newR.clientX == newR.finalX && newR.clientY == newR.finalY
                        && newR.maxJump < 0.23f && newR.maxJump < snapR.maxJump);

        // LAG-03 들쭉날쭉해도 뒤처짐은 (최대 지연 150ms만큼 + 한 칸) 안쪽
        check("LAG-03", newR.maxBehind < 150.0f / 96.0f + 1.0f);

        // LAG-04 따라가기: 멈춰 있는 프레임이 바로 옮기기보다 많지 않음
        check("LAG-04", newR.stallFrames <= snapR.stallFrames);

        // LAG-05 1초 끊겼다 몰려옴: 너무 멀어지면 바로 옮기고 결국 같은 곳
        LagResult spike = RunWithLag<ClientPlayer>([](int sentMs) { return (sentMs > 300 && sentMs < 1300) ? 1000 : 50; });
        printf("  LAG-05 spike: final (%.3f,%.3f) client (%.3f,%.3f) maxJump %.3f\n",
               spike.finalX, spike.finalY, spike.clientX, spike.clientY, spike.maxJump);
        check("LAG-05", spike.clientX == spike.finalX && spike.clientY == spike.finalY);
    }

    printf("failed: %d\n", failed);
    return failed;
}
