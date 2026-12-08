#include "GameWorld.h"
#include <cstdlib>
#include <algorithm>
#include <initializer_list>

namespace {
constexpr unsigned char forestLayout[GameWorld::MapTiles][GameWorld::MapTiles] = {
        {0,0,1,1,0,1,0,0,0,0,0,0,0,0,1,0,1,1,0,0},
        {0,0,0,1,0,0,0,0,0,2,2,0,0,0,0,0,1,0,0,0},
        {1,0,0,0,0,0,1,0,0,2,2,0,0,1,0,0,0,0,0,1},
        {0,0,0,1,1,1,1,0,0,0,0,0,0,1,1,1,1,0,0,0},
        {0,0,1,1,1,1,1,1,1,0,0,1,1,1,1,1,1,1,0,0},
        {0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0},
        {0,0,0,0,0,0,0,0,1,1,1,1,0,0,0,0,0,0,0,0},
        {0,1,0,0,1,0,0,0,0,1,1,0,0,0,0,1,0,0,1,0},
        {1,1,1,0,1,1,1,0,0,1,1,0,0,1,1,1,0,1,1,1},
        {1,1,1,1,1,1,0,0,1,1,1,1,0,0,1,1,1,1,1,1},
        {1,1,1,1,1,1,0,0,1,1,1,1,0,0,1,1,1,1,1,1},
        {1,0,0,0,0,1,1,0,0,1,1,0,0,1,1,0,0,0,0,1},
        {0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0},
        {0,0,1,0,0,1,0,0,0,1,1,0,0,0,1,0,0,1,0,0},
        {0,1,1,1,0,1,1,0,0,0,0,0,0,1,1,0,1,1,1,0},
        {0,0,0,1,1,1,1,0,1,1,1,1,0,1,1,1,1,0,0,0},
        {0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0},
        {0,0,0,0,1,0,0,1,1,1,1,1,1,0,0,1,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0},
        {1,1,0,0,0,0,0,0,3,1,1,3,0,0,0,0,0,0,1,1},
    };

constexpr unsigned char cityLayout[GameWorld::MapTiles][GameWorld::MapTiles] = {
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0},
        {0,2,2,2,2,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0},
        {0,2,2,4,2,2,2,0,0,0,0,0,0,2,2,4,2,2,2,0},
        {0,3,2,0,0,3,2,1,1,0,0,1,1,5,2,0,0,5,2,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,6,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,6,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,2,2,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0},
        {0,2,2,2,2,0,0,0,0,0,0,0,0,0,0,2,2,0,0,0},
        {0,2,2,4,2,2,2,0,0,0,0,0,0,2,2,4,2,2,2,0},
        {0,3,2,0,0,3,2,1,1,0,0,1,1,5,2,0,0,5,2,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    };

constexpr unsigned char iceLayout[GameWorld::MapTiles][GameWorld::MapTiles] = {
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,2,2,2,0,0,0,0,2,2,2,0,0,0,0,0},
        {0,0,0,0,0,2,2,2,0,0,0,0,2,2,2,0,0,0,0,0},
        {0,0,0,0,0,2,2,2,0,0,0,0,2,2,2,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0},
        {0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,2,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0},
        {0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,2,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    };

struct Placement { int row, col, variant; };
    const Placement cityVariants[] = {
        { 4, 7, 1 },  { 4, 8, 2 },  { 4, 11, 2 },  { 4, 12, 1 },
        { 18, 7, 1 }, { 18, 8, 2 }, { 18, 11, 2 }, { 18, 12, 1 },
    };
}

/* 수정 - 2026-11-09 */
bool GameWorld::InitBoard(MAP_ID id)
{
    const unsigned char (*layout)[MapTiles] = nullptr;
    switch (id) {
    case MAP_FOREST: layout = forestLayout; break;
    case MAP_CITY: layout = cityLayout; break;
    case MAP_ICE: layout = iceLayout; break;
    default: return false;
    }
    clock = FixedStepLoop{};
    train = ServerTrain{};
    bombs.clear();
    nextBombId = 0;
    mapId = id;
    for (int row = 0; row < MapTiles; ++row) {
        for (int col = 0; col < MapTiles; ++col) {
            Board& tile = board[row][col];
            tile = {};
            tile.obstacle = layout[row][col];
            if (id == MAP_FOREST && tile.obstacle == 3)
                tile.obstacle = 0; // 기존 2인용 바구니 제거
            if (id == MAP_ICE && tile.obstacle == 0 && std::rand() % 10 > 5)
                tile.obstacle = 1;
            if (id != MAP_CITY && tile.obstacle == 1) {
                tile.variant = std::rand() % (id == MAP_FOREST ? 5 : 2);
                if (std::rand() % 10 > 5)
                    tile.hiddenItem = 1 + std::rand() % 3;
            }
        }
    }
    if (id == MAP_CITY) {
        for (const auto& p : cityVariants)
            board[p.row][p.col].variant = p.variant;
    }
    // 네 모서리에서 시작하고 옆 칸으로 나올 수 있게 한다.
    for (int row : {0, MapTiles - 1}) {
        for (int col : {0, MapTiles - 1}) {
            int innerRow = row == 0 ? 1 : row - 1;
            int innerCol = col == 0 ? 1 : col - 1;
            board[row][col] = {};
            board[innerRow][col] = {};
            board[row][innerCol] = {};
            if (id == MAP_FOREST)
                board[innerRow][col].obstacle = 3;
        }
    }
    return true;
}

/* 수정 - 2026-11-10 */
void GameWorld::BuildMapInfo(S2C_MapInfo& out) const
{
    out.size = sizeof(out);
    out.type = S2C_MAP_INFO;
    out.mapId = mapId;
    for (int row = 0; row < MapTiles; ++row) {
        for (int col = 0; col < MapTiles; ++col) {
            out.obstacle[row][col] = board[row][col].obstacle;
            out.obstacleType[row][col] = board[row][col].variant;
        }
    }
}

/* 수정 - 2026-11-12 */
// 서버가 50ms마다 한 번 호출한다.
void GameWorld::StepBomb()
{
    StepBomb({});
}

/* 수정 - 2026-11-19 */
void GameWorld::StepBomb(const std::function<void(const S2C_Explode&)>& broadcast,
    const std::function<void(const S2C_BlockBreak&)>& blockBreak,
    const std::function<void(const ServerBomb&)>& appleTree)
{
    /* 수정 - 2026-12-03 */
    std::vector<size_t> pending;
    // 각 물풍선의 시간은 틱당 한 번만 줄인다.
    for (size_t i = 0; i < bombs.size(); ++i)
        if (bombs[i].Tick()) pending.push_back(i);

    auto igniteCovered = [&] {
        for (const auto& flame : bombs) {
            if (flame.state != ServerBomb::Exploding) continue;
            for (size_t i = 0; i < bombs.size(); ++i) {
                auto& target = bombs[i];
                if (target.state != ServerBomb::Fuse || !flame.Covers(target.row, target.col)) continue;
                target.state = ServerBomb::Exploding;
                target.ticksLeft = ServerBomb::FlameTicks;
                pending.push_back(i); // 상태를 먼저 바꾸므로 중복 예약되지 않는다.
            }
        }
    };
    igniteCovered(); // 이미 남아 있는 물줄기 위에 설치한 경우
    for (size_t next = 0; next < pending.size(); ++next) {
        ServerBomb& bomb = bombs[pending[next]];
        ResolveExplosion(bomb, blockBreak, appleTree);
        S2C_Explode packet{};
        packet.size = sizeof(packet);
        packet.type = S2C_EXPLODE;
        packet.bombId = bomb.id;
        packet.reachLeft = static_cast<unsigned char>(bomb.reachL);
        packet.reachRight = static_cast<unsigned char>(bomb.reachR);
        packet.reachUp = static_cast<unsigned char>(bomb.reachU);
        packet.reachDown = static_cast<unsigned char>(bomb.reachD);
        if (broadcast) broadcast(packet);
        igniteCovered(); // 같은 틱에서 연쇄 폭발까지 처리
    }

    bombs.erase(std::remove_if(bombs.begin(), bombs.end(),
        [](const ServerBomb& bomb) { return bomb.state == ServerBomb::Removed; }),
        bombs.end());
}

/* 수정 - 2026-11-13 */
void GameWorld::ResolveExplosion(ServerBomb& bomb,
    const std::function<void(const S2C_BlockBreak&)>& blockBreak,
    const std::function<void(const ServerBomb&)>& appleTree)
{
    constexpr int empty = 0, box = 1, tree = 2, balloon = 9;
    board[bomb.row][bomb.col].obstacle = empty;

    auto spread = [&](int dRow, int dCol) {
        int distance = 0;
        for (int step = 1; step <= bomb.reach; ++step) {
            int row = bomb.row + step * dRow;
            int col = bomb.col + step * dCol;
            if (row < 0 || row >= MapTiles || col < 0 || col >= MapTiles) break;

            Board& tile = board[row][col];
            if (tile.obstacle == box) {
                tile.obstacle = empty; // 상자 안의 아이템은 해당 칸에 남는다.
                tile.variant = 0;
                S2C_BlockBreak packet{};
                packet.size = sizeof(packet);
                packet.type = S2C_BLOCK_BREAK;
                packet.x = static_cast<unsigned char>(col);
                packet.y = static_cast<unsigned char>(row);
                packet.item = static_cast<ITEM_TYPE>(tile.hiddenItem);
                if (blockBreak) blockBreak(packet);
                distance = step;
                break;
            }
            if (tile.obstacle != empty && tile.obstacle != balloon) {
                /* 수정 - 2026-12-08 */
                // 숲: 사과나무는 그대로 남고, 물풍선 주인이 사과 1개를 얻는다 (원본 ForestStage::OnFlameBlocked)
                if (mapId == MAP_FOREST && tile.obstacle == tree && appleTree) appleTree(bomb);
                break;
            }
            distance = step;
        }
        return distance;
    };

    bomb.reachU = spread(-1, 0);
    bomb.reachD = spread(1, 0);
    bomb.reachL = spread(0, -1);
    bomb.reachR = spread(0, 1);
}

/* 수정 - 2026-11-16 */
bool GameWorld::PlaceBomb(const C2S_Attack& request, const BombOwner& owner)
{
    return PlaceBomb(request, owner, nullptr);
}

bool GameWorld::PlaceBomb(const C2S_Attack& request, const BombOwner& owner, S2C_Attack* placed)
{
    if (request.size != sizeof(request) || request.type != C2S_ATTACK)
        return false;
    if (!owner.alive || owner.slot < 0 || owner.slot >= MAX_ROOM_PLAYER
        || owner.reach < 1 || owner.reach > 255 || !IsWalkable(owner.row, owner.col))
        return false;

    int limit = owner.maxBombs;
    if (mapId == MAP_FOREST) limit -= owner.apples;
    auto owned = std::count_if(bombs.begin(), bombs.end(),
        [&](const ServerBomb& bomb) { return bomb.ownerSlot == owner.slot; });
    if (owned >= limit) return false;

    bombs.push_back({nextBombId, owner.slot, owner.row, owner.col, owner.reach});
    if (placed) {
        placed->size = sizeof(*placed);
        placed->type = S2C_ATTACK;
        placed->bombId = nextBombId;
        placed->x = static_cast<unsigned char>(owner.col);
        placed->y = static_cast<unsigned char>(owner.row);
        placed->reach = static_cast<unsigned char>(owner.reach);
    }
    ++nextBombId;
    board[owner.row][owner.col].obstacle = 9;
    return true;
}

/* 수정 - 2026-11-23 */
bool GameWorld::TakeItem(ItemOwner& owner, S2C_ItemGet& packet)
{
    if (!owner.alive || owner.slot < 0 || owner.slot >= MAX_ROOM_PLAYER
        || !IsWalkable(owner.row, owner.col)) return false;
    Board& tile = board[owner.row][owner.col];
    ITEM_TYPE item = static_cast<ITEM_TYPE>(tile.hiddenItem);
    switch (item) {
    case ITEM_POWER: owner.reach = std::min(owner.reach + 1, 255); break;
    case ITEM_BOMB: owner.maxBombs = std::min(owner.maxBombs + 1, 255); break;
    case ITEM_SPEED: owner.speed = std::min(owner.speed + 0.1f, 1.5f); break;
    case ITEM_CLOCK:
        if (mapId != MAP_CITY) return false;
        owner.timeLeftMs += 5000;
        break;
    default: return false;
    }
    tile.hiddenItem = 0;
    packet.size = sizeof(packet);
    packet.type = S2C_ITEM_GET;
    packet.x = static_cast<unsigned char>(owner.col);
    packet.y = static_cast<unsigned char>(owner.row);
    packet.item = item;
    packet.bombReach = static_cast<unsigned char>(owner.reach);
    packet.maxBomb = static_cast<unsigned char>(owner.maxBombs);
    packet.speed = owner.speed;
    return true;
}

/* 수정 - 2026-11-25 */
// 원본 Bomb::Covers / TryHit의 십자 범위와 피해자 비트 마스크를 서버로 옮겼다.
void GameWorld::CheckHits(HitPlayer (&players)[MAX_ROOM_PLAYER],
    const std::function<void(const S2C_Hit&)>& broadcast)
{
    /* 수정 - 2026-12-03: 규칙 콜백 전에 이 틱의 피격 대상을 확정한다. */
    std::vector<S2C_Hit> hits;
    for (auto& bomb : bombs) {
        for (int slot = 0; slot < MAX_ROOM_PLAYER; ++slot) {
            HitPlayer& player = players[slot];
            unsigned bit = 1u << slot;
            if (player.id < 0 || !player.alive || player.invincibleTicks > 0
                || (bomb.hitMask & bit) || !bomb.Covers(player.row, player.col)) continue;
            bomb.hitMask |= bit;
            player.invincibleTicks = 10;
            S2C_Hit packet{};
            packet.size = sizeof(packet);
            packet.type = S2C_HIT;
            packet.victimId = player.id;
            packet.attackerId = bomb.ownerId;
            packet.cause = HIT_BOMB;
            hits.push_back(packet);
        }
    }
    for (const auto& packet : hits) if (broadcast) broadcast(packet);
}

/* 수정 - 2026-11-27 */
void GameWorld::StepTrain(HitPlayer* players,
    const std::function<void(const S2C_Train&)>& broadcast,
    const std::function<void(const S2C_Hit&)>& hit,
    const std::function<void(const S2C_ItemSpawn&)>& spawn)
{
    if (mapId != MAP_CITY) return;
    bool wasRunning = train.running;
    train.Tick();
    if (wasRunning != train.running && broadcast) {
        S2C_Train packet{};
        packet.size = sizeof(packet);
        packet.type = S2C_TRAIN;
        packet.spawned = train.running;
        broadcast(packet);
    }
    /* 수정 - 2026-11-30 */
    if (train.dropItems) DropTrainItems(spawn);
    if (!players) return;
    for (int slot = 0; slot < MAX_ROOM_PLAYER; ++slot) {
        auto& player = players[slot];
        unsigned bit = 1u << slot;
        if (player.id < 0 || !player.alive || player.invincibleTicks > 0
            || (train.hitMask & bit) || !train.Covers(player.row, player.col)) continue;
        train.hitMask |= bit;
        player.invincibleTicks = 10;
        S2C_Hit packet{};
        packet.size = sizeof(packet);
        packet.type = S2C_HIT;
        packet.victimId = player.id;
        packet.attackerId = -1; // 기차는 공격자 플레이어가 없다.
        packet.cause = HIT_TRAIN;
        if (hit) hit(packet); // 도시의 시간 5초 차감은 스테이지 규칙 담당 콜백
    }
}

/* 수정 - 2026-11-30 */
// 원본 CityStage::DropItems처럼 빈 칸 목록에서 중복 없이 최대 6칸을 선택한다.
void GameWorld::DropTrainItems(const std::function<void(const S2C_ItemSpawn&)>& spawn)
{
    std::vector<int> emptyTiles;
    for (int row = 0; row < MapTiles; ++row)
        for (int col = 0; col < MapTiles; ++col)
            if (board[row][col].obstacle == 0 && board[row][col].hiddenItem == ITEM_NONE)
                emptyTiles.push_back(row * MapTiles + col);
    S2C_ItemSpawn packet{};
    packet.size = sizeof(packet);
    packet.type = S2C_ITEM_SPAWN;
    while (packet.count < 6 && !emptyTiles.empty()) {
        size_t index = std::rand() % emptyTiles.size();
        int tile = emptyTiles[index];
        emptyTiles[index] = emptyTiles.back();
        emptyTiles.pop_back();
        int row = tile / MapTiles, col = tile % MapTiles;
        ITEM_TYPE item = static_cast<ITEM_TYPE>(std::rand() % 4 + 1); // 도시: 시계 포함
        board[row][col].hiddenItem = item;
        packet.drops[packet.count++] = {static_cast<unsigned char>(col),
            static_cast<unsigned char>(row), item};
    }
    if (packet.count > 0 && spawn) spawn(packet);
}

/* 수정 - 2026-12-04 */
bool GameWorld::CanMoveTo(int fromRow, int fromCol, int row, int col) const
{
    if (fromRow < 0 || fromRow >= MapTiles || fromCol < 0 || fromCol >= MapTiles
        || row < 0 || row >= MapTiles || col < 0 || col >= MapTiles) return false;
    if (std::abs(row - fromRow) + std::abs(col - fromCol) > 1) return false;
    if (board[row][col].obstacle == 0) return true;
    // 현재 발밑에 설치된 물풍선은 그 칸 안에 머무는 동안만 허용한다.
    // 빈 칸으로 빠져나간 뒤에는 출발 좌표가 달라져 다시 진입할 수 없다.
    return row == fromRow && col == fromCol && board[row][col].obstacle == 9;
}
