#pragma once
#include "Common.h"

enum class BitmapID {
    // UI
    Login,
    SelectStage,
    P1Check,
    P2Check,
    GameUI,
    GameEnd,
    // 물풍선
    BombSet,
    BombCenter,
    BombUp,
    BombDown,
    BombLeft,
    BombRight,
    // 숲
    ForestTileMax,
    ForestObstacle1,
    ForestObstacle2,
    ForestObstacle3,
    ForestObstacle4,
    ForestObstacle5,
    ForestTree,
    ForestApple,
    ForestAppleBox,
    // 도시
    CityTileMax,
    CityTrain,
    CityBuilding1,
    CityBuilding2,
    CityBuilding3,
    CityObstacles,
    CityTrashbox,
    CityBlinkerOff,
    CityBlinkerOn,
    CityClock,
    // 얼음
    IceTileMax,
    IceBlock1,
    IceBlock2,
    IceObstacles,
    Heart,
    // 플레이어 (색상은 Player가 자기 복사본을 만들어 입힌다)
    Player,
    PlayerMask,
    PlayerDie,
    // 아이템
    ItemPower,
    ItemBombCount,
    ItemSpeed,
    // 로비
    LobbyBg,        // 배경
    LobbyTiles,     // 열린 칸, X 칸
    LobbyMaps,      // 맵 아이콘
    LobbySprites,   // 아이콘, 숫자 (알파)
    // 대기방
    RoomBg,         // 배경
    RoomSprites,    // 배찌, 체크 (알파)

    Count
};

class ResourceManager {
public:
    static void LoadAll(HINSTANCE hInst);
    static void UnloadAll();
    static HBITMAP Get(BitmapID id) { return sBitmaps[static_cast<int>(id)]; }
    // 색깔별 물풍선 그림 (12/5). 범위 밖이면 기본 그림
    static HBITMAP GetBombSprite(int color);

private:
    static HBITMAP sBitmaps[static_cast<int>(BitmapID::Count)];
};
