#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <filesystem>

namespace survival_shield {

class RocolaConfigStore;
class CustomAudioPlayer;
struct MusicIpcState;

// Hosted inside SurvivalShieldLoader.exe alongside HudOverlay (opened via F9,
// Extras -> Rocola inside DOOM, or --rocola). Renders an interactive Ripatorium
// 3.0-styled jukebox UI over GDI+ and coordinates CustomAudioPlayer + Wwise IPC.
class RocolaHost {
public:
    RocolaHost();
    ~RocolaHost();

    RocolaHost(const RocolaHost&) = delete;
    RocolaHost& operator=(const RocolaHost&) = delete;

    bool Initialize(const std::filesystem::path& binaryDir,
                    HANDLE gameProcess,
                    bool standalone = false);
    void Shutdown();

    void Open(bool forceForeground = true);
    void Close(bool returnFocusToGame = true);
    void Toggle();
    bool IsOpen() const noexcept;

    // Called every ~33 ms from the loader's UI thread timer (and during standalone loop).
    void Tick();

    HWND Hwnd() const noexcept;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

// Standalone blocking entry point for `SurvivalShieldLoader.exe --rocola`.
int RunRocolaStandalone(const std::filesystem::path& binaryDir);

// Offscreen preview generator for `--rocola-preview <outDir>` QA verification.
int RenderRocolaPreviewPngs(const std::filesystem::path& outDir,
                            const std::filesystem::path& fontDir);

} // namespace survival_shield
