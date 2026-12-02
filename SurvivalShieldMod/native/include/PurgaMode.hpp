#pragma once

#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace survival_shield {

// Normalizes a campaign save slot name (e.g., "SAVE_SLOT_0", "CampaignSlot1")
// to a trimmed uppercase ASCII key. Returns empty string if invalid/empty.
std::string NormalizePurgaSlotKey(std::string_view rawSlot);

// Normalizes an idAI instance/entityDef name by lowercasing, normalizing
// slashes, stripping optional entityDef prefixes, and removing a trailing
// numeric instance suffix ("_<digits>").
std::string NormalizePurgaEntityName(std::string_view rawEntityName);

// Decides whether an AI spawned during Purga difficulty should receive a
// twin spawn.
//   - Returns true for Champions (banner flag), Banner/Essence Leaders,
//     Arena Mini-Bosses (vagary_boss, komodo_boss, agaddon_hunter_boss, etc.),
//     and dynamically Empowered encounter spawns.
//   - Strictly returns false for scripted story bosses (ai/boss/*: Kreed Maykr,
//     Prince Ahzrak, Witch, Cthulhu Mecha), Atlan/Dragon Titans (ai/titan/*),
//     mounts, clones, turrets, and ability/hazard helper entities.
bool ShouldClonePurgaBoss(std::string_view rawEntityName, bool isEmpoweredSpawn);

// Persistent per-save-slot Purga difficulty registry stored under
// %LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\purga_slots.json so vanilla
// DOOM save files remain 100% Nightmare-compatible on disk.
class PurgaSlotStore {
public:
    explicit PurgaSlotStore(std::wstring filePath = {});

    void SetPath(std::wstring filePath);
    const std::wstring& Path() const noexcept { return path_; }

    bool Load();
    bool Save() const;

    // Sets or clears Purga mode for a save slot key and persists to disk.
    // Returns true if the stored state changed.
    bool SetSlotPurga(std::string_view rawSlot, bool isPurga);
    bool IsSlotPurga(std::string_view rawSlot) const;

    // Tracks a brand-new campaign difficulty selection until the game assigns
    // the active save slot name (handles cases where the slot name is empty
    // during the Difficulty screen and populated on mission launch).
    void SetPendingNewGamePurga(bool isPurga);
    bool ConsumePendingIfApplicable(std::string_view rawSlot, bool* outAppliedPurga = nullptr);
    bool HasPendingNewGamePurga() const;

private:
    bool SaveUnlocked() const;

    mutable std::mutex mutex_;
    std::wstring path_;
    std::unordered_map<std::string, bool> slots_;
    int pendingMode_ = 0; // 0 = none, 1 = pending Purga ON, -1 = pending Purga OFF
};

std::wstring DefaultPurgaSlotsPath();

} // namespace survival_shield
