/* 수정 - 2026-12-02 */
// 네트워크 대신 패킷 전달용 방으로 실제 GameWorld와 두 CityStage를 연결한다.
#include "../Server/GameWorld.h"
#include "../Client/CrazyArcade/CityStage.h"
#include "../Client/CrazyArcade/GameClient.h"
#include <cstdio>

class CityProbe : public CityStage {
public:
    ItemType ItemAt(int row, int col) const { return mMap.At(row, col).item; }
};
struct CityRoom {
    CityProbe &first, &second;
    S2C_ItemSpawn last{};
    int spawns = 0, hits = 0;
    bool accepted = true;
    int FindSlot(int id) const { return id == 42 ? 0 : -1; }
    void Broadcast(const void* raw) {
        switch (static_cast<const PACKET_HEADER*>(raw)->type) {
        case S2C_TRAIN: {
            auto p = *static_cast<const S2C_Train*>(raw);
            accepted = first.OnTrain(p) && second.OnTrain(p) && accepted;
            break;
        }
        case S2C_ITEM_SPAWN:
            last = *static_cast<const S2C_ItemSpawn*>(raw); ++spawns;
            accepted = first.OnItemSpawn(last) && second.OnItemSpawn(last) && accepted;
            break;
        case S2C_ITEM_GET: {
            auto p = *static_cast<const S2C_ItemGet*>(raw);
            accepted = first.OnItemGet(p) && second.OnItemGet(p) && accepted;
            break;
        }
        case S2C_HIT: {
            auto p = *static_cast<const S2C_Hit*>(raw); ++hits;
            accepted = first.OnHit(p) && second.OnHit(p) && accepted;
            break;
        }
        }
    }
};
int main()
{
    int failed = 0;
    auto check = [&](const char* id, bool ok) {
        std::printf("%s %s\n", id, ok ? "PASS" : "FAIL");
        if (!ok) ++failed;
    };
    GameClient::StartLobbyPreview();
    GameClient::RequestJoinRoom(1);
    S2C_GameStart start{};
    start.size = sizeof(start); start.type = S2C_GAME_START; start.mapId = MAP_CITY;
    for (auto& player : start.players) player.id = -1;
    start.players[0] = {42, 0, 8, 0};
    start.players[1] = {77, 19, 19, 1};
    GameClient::OnGameStart(&start);
    CityProbe first, second;
    first.OnEnter(); second.OnEnter();
    GameWorld world;
    world.InitBoard(MAP_CITY);
    S2C_MapInfo map{};
    world.BuildMapInfo(map);
    first.ApplyMapInfo(map); second.ApplyMapInfo(map);
    CityRoom room{first, second};
    HitPlayer players[MAX_ROOM_PLAYER]{};
    players[0] = {42, 8, 0, true};
    players[1] = {77, 19, 19, true};
    world.Advance(room, 12144, [&] { first.FixedUpdate(); second.FixedUpdate(); }, players);
    check("CITY-01", room.accepted && room.spawns == 1 && room.hits == 1);
    if (room.last.count < 2) return failed + 1;
    auto eaten = room.last.drops[0], landed = room.last.drops[1];
    ItemOwner owner{};
    owner.slot = 0; owner.alive = true; owner.row = eaten.y; owner.col = eaten.x;
    check("CITY-02", world.PickUpItem(room, 42, owner));
    for (int i = 0; i < 200; ++i) { first.FixedUpdate(); second.FixedUpdate(); }
    check("CITY-03", first.ItemAt(eaten.y, eaten.x) == ItemType::None
        && second.ItemAt(eaten.y, eaten.x) == ItemType::None);
    check("CITY-04", first.ItemAt(landed.y, landed.x) == static_cast<ItemType>(landed.item)
        && second.ItemAt(landed.y, landed.x) == static_cast<ItemType>(landed.item));
    S2C_ItemSpawn bad = room.last;
    bad.count = 7;
    check("CITY-05", !first.OnItemSpawn(bad));
    bad = room.last; bad.drops[1] = bad.drops[0];
    check("CITY-06", !first.OnItemSpawn(bad));
    bad = room.last; bad.drops[1].x = MAP_TILES;
    check("CITY-07", !first.OnItemSpawn(bad)
        && first.ItemAt(landed.y, landed.x) == static_cast<ItemType>(landed.item));
    first.OnItemSpawn(room.last);
    first.ApplyMapInfo(map);
    for (int i = 0; i < 200; ++i) first.FixedUpdate();
    check("CITY-08", first.ItemAt(landed.y, landed.x) == ItemType::None);
    return failed;
}
