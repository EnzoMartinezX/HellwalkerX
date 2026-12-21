#include "PurgaMode.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <filesystem>
#include <vector>

namespace survival_shield {
namespace {

bool EndsWith(std::string_view s, std::string_view suffix) noexcept {
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool StartsWith(std::string_view s, std::string_view prefix) noexcept {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool Contains(std::string_view s, std::string_view needle) noexcept {
    return s.find(needle) != std::string_view::npos;
}

std::string EscapeJsonString(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 4U);
    for (const char c : s) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

} // namespace

std::wstring DefaultPurgaSlotsPath() {
    wchar_t localApp[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return {};
    }
    std::wstring path(localApp, n);
    path += L"\\DOOMTheDarkAges\\SurvivalShield\\purga_slots.json";
    return path;
}

std::wstring DefaultPurgaRewardsPath() {
    wchar_t localApp[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return {};
    }
    std::wstring path(localApp, n);
    path += L"\\DOOMTheDarkAges\\SurvivalShield\\purga_rewards.json";
    return path;
}

std::string NormalizePurgaSlotKey(std::string_view rawSlot) {
    std::size_t start = 0;
    while (start < rawSlot.size() &&
           (rawSlot[start] == ' ' || rawSlot[start] == '\t' ||
            rawSlot[start] == '\r' || rawSlot[start] == '\n')) {
        ++start;
    }
    std::size_t end = rawSlot.size();
    while (end > start &&
           (rawSlot[end - 1] == ' ' || rawSlot[end - 1] == '\t' ||
            rawSlot[end - 1] == '\r' || rawSlot[end - 1] == '\n')) {
        --end;
    }
    if (start >= end) {
        return {};
    }
    std::string out;
    out.reserve(end - start);
    for (std::size_t i = start; i < end; ++i) {
        const auto ch = static_cast<unsigned char>(rawSlot[i]);
        if (ch < 0x20U || ch > 0x7EU) {
            return {};
        }
        if (ch >= 'a' && ch <= 'z') {
            out.push_back(static_cast<char>(ch - ('a' - 'A')));
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}

std::string NormalizePurgaEntityName(std::string_view rawEntityName) {
    std::size_t start = 0;
    while (start < rawEntityName.size() &&
           (rawEntityName[start] == ' ' || rawEntityName[start] == '\t' ||
            rawEntityName[start] == '\r' || rawEntityName[start] == '\n')) {
        ++start;
    }
    std::size_t end = rawEntityName.size();
    while (end > start &&
           (rawEntityName[end - 1] == ' ' || rawEntityName[end - 1] == '\t' ||
            rawEntityName[end - 1] == '\r' || rawEntityName[end - 1] == '\n')) {
        --end;
    }
    if (start >= end) {
        return {};
    }

    std::string out;
    out.reserve(end - start);
    for (std::size_t i = start; i < end; ++i) {
        char c = rawEntityName[i];
        if (c == '\\') {
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + ('a' - 'A'));
        }
        out.push_back(c);
    }

    constexpr std::string_view kGenPrefix = "generated/decls/entitydef/";
    constexpr std::string_view kDeclPrefix = "entitydef/";
    if (StartsWith(out, kGenPrefix)) {
        out.erase(0, kGenPrefix.size());
    } else if (StartsWith(out, kDeclPrefix)) {
        out.erase(0, kDeclPrefix.size());
    }
    if (EndsWith(out, ".decl")) {
        out.resize(out.size() - 5U);
    }

    // Strip trailing "_<digits>" instance suffix appended by idMapInstanceLocal
    // (e.g. "ai/heavy/leader/battleknight_1" -> "ai/heavy/leader/battleknight"),
    // preserving names like "pinky_rider_tier1" where digits are not preceded by '_'.
    const std::size_t lastUnderscore = out.rfind('_');
    if (lastUnderscore != std::string::npos && lastUnderscore + 1U < out.size()) {
        bool allDigits = true;
        for (std::size_t i = lastUnderscore + 1U; i < out.size(); ++i) {
            if (out[i] < '0' || out[i] > '9') {
                allDigits = false;
                break;
            }
        }
        if (allDigits) {
            out.resize(lastUnderscore);
        }
    }

    return out;
}

bool ShouldClonePurgaBoss(std::string_view rawEntityName, bool isEmpoweredSpawn) {
    const std::string name = NormalizePurgaEntityName(rawEntityName);
    if (name.empty()) {
        return false;
    }

    // 1) Hard exclusions: NEVER clone scripted story bosses (cutscenes/phases),
    // Atlan/Dragon Titans, mounts, clones, turrets, ambient objects, or ability
    // hazard sub-entities.
    if (StartsWith(name, "ai/boss/") || Contains(name, "/boss/") ||
        Contains(name, "ai_boss_") ||
        Contains(name, "kreed_maykr") ||
        Contains(name, "prince_ahzrak") ||
        Contains(name, "prince_enhanced") ||
        Contains(name, "prince_winged") ||
        Contains(name, "enhanced_winged_ahzrak") ||
        Contains(name, "cthulhu_mecha") ||
        name == "ai/boss/witch" || Contains(name, "/witch") || Contains(name, "_witch")) {
        return false;
    }

    if (StartsWith(name, "ai/titan/") || Contains(name, "/titan/") ||
        Contains(name, "_titan_") ||
        Contains(name, "default_titan") ||
        Contains(name, "cacodemon_giant") ||
        Contains(name, "lostsoul_giant")) {
        return false;
    }

    if (StartsWith(name, "ai/ambient/") || Contains(name, "_ambient_") ||
        Contains(name, "/turret/") || Contains(name, "_turret_") || EndsWith(name, "_turret") ||
        Contains(name, "_mount") || Contains(name, "_clone") ||
        Contains(name, "wavefront") || Contains(name, "sphereblast") ||
        Contains(name, "spike_clip") || Contains(name, "spike_target") ||
        Contains(name, "stomp_target") || Contains(name, "rain_target") ||
        Contains(name, "wave_impact") || Contains(name, "wave_explosion") ||
        Contains(name, "wave_lead") || Contains(name, "lingering_") ||
        Contains(name, "shield_large") || Contains(name, "shield_medium") ||
        Contains(name, "red_flash") || Contains(name, "hazard_orb") ||
        Contains(name, "bounce_pad") || Contains(name, "bounce_destination") ||
        Contains(name, "meteor_target") || Contains(name, "path_particle") ||
        Contains(name, "starfall_tell") || Contains(name, "halo_slam") ||
        Contains(name, "orbital_strike") || Contains(name, "flying_slam") ||
        Contains(name, "regular_slam") || Contains(name, "clearout_") ||
        Contains(name, "lightning_strike") || Contains(name, "dynamicclip") ||
        EndsWith(name, "_geo") || EndsWith(name, "_target") || EndsWith(name, "_clip")) {
        return false;
    }

    // 2) Inclusions: Champions (banner flag), Banner/Essence Leaders, Arena
    // Mini-Bosses (vagary_boss, komodo_boss, agaddon_hunter_boss, etc.), and
    // dynamically Empowered encounter spawns — supporting both canonical slash
    // paths ("ai/heavy/champion/...") and map-inlined defs ("ai3_ai_heavy_champion_...").
    if (Contains(name, "/champion/") || Contains(name, "_champion_") || EndsWith(name, "_champion")) {
        return true;
    }
    if (Contains(name, "/leader/") || Contains(name, "_leader_") || EndsWith(name, "_leader")) {
        return true;
    }
    if (EndsWith(name, "_boss")) {
        return true;
    }
    if (isEmpoweredSpawn) {
        return true;
    }

    return false;
}

PurgaSlotStore::PurgaSlotStore(std::wstring filePath)
    : path_(filePath.empty() ? DefaultPurgaSlotsPath() : std::move(filePath)) {}

void PurgaSlotStore::SetPath(std::wstring filePath) {
    std::lock_guard lock(mutex_);
    path_ = std::move(filePath);
}

bool PurgaSlotStore::Load() {
    std::lock_guard lock(mutex_);
    slots_.clear();
    if (path_.empty()) {
        return false;
    }

    HANDLE h = CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER sizeLi{};
    std::string raw;
    if (GetFileSizeEx(h, &sizeLi) != FALSE && sizeLi.QuadPart > 0 && sizeLi.QuadPart <= 65536) {
        raw.resize(static_cast<std::size_t>(sizeLi.QuadPart));
        DWORD read = 0;
        if (ReadFile(h, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr) == FALSE) {
            raw.clear();
        } else {
            raw.resize(read);
        }
    }
    CloseHandle(h);
    if (raw.empty()) {
        return false;
    }

    // Minimal flat JSON object parser: { "SLOT_KEY": true/false, ... }
    std::size_t i = 0;
    const std::size_t n = raw.size();
    auto skipWs = [&]() {
        while (i < n && (raw[i] == ' ' || raw[i] == '\t' || raw[i] == '\r' || raw[i] == '\n' || raw[i] == ',')) {
            ++i;
        }
    };
    while (i < n && raw[i] != '{') {
        ++i;
    }
    if (i >= n) {
        return false;
    }
    ++i; // skip '{'

    while (i < n) {
        skipWs();
        if (i >= n || raw[i] == '}') {
            break;
        }
        if (raw[i] != '"') {
            ++i;
            continue;
        }
        ++i;
        std::string key;
        while (i < n && raw[i] != '"') {
            if (raw[i] == '\\' && i + 1U < n) {
                ++i;
            }
            key.push_back(raw[i++]);
        }
        if (i < n && raw[i] == '"') {
            ++i;
        }
        skipWs();
        if (i >= n || raw[i] != ':') {
            continue;
        }
        ++i;
        skipWs();
        PurgaTier tierVal = PurgaTier::None;
        bool validVal = false;
        if (i + 4U <= n && raw.compare(i, 4U, "true") == 0) {
            tierVal = PurgaTier::Purga;
            validVal = true;
            i += 4U;
        } else if (i + 5U <= n && raw.compare(i, 5U, "false") == 0) {
            tierVal = PurgaTier::None;
            validVal = true;
            i += 5U;
        } else if (i < n && raw[i] == '"') {
            ++i;
            std::string strVal;
            while (i < n && raw[i] != '"') {
                if (raw[i] == '\\' && i + 1U < n) {
                    ++i;
                }
                strVal.push_back(raw[i++]);
            }
            if (i < n && raw[i] == '"') {
                ++i;
            }
            const std::string upper = NormalizePurgaSlotKey(strVal);
            if (upper == "JUICIO_FINAL" || upper == "JUICIOFINAL" || upper == "ULTRA_PURGA") {
                tierVal = PurgaTier::JuicioFinal;
                validVal = true;
            } else if (upper == "PURGA" || upper == "TRUE") {
                tierVal = PurgaTier::Purga;
                validVal = true;
            } else if (upper == "NONE" || upper == "FALSE" || upper == "OFF") {
                tierVal = PurgaTier::None;
                validVal = true;
            }
        } else if (i < n && (raw[i] >= '0' && raw[i] <= '2')) {
            const int num = raw[i] - '0';
            ++i;
            tierVal = (num == 2) ? PurgaTier::JuicioFinal
                                 : ((num == 1) ? PurgaTier::Purga : PurgaTier::None);
            validVal = true;
        }
        if (validVal) {
            const std::string normKey = NormalizePurgaSlotKey(key);
            if (!normKey.empty()) {
                slots_[normKey] = tierVal;
            }
        }
    }
    return true;
}

bool PurgaSlotStore::Save() const {
    std::lock_guard lock(mutex_);
    return SaveUnlocked();
}

bool PurgaSlotStore::SaveUnlocked() const {
    if (path_.empty()) {
        return false;
    }
    std::error_code ec;
    const std::filesystem::path target(path_);
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), ec);
    }

    std::vector<std::pair<std::string, PurgaTier>> ordered(slots_.begin(), slots_.end());
    std::sort(ordered.begin(), ordered.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    std::string json = "{\n";
    for (std::size_t idx = 0; idx < ordered.size(); ++idx) {
        json += "  \"";
        json += EscapeJsonString(ordered[idx].first);
        json += "\": ";
        if (ordered[idx].second == PurgaTier::JuicioFinal) {
            json += "\"juicio_final\"";
        } else if (ordered[idx].second == PurgaTier::Purga) {
            json += "true";
        } else {
            json += "false";
        }
        if (idx + 1U < ordered.size()) {
            json += ",";
        }
        json += "\n";
    }
    json += "}\n";

    const std::wstring tmpPath = path_ + L".tmp";
    HANDLE h = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(h, json.data(), static_cast<DWORD>(json.size()), &written, nullptr);
    CloseHandle(h);
    if (ok == FALSE || written != json.size()) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    if (MoveFileExW(tmpPath.c_str(), path_.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

bool PurgaSlotStore::SetSlotTier(std::string_view rawSlot, PurgaTier tier) {
    const std::string key = NormalizePurgaSlotKey(rawSlot);
    if (key.empty()) {
        return false;
    }
    std::lock_guard lock(mutex_);
    const auto it = slots_.find(key);
    if (it != slots_.end() && it->second == tier) {
        return false;
    }
    slots_[key] = tier;
    SaveUnlocked();
    return true;
}

PurgaTier PurgaSlotStore::GetSlotTier(std::string_view rawSlot) const {
    const std::string key = NormalizePurgaSlotKey(rawSlot);
    if (key.empty()) {
        return PurgaTier::None;
    }
    std::lock_guard lock(mutex_);
    const auto it = slots_.find(key);
    return it != slots_.end() ? it->second : PurgaTier::None;
}

void PurgaSlotStore::SetPendingNewGameTier(PurgaTier tier) {
    std::lock_guard lock(mutex_);
    if (tier == PurgaTier::JuicioFinal) {
        pendingTier_ = 3;
    } else if (tier == PurgaTier::Purga) {
        pendingTier_ = 2;
    } else {
        pendingTier_ = 1;
    }
}

bool PurgaSlotStore::ConsumePendingTierIfApplicable(std::string_view rawSlot,
                                                  PurgaTier* outAppliedTier) {
    const std::string key = NormalizePurgaSlotKey(rawSlot);
    if (key.empty()) {
        return false;
    }
    std::lock_guard lock(mutex_);
    if (pendingTier_ == 0) {
        return false;
    }
    PurgaTier wantTier = PurgaTier::None;
    if (pendingTier_ == 3) {
        wantTier = PurgaTier::JuicioFinal;
    } else if (pendingTier_ == 2) {
        wantTier = PurgaTier::Purga;
    }
    pendingTier_ = 0;
    slots_[key] = wantTier;
    SaveUnlocked();
    if (outAppliedTier != nullptr) {
        *outAppliedTier = wantTier;
    }
    return true;
}

bool PurgaSlotStore::SetSlotPurga(std::string_view rawSlot, bool isPurga) {
    return SetSlotTier(rawSlot, isPurga ? PurgaTier::Purga : PurgaTier::None);
}

bool PurgaSlotStore::IsSlotPurga(std::string_view rawSlot) const {
    return GetSlotTier(rawSlot) != PurgaTier::None;
}

void PurgaSlotStore::SetPendingNewGamePurga(bool isPurga) {
    SetPendingNewGameTier(isPurga ? PurgaTier::Purga : PurgaTier::None);
}

bool PurgaSlotStore::ConsumePendingIfApplicable(std::string_view rawSlot, bool* outAppliedPurga) {
    PurgaTier applied = PurgaTier::None;
    if (!ConsumePendingTierIfApplicable(rawSlot, &applied)) {
        return false;
    }
    if (outAppliedPurga != nullptr) {
        *outAppliedPurga = (applied != PurgaTier::None);
    }
    return true;
}

bool PurgaSlotStore::HasPendingNewGamePurga() const {
    return PendingNewGameTier() != PurgaTier::None;
}

PurgaTier PurgaSlotStore::PendingNewGameTier() const {
    std::lock_guard lock(mutex_);
    if (pendingTier_ == 3) {
        return PurgaTier::JuicioFinal;
    }
    if (pendingTier_ == 2) {
        return PurgaTier::Purga;
    }
    return PurgaTier::None;
}

bool IsBaseCampaignMapName(std::string_view mapName) noexcept {
    if (mapName.empty()) {
        return false;
    }
    std::string norm;
    norm.reserve(mapName.size());
    for (char c : mapName) {
        if (c == '\\') {
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + ('a' - 'A'));
        }
        norm.push_back(c);
    }
    if (Contains(norm, "dlc") || Contains(norm, "ripatorium") || Contains(norm, "horde") ||
        Contains(norm, "shell") || Contains(norm, "credits")) {
        return false;
    }
    for (int m = 15; m <= 29; ++m) {
        char pat[8]{};
        pat[0] = 'm';
        pat[1] = static_cast<char>('0' + (m / 10));
        pat[2] = static_cast<char>('0' + (m % 10));
        pat[3] = '\0';
        if (Contains(norm, std::string_view(pat, 3U))) {
            return false;
        }
    }
    return Contains(norm, "m14_hell_boss") || Contains(norm, "game/sp/m");
}

PurgaRewardStore::PurgaRewardStore(std::wstring filePath)
    : path_(filePath.empty() ? DefaultPurgaRewardsPath() : std::move(filePath)) {}

void PurgaRewardStore::SetPath(std::wstring filePath) {
    std::lock_guard lock(mutex_);
    path_ = std::move(filePath);
}

bool PurgaRewardStore::Load() {
    std::lock_guard lock(mutex_);
    state_ = {};
    if (path_.empty()) {
        return false;
    }
    HANDLE h = CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) {
            SaveUnlocked();
        }
        return false;
    }

    LARGE_INTEGER sizeLi{};
    std::string raw;
    if (GetFileSizeEx(h, &sizeLi) != FALSE && sizeLi.QuadPart > 0 && sizeLi.QuadPart <= 65536) {
        raw.resize(static_cast<std::size_t>(sizeLi.QuadPart));
        DWORD read = 0;
        if (ReadFile(h, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr) == FALSE) {
            raw.clear();
        } else {
            raw.resize(read);
        }
    }
    CloseHandle(h);
    if (raw.empty()) {
        return false;
    }

    std::size_t i = 0;
    const std::size_t n = raw.size();
    auto skipWs = [&]() {
        while (i < n && (raw[i] == ' ' || raw[i] == '\t' || raw[i] == '\r' || raw[i] == '\n' || raw[i] == ',')) {
            ++i;
        }
    };
    while (i < n && raw[i] != '{') {
        ++i;
    }
    if (i >= n) {
        return false;
    }
    ++i;
    while (i < n) {
        skipWs();
        if (i >= n || raw[i] == '}') {
            break;
        }
        if (raw[i] != '"') {
            ++i;
            continue;
        }
        ++i;
        std::string key;
        while (i < n && raw[i] != '"') {
            if (raw[i] == '\\' && i + 1U < n) {
                ++i;
            }
            key.push_back(raw[i++]);
        }
        if (i < n && raw[i] == '"') {
            ++i;
        }
        skipWs();
        if (i >= n || raw[i] != ':') {
            continue;
        }
        ++i;
        skipWs();
        bool val = false;
        bool validVal = false;
        if (i + 4U <= n && raw.compare(i, 4U, "true") == 0) {
            val = true;
            validVal = true;
            i += 4U;
        } else if (i + 5U <= n && raw.compare(i, 5U, "false") == 0) {
            val = false;
            validVal = true;
            i += 5U;
        }
        if (validVal) {
            if (key == "purgaCompleted") {
                state_.purgaCompleted = val;
            } else if (key == "juicioFinalCompleted") {
                state_.juicioFinalCompleted = val;
            } else if (key == "debugUnlockAll") {
                state_.debugUnlockAll = val;
            }
        }
    }
    return true;
}

bool PurgaRewardStore::Save() const {
    std::lock_guard lock(mutex_);
    return SaveUnlocked();
}

bool PurgaRewardStore::SaveUnlocked() const {
    if (path_.empty()) {
        return false;
    }
    std::error_code ec;
    const std::filesystem::path target(path_);
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), ec);
    }
    std::string json = "{\n";
    json += "  \"purgaCompleted\": ";
    json += state_.purgaCompleted ? "true,\n" : "false,\n";
    json += "  \"juicioFinalCompleted\": ";
    json += state_.juicioFinalCompleted ? "true,\n" : "false,\n";
    json += "  \"debugUnlockAll\": ";
    json += state_.debugUnlockAll ? "true\n" : "false\n";
    json += "}\n";

    const std::wstring tmpPath = path_ + L".tmp";
    HANDLE h = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(h, json.data(), static_cast<DWORD>(json.size()), &written, nullptr);
    CloseHandle(h);
    if (ok == FALSE || written != json.size()) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    if (MoveFileExW(tmpPath.c_str(), path_.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

PurgaRewardState PurgaRewardStore::Snapshot() const {
    std::lock_guard lock(mutex_);
    return state_;
}

bool PurgaRewardStore::IsHellwalkerUnlocked() const noexcept {
    std::lock_guard lock(mutex_);
    return state_.purgaCompleted || state_.juicioFinalCompleted || state_.debugUnlockAll;
}

bool PurgaRewardStore::IsHellwalkerGoldUnlocked() const noexcept {
    std::lock_guard lock(mutex_);
    return state_.juicioFinalCompleted || state_.debugUnlockAll;
}

bool PurgaRewardStore::OnBaseCampaignCompleted(PurgaTier activeTier, std::string_view mapName) {
    if (activeTier == PurgaTier::None || !IsBaseCampaignMapName(mapName)) {
        return false;
    }
    std::lock_guard lock(mutex_);
    bool unlockedNew = false;
    if (activeTier == PurgaTier::Purga) {
        if (!state_.purgaCompleted) {
            state_.purgaCompleted = true;
            unlockedNew = true;
        }
    } else if (activeTier == PurgaTier::JuicioFinal) {
        if (!state_.juicioFinalCompleted || !state_.purgaCompleted) {
            state_.purgaCompleted = true;
            state_.juicioFinalCompleted = true;
            unlockedNew = true;
        }
    }
    if (unlockedNew) {
        SaveUnlocked();
    }
    return unlockedNew;
}

bool IsDemonicEssencePerkName(std::string_view rawPerkName) noexcept {
    if (rawPerkName.empty()) {
        return false;
    }
    std::string norm;
    norm.reserve(rawPerkName.size());
    for (char c : rawPerkName) {
        if (c == '\\') {
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + ('a' - 'A'));
        }
        norm.push_back(c);
    }
    return Contains(norm, "perk/slayer/essence/");
}

bool IsDemonicEssencePerkName(std::wstring_view rawPerkName) noexcept {
    if (rawPerkName.empty()) {
        return false;
    }
    std::string ascii;
    ascii.reserve(rawPerkName.size());
    for (const wchar_t wc : rawPerkName) {
        if (wc >= 0x20 && wc <= 0x7E) {
            ascii.push_back(static_cast<char>(wc));
        }
    }
    return IsDemonicEssencePerkName(std::string_view(ascii));
}

bool IsLeaderGiveEssenceEvent(std::uint32_t eventId, std::string_view declName) noexcept {
    if (eventId != kLeaderGiveEssenceEventId) {
        return false;
    }
    if (declName.empty()) {
        return true;
    }
    std::string norm;
    norm.reserve(declName.size());
    for (char c : declName) {
        if (c == '\\') {
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + ('a' - 'A'));
        }
        norm.push_back(c);
    }
    return Contains(norm, "leader_events");
}

PurgaDelayedSpawnAction EvaluatePurgaDelayedSpawn(const PurgaDelayedSpawnState& state) noexcept {
    if (!state.origAlive) {
        return PurgaDelayedSpawnAction::SpawnAtPrimary;
    }
    if (state.elapsedMs >= kPurgaTwinMinDelayMs &&
        state.movedDistXY >= kPurgaTwinClearanceMeters) {
        return PurgaDelayedSpawnAction::SpawnAtPrimary;
    }
    if (state.origTookDamage && state.elapsedMs >= kPurgaTwinPinnedFallbackMs) {
        return PurgaDelayedSpawnAction::SpawnPreferAlternate;
    }
    if (state.elapsedMs >= kPurgaTwinMaxWaitMs) {
        return PurgaDelayedSpawnAction::DropExpired;
    }
    return PurgaDelayedSpawnAction::Wait;
}

PurgaTwinCoordinator::TwinPair* PurgaTwinCoordinator::FindPairLocked(void* aiEntity) noexcept {
    if (aiEntity == nullptr) {
        return nullptr;
    }
    for (auto it = pairs_.rbegin(); it != pairs_.rend(); ++it) {
        if (it->origAi == aiEntity || it->twinAi == aiEntity) {
            return &(*it);
        }
    }
    return nullptr;
}

PurgaTwinCoordinator::TwinPair* PurgaTwinCoordinator::FindPairByHandleLocked(
    std::uint32_t entityHandle) noexcept {
    constexpr std::uint32_t kSpawnIdMask = 0x0FFFFFFFU;
    constexpr std::uint32_t kInvalidId = 0x01FFFFFEU;
    const std::uint32_t norm = entityHandle & kSpawnIdMask;
    if (norm == 0U || norm == kInvalidId) {
        return nullptr;
    }
    for (auto it = pairs_.rbegin(); it != pairs_.rend(); ++it) {
        const std::uint32_t oh = it->origHandle & kSpawnIdMask;
        const std::uint32_t th = it->twinHandle & kSpawnIdMask;
        if ((oh != 0U && oh != kInvalidId && oh == norm) ||
            (th != 0U && th != kInvalidId && th == norm)) {
            return &(*it);
        }
    }
    return nullptr;
}

void PurgaTwinCoordinator::RegisterPair(void* origAi,
                                        void* twinAi,
                                        std::string_view defName,
                                        void* encMgr,
                                        bool isMoraleChampion,
                                        std::uint32_t origHandle,
                                        std::uint32_t twinHandle) {
    if (origAi == nullptr || twinAi == nullptr || origAi == twinAi) {
        return;
    }
    std::lock_guard lock(mutex_);
    // Remove stale entries reusing either pointer address (entity pool reuse).
    pairs_.erase(
        std::remove_if(pairs_.begin(), pairs_.end(),
                       [origAi, twinAi](const TwinPair& p) {
                           return p.origAi == origAi || p.twinAi == origAi ||
                                  p.origAi == twinAi || p.twinAi == twinAi;
                       }),
        pairs_.end());
    // Prune fully finished old pairs if list grows large.
    if (pairs_.size() >= 64U) {
        pairs_.erase(
            std::remove_if(pairs_.begin(), pairs_.end(),
                           [](const TwinPair& p) {
                               return p.origDead && p.twinDead &&
                                      !p.deferredKillAll.valid &&
                                      !p.deferredGiveEssence.valid &&
                                      !p.deferredEssence.valid &&
                                      p.deferredUserFlags.empty();
                           }),
            pairs_.end());
    }
    TwinPair pair{};
    pair.origAi = origAi;
    pair.twinAi = twinAi;
    pair.encMgr = encMgr;
    pair.origHandle = origHandle;
    pair.twinHandle = twinHandle;
    pair.isMoraleChampion = isMoraleChampion;
    pair.defName.assign(defName.begin(), defName.end());
    pairs_.push_back(std::move(pair));
}

void PurgaTwinCoordinator::Clear() {
    std::lock_guard lock(mutex_);
    pairs_.clear();
    grantedEssenceDecls_.clear();
}

std::size_t PurgaTwinCoordinator::ActivePairCount() const {
    std::lock_guard lock(mutex_);
    std::size_t count = 0U;
    for (const auto& p : pairs_) {
        if (!p.origDead || !p.twinDead) {
            ++count;
        }
    }
    return count;
}

PurgaTwinDecision PurgaTwinCoordinator::OnKillAllInEncounter(void* aiEntity,
                                                             float f0,
                                                             float f1,
                                                             float f2,
                                                             std::int32_t flags,
                                                             std::uint64_t nowMs,
                                                             const IsAliveFn& isAlive,
                                                             void** outSibling) {
    if (outSibling != nullptr) {
        *outSibling = nullptr;
    }
    if (aiEntity == nullptr) {
        return PurgaTwinDecision::Allow;
    }
    std::lock_guard lock(mutex_);
    TwinPair* pair = FindPairLocked(aiEntity);
    if (pair == nullptr) {
        return PurgaTwinDecision::Allow;
    }

    const bool isOrig = (aiEntity == pair->origAi);
    void* sibling = isOrig ? pair->twinAi : pair->origAi;
    bool& siblingDeadFlag = isOrig ? pair->twinDead : pair->origDead;
    if (!siblingDeadFlag && isAlive && !isAlive(sibling)) {
        siblingDeadFlag = true;
    }
    if (outSibling != nullptr) {
        *outSibling = sibling;
    }

    if (!siblingDeadFlag) {
        // First twin executing/dying while its sibling is still alive:
        // suppress the encounter-wide kill wave so the surviving twin lives,
        // and stash the parameters in case the second twin dies without firing
        // ae_killAllAIInCurrentEncounter itself.
        pair->firstEndSuppressed = true;
        if (pair->firstEndMs == 0ULL) {
            pair->firstEndMs = nowMs;
        }
        pair->deferredKillAll = DeferredTwinKillAll{true, f0, f1, f2, flags};
        return PurgaTwinDecision::Suppress;
    }

    // Sibling is already dead — this is the LAST surviving twin!
    pair->secondTwinEnding = true;
    pair->killAllExecuted = true;
    pair->deferredKillAll.valid = false;
    return PurgaTwinDecision::Allow;
}

PurgaTwinDecision PurgaTwinCoordinator::OnRaiseUserFlag(void* aiEntity,
                                                        std::string_view flagName,
                                                        std::uint64_t nowMs,
                                                        const IsAliveFn& isAlive,
                                                        void** outSibling) {
    if (outSibling != nullptr) {
        *outSibling = nullptr;
    }
    if (aiEntity == nullptr || flagName.empty()) {
        return PurgaTwinDecision::Allow;
    }
    std::lock_guard lock(mutex_);
    TwinPair* pair = FindPairLocked(aiEntity);
    if (pair == nullptr) {
        return PurgaTwinDecision::Allow;
    }

    const bool isOrig = (aiEntity == pair->origAi);
    void* sibling = isOrig ? pair->twinAi : pair->origAi;
    bool& siblingDeadFlag = isOrig ? pair->twinDead : pair->origDead;
    if (!siblingDeadFlag && isAlive && !isAlive(sibling)) {
        siblingDeadFlag = true;
    }
    if (outSibling != nullptr) {
        *outSibling = sibling;
    }

    const std::string flagStr(flagName);
    if (!siblingDeadFlag) {
        pair->firstEndSuppressed = true;
        if (pair->firstEndMs == 0ULL) {
            pair->firstEndMs = nowMs;
        }
        if (std::find(pair->deferredUserFlags.begin(), pair->deferredUserFlags.end(), flagStr) ==
            pair->deferredUserFlags.end()) {
            pair->deferredUserFlags.push_back(flagStr);
        }
        return PurgaTwinDecision::Suppress;
    }

    pair->secondTwinEnding = true;
    if (std::find(pair->raisedUserFlags.begin(), pair->raisedUserFlags.end(), flagStr) ==
        pair->raisedUserFlags.end()) {
        pair->raisedUserFlags.push_back(flagStr);
    }
    pair->deferredUserFlags.erase(
        std::remove(pair->deferredUserFlags.begin(), pair->deferredUserFlags.end(), flagStr),
        pair->deferredUserFlags.end());
    return PurgaTwinDecision::Allow;
}

PurgaTwinDecision PurgaTwinCoordinator::OnLeaderGiveEssence(void* logicSystem,
                                                            void* aiEntity,
                                                            void* decl,
                                                            std::uint32_t eventId,
                                                            std::uint64_t nowMs,
                                                            const IsAliveFn& isAlive,
                                                            void** outSibling) {
    if (outSibling != nullptr) {
        *outSibling = nullptr;
    }
    if (aiEntity == nullptr) {
        return PurgaTwinDecision::Allow;
    }
    std::lock_guard lock(mutex_);
    TwinPair* pair = FindPairLocked(aiEntity);
    if (pair == nullptr) {
        return PurgaTwinDecision::Allow;
    }

    const bool isOrig = (aiEntity == pair->origAi);
    void* sibling = isOrig ? pair->twinAi : pair->origAi;
    bool& siblingDeadFlag = isOrig ? pair->twinDead : pair->origDead;
    if (!siblingDeadFlag && isAlive && !isAlive(sibling)) {
        siblingDeadFlag = true;
    }
    if (outSibling != nullptr) {
        *outSibling = sibling;
    }

    if (pair->giveEssenceExecuted) {
        return PurgaTwinDecision::Suppress;
    }

    if (!siblingDeadFlag) {
        pair->firstEndSuppressed = true;
        if (pair->firstEndMs == 0ULL) {
            pair->firstEndMs = nowMs;
        }
        pair->deferredGiveEssence = DeferredTwinLogicEvent{true, logicSystem, decl, eventId};
        return PurgaTwinDecision::Suppress;
    }

    pair->secondTwinEnding = true;
    pair->giveEssenceExecuted = true;
    pair->deferredGiveEssence.valid = false;
    return PurgaTwinDecision::Allow;
}

PurgaTwinDecision PurgaTwinCoordinator::OnLeaderGiveEssenceByHandle(
    std::uint32_t senderHandle,
    std::uint64_t nowMs,
    const IsAliveFn& isAlive,
    void** outSibling) {
    if (outSibling != nullptr) {
        *outSibling = nullptr;
    }
    std::lock_guard lock(mutex_);

    auto syncAlive = [&](TwinPair& p) noexcept -> int {
        if (!p.origDead && isAlive && !isAlive(p.origAi)) {
            p.origDead = true;
        }
        if (!p.twinDead && isAlive && !isAlive(p.twinAi)) {
            p.twinDead = true;
        }
        return (!p.origDead ? 1 : 0) + (!p.twinDead ? 1 : 0);
    };

    // Priority 1: Direct match by sender entity handle (normal path when
    // ae_logicEvent or AI death logic script emits giveEssence from idAI).
    if (TwinPair* pair = FindPairByHandleLocked(senderHandle)) {
        if (pair->giveEssenceExecuted) {
            return PurgaTwinDecision::Suppress;
        }
        constexpr std::uint32_t kSpawnIdMask = 0x0FFFFFFFU;
        const bool isOrig = ((pair->origHandle & kSpawnIdMask) == (senderHandle & kSpawnIdMask));
        void* sibling = isOrig ? pair->twinAi : pair->origAi;
        bool& siblingDeadFlag = isOrig ? pair->twinDead : pair->origDead;
        if (!siblingDeadFlag && isAlive && !isAlive(sibling)) {
            siblingDeadFlag = true;
        }
        if (outSibling != nullptr) {
            *outSibling = sibling;
        }
        if (!siblingDeadFlag) {
            pair->firstEndSuppressed = true;
            if (pair->firstEndMs == 0ULL) {
                pair->firstEndMs = nowMs;
            }
            return PurgaTwinDecision::Suppress;
        }
        pair->secondTwinEnding = true;
        pair->giveEssenceExecuted = true;
        pair->deferredGiveEssence.valid = false;
        return PurgaTwinDecision::Allow;
    }

    // Priority 2 (fallback when emitted by sync_entity or player): check active
    // twin pairs where both twins are still alive (1st twin mid-execution) or
    // 1st twin just finished while 2nd twin lives.
    for (auto it = pairs_.rbegin(); it != pairs_.rend(); ++it) {
        TwinPair& p = *it;
        if (p.giveEssenceExecuted) {
            continue;
        }
        const int aliveCount = syncAlive(p);
        if (aliveCount >= 2) {
            p.firstEndSuppressed = true;
            if (p.firstEndMs == 0ULL) {
                p.firstEndMs = nowMs;
            }
            if (outSibling != nullptr) {
                *outSibling = p.twinAi;
            }
            return PurgaTwinDecision::Suppress;
        }
        if (aliveCount == 1 && !p.secondTwinEnding) {
            if (!p.firstEndSuppressed || (nowMs >= p.firstEndMs && (nowMs - p.firstEndMs) < 1500ULL)) {
                p.firstEndSuppressed = true;
                if (p.firstEndMs == 0ULL) {
                    p.firstEndMs = nowMs;
                }
                if (outSibling != nullptr) {
                    *outSibling = !p.twinDead ? p.twinAi : p.origAi;
                }
                return PurgaTwinDecision::Suppress;
            }
            // Past 1st twin window: this is the 2nd (last) twin executing now!
            p.secondTwinEnding = true;
            p.giveEssenceExecuted = true;
            p.deferredGiveEssence.valid = false;
            if (outSibling != nullptr) {
                *outSibling = p.origDead ? p.origAi : p.twinAi;
            }
            return PurgaTwinDecision::Allow;
        }
        if (aliveCount == 0 && (p.firstEndSuppressed || p.secondTwinEnding)) {
            p.secondTwinEnding = true;
            p.giveEssenceExecuted = true;
            p.deferredGiveEssence.valid = false;
            if (outSibling != nullptr) {
                *outSibling = p.origAi;
            }
            return PurgaTwinDecision::Allow;
        }
    }

    return PurgaTwinDecision::Allow;
}

std::vector<void*> PurgaTwinCoordinator::GetTwinsForEncounter(
    void* encMgr,
    const IsAliveFn& isAlive) const {
    std::vector<void*> result;
    if (encMgr == nullptr) {
        return result;
    }
    std::lock_guard lock(mutex_);
    for (const auto& p : pairs_) {
        if (p.encMgr != encMgr) {
            continue;
        }
        if (p.origAi != nullptr && !p.origDead && (!isAlive || isAlive(p.origAi))) {
            result.push_back(p.origAi);
        }
        if (p.twinAi != nullptr && !p.twinDead && (!isAlive || isAlive(p.twinAi))) {
            result.push_back(p.twinAi);
        }
    }
    return result;
}

bool PurgaTwinCoordinator::IsTrackedTwin(void* aiEntity) const {
    if (aiEntity == nullptr) {
        return false;
    }
    std::lock_guard lock(mutex_);
    for (const auto& p : pairs_) {
        if (p.origAi == aiEntity || p.twinAi == aiEntity) {
            return true;
        }
    }
    return false;
}

PurgaMoraleKillResult PurgaTwinCoordinator::OnEncounterAIKill(
    void* encMgr,
    void* killedAi,
    const IsAliveFn& isAlive,
    bool captainDeadFlagWasSet) {
    PurgaMoraleKillResult res{};
    if (encMgr == nullptr) {
        return res;
    }
    std::lock_guard lock(mutex_);

    void* preferredSurvivor = nullptr;
    void* fallbackSurvivor = nullptr;
    TwinPair* fallbackPair = nullptr;
    bool killedWasMoraleChampion = false;
    bool encHasTrackedMoralePair = false;

    for (auto it = pairs_.rbegin(); it != pairs_.rend(); ++it) {
        TwinPair& p = *it;
        if (p.encMgr != encMgr) {
            continue;
        }
        bool killedInThisPair = false;
        if (killedAi != nullptr) {
            if (killedAi == p.origAi) {
                p.origDead = true;
                killedInThisPair = true;
                if (p.isMoraleChampion) {
                    killedWasMoraleChampion = true;
                }
            } else if (killedAi == p.twinAi) {
                p.twinDead = true;
                killedInThisPair = true;
                if (p.isMoraleChampion) {
                    killedWasMoraleChampion = true;
                }
            }
        }
        if (!p.origDead && isAlive && !isAlive(p.origAi)) {
            p.origDead = true;
        }
        if (!p.twinDead && isAlive && !isAlive(p.twinAi)) {
            p.twinDead = true;
        }

        if (p.isMoraleChampion) {
            encHasTrackedMoralePair = true;
            void* pairSurvivor = nullptr;
            if (!p.origDead && p.origAi != killedAi) {
                pairSurvivor = p.origAi;
            } else if (!p.twinDead && p.twinAi != killedAi) {
                pairSurvivor = p.twinAi;
            }
            if (pairSurvivor != nullptr) {
                if (fallbackSurvivor == nullptr) {
                    fallbackSurvivor = pairSurvivor;
                    fallbackPair = &p;
                }
                if (killedInThisPair) {
                    preferredSurvivor = pairSurvivor;
                    p.firstEndSuppressed = true;
                }
            }
        }
    }

    // CRITICAL: Regular non-twin demon kills MUST NOT interfere with morale,
    // encMgr->moraleCaptainDead (+0x838), or encMgr->moraleChampion (+0x840).
    // Only act when a tracked Morale Champion twin actually died OR vanilla
    // Notice_AIKill just raised captainDeadFlagWasSet on an encounter that has a
    // tracked Morale Champion pair.
    if (!killedWasMoraleChampion && (!captainDeadFlagWasSet || !encHasTrackedMoralePair)) {
        return res;
    }

    void* survivor = (preferredSurvivor != nullptr) ? preferredSurvivor : fallbackSurvivor;
    if (survivor != nullptr) {
        if (preferredSurvivor == nullptr && fallbackPair != nullptr) {
            fallbackPair->firstEndSuppressed = true;
        }
        res.action = PurgaMoraleKillAction::SuppressCaptainDeathAndPromote;
        res.survivingTwin = survivor;
        return res;
    }

    if (encHasTrackedMoralePair) {
        res.action = PurgaMoraleKillAction::AllowFinalCaptainDeath;
    }
    return res;
}

PurgaTwinDecision PurgaTwinCoordinator::OnAddEssencePerk(void* perkComp,
                                                         void* perkDecl,
                                                         std::uint8_t arg3,
                                                         std::uint8_t arg4,
                                                         std::uint8_t arg5,
                                                         std::uint8_t arg6,
                                                         std::string_view perkName,
                                                         std::uint64_t nowMs,
                                                         const IsAliveFn& isAlive,
                                                         void** outWaitingSibling) {
    if (outWaitingSibling != nullptr) {
        *outWaitingSibling = nullptr;
    }
    if (perkComp == nullptr || perkDecl == nullptr) {
        return PurgaTwinDecision::Allow;
    }
    std::lock_guard lock(mutex_);

    // Hard double-reward guard: never grant the same Essence capacity perk twice
    // for a Purga twin encounter.
    if (grantedEssenceDecls_.contains(perkDecl)) {
        return PurgaTwinDecision::Suppress;
    }

    auto syncAlive = [&](TwinPair& p) noexcept -> int {
        if (!p.origDead && isAlive && !isAlive(p.origAi)) {
            p.origDead = true;
        }
        if (!p.twinDead && isAlive && !isAlive(p.twinAi)) {
            p.twinDead = true;
        }
        return (!p.origDead ? 1 : 0) + (!p.twinDead ? 1 : 0);
    };

    auto stashEssence = [&](TwinPair& p) {
        p.deferredEssence = DeferredTwinEssencePerk{
            true, perkComp, perkDecl, arg3, arg4, arg5, arg6, std::string(perkName)};
        if (outWaitingSibling != nullptr) {
            *outWaitingSibling = !p.twinDead ? p.twinAi : p.origAi;
        }
    };

    // Priority 1: A pair that already triggered a 1st-twin Leader end event
    // (KillAll / RaiseUserFlag / giveEssence / earlier Essence defer) or whose
    // 2nd twin is now executing/ending, and hasn't granted yet.
    for (auto it = pairs_.rbegin(); it != pairs_.rend(); ++it) {
        TwinPair& p = *it;
        if ((!p.firstEndSuppressed && !p.secondTwinEnding && !p.giveEssenceExecuted) ||
            p.essenceGranted) {
            continue;
        }
        const int aliveCount = syncAlive(p);
        if (aliveCount >= 2) {
            // Both twins still alive (1st twin mid-execution): defer reward!
            stashEssence(p);
            return PurgaTwinDecision::Suppress;
        }
        if (aliveCount == 1 && !p.secondTwinEnding &&
            nowMs >= p.firstEndMs && (nowMs - p.firstEndMs) < 1000ULL) {
            // Still inside the 1st twin's immediate death window while sibling lives: defer!
            stashEssence(p);
            return PurgaTwinDecision::Suppress;
        }
        // Second (last) twin is now ending/dead — grant the single stat upgrade!
        p.essenceGranted = true;
        p.deferredEssence.valid = false;
        grantedEssenceDecls_.insert(perkDecl);
        return PurgaTwinDecision::Allow;
    }

    // Priority 2: Active pair with BOTH twins still alive (AddPerk fired
    // slightly before ae_killAllAIInCurrentEncounter during 1st twin sync).
    for (auto it = pairs_.rbegin(); it != pairs_.rend(); ++it) {
        TwinPair& p = *it;
        if (p.essenceGranted) {
            continue;
        }
        const int aliveCount = syncAlive(p);
        if (aliveCount >= 2) {
            p.firstEndSuppressed = true;
            if (p.firstEndMs == 0ULL) {
                p.firstEndMs = nowMs;
            }
            stashEssence(p);
            return PurgaTwinDecision::Suppress;
        }
    }

    // Priority 3: Active pair where 1 twin just died (e.g. shot without sync
    // melee) and the map/encounter script immediately granted Essence while
    // the 2nd twin is still alive.
    for (auto it = pairs_.rbegin(); it != pairs_.rend(); ++it) {
        TwinPair& p = *it;
        if (p.essenceGranted || p.firstEndSuppressed) {
            continue;
        }
        const int aliveCount = syncAlive(p);
        if (aliveCount == 1) {
            p.firstEndSuppressed = true;
            p.firstEndMs = nowMs;
            stashEssence(p);
            return PurgaTwinDecision::Suppress;
        }
    }

    // Priority 4: If both twins of a pair are already dead and haven't granted
    // yet, mark that pair granted so a duplicate trigger cannot double-reward.
    for (auto it = pairs_.rbegin(); it != pairs_.rend(); ++it) {
        TwinPair& p = *it;
        if (p.origDead && p.twinDead && !p.essenceGranted) {
            p.essenceGranted = true;
            p.deferredEssence.valid = false;
            grantedEssenceDecls_.insert(perkDecl);
            return PurgaTwinDecision::Allow;
        }
    }

    return PurgaTwinDecision::Allow;
}

PurgaTwinReplayActions PurgaTwinCoordinator::OnAiDead(void* aiEntity,
                                                      const IsAliveFn& isAlive) {
    PurgaTwinReplayActions out{};
    if (aiEntity == nullptr) {
        return out;
    }
    std::lock_guard lock(mutex_);
    TwinPair* pair = FindPairLocked(aiEntity);
    if (pair == nullptr) {
        return out;
    }

    if (aiEntity == pair->origAi) {
        pair->origDead = true;
    } else {
        pair->twinDead = true;
    }

    if (!pair->origDead && isAlive && !isAlive(pair->origAi)) {
        pair->origDead = true;
    }
    if (!pair->twinDead && isAlive && !isAlive(pair->twinAi)) {
        pair->twinDead = true;
    }

    // Still waiting for the surviving twin!
    if (!pair->origDead || !pair->twinDead) {
        return out;
    }

    // Both twins are now dead — replay any deferred actions that Twin #2 did
    // not naturally trigger on its own (e.g. shot to death instead of executed,
    // or map logic only wired to origAi).
    if (pair->deferredKillAll.valid && !pair->killAllExecuted) {
        out.replayKillAll = true;
        out.killAll = pair->deferredKillAll;
        pair->killAllExecuted = true;
        pair->deferredKillAll.valid = false;
    }
    for (const auto& flag : pair->deferredUserFlags) {
        if (std::find(pair->raisedUserFlags.begin(), pair->raisedUserFlags.end(), flag) ==
            pair->raisedUserFlags.end()) {
            out.replayUserFlags.push_back(flag);
            pair->raisedUserFlags.push_back(flag);
        }
    }
    pair->deferredUserFlags.clear();

    if (pair->deferredGiveEssence.valid && !pair->giveEssenceExecuted) {
        out.replayGiveEssence = true;
        out.giveEssence = pair->deferredGiveEssence;
        pair->giveEssenceExecuted = true;
        pair->secondTwinEnding = true;
        pair->deferredGiveEssence.valid = false;
    }

    if (!out.replayGiveEssence && pair->deferredEssence.valid && !pair->essenceGranted) {
        if (pair->deferredEssence.perkDecl != nullptr &&
            !grantedEssenceDecls_.contains(pair->deferredEssence.perkDecl)) {
            out.replayEssence = true;
            out.essence = pair->deferredEssence;
            grantedEssenceDecls_.insert(pair->deferredEssence.perkDecl);
        }
        pair->essenceGranted = true;
        pair->deferredEssence.valid = false;
    }
    return out;
}

namespace {

bool AsciiCaseInsensitiveEqual(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') {
            ca = static_cast<char>(ca + ('a' - 'A'));
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = static_cast<char>(cb + ('a' - 'A'));
        }
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

} // namespace

bool IsEligibleForPurgaExtraWave(std::string_view rawEntityName,
                                 bool isEmpoweredSpawn,
                                 bool isMoraleChampion) {
    if (isEmpoweredSpawn || isMoraleChampion) {
        return false;
    }
    const std::string name = NormalizePurgaEntityName(rawEntityName);
    if (name.empty()) {
        return false;
    }

    // Never include any boss, miniboss, leader, champion, or empowered entity.
    if (ShouldClonePurgaBoss(name, false)) {
        return false;
    }

    // Hard-exclude story bosses, superheavies (avoid duplicating zone bosses),
    // titans, vehicles, NPCs, civilians, friendly soldiers, ambient, tentacles,
    // turrets, and static hazards.
    if (StartsWith(name, "ai/boss/") || Contains(name, "/boss/") ||
        Contains(name, "ai_boss_") || EndsWith(name, "_boss") ||
        Contains(name, "leader") || Contains(name, "champion") ||
        Contains(name, "ahzrak") || Contains(name, "kreed") ||
        Contains(name, "witch") || Contains(name, "marok") ||
        Contains(name, "cthulhu") ||
        // Superheavies / zone bosses:
        Contains(name, "tyrant") || Contains(name, "cyberdemon") ||
        Contains(name, "agaddon") || Contains(name, "vagary") ||
        Contains(name, "komodo") || Contains(name, "baron") ||
        Contains(name, "abomination") || Contains(name, "behemoth") ||
        Contains(name, "giant_cacodemon") || Contains(name, "cacodemon_giant") ||
        Contains(name, "lostsoul_giant") || Contains(name, "lost_soul_giant") ||
        // Titans / dragons / mechs / vehicles:
        StartsWith(name, "ai/titan/") || Contains(name, "/titan/") ||
        Contains(name, "_titan_") || EndsWith(name, "_titan") ||
        Contains(name, "dragon") || Contains(name, "atlan") ||
        Contains(name, "serf") || Contains(name, "hell_tank") ||
        Contains(name, "sentinel_tank") || Contains(name, "_mount") ||
        // NPCs / civilians / friendlies / ambient:
        StartsWith(name, "ai/npc/") || Contains(name, "/npc/") ||
        Contains(name, "_npc_") || EndsWith(name, "_npc") ||
        StartsWith(name, "ai/ambient/") || Contains(name, "/ambient/") ||
        Contains(name, "_ambient_") || EndsWith(name, "_ambient") ||
        Contains(name, "civilian") || Contains(name, "villager") ||
        Contains(name, "cultist") || Contains(name, "flashback") ||
        Contains(name, "sentinel_soldier") || Contains(name, "ally") ||
        Contains(name, "friendly") || Contains(name, "trooper") ||
        // Static/gimmick/hazard spawns:
        Contains(name, "tentacle") || Contains(name, "turret") ||
        Contains(name, "buff_pod") || Contains(name, "buzzsaw") ||
        Contains(name, "leech") || Contains(name, "_clone") ||
        Contains(name, "hazard") || Contains(name, "dynamicclip") ||
        EndsWith(name, "_geo") || EndsWith(name, "_target") || EndsWith(name, "_clip")) {
        return false;
    }

    // Must look like an AI entityDef (canonical "ai/..." or map-inlined "..._ai_...").
    const bool looksLikeAi =
        StartsWith(name, "ai/") ||
        StartsWith(name, "ai1_") || StartsWith(name, "ai2_") ||
        StartsWith(name, "ai3_") || StartsWith(name, "ai4_") ||
        StartsWith(name, "ai5_") ||
        Contains(name, "_ai_");
    return looksLikeAi;
}

bool IsPurgaExtraWaveHeavyDemon(std::string_view rawEntityName) {
    const std::string name = NormalizePurgaEntityName(rawEntityName);
    if (name.empty()) {
        return false;
    }
    return Contains(name, "/heavy/") || Contains(name, "_heavy_") ||
           Contains(name, "hellknight") || Contains(name, "hell_knight") ||
           Contains(name, "battleknight") || Contains(name, "impstalker") ||
           Contains(name, "imp_stalker") || Contains(name, "mancubus") ||
           Contains(name, "arachnotron") || Contains(name, "revenant") ||
           Contains(name, "pinky") || Contains(name, "cacodemon") ||
           Contains(name, "whiplash") || Contains(name, "pain_elemental") ||
           Contains(name, "painelemental") || Contains(name, "archvile") ||
           Contains(name, "acolyte") || Contains(name, "wizard");
}

bool ShouldTriggerPurgaExtraWaveOnKill(bool alreadyInjected,
                                       bool entityInWaitList,
                                       std::int32_t currentWaitCount,
                                       std::int32_t targetRemainingCount) noexcept {
    if (alreadyInjected || !entityInWaitList || currentWaitCount <= 0) {
        return false;
    }
    const std::int32_t clampedTarget = (targetRemainingCount < 0) ? 0 : targetRemainingCount;
    return currentWaitCount <= (clampedTarget + 1);
}

bool MatchesPurgaWaitFilter(std::uint64_t waitMask,
                            std::string_view waitGroupLabel,
                            std::uint64_t aiTypeMask,
                            std::string_view aiGroupLabel) noexcept {
    if (!waitGroupLabel.empty() && !AsciiCaseInsensitiveEqual(waitGroupLabel, aiGroupLabel)) {
        return false;
    }
    std::uint64_t expandedMask = waitMask;
    if ((expandedMask & kEncounterSpawnAnyBit) != 0ULL) {
        expandedMask |= kEncounterSpawnAllMask;
    }
    if (expandedMask == 0ULL) {
        expandedMask = kEncounterSpawnAllMask;
    }
    std::uint64_t tm = aiTypeMask;
    if ((tm & kEncounterSpawnAnyBit) != 0ULL) {
        tm |= kEncounterSpawnAllMask;
    }
    return (tm == 0ULL) || ((tm & expandedMask) != 0ULL);
}

bool ShouldTriggerPurgaExtraWaveOnKillCount(bool alreadyInjected,
                                            bool killMatchesWait,
                                            std::int32_t currentKillCount,
                                            std::int32_t targetKillCount) noexcept {
    if (alreadyInjected || !killMatchesWait || targetKillCount <= 0 || currentKillCount < 0) {
        return false;
    }
    return currentKillCount < targetKillCount && (currentKillCount + 1) >= targetKillCount;
}

PurgaExtraWavePlan PlanPurgaExtraWave(const std::vector<PurgaWaveTemplateMeta>& templates,
                                      std::uint64_t waitMask,
                                      std::string_view waitGroupLabel,
                                      std::size_t maxTotal,
                                      std::size_t maxImmediate) {
    PurgaExtraWavePlan plan{};
    if (templates.empty() || maxTotal == 0U || maxImmediate == 0U) {
        return plan;
    }

    std::uint64_t expandedMask = waitMask;
    if ((expandedMask & kEncounterSpawnAnyBit) != 0ULL) {
        expandedMask |= kEncounterSpawnAllMask;
    }
    if (expandedMask == 0ULL) {
        expandedMask = kEncounterSpawnAllMask;
    }

    std::vector<std::size_t> matchHeavy;
    std::vector<std::size_t> matchLight;
    std::vector<std::size_t> escortHeavy;
    std::vector<std::size_t> escortLight;

    for (std::size_t i = 0; i < templates.size(); ++i) {
        const auto& t = templates[i];
        std::uint64_t tm = t.aiTypeMask;
        if ((tm & kEncounterSpawnAnyBit) != 0ULL) {
            tm |= kEncounterSpawnAllMask;
        }
        const bool typeMatches = (tm == 0ULL) || ((tm & expandedMask) != 0ULL);
        const bool labelMatches =
            waitGroupLabel.empty() || AsciiCaseInsensitiveEqual(t.groupLabel, waitGroupLabel);
        if (typeMatches && labelMatches) {
            if (t.isHeavy) {
                matchHeavy.push_back(i);
            } else {
                matchLight.push_back(i);
            }
        } else {
            if (t.isHeavy) {
                escortHeavy.push_back(i);
            } else {
                escortLight.push_back(i);
            }
        }
    }

    // Strictly require at least one eligible regular template matching the wait
    // condition. This automatically skips boss-only / leader-only / ambient waits.
    if (matchHeavy.empty() && matchLight.empty()) {
        return plan;
    }

    // Build ordered matching pool (heavies first, then regular/fodder).
    std::vector<std::size_t> matchingPool;
    matchingPool.reserve(matchHeavy.size() + matchLight.size());
    matchingPool.insert(matchingPool.end(), matchHeavy.begin(), matchHeavy.end());
    matchingPool.insert(matchingPool.end(), matchLight.begin(), matchLight.end());

    std::vector<bool> used(templates.size(), false);
    const std::size_t targetImmediate = std::min(maxImmediate, maxTotal);

    // Pick 1..maxImmediate immediate anchor demons on DISTINCT spawners first so
    // two anchors never overlap on frame 0 while WaitAIRemaining stays open.
    std::vector<void*> usedImmediateSpawners;
    for (const std::size_t idx : matchingPool) {
        if (plan.immediateIndices.size() >= targetImmediate) {
            break;
        }
        void* spw = templates[idx].targetSpawner;
        const bool dupSpawner =
            (spw != nullptr) &&
            (std::find(usedImmediateSpawners.begin(), usedImmediateSpawners.end(), spw) !=
             usedImmediateSpawners.end());
        if (!plan.immediateIndices.empty() && dupSpawner) {
            continue;
        }
        plan.immediateIndices.push_back(idx);
        used[idx] = true;
        if (spw != nullptr) {
            usedImmediateSpawners.push_back(spw);
        }
    }

    // Put remaining matching demons into the staggered queue (up to maxTotal).
    // Reserve up to 3 slots for escorts when escorts exist and matchingPool is
    // large (e.g., 20 hell soldiers + 2 heavy escorts -> balanced mix!).
    const std::size_t escortAvail = escortHeavy.size() + escortLight.size();
    const std::size_t reserveForEscorts =
        (escortAvail > 0U && maxTotal >= 4U) ? std::min<std::size_t>(escortAvail, maxTotal / 2U) : 0U;
    const std::size_t maxMatchingBudget =
        (maxTotal > reserveForEscorts) ? (maxTotal - reserveForEscorts) : maxTotal;

    for (const std::size_t idx : matchingPool) {
        if (plan.TotalCount() >= maxMatchingBudget) {
            break;
        }
        if (used[idx]) {
            continue;
        }
        plan.staggeredIndices.push_back(idx);
        used[idx] = true;
    }

    // Add wave escorts (heavies first, then fodder) up to maxTotal so waves where
    // waitAIRemaining only watches "heavy" still feel like a full arena tanda.
    for (const std::size_t idx : escortHeavy) {
        if (plan.TotalCount() >= maxTotal) {
            break;
        }
        if (!used[idx]) {
            plan.staggeredIndices.push_back(idx);
            used[idx] = true;
        }
    }
    for (const std::size_t idx : escortLight) {
        if (plan.TotalCount() >= maxTotal) {
            break;
        }
        if (!used[idx]) {
            plan.staggeredIndices.push_back(idx);
            used[idx] = true;
        }
    }

    // If we still have budget left and unused matching demons, top up cleanly.
    for (const std::size_t idx : matchingPool) {
        if (plan.TotalCount() >= maxTotal) {
            break;
        }
        if (!used[idx]) {
            plan.staggeredIndices.push_back(idx);
            used[idx] = true;
        }
    }

    return plan;
}

} // namespace survival_shield
