#pragma once

#include <filesystem>
#include <string>

namespace survival_shield {

struct DlcState {
    bool known = false;
    bool dlc1Owned = false;
    bool hadDlc1Files = false;
    std::string source = "unknown";
};

// Persistent DLC ownership cache path (%LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\dlc_state.json).
std::filesystem::path DlcStatePath();

// Returns true when at least one DLC1 campaign map archive (*.resources) exists
// under <gameDir>\base\game\dlc.
bool DetectDlc1FilesOnDisk(const std::filesystem::path& gameDir);

// Loads previously verified DLC ownership state (default: known=false).
DlcState LoadDlcState(const std::filesystem::path& path);

// Atomically persists verified DLC ownership state for the launcher/menu generator.
bool SaveDlcState(const std::filesystem::path& path, const DlcState& state);

// Combines live engine entitlement state, disk presence, and active DLC1 map check.
bool ResolveDlc1Availability(bool engineKnown,
                             bool engineOwned,
                             bool hasDiskFiles,
                             bool inDlc1Map) noexcept;

} // namespace survival_shield
