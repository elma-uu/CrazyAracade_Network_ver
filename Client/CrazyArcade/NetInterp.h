#pragma once
#include <cmath>

// 서버 이동(S2C_Move) 따라가기
// 12/5 (김형민) 칸 단위 → 실수 좌표: 서버가 12ms마다 바뀐 위치(실수)를 보내고, 클라는 받은 위치들을 차례로 지나간다
//  - 받을 때마다 순간이동하지 않는다 (클라 프레임 16ms와 서버 스텝 12ms가 달라도 부드럽게)
//  - 마지막 위치로 곧장 가지 않고 받은 순서대로 지나가므로, 지연 때문에 몰려 와도 모서리를 대각선으로 자르지 않는다
//  - 남은 길이 kCatchUpDist보다 길면(밀림) 1.3배로 따라잡는다
//  - 너무 멀면(kSnapDist 초과: 큰 지연·끊김 뒤) 마지막 위치로 바로 옮긴다
//  - 서버가 멈추면 마지막으로 보낸 위치에 정확히 멈춘다 (화면마다 같은 곳)
// Player가 쓰고, Tests/MovementCases.cpp가 같은 코드를 테스트한다 (Windows 헤더 없음)
struct NetInterp {
    static constexpr float kTilesPerSec = 1000.0f / 96.0f;   // 속도 1.0 = 96ms에 한 칸 (서버와 같음)
    static constexpr float kSnapDist    = 2.0f;
    static constexpr float kCatchUpDist = 0.5f;
    static constexpr float kCatchUp     = 1.3f;
    static constexpr int   kMaxPoints   = 64;    // 12ms × 64 = 0.77초 분량

    float ptX[kMaxPoints] = {}, ptY[kMaxPoints] = {};   // 아직 지나지 않은 서버 위치 (원형 큐)
    int   head = 0, count = 0;
    float speed = 1.0f;

    void Reset(float, float) { head = count = 0; }

    void SetMove(float& px, float& py, float x, float y, float moveSpeed)
    {
        speed = moveSpeed;
        if (count == kMaxPoints) {   // 꽉 찼으면 가장 오래된 것을 버린다
            head = (head + 1) % kMaxPoints;
            --count;
        }
        const int tail = (head + count) % kMaxPoints;
        ptX[tail] = x;
        ptY[tail] = y;
        ++count;

        if (Remaining(px, py) > kSnapDist) {   // 너무 멀다: 바로 옮긴다
            px = x;
            py = y;
            head = count = 0;
        }
    }

    // 지금 위치에서 받은 위치들을 차례로 지나 마지막 위치까지의 길이
    float Remaining(float px, float py) const
    {
        float sum = 0, x = px, y = py;
        for (int k = 0; k < count; ++k) {
            const int i = (head + k) % kMaxPoints;
            sum += std::sqrt((ptX[i] - x) * (ptX[i] - x) + (ptY[i] - y) * (ptY[i] - y));
            x = ptX[i];
            y = ptY[i];
        }
        return sum;
    }

    bool Arrived(float, float) const { return count == 0; }

    // 이번 프레임에 움직였으면 true (걷기 그림용)
    bool Update(float& px, float& py, float deltaTime)
    {
        if (count == 0) return false;

        float rate = speed * kTilesPerSec;
        if (Remaining(px, py) > kCatchUpDist) rate *= kCatchUp;   // 밀렸으면 따라잡기
        float step = rate * deltaTime;

        bool moved = false;
        while (step > 0.0f && count > 0) {
            const float tx = ptX[head], ty = ptY[head];
            const float dx = tx - px, dy = ty - py;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d <= step) {   // 이 위치 도착 → 다음 위치로
                moved = moved || d > 0.0f;
                px = tx;
                py = ty;
                step -= d;
                head = (head + 1) % kMaxPoints;
                --count;
            } else {
                px += dx / d * step;
                py += dy / d * step;
                step = 0.0f;
                moved = true;
            }
        }
        return moved;
    }
};
