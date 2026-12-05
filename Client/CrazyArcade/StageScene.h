#pragma once
#include "Scene.h"
#include "TileMap.h"
#include "../../Common/protocol.h"
#include "Player.h"
#include "Bomb.h"
#include <array>

// 세 스테이지가 공유하는 대전 규칙: 2인 이동/물풍선/아이템/승패/공통 HUD.
// 스테이지별 맵, 피격 규칙, 승리 조건, 그리기는 파생 클래스가 채운다.
// 온라인 모드에서는 서버가 판정하고 클라는 그리기만 한다
class StageScene : public Scene {
public:
    StageScene();
    bool OnBlockBreak(const S2C_BlockBreak& packet);
    /* 수정 - 2026-11-24 */
    bool OnItemGet(const S2C_ItemGet& packet);
    /* 수정 - 2026-11-26 */
    /* 수정 - 2026-11-28 */
    /* 수정 - 2026-12-01 */
    virtual bool OnItemSpawn(const S2C_ItemSpawn&) { return false; }
    virtual bool OnTrain(const S2C_Train&) { return false; }
    bool OnHit(const S2C_Hit& packet);
    bool OnExplode(const S2C_Explode& packet);
    bool OnAttack(const S2C_Attack& packet);
    void ApplyMapInfo(const S2C_MapInfo& packet);

    void OnEnter() override;
    void Update(float deltaTime) override;
    void FixedUpdate() override;
    void Render(HDC hdc) override;

    // ClockItem 효과. 시간제가 아닌 스테이지는 무시
    virtual void AddTime(Player& player, int seconds) {}

protected:
    // 맵 구성 (OnEnter에서 호출)
    virtual void BuildMap(TileMap& map) = 0;
    // {col, row}
    virtual POINT GetSpawnTile(int playerIndex) const = 0;
    // 스테이지 전용 로직 (기차, 타이머, 사과 바구니 등)
    virtual void OnFixedUpdate() {}

    virtual bool CanPlaceBomb(const Player& player) const;
    // 상대 물풍선에 맞았을 때 스테이지별 페널티
    virtual void OnNetworkFixedUpdate() {}
    virtual void OnNetworkItemRemoved(int row, int col) {}
    virtual void OnNetworkMapReset() {}
    virtual void OnPlayerHit(Player& victim, Player& attacker) = 0;
    // 물줄기가 부서지지 않는 장애물에 막혔을 때
    virtual void OnFlameBlocked(Tile& tile, Player& owner) {}

    virtual void RenderBackground(HDC hdc) = 0;
    // 타일/장애물/플레이어를 행 순서로 그려 앞뒤가 맞게 겹치도록 한다
    virtual void RenderMap(HDC hdc) = 0;
    virtual void RenderHud(HDC hdc) {}
    // 온라인 HUD (S2C_StageState 값으로)
    virtual void RenderOnlineHud(HDC hdc) {}

    // 온라인 플레이어 카드: 시작 모서리 쪽 (0 왼위, 1 오른위, 2 왼아래, 3 오른아래)
    static RECT OnlineCardRect(int slot);
    // 카드 바탕·초상화·이름을 그리고 내용 칸을 돌려준다
    RECT DrawOnlineCard(HDC hdc, int slot) const;
    // 탈락이면 카드를 어둡게
    void DrawOnlineCardOut(HDC hdc, int slot) const;
    // 맵 양옆 가운데: 왼쪽 스테이지 규칙, 오른쪽 남은 인원
    void DrawOnlineStageInfo(HDC hdc, const wchar_t* title, const wchar_t* sub,
        std::initializer_list<const wchar_t*> rules) const;

    void EndGame(int winnerIndex);
    bool IsGameOver() const { return mWinner >= 0; }

    Player& GetPlayer(int index) { return *mPlayers[index]; }
    Player& GetOpponent(const Player& player) { return *mPlayers[1 - player.GetIndex()]; }
    int CountBombs(const Player& owner) const;

    // RenderMap 도중 (row, col)에 서 있는 플레이어를 그린다
    void RenderPlayersAt(HDC hdc, int row, int col) const;

    bool IsOnline() const { return mOnline; }

    static constexpr int PlayerCount = 2;   // 한 컴퓨터 2인 모드
    static constexpr int MaxPlayers = 4;    // 온라인 최대 인원
    TileMap mMap;
    std::unique_ptr<Player> mPlayers[MaxPlayers];

private:
    bool mOnline = false;

    // 온라인 이동 입력
    void UpdateOnlineInput();
    int mInputOrder[4] = { 0, 1, 2, 3 };   // 최근에 누른 방향 순서
    INPUT_DIR mSentDir = IN_NONE;          // 마지막으로 서버에 보낸 방향

    void PlaceBomb(Player& player);
    void UpdateBombs();
    void PickUpItem(Player& player);
    void RenderCommonHud(HDC hdc) const;
    void RenderResult(HDC hdc) const;

    // 12/5 (김동연) 자리별 물풍선 색. 캐릭터 색을 따르고, 같은 색이 겹치면 남은 색을 준다
    std::array<int, MaxPlayers> mBalloonColors;
    std::vector<std::unique_ptr<Bomb>> mBombs;
    struct NetworkBomb : S2C_Attack {
        NetworkBomb(const S2C_Attack& packet, int color) : S2C_Attack(packet), color(color) {}
        int color;   // 놓은 사람의 물풍선 색
        bool exploding = false;
        float remaining = 0.5f;
        unsigned char up = 0, down = 0, left = 0, right = 0;
    };
    std::vector<NetworkBomb> mNetworkBombs;
    int mWinner = -1;

    // 12/4 온라인 안내: 내가 탈락하면 관전 띠, 연결이 끊기면 안내 창 (확인하거나 8초 뒤 로그인 화면)
    void RenderOnlineOverlay(HDC hdc) const;
    bool UpdateConnectionLost();   // 끊겼으면 true
    bool        mLost = false;
    ULONGLONG   mLostAt = 0;
    std::wstring mLostReason;

    // 11/24 결과 화면 (S2C_GameOver를 받으면): 내 승/패 배너, 참가자별 결과, 끝난 이유
    void RenderOnlineResult(HDC hdc) const;
    bool mResultSoundPlayed = false;
    // 11/25 결과 화면이 뜬 시각: 처음 1초는 입력을 받지 않고, 10초 뒤에는 자동으로 대기방으로
    ULONGLONG mResultShownAt = 0;
};
