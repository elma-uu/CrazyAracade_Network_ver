#pragma once
#include "Scene.h"

struct S2C_MapInfo;
struct S2C_Attack;
struct S2C_Explode;
struct S2C_BlockBreak;
struct S2C_ItemGet;
struct S2C_Hit;
struct S2C_Train;
struct S2C_ItemSpawn;

enum class SceneType { Title, Login, Lobby, Room, Select, Forest, City, Ice, Count };

class SceneManager {
public:
    template <typename T>
    static void Register(SceneType type)
    {
        sFactories[static_cast<int>(type)] = [] { return std::unique_ptr<Scene>(new T()); };
    }

    // 전환은 현재 프레임이 끝난 뒤 적용된다 (Update 도중 자기 자신이 파괴되는 일 방지).
    // 씬은 진입할 때마다 새로 생성되므로 이전 판의 상태가 남지 않는다.
    static void ChangeScene(SceneType type);
    static bool OnBlockBreak(const S2C_BlockBreak& packet);
    /* 수정 - 2026-11-24 */
    static bool OnItemGet(const S2C_ItemGet& packet);
    /* 수정 - 2026-11-26 */
    static bool OnHit(const S2C_Hit& packet);
    /* 수정 - 2026-11-28 */
    static bool OnTrain(const S2C_Train& packet);
    /* 수정 - 2026-12-01 */
    static bool OnItemSpawn(const S2C_ItemSpawn& packet);
    static bool OnExplode(const S2C_Explode& packet);
    static bool OnAttack(const S2C_Attack& packet);
    static bool OnMapInfo(const S2C_MapInfo& packet);

    static void Update(float deltaTime);
    static void FixedUpdate();
    static void Render(HDC hdc);
    static void Release();

    // 이번 프레임에 씬이 바뀌었으면 true (고정 스텝 누적 시간 초기화용)
    static bool ApplyPendingChange();

private:
    static std::function<std::unique_ptr<Scene>()> sFactories[static_cast<int>(SceneType::Count)];
    static std::unique_ptr<Scene> sActive;
    static SceneType sPending;
    static bool sHasPending;
};
