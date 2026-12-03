#pragma once

// 12/2 서버 이벤트 기반 효과음
// S2C_StageState를 받기 전·후 값을 비교해 어떤 소리를 낼지 고른다.
// 판정은 서버가 하고, 클라는 바뀐 값만 보고 소리를 낸다 (화면 밖 계산 없음).
// Windows 헤더 없이 테스트할 수 있게 값만 받는다.
namespace StageSound {

    enum class Effect { None, Gain, Out };

    struct Snapshot {
        int  apple = 0, appleBox = 0, heart = 0, timeLeft = 0;
        bool alive = true;
    };

    // 한 자리의 변화로 낼 소리. 탈락이 가장 먼저
    //  Out : 살아 있다가 탈락 (누구든)
    //  Gain: 내 사과·사과상자·남은 시간이 늘었을 때 (사과 줍기·뺏기·저장·시계 아이템)
    // 잃는 쪽(맞아서 사과·하트·시간 감소)은 S2C_Hit 피격 효과음이 따로 있어서 여기서는 내지 않는다
    inline Effect Pick(const Snapshot& before, const Snapshot& after, bool mine)
    {
        if (before.alive && !after.alive) return Effect::Out;
        if (!mine || !after.alive) return Effect::None;
        if (after.apple > before.apple)       return Effect::Gain;
        if (after.appleBox > before.appleBox) return Effect::Gain;
        if (after.timeLeft > before.timeLeft) return Effect::Gain;
        return Effect::None;
    }

    // 한 패킷(최대 4자리)에서 소리는 하나만: Out > Gain
    inline Effect Merge(Effect a, Effect b)
    {
        if (a == Effect::Out || b == Effect::Out) return Effect::Out;
        if (a == Effect::Gain || b == Effect::Gain) return Effect::Gain;
        return Effect::None;
    }

    inline const char* FileOf(Effect e)
    {
        switch (e) {
        case Effect::Out:  return "Die.wav";
        case Effect::Gain: return "Acting.wav";
        default:           return nullptr;
        }
    }
}
