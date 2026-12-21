#pragma once

#include <cstdint>
#include <string>

namespace survival_shield {

struct CustomAudioStatus {
    bool playing = false;
    bool paused = false;
    double currentSec = 0.0;
    double durationSec = 0.0;
    std::wstring currentFile;
    std::wstring lastError;
};

// Windows Media Foundation (IMFSourceReader) + WASAPI audio render engine.
// Hosted exclusively in SurvivalShieldLoader.exe (never injected into DOOM) to
// decode .mp3 / .wav / .flac / .m4a / .aac / .wma cleanly, seek to startSec,
// apply smooth cosine fades, and loop sample-accurately from loopEndSec back
// to (startSec > 0 ? startSec : 1.0s).
class CustomAudioPlayer {
public:
    CustomAudioPlayer();
    ~CustomAudioPlayer();

    CustomAudioPlayer(const CustomAudioPlayer&) = delete;
    CustomAudioPlayer& operator=(const CustomAudioPlayer&) = delete;

    bool Play(const std::wstring& filePath,
              double startSec,
              bool loopEnabled,
              double loopEndSec,
              float volume01,
              std::uint32_t fadeInMs = 300U);
    void Seek(double targetSec);
    void SetPaused(bool paused);
    void SetVolume(float volume01);
    void UpdateLoopParams(double startSec, bool loopEnabled, double loopEndSec);
    void FadeOutAndStop(std::uint32_t fadeOutMs = 700U);
    void StopImmediate();

    CustomAudioStatus GetStatus() const;

    // Fast synchronous duration probe via IMFSourceReader (returns <= 0 on failure).
    static double ProbeDurationSec(const std::wstring& filePath);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

} // namespace survival_shield
