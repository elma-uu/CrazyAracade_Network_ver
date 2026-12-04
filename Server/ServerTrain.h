#pragma once

/* 수정 - 2026-11-27 */
// Client/CrazyArcade/Train.cpp의 위치·속도·대기 시간을 그대로 사용한다.
struct ServerTrain {
    static constexpr int StartLeft = -690, EndLeft = 1125, Width = 1029;
    static constexpr int Top = 320, Height = 101;
    int left = StartLeft, idleMs = 0;
    bool running = false, dropItems = false;
    unsigned hitMask = 0;

    void Tick() // 이동과 같은 12ms 주기
    {
        dropItems = false;
        if (!running) {
            idleMs += 12;
            if (idleMs >= 10000) {
                idleMs = 0;
                running = true;
                hitMask = 0;
            }
            return;
        }
        left += 5;
        if (left > EndLeft) {
            running = false;
            left = StartLeft;
            return;
        }
        dropItems = left == 200;
    }
    bool Covers(int row, int col) const
    {
        // TileMap::TileCenter: 원점 (325,20), 한 칸 40px, 중심 +20px
        int x = 325 + col * 40 + 20, y = 20 + row * 40 + 20;
        return running && x >= left && x <= left + Width && y >= Top && y <= Top + Height;
    }
};
