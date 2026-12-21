#pragma once

#include <cstdint>
#include <type_traits>

namespace survival_shield {

// Dedicated bidirectional shared memory section between SurvivalShield.dll (in game)
// and SurvivalShieldLoader.exe (Rocola UI + Media Foundation / WASAPI custom audio).
// Keeping this separate from Local\HellwalkerHudState preserves v1/v2 HUD compat.
constexpr wchar_t kMusicIpcName[] = L"Local\\HellwalkerMusicIpc";
constexpr std::uint32_t kMusicIpcMagic = 0x48574D31U; // "HWM1"
constexpr std::uint32_t kMusicIpcVersion = 1U;

struct MusicIpcState {
    std::uint32_t magic;
    std::uint32_t version;

    // --- DLL -> Loader (written solely by SurvivalShield.dll) ---
    std::uint64_t dllHeartbeatMs;
    std::uint64_t rocolaOpenReqSeq;     // Incremented when Extras -> Rocola is pressed
    std::uint64_t customPlaySeq;        // Incremented to start / restart a custom track
    std::uint32_t customActive;         // 0 = stop/fade out, 1 = play custom track
    std::uint32_t customLoopEnabled;    // 0/1
    std::uint32_t customFadeMs;         // fade in/out duration in ms
    std::uint32_t dlc1Owned;            // 0/1 live DLC1 ownership
    std::uint32_t inStoryGameplay;      // 0/1 in playable story mission
    std::uint32_t reservedDll0;
    double customStartSec;              // >= 0.0
    double customLoopEndSec;            // <= 0.0 means natural track EOF
    char customFileUtf8[520];           // UTF-8 filename or full path

    // --- Loader -> DLL (written solely by SurvivalShieldLoader.exe) ---
    std::uint64_t loaderHeartbeatMs;
    std::uint64_t configReloadSeq;          // Incremented when music_rocola.json changes
    std::uint64_t previewOfficialSeq;       // Incremented when official preview changes
    std::uint32_t rocolaVisible;            // 0/1
    std::uint32_t previewOfficialActive;    // 0/1 request Wwise official track preview
    std::uint32_t previewOfficialSwitchId;  // Wwise music_titan_switch ID
    std::uint32_t previewOfficialStateId;   // Wwise music_titan_states ID
    std::uint32_t previewCustomActive;      // 0/1 mute vanilla Wwise while previewing MP3/WAV
    std::uint32_t reservedLoader0;
};

static_assert(std::is_trivially_copyable_v<MusicIpcState>,
              "MusicIpcState must be trivially copyable for shared memory IPC");

} // namespace survival_shield
