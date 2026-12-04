/* 수정 - 2026-12-03 */
#include "../Server/GameWorld.h"
#include <cstdio>
#include <vector>
struct CombatRoom {
    std::vector<S2C_Explode> explosions;
    int FindSlot(int id) const { return id == 42 ? 0 : -1; }
    void Broadcast(const void* p) {
        if (static_cast<const PACKET_HEADER*>(p)->type == S2C_EXPLODE)
            explosions.push_back(*static_cast<const S2C_Explode*>(p));
    }
};
int main()
{
    int failed = 0;
    auto check = [&](const char* id, bool ok) {
        std::printf("%s %s\n", id, ok ? "PASS" : "FAIL");
        if (!ok) ++failed;
    };
    GameWorld world;
    CombatRoom room;
    C2S_Attack request{sizeof(C2S_Attack), C2S_ATTACK};
    BombOwner owner{0, 0, 2, true}; owner.maxBombs = 4;
    world.InitBoard(MAP_CITY);
    world.OnAttack(room, 42, request, owner);
    world.Advance(room, 500, [] {});
    owner.col = 1; world.OnAttack(room, 42, request, owner);
    owner.col = 0; world.OnAttack(room, 42, request, owner);
    world.Advance(room, 500, [] {});
    check("CHAIN-01", room.explosions.size() == 3);
    check("CHAIN-02", room.explosions.size() == 3 && room.explosions[0].bombId == 0
        && room.explosions[1].bombId == 1 && room.explosions[2].bombId == 2);
    world.Advance(room, 500, [] {});
    check("CHAIN-03", room.explosions.size() == 3 && world.IsWalkable(0, 0));
    world.InitBoard(MAP_FOREST); room.explosions.clear();
    owner.col = 0; owner.reach = 5;
    world.OnAttack(room, 42, request, owner);
    world.Advance(room, 500, [] {});
    owner.col = 4;
    world.OnAttack(room, 42, request, owner);
    world.Advance(room, 500, [] {});
    check("CHAIN-04", room.explosions.size() == 1); // 상자가 연쇄를 막는다.
    world.InitBoard(MAP_CITY); room.explosions.clear();
    owner.col = 0; owner.reach = 1;
    world.OnAttack(room, 42, request, owner);
    world.Advance(room, 1000, [] {});
    owner.col = 1; world.OnAttack(room, 42, request, owner);
    world.Advance(room, 50, [] {});
    check("CHAIN-05", room.explosions.size() == 2); // 남은 물줄기 위 설치
    world.InitBoard(MAP_CITY);
    owner.col = 0;
    world.OnAttack(room, 42, request, owner);
    world.Advance(room, 1000, [] {});
    HitPlayer players[MAX_ROOM_PLAYER]{};
    players[0] = {42, 0, 0, true}; players[1] = {77, 0, 1, true};
    int hits = 0;
    world.CheckHits(players, [&](const S2C_Hit&) {
        ++hits;
        // 첫 피해의 규칙 처리가 다른 플레이어 상태까지 바꿔도 확정된 피격은 전달한다.
        players[0].alive = players[1].alive = false;
    });
    check("SIMULTANEOUS-01", hits == 2);
    /* 수정 - 2026-12-04 */
    world.InitBoard(MAP_CITY);
    owner.col = 0;
    world.OnAttack(room, 42, request, owner);
    check("BOMB-MOVE-01", world.CanMoveTo(0, 0, 0, 0));
    check("BOMB-MOVE-02", world.CanMoveTo(0, 0, 0, 1));
    check("BOMB-MOVE-03", !world.CanMoveTo(0, 1, 0, 0));
    check("BOMB-MOVE-04", !world.PlaceBomb(request, owner));
    BombOwner overlapping = owner; overlapping.slot = 1;
    check("BOMB-MOVE-05", !world.PlaceBomb(request, overlapping)
        && world.CanMoveTo(overlapping.row, overlapping.col, 0, 1));
    check("BOMB-MOVE-06", !world.CanMoveTo(0, 0, -1, 0)
        && !world.CanMoveTo(0, 0, 1, 1) && !world.CanMoveTo(0, 0, 0, 2));
    world.Advance(room, 1000, [] {});
    check("BOMB-MOVE-07", world.CanMoveTo(0, 1, 0, 0)); // 물줄기 피격은 별도 판정
    world.InitBoard(MAP_FOREST);
    check("BOMB-MOVE-08", !world.CanMoveTo(0, 1, 0, 2)); // 일반 상자는 통과 불가
    return failed;
}
