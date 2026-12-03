#pragma once
#include <cmath>

// 12/3 서버 이동(S2C_Move) 보간 + 지연 보정
// 예전: S2C_Move를 받을 때마다 출발 칸으로 순간이동 → 지연이 들쭉날쭉하면 앞뒤로 튐
// 지금:
//  - 지금 위치가 출발 칸과 가까우면(1.5칸 이하) 그 자리에서 이어서 간다.
//    출발 칸을 먼저 지나고 목적 칸으로 (모서리를 대각선으로 자르지 않게)
//  - 남은 거리가 한 칸보다 길면(패킷이 늦게 와서 밀림) 1.3배로 따라잡는다
//  - 너무 멀면(1.5칸 초과: 큰 지연·끊김 뒤) 예전처럼 출발 칸으로 옮긴다
// Player가 쓰고, Tests/MovementCases.cpp가 같은 코드를 테스트한다 (Windows 헤더 없음)
struct NetInterp {
    static constexpr float kTilesPerSec = 1000.0f / 96.0f;   // 속도 1.0 = 96ms에 한 칸 (서버와 같음)
    static constexpr float kSnapDist = 1.5f;
    static constexpr float kCatchUp = 1.3f;

    float wayX = 0, wayY = 0;     // 먼저 지날 칸 (S2C_Move의 출발 칸)
    float destX = 0, destY = 0;   // 목적 칸
    float speed = 1.0f;
    bool  viaWay = false;

    void Reset(float x, float y)
    {
        wayX = destX = x;
        wayY = destY = y;
        viaWay = false;
    }

    void SetMove(float& px, float& py, int x, int y, int toX, int toY, float moveSpeed)
    {
        speed = moveSpeed;
        wayX = static_cast<float>(x);
        wayY = static_cast<float>(y);
        destX = static_cast<float>(toX);
        destY = static_cast<float>(toY);

        float off = std::fabs(px - wayX) + std::fabs(py - wayY);
        if (off > kSnapDist) {   // 너무 멀다: 출발 칸으로
            px = wayX;
            py = wayY;
            viaWay = false;
            return;
        }
        viaWay = off > 0.0f;
    }

    float Remaining(float px, float py) const
    {
        if (viaWay)
            return std::fabs(px - wayX) + std::fabs(py - wayY) + std::fabs(wayX - destX) + std::fabs(wayY - destY);
        return std::fabs(px - destX) + std::fabs(py - destY);
    }

    bool Arrived(float px, float py) const { return !viaWay && px == destX && py == destY; }

    // 이번 프레임에 움직였으면 true (걷기 그림용)
    bool Update(float& px, float& py, float deltaTime)
    {
        if (Arrived(px, py)) return false;

        float rate = speed * kTilesPerSec;
        if (Remaining(px, py) > 1.0f + 1e-4f) rate *= kCatchUp;   // 밀렸으면 따라잡기
        float step = rate * deltaTime;

        while (step > 0.0f) {
            float tx = viaWay ? wayX : destX;
            float ty = viaWay ? wayY : destY;
            float dx = std::fabs(px - tx), dy = std::fabs(py - ty);

            if (dx + dy <= step) {   // 이번 목표 도착
                px = tx;
                py = ty;
                step -= dx + dy;
                if (viaWay) { viaWay = false; continue; }
                break;
            }
            // 한 축씩 (가로 먼저)
            if (dx > 0.0f) {
                float m = dx < step ? dx : step;
                px += (tx > px) ? m : -m;
                step -= m;
            }
            if (step > 0.0f && dy > 0.0f) {
                float m = dy < step ? dy : step;
                py += (ty > py) ? m : -m;
                step -= m;
            }
            step = 0.0f;
        }
        return true;
    }
};
