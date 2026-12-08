#pragma once

#include <cstdint>
#include <vector>
#include <functional>
#include "ServerBomb.h"
#include "ServerTrain.h"
#include "FixedStepLoop.h"

/* 수정 - 2026-11-07 */
#include "../Common/protocol.h"

struct Board {
    std::uint8_t obstacle = 0;
    std::uint8_t variant = 0;
    std::uint8_t hiddenItem = 0;
};

// 공격을 요청한 세션의 서버 측 플레이어 상태
struct BombOwner {
    int slot, row, col;
    bool alive;
    int reach = 1, maxBombs = 2, apples = 0;
};

struct ItemOwner : BombOwner {
    float speed = 1.0f;
    int timeLeftMs = 30000;
};

/* 수정 - 2026-11-25 */
struct HitPlayer {
    int id = -1, row = 0, col = 0;
    bool alive = false;
    int invincibleTicks = 0; // 50ms 단위, 원본 Player의 500ms 무적 = 10틱
};

class GameWorld {
public:
    static constexpr int MapTiles = MAP_TILES;
    void BuildMapInfo(S2C_MapInfo& out) const;
    // 방이 넘겨준 경과 시간만큼 이동과 물풍선을 갱신한다.
    template<class Move>
    void Advance(std::uint64_t elapsedMs, Move stepMovement)
    {
        clock.Advance(elapsedMs, [&] { stepMovement(); StepTrain(nullptr, {}, {}); }, [this] { StepBomb(); });
    }
    bool PlaceBomb(const C2S_Attack& request, const BombOwner& owner);
    /* 수정 - 2026-11-17 */
    template<class Room>
    bool OnAttack(Room& room, int sessionId, const C2S_Attack& request, const BombOwner& owner)
    {
        if (sessionId < 0 || room.FindSlot(sessionId) != owner.slot) return false;

        S2C_Attack placed{};
        if (!PlaceBomb(request, owner, &placed)) return false;
        placed.ownerId = sessionId;
        bombs.back().ownerId = sessionId;
        room.Broadcast(&placed);
        return true;
    }
    /* 수정 - 2026-11-19 */
    template<class Room, class Move>
    void Advance(Room& room, std::uint64_t elapsedMs, Move stepMovement)
    {
        clock.Advance(elapsedMs, [&] {
            stepMovement();
            StepTrain(nullptr, [&room](const S2C_Train& p) { room.Broadcast(&p); }, {},
                [&room](const S2C_ItemSpawn& p) { room.Broadcast(&p); });
        }, [this, &room] {
            StepBomb([&room](const S2C_Explode& packet) { room.Broadcast(&packet); },
                [&room](const S2C_BlockBreak& packet) { room.Broadcast(&packet); });
        });
    }
    /* 수정 - 2026-11-23 */
    template<class Room>
    bool PickUpItem(Room& room, int sessionId, ItemOwner& owner)
    {
        if (sessionId < 0 || room.FindSlot(sessionId) != owner.slot) return false;
        S2C_ItemGet packet{};
        if (!TakeItem(owner, packet)) return false;
        packet.id = sessionId;
        room.Broadcast(&packet);
        return true;
    }
    /* 수정 - 2026-11-25 */
    // Room이 유지하는 실제 참가자 상태를 참조로 전달한다. 규칙 콜백은 사과/하트를 처리한다.
    template<class Room, class Move>
    void Advance(Room& room, std::uint64_t elapsedMs, Move stepMovement,
        HitPlayer (&players)[MAX_ROOM_PLAYER],
        const std::function<void(const S2C_Hit&)>& applyHit = {},
        const std::function<void(const ServerBomb&)>& appleTree = {})
    {
        clock.Advance(elapsedMs, [&] {
            stepMovement();
            StepTrain(players, [&room](const S2C_Train& p) { room.Broadcast(&p); },
                [&](const S2C_Hit& p) {
                    if (applyHit) applyHit(p);
                    room.Broadcast(&p);
                }, [&room](const S2C_ItemSpawn& p) { room.Broadcast(&p); });
        }, [this, &room, &players, &applyHit, &appleTree] {
            for (auto& player : players)
                if (player.invincibleTicks > 0) --player.invincibleTicks;
            StepBomb([&room](const S2C_Explode& p) { room.Broadcast(&p); },
                [&room](const S2C_BlockBreak& p) { room.Broadcast(&p); }, appleTree);
            CheckHits(players, [&](const S2C_Hit& p) {
                if (applyHit) applyHit(p);
                room.Broadcast(&p);
            });
        });
    }
    /* 수정 - 2026-11-27 */
    void StepTrain(HitPlayer* players,
        const std::function<void(const S2C_Train&)>& broadcast,
        const std::function<void(const S2C_Hit&)>& hit,
        const std::function<void(const S2C_ItemSpawn&)>& spawn = {});
    void CheckHits(HitPlayer (&players)[MAX_ROOM_PLAYER],
        const std::function<void(const S2C_Hit&)>& broadcast);
    void StepBomb();
    /* 수정 - 2026-12-08 */
    // appleTree: 숲에서 물줄기가 사과나무에 막히면 그 물풍선으로 불린다 (원본 ForestStage::OnFlameBlocked)
    void StepBomb(const std::function<void(const S2C_Explode&)>& broadcast,
        const std::function<void(const S2C_BlockBreak&)>& blockBreak = {},
        const std::function<void(const ServerBomb&)>& appleTree = {});
    void ResolveExplosion(ServerBomb& bomb,
        const std::function<void(const S2C_BlockBreak&)>& blockBreak = {},
        const std::function<void(const ServerBomb&)>& appleTree = {});
    bool InitBoard(MAP_ID id);
    /* 수정 - 2026-12-04 */
    // 서버가 유지하는 출발/도착 타일을 전달한다. 겹쳐 서 있던 플레이어도 탈출 가능.
    bool CanMoveTo(int fromRow, int fromCol, int row, int col) const;
    bool IsWalkable(int row, int col) const
    {
        return row >= 0 && row < MapTiles && col >= 0 && col < MapTiles
            && board[row][col].obstacle == 0;
    }

private:
    bool PlaceBomb(const C2S_Attack& request, const BombOwner& owner, S2C_Attack* placed);
    bool TakeItem(ItemOwner& owner, S2C_ItemGet& packet);
    void DropTrainItems(const std::function<void(const S2C_ItemSpawn&)>& spawn);
    int nextBombId = 0;
    FixedStepLoop clock;
    ServerTrain train;
    std::vector<ServerBomb> bombs;
    Board board[MapTiles][MapTiles]{};
    MAP_ID mapId = MAP_FOREST;
};
