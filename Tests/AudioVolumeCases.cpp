#include "../Client/CrazyArcade/AudioManager.h"
#include <cstdio>

// 수정 - 2026-12-05: 무음 빌드와 FMOD 빌드 양쪽에서 실행한다.
int main()
{
    int failures = 0;
    auto check = [&](const char* name, bool ok) {
        std::printf("%s %s\n", name, ok ? "PASS" : "FAIL");
        if (!ok) ++failures;
    };
    Audio::SetMusicVolume(-10);
    Audio::SetEffectVolume(200);
    check("VOLUME-01", Audio::MusicVolume() == 0 && Audio::EffectVolume() == 100);
    Audio::SetMusicVolume(30);
    Audio::SetEffectVolume(70);
    Audio::SetMuted(true);
    check("VOLUME-02", Audio::IsMuted() && Audio::MusicVolume() == 30 && Audio::EffectVolume() == 70);
    if (!Audio::Initialize()) return 10;
    Audio::PlayMusic("Menu.wav");
    Audio::PlayEffect("Ballon.wav");
    Audio::Update();
    Audio::SetMusicVolume(40);
    check("VOLUME-03", Audio::IsMuted() && Audio::MusicVolume() == 40 && Audio::EffectVolume() == 70);
    Audio::StopMusic();
    Audio::Shutdown();
    Audio::SetMuted(false);
    check("VOLUME-04", !Audio::IsMuted() && Audio::MusicVolume() == 40 && Audio::EffectVolume() == 70);
    Audio::SetMuted(true);
    check("VOLUME-05", Audio::Initialize());
    Audio::Shutdown();
    Audio::Shutdown();
    return failures;
}
