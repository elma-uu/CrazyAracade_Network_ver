#include "../Server/GameWorld.h"
#include <cstdio>
#include <vector>

// 수정 - 2026-11-29: 실제 고정 스텝을 통해 기차/피격 알림 확인
struct TestRoom {
    std::vector<S2C_Train> trains;
    std::vector<S2C_Hit> hits;
    void Broadcast(const void* raw) {
        auto type = static_cast<const PACKET_HEADER*>(raw)->type;
        if (type == S2C_TRAIN) trains.push_back(*static_cast<const S2C_Train*>(raw));
        if (type == S2C_HIT) hits.push_back(*static_cast<const S2C_Hit*>(raw));
    }
};
int main()
{
    int failed = 0;
    auto check = [&](const char* name, bool ok) {
        std::printf("%s %s\n", name, ok ? "PASS" : "FAIL");
        if (!ok) ++failed;
    };
    GameWorld world;
    TestRoom room;
    HitPlayer players[MAX_ROOM_PLAYER]{};
    players[0] = {42, 8, 0, true};
    players[1] = {77, 0, 0, true}; // 선로 밖
    players[2] = {88, 8, 0, false}; // 탈락자
    world.InitBoard(MAP_CITY);
    world.Advance(room, 9996, [] {}, players);
    check("TRAIN-01", room.trains.empty() && room.hits.empty());
    world.Advance(room, 12, [] {}, players);
    check("TRAIN-02", room.trains.size() == 1 && room.trains[0].spawned);
    world.Advance(room, 24, [] {}, players);
    check("TRAIN-03", room.hits.size() == 1 && room.hits[0].victimId == 42
        && room.hits[0].attackerId == -1 && room.hits[0].cause == HIT_TRAIN);
    world.Advance(room, 4344, [] {}, players);
    check("TRAIN-04", room.trains.size() == 2 && !room.trains.back().spawned
        && room.hits.size() == 1);
    world.Advance(room, 10032, [] {}, players);
    check("TRAIN-05", room.trains.size() == 3 && room.hits.size() == 2);
    for (auto map : {MAP_FOREST, MAP_ICE}) {
        world.InitBoard(map);
        TestRoom other;
        world.Advance(other, 20000, [] {}, players);
        check("TRAIN-06", other.trains.empty() && other.hits.empty());
    }
    world.InitBoard(MAP_CITY);
    TestRoom reset;
    world.Advance(reset, 9996, [] {}, players);
    check("TRAIN-07", reset.trains.empty());
    return failed;
}
