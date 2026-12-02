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
            const std::string normKey = NormalizePurgaSlotKey(key);
            if (!normKey.empty()) {
                slots_[normKey] = val;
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

    std::vector<std::pair<std::string, bool>> ordered(slots_.begin(), slots_.end());
    std::sort(ordered.begin(), ordered.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    std::string json = "{\n";
    for (std::size_t idx = 0; idx < ordered.size(); ++idx) {
        json += "  \"";
        json += EscapeJsonString(ordered[idx].first);
        json += "\": ";
        json += ordered[idx].second ? "true" : "false";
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

bool PurgaSlotStore::SetSlotPurga(std::string_view rawSlot, bool isPurga) {
    const std::string key = NormalizePurgaSlotKey(rawSlot);
    if (key.empty()) {
        return false;
    }
    std::lock_guard lock(mutex_);
    const auto it = slots_.find(key);
    if (it != slots_.end() && it->second == isPurga) {
        return false;
    }
    slots_[key] = isPurga;
    SaveUnlocked();
    return true;
}

bool PurgaSlotStore::IsSlotPurga(std::string_view rawSlot) const {
    const std::string key = NormalizePurgaSlotKey(rawSlot);
    if (key.empty()) {
        return false;
    }
    std::lock_guard lock(mutex_);
    const auto it = slots_.find(key);
    return it != slots_.end() && it->second;
}

void PurgaSlotStore::SetPendingNewGamePurga(bool isPurga) {
    std::lock_guard lock(mutex_);
    pendingMode_ = isPurga ? 1 : -1;
}

bool PurgaSlotStore::ConsumePendingIfApplicable(std::string_view rawSlot, bool* outAppliedPurga) {
    const std::string key = NormalizePurgaSlotKey(rawSlot);
    if (key.empty()) {
        return false;
    }
    std::lock_guard lock(mutex_);
    if (pendingMode_ == 0) {
        return false;
    }
    const bool wantPurga = (pendingMode_ > 0);
    pendingMode_ = 0;
    slots_[key] = wantPurga;
    SaveUnlocked();
    if (outAppliedPurga != nullptr) {
        *outAppliedPurga = wantPurga;
    }
    return true;
}

bool PurgaSlotStore::HasPendingNewGamePurga() const {
    std::lock_guard lock(mutex_);
    return pendingMode_ > 0;
}

} // namespace survival_shield
