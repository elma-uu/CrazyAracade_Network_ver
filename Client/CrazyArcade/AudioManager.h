#pragma once

namespace Audio {
    /* 수정 - 2026-12-05 */
    int MusicVolume();
    int EffectVolume();
    bool IsMuted();
    void SetMusicVolume(int percent);
    void SetEffectVolume(int percent);
    void SetMuted(bool muted);
    bool Initialize();
    void PlayEffect(const char* filename);
    void PlayMusic(const char* filename);
    void StopMusic();
    void Update();
    void Shutdown();
}
