#include "../Server/GameWorld.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <set>

// 수정 - 2026-11-30
struct SpawnRoom {
    std::vector<S2C_ItemSpawn> spawns;
    std::vector<S2C_ItemGet> pickups;
    int FindSlot(int id) const { return id == 42 ? 0 : -1; }
    void Broadcast(const void* raw) {
        auto type = static_cast<const PACKET_HEADER*>(raw)->type;
        if (type == S2C_ITEM_SPAWN) spawns.push_back(*static_cast<const S2C_ItemSpawn*>(raw));
        if (type == S2C_ITEM_GET) pickups.push_back(*static_cast<const S2C_ItemGet*>(raw));
    }
};
int main()
{
    int failed = 0;
    auto check = [&](const char* name, bool ok) {
        std::printf("%s %s\n", name, ok ? "PASS" : "FAIL");
        if (!ok) ++failed;
    };
    std::srand(30);
    GameWorld world;
    SpawnRoom room;
    world.InitBoard(MAP_CITY);
    world.Advance(room, 12132, [] {});
    check("SPAWN-01", room.spawns.empty());
    world.Advance(room, 12, [] {});
    check("SPAWN-02", room.spawns.size() == 1 && room.spawns[0].count == 6);
    if (room.spawns.empty()) return failed + 1;
    const auto packet = room.spawns[0];
    std::set<int> tiles;
    bool valid = packet.size == sizeof(packet) && packet.type == S2C_ITEM_SPAWN;
    for (int i = 0; i < packet.count; ++i) {
        auto drop = packet.drops[i];
        valid = valid && world.IsWalkable(drop.y, drop.x)
            && drop.item >= ITEM_POWER && drop.item <= ITEM_CLOCK;
        tiles.insert(drop.y * MAP_TILES + drop.x);
    }
    check("SPAWN-03", valid && tiles.size() == 6);
    ItemOwner owner{};
    owner.slot = 0;
    owner.alive = true;
    bool pickup = true;
    for (int i = 0; i < packet.count; ++i) {
        auto drop = packet.drops[i];
        owner.row = drop.y;
        owner.col = drop.x;
        int timeBefore = owner.timeLeftMs;
        pickup = pickup && world.PickUpItem(room, 42, owner);
        if (drop.item == ITEM_CLOCK) pickup = pickup && owner.timeLeftMs == timeBefore + 5000;
        pickup = pickup && !world.PickUpItem(room, 42, owner);
    }
    check("SPAWN-04", pickup && room.pickups.size() == 6);
    world.Advance(room, 2220, [] {});
    check("SPAWN-05", room.spawns.size() == 1);
    // 획득하지 않고 반복: 기존 아이템과 겹치지 않고 빈 칸 소진 시에도 종료.
    world.InitBoard(MAP_CITY);
    SpawnRoom full;
    world.Advance(full, 14376 * 80, [] {});
    std::set<int> allTiles;
    bool distinct = true;
    for (const auto& batch : full.spawns) {
        distinct = distinct && batch.count > 0 && batch.count <= 6;
        for (int i = 0; i < batch.count; ++i)
            distinct = distinct && allTiles.insert(batch.drops[i].y * MAP_TILES + batch.drops[i].x).second;
    }
    check("SPAWN-06", distinct && !allTiles.empty());
    auto previous = full.spawns.size();
    world.Advance(full, 14376 * 2, [] {});
    check("SPAWN-07", full.spawns.size() == previous);
    for (auto map : {MAP_FOREST, MAP_ICE}) {
        world.InitBoard(map);
        SpawnRoom other;
        world.Advance(other, 30000, [] {});
        check("SPAWN-08", other.spawns.empty());
    }
    return failed;
}
