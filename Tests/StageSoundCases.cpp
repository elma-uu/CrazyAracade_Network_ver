// 12/2 서버 이벤트 기반 효과음 고르기 확인
// 빌드:
//   cl /nologo /utf-8 /EHsc /std:c++17 Tests\StageSoundCases.cpp
//   StageSoundCases.exe
#include "../Client/CrazyArcade/StageSound.h"
#include <cstdio>
#include <cstring>

using namespace StageSound;

static int failed = 0;
static void check(const char* id, bool passed)
{
    printf("%s %s\n", id, passed ? "PASS" : "FAIL");
    if (!passed) failed++;
}

int main()
{
    Snapshot base;
    base.apple = 1; base.appleBox = 2; base.heart = 3; base.timeLeft = 20;

    Snapshot same = base;
    check("no change -> none", Pick(base, same, true) == Effect::None);

    Snapshot apple = base; apple.apple = 3;
    check("my apple up (pick up / steal) -> gain", Pick(base, apple, true) == Effect::Gain);
    check("other's apple up -> none", Pick(base, apple, false) == Effect::None);

    Snapshot deposit = base; deposit.apple = 0; deposit.appleBox = 3;
    check("my deposit (apple down, box up) -> gain", Pick(base, deposit, true) == Effect::Gain);

    Snapshot clock = base; clock.timeLeft = 25;
    check("my clock item (+5s) -> gain", Pick(base, clock, true) == Effect::Gain);

    Snapshot tick = base; tick.timeLeft = 19;
    check("city 1s tick -> none (no sound every second)", Pick(base, tick, true) == Effect::None);

    Snapshot lost = base; lost.apple = 0; lost.heart = 2; lost.appleBox = 1;
    check("losing apple/heart/box -> none (hit sound is S2C_Hit)", Pick(base, lost, true) == Effect::None);

    Snapshot out = base; out.alive = false; out.apple = 5;
    check("someone out -> out (mine or not)", Pick(base, out, true) == Effect::Out && Pick(base, out, false) == Effect::Out);

    Snapshot outBefore = base; outBefore.alive = false;
    Snapshot stillOut = outBefore; stillOut.timeLeft = 30;
    check("already out -> none", Pick(outBefore, stillOut, true) == Effect::None);

    check("merge: out wins over gain", Merge(Effect::Gain, Effect::Out) == Effect::Out && Merge(Effect::Out, Effect::None) == Effect::Out);
    check("merge: gain over none", Merge(Effect::None, Effect::Gain) == Effect::Gain && Merge(Effect::None, Effect::None) == Effect::None);

    check("files: Die.wav / Acting.wav / none",
          std::strcmp(FileOf(Effect::Out), "Die.wav") == 0 && std::strcmp(FileOf(Effect::Gain), "Acting.wav") == 0 &&
          FileOf(Effect::None) == nullptr);

    printf(failed == 0 ? "ALL PASS\n" : "FAILED: %d\n", failed);
    return failed;
}
