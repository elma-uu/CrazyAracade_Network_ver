#include "CityStage.h"
#include "AudioManager.h"
#include "Gfx.h"
#include "GameClient.h"

namespace {
    // 도시 전용 장애물 코드
    constexpr int kBuildingBody = 2;  // 건물이 차지하는 칸 (그림은 건물 기준 칸에서 그림)
    constexpr int kBuilding1 = 3;
    constexpr int kBuilding2 = 4;
    constexpr int kBuilding3 = 5;
    constexpr int kBlinker = 6;       // 신호등: 기차가 오면 꺼진다

    // 블록(1)의 그림: 1 = 가로등, 2 = 쓰레기통
    constexpr int kLamp = 1;
    constexpr int kTrash = 2;

    constexpr int kDropCount = 6;
    const RECT kMapClip = { 320, 0, 1125, 1000 };  // 기차가 맵 밖으로 삐져나오지 않게

    const TileMap::Layout kLayout = {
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

    // 블록 그림 배치 {row, col, variant}
    struct Placement { int row, col, variant; };
    const Placement kBoxVariants[] = {
        { 4, 7, kLamp },  { 4, 8, kTrash },  { 4, 11, kTrash },  { 4, 12, kLamp },
        { 18, 7, kLamp }, { 18, 8, kTrash }, { 18, 11, kTrash }, { 18, 12, kLamp },
    };
}

void CityStage::BuildMap(TileMap& map)
{
    map.Load(kLayout);
    for (const Placement& p : kBoxVariants) map.At(p.row, p.col).variant = p.variant;
}

POINT CityStage::GetSpawnTile(int playerIndex) const
{
    return playerIndex == 0 ? POINT{ 8, 5 } : POINT{ 11, 14 };
}

void CityStage::AddTime(Player& player, int seconds)
{
    mTimeLeft[player.GetIndex()] += seconds;
}

void CityStage::OnFixedUpdate()
{
    mTrain.FixedUpdate();
    if (mTrain.ShouldDropItems()) DropItems();

    for (auto& item : mFloatingItems) item->FixedUpdate();
    mFloatingItems.erase(std::remove_if(mFloatingItems.begin(), mFloatingItems.end(),
        [](const std::unique_ptr<FloatingItem>& item) { return item->IsDead(); }), mFloatingItems.end());

    for (int i = 0; i < PlayerCount; ++i) {
        Player& player = GetPlayer(i);
        if (mTrain.TryHit(player, TileMap::TileCenter(player.GetRow(), player.GetCol()))) {
            mTimeLeft[i] -= 5;
            player.Hit();
            Audio::PlayEffect("Die.wav");
        }
    }

    mElapsedMs += Config::FixedStepMs;
    if (mElapsedMs >= 1000) {
        mElapsedMs -= 1000;
        for (int& time : mTimeLeft) --time;
    }
    CheckTimeOver();
}

void CityStage::DropItems()
{
    std::vector<POINT> emptyTiles;  // {col, row}
    for (int row = 0; row < TileMap::Size; ++row)
        for (int col = 0; col < TileMap::Size; ++col)
            if (mMap.At(row, col).obstacle == Obstacle::Empty && mMap.At(row, col).item == ItemType::None)
                emptyTiles.push_back({ col, row });

    POINT origin = mTrain.GetDropOrigin();
    for (int i = 0; i < kDropCount && !emptyTiles.empty(); ++i) {
        size_t index = rand() % emptyTiles.size();
        POINT target = emptyTiles[index];
        emptyTiles[index] = emptyTiles.back();
        emptyTiles.pop_back();
        mFloatingItems.push_back(std::make_unique<FloatingItem>(Item::Random(true), origin, target.y, target.x, mMap));
    }
}

void CityStage::CheckTimeOver()
{
    if (mTimeLeft[0] <= 0) EndGame(1);
    else if (mTimeLeft[1] <= 0) EndGame(0);
}

void CityStage::OnPlayerHit(Player& victim, Player&)
{
    mTimeLeft[victim.GetIndex()] -= 2;
    CheckTimeOver();
}

void CityStage::RenderBackground(HDC hdc)
{
    Gfx::DrawOpaque(hdc, BitmapID::CityTileMax, Config::MapOriginX, Config::MapOriginY, 800, 803, 0, 3, 1400, 1400);
}

void CityStage::RenderMap(HDC hdc)
{
    SaveDC(hdc);
    IntersectClipRect(hdc, kMapClip.left, kMapClip.top, kMapClip.right, kMapClip.bottom);

    for (int row = 0; row < TileMap::Size; ++row) {
        for (int col = 0; col < TileMap::Size; ++col) {
            const Tile& tile = mMap.At(row, col);
            POINT c = TileMap::TileCenter(row, col);
            int left = c.x - Config::TileHalf;

            switch (tile.obstacle) {
            case Obstacle::Box:
                if (tile.variant == kLamp)
                    Gfx::Draw(hdc, BitmapID::CityObstacles, left, c.y - 90, 40, 112, 560, 0, 40, 112);
                else if (tile.variant == kTrash)
                    Gfx::Draw(hdc, BitmapID::CityTrashbox, c.x - 25, c.y - 25, 50, 50, 0, 0, 64, 64);
                break;
            case kBuilding1: Gfx::Draw(hdc, BitmapID::CityBuilding1, left, c.y - 120, 80, 140, 0, 0, 68, 149); break;
            case kBuilding2: Gfx::Draw(hdc, BitmapID::CityBuilding2, left, c.y - 140, 80, 160, 0, 0, 68, 166); break;
            case kBuilding3: Gfx::Draw(hdc, BitmapID::CityBuilding3, left, c.y - 120, 80, 140, 0, 0, 68, 109); break;
            case kBlinker: {
                BitmapID light = mTrain.IsRunning() ? BitmapID::CityBlinkerOff : BitmapID::CityBlinkerOn;
                Gfx::Draw(hdc, light, left, c.y - 90, 40, 110, 0, 0, 40, 110);
                break;
            }
            default: break;
            }

            // 기차는 선로 줄(10행)을 그릴 차례에 그려 위아래 오브젝트와 겹침 순서를 맞춘다
            if (row == 10 && col == 0) mTrain.Render(hdc);

            mMap.RenderItemAt(hdc, row, col);
            RenderPlayersAt(hdc, row, col);
        }
    }
    for (const auto& item : mFloatingItems) item->Render(hdc);

    RestoreDC(hdc, -1);
}

void CityStage::RenderHud(HDC hdc)
{
    const int iconX[PlayerCount] = { 100, 1255 };
    for (int i = 0; i < PlayerCount; ++i) {
        Gfx::Draw(hdc, BitmapID::CityClock, iconX[i], 250, 40, 46, 0, 0, 40, 46);
        Gfx::DrawOutlinedText(hdc, iconX[i] + 55, 250, std::to_wstring(mTimeLeft[i]));
    }
}

// 12/1 온라인 도시 HUD: 자리마다 남은 시간 (서버가 1초마다 S2C_StageState로 보내 준다)
// 시계 아이콘 + 초, 아래에 30초 기준 막대. 10초 이하면 빨갛게
void CityStage::RenderOnlineHud(HDC hdc)
{
    constexpr int kStartSeconds = 30;   // 서버 도시 시작 시간
    const GameClient::GameStartInfo& start = GameClient::GameStart();

    DrawOnlineStageInfo(hdc, L"도시", L"시간 버티기", {
        L"각자 30초로 시작",
        L"물풍선에 맞으면 -2초",
        L"기차에 치이면 -5초",
        L"시계 아이템은 +5초",
        L"0초가 되면 탈락" });

    for (int i = 0; i < MaxPlayers; i++) {
        if (!start.players[i].exist) continue;

        RECT body = DrawOnlineCard(hdc, i);
        const GameClient::StageView& s = GameClient::Stage(i);

        // 서버 상태를 받기 전에는 시작 시간으로
        int seconds = GameClient::HasStageState() ? s.timeLeft : kStartSeconds;
        if (seconds < 0) seconds = 0;
        const bool danger = seconds <= 10;
        const COLORREF color = danger ? RGB(255, 110, 110) : RGB(255, 230, 0);

        // 시계 아이콘과 남은 초
        int top = body.top + 8;
        Gfx::Draw(hdc, BitmapID::CityClock, body.left + 18, top, 40, 46, 0, 0, 40, 46);
        RECT text = { body.left + 70, top, body.right - 18, top + 46 };
        Gfx::DrawPixelText(hdc, text, L"남은 시간", RGB(255, 255, 255), Gfx::Align::Left, 20);
        Gfx::DrawPixelText(hdc, text, std::to_wstring(seconds) + L"초", color, Gfx::Align::Right, 32);

        // 남은 시간 막대 (시계로 30초를 넘으면 꽉 찬 채로)
        RECT bar = { body.left + 18, top + 60, body.right - 18, top + 78 };
        Gfx::FillAlpha(hdc, bar, RGB(0, 0, 0), 120);
        int filled = (bar.right - bar.left) * (seconds > kStartSeconds ? kStartSeconds : seconds) / kStartSeconds;
        if (filled > 0) {
            RECT fill = { bar.left, bar.top, bar.left + filled, bar.bottom };
            Gfx::FillAlpha(hdc, fill, danger ? RGB(230, 60, 60) : RGB(80, 200, 255), 220);
        }
        Gfx::DrawRoundFrame(hdc, bar, 4, RGB(90, 170, 240), 1);

        DrawOnlineCardOut(hdc, i);
    }
}

/* 수정 - 2026-11-28 */
bool CityStage::OnTrain(const S2C_Train& packet)
{
    if (!IsOnline() || packet.size != sizeof(packet) || packet.type != S2C_TRAIN)
        return false;
    mTrain.SetNetworkRunning(packet.spawned);
    return true;
}

void CityStage::OnNetworkFixedUpdate()
{
    mTrain.UpdateNetwork();
    for (auto& item : mFloatingItems) item->FixedUpdate();
    mFloatingItems.erase(std::remove_if(mFloatingItems.begin(), mFloatingItems.end(),
        [](const auto& item) { return item->IsDead(); }), mFloatingItems.end());
}

/* 수정 - 2026-12-01 */
bool CityStage::OnItemSpawn(const S2C_ItemSpawn& packet)
{
    if (!IsOnline() || packet.size != sizeof(packet) || packet.type != S2C_ITEM_SPAWN
        || packet.count > 6) return false;
    // 전부 확인한 뒤 반영하여 잘못된 패킷의 일부만 화면에 남지 않게 한다.
    for (int i = 0; i < packet.count; ++i) {
        const auto& drop = packet.drops[i];
        if (!TileMap::InBounds(drop.y, drop.x) || drop.item < ITEM_POWER || drop.item > ITEM_CLOCK)
            return false;
        for (int j = 0; j < i; ++j)
            if (drop.x == packet.drops[j].x && drop.y == packet.drops[j].y) return false;
    }
    for (int i = 0; i < packet.count; ++i) {
        const auto& drop = packet.drops[i];
        OnNetworkItemRemoved(drop.y, drop.x);
        mMap.At(drop.y, drop.x).item = ItemType::None;
        mFloatingItems.push_back(std::make_unique<FloatingItem>(static_cast<ItemType>(drop.item),
            mTrain.GetDropOrigin(), drop.y, drop.x, mMap));
    }
    return true;
}

void CityStage::OnNetworkItemRemoved(int row, int col)
{
    // 비행 중 획득한 아이템이 착지하면서 다시 나타나지 않도록 제거한다.
    mFloatingItems.erase(std::remove_if(mFloatingItems.begin(), mFloatingItems.end(),
        [&](const auto& item) { return item->Targets(row, col); }), mFloatingItems.end());
}

void CityStage::OnNetworkMapReset()
{
    mFloatingItems.clear();
    mTrain.SetNetworkRunning(false);
}
