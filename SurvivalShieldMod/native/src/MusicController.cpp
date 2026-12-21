#include "MusicController.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include "SettingsStore.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace survival_shield {

namespace {

constexpr std::array<MusicCatalogEntry, 28> kMusicCatalog = {{
    // Base Campaign (13 tracks — dedicated main_heavy_high combat tier)
    {"m1_intro", L"Depredador liberado", L"Finishing Move",
     wwise_music::kSwitchM1Intro, wwise_music::kStateMainHeavyHigh, 0xFF9E3F24U, false},
    {"m2_hebeth", L"Batalla en el Atlan", L"Finishing Move",
     wwise_music::kSwitchM2Hebeth, wwise_music::kStateMainHeavyHigh, 0xFF2D6E76U, false},
    {"m3_holy_city", L"Rojo sangre", L"Finishing Move",
     wwise_music::kSwitchM3HolyCity, wwise_music::kStateMainHeavyHigh, 0xFF8C2525U, false},
    {"m4_siege", L"Asedio imp\u00EDo", L"Finishing Move",
     wwise_music::kSwitchM4Siege, wwise_music::kStateMainHeavyHigh, 0xFF3E6A58U, false},
    {"m5_forge", L"Persecuci\u00F3n de demonios", L"Finishing Move",
     wwise_music::kSwitchM5Forge, wwise_music::kStateMainHeavyHigh, 0xFFB05824U, false},
    {"m6_hell", L"Abismo infernal", L"Finishing Move",
     wwise_music::kSwitchM6Hell, wwise_music::kStateMainHeavyHigh, 0xFFA1351EU, false},
    {"m7_armada", L"Grieta infernal", L"Finishing Move",
     wwise_music::kSwitchM7Armada, wwise_music::kStateMainHeavyHigh, 0xFF5D4C78U, false},
    {"m8_terror_below", L"Bestia ancestral", L"Finishing Move",
     wwise_music::kSwitchM8TerrorBelow, wwise_music::kStateMainHeavyHigh, 0xFF2A5B4BU, false},
    {"m9_cosmic_realm_a", L"Hacia el vac\u00EDo", L"Finishing Move",
     wwise_music::kSwitchM9CosmicRealmA, wwise_music::kStateMainHeavyHigh, 0xFF28606EU, false},
    {"m10_cosmic_realm_b", L"Lo que yace abajo", L"Finishing Move",
     wwise_music::kSwitchM10CosmicRealmB, wwise_music::kStateMainHeavyHigh, 0xFF225060U, false},
    {"m11_styx", L"Batalla de la marea negra", L"Finishing Move",
     wwise_music::kSwitchM11Styx, wwise_music::kStateMainHeavyHigh, 0xFF335568U, false},
    {"m12_argent_return", L"Acero m\u00E1s all\u00E1 de la tumba", L"Finishing Move",
     wwise_music::kSwitchM12ArgentReturn, wwise_music::kStateMainHeavyHigh, 0xFF6B5332U, false},
    {"m13_final_battle", L"Coloso desatado", L"Finishing Move",
     wwise_music::kSwitchM13FinalBattle, wwise_music::kStateMainHeavyHigh, 0xFFB33822U, false},
    // Base Standalone Boss / Arena Jukebox (7 tracks — jukebox_heavy)
    {"crusader_jukebox", L"Entre hechizo y llama", L"Finishing Move",
     wwise_music::kSwitchCrusaderJukebox, wwise_music::kStateJukeboxHeavy, 0xFFA64A25U, false},
    {"apotheosis_jukebox", L"Apoteosis", L"Finishing Move",
     wwise_music::kSwitchApotheosisJukebox, wwise_music::kStateJukeboxHeavy, 0xFF8C662BU, false},
    {"theomachy_jukebox", L"Teomaquia", L"Finishing Move",
     wwise_music::kSwitchTheomachyJukebox, wwise_music::kStateJukeboxHeavy, 0xFF476970U, false},
    {"bloodspill_jukebox", L"Derramamiento de sangre", L"Finishing Move",
     wwise_music::kSwitchBloodspillJukebox, wwise_music::kStateJukeboxHeavy, 0xFF962424U, false},
    {"divine_retribution_jukebox", L"Retribuci\u00F3n divina", L"Finishing Move",
     wwise_music::kSwitchDivineRetributionJukebox, wwise_music::kStateJukeboxHeavy, 0xFF7D552EU, false},
    {"from_the_ashes_jukebox", L"Desde las cenizas", L"Finishing Move",
     wwise_music::kSwitchFromTheAshesJukebox, wwise_music::kStateJukeboxHeavy, 0xFFAD4722U, false},
    {"wither_and_writhe_jukebox", L"Marchitar y retorcer", L"Finishing Move",
     wwise_music::kSwitchWitherAndWritheJukebox, wwise_music::kStateJukeboxHeavy, 0xFF4D3E60U, false},
    // DLC1 Revelations (8 tracks — jukebox_heavy, gated by DLC1 ownership)
    {"m16_upper_hell", L"Alto Consejo", L"Finishing Move",
     wwise_music::kSwitchM16UpperHell, wwise_music::kStateJukeboxHeavy, 0xFF9C2E2EU, true},
    {"m17_ice_hell", L"Tundra carmes\u00ED", L"Finishing Move",
     wwise_music::kSwitchM17IceHell, wwise_music::kStateJukeboxHeavy, 0xFF783848U, true},
    {"m18_cosmic_maze", L"Abismo fractal", L"Finishing Move",
     wwise_music::kSwitchM18CosmicMaze, wwise_music::kStateJukeboxHeavy, 0xFF2A6972U, true},
    {"m20_bone_city", L"Valle de huesos", L"Finishing Move",
     wwise_music::kSwitchM20BoneCity, wwise_music::kStateJukeboxHeavy, 0xFF6B5B45U, true},
    {"m21_argent_dnur", L"Hasta que termine II", L"Finishing Move",
     wwise_music::kSwitchM21ArgentDnur, wwise_music::kStateJukeboxHeavy, 0xFFAC4920U, true},
    {"abomination_first_fight_jukebox", L"Abominaci\u00F3n I", L"Finishing Move",
     wwise_music::kSwitchAbominationFirstJukebox, wwise_music::kStateJukeboxHeavy, 0xFF5D3A5EU, true},
    {"marok_boss_fight_jukebox", L"Marok", L"Finishing Move",
     wwise_music::kSwitchMarokBossJukebox, wwise_music::kStateJukeboxHeavy, 0xFF8C3E24U, true},
    {"abomination_second_fight_jukebox", L"Abominaci\u00F3n II", L"Finishing Move",
     wwise_music::kSwitchAbominationSecondJukebox, wwise_music::kStateJukeboxHeavy, 0xFF703266U, true},
}};

std::string NormalizeTrackKey(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (const char c : raw) {
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c + ('a' - 'A')));
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') {
            out.push_back(c);
        }
    }
    return out;
}

std::string EscapeJsonString(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8U);
    for (const unsigned char ch : s) {
        if (ch == '\\') {
            out += "\\\\";
        } else if (ch == '"') {
            out += "\\\"";
        } else if (ch == '\n') {
            out += "\\n";
        } else if (ch == '\r') {
            out += "\\r";
        } else if (ch == '\t') {
            out += "\\t";
        } else if (ch < 0x20U) {
            char buf[8]{};
            snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(ch));
            out += buf;
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}

void SkipWs(std::string_view s, std::size_t& pos) noexcept {
    while (pos < s.size() &&
           (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) {
        ++pos;
    }
}

bool ParseJsonString(std::string_view s, std::size_t& pos, std::string& out) {
    SkipWs(s, pos);
    if (pos >= s.size() || s[pos] != '"') {
        return false;
    }
    ++pos;
    out.clear();
    while (pos < s.size()) {
        const char ch = s[pos++];
        if (ch == '"') {
            return true;
        }
        if (ch == '\\') {
            if (pos >= s.size()) {
                return false;
            }
            const char esc = s[pos++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                default: out.push_back(esc); break;
            }
        } else {
            out.push_back(ch);
        }
    }
    return false;
}

bool ParseJsonBool(std::string_view s, std::size_t& pos, bool& out) {
    SkipWs(s, pos);
    if (pos + 4U <= s.size() && s.compare(pos, 4U, "true") == 0) {
        pos += 4U;
        out = true;
        return true;
    }
    if (pos + 5U <= s.size() && s.compare(pos, 5U, "false") == 0) {
        pos += 5U;
        out = false;
        return true;
    }
    return false;
}

bool ParseJsonDouble(std::string_view s, std::size_t& pos, double& out) {
    SkipWs(s, pos);
    if (pos >= s.size()) {
        return false;
    }
    std::size_t end = pos;
    if (s[end] == '-' || s[end] == '+') {
        ++end;
    }
    bool sawDigit = false;
    while (end < s.size() &&
           ((s[end] >= '0' && s[end] <= '9') || s[end] == '.')) {
        if (s[end] >= '0' && s[end] <= '9') {
            sawDigit = true;
        }
        ++end;
    }
    if (!sawDigit) {
        return false;
    }
    std::string token(s.substr(pos, end - pos));
    char* parseEnd = nullptr;
    const double val = std::strtod(token.c_str(), &parseEnd);
    if (parseEnd != token.c_str() + token.size() || !std::isfinite(val)) {
        return false;
    }
    pos = end;
    out = val;
    return true;
}

void SkipJsonValue(std::string_view s, std::size_t& pos) {
    SkipWs(s, pos);
    if (pos >= s.size()) {
        return;
    }
    const char c = s[pos];
    if (c == '"') {
        std::string dummy;
        ParseJsonString(s, pos, dummy);
        return;
    }
    if (c == '{' || c == '[') {
        const char openCh = c;
        const char closeCh = (c == '{') ? '}' : ']';
        int depth = 0;
        bool inStr = false;
        while (pos < s.size()) {
            const char cur = s[pos++];
            if (cur == '\\' && inStr && pos < s.size()) {
                ++pos;
                continue;
            }
            if (cur == '"') {
                inStr = !inStr;
                continue;
            }
            if (!inStr) {
                if (cur == openCh) {
                    ++depth;
                } else if (cur == closeCh) {
                    --depth;
                    if (depth <= 0) {
                        return;
                    }
                }
            }
        }
        return;
    }
    while (pos < s.size() && s[pos] != ',' && s[pos] != '}' && s[pos] != ']') {
        ++pos;
    }
}

bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb + ('a' - 'A'));
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

std::string MakeFullOrRelativeMusicPathUtf8(const std::filesystem::path& musicDir,
                                            const std::string& fileNameUtf8) {
    if (musicDir.empty()) {
        return fileNameUtf8;
    }
    const std::filesystem::path p = musicDir / std::filesystem::path(Utf8ToWide(fileNameUtf8));
    return WideToUtf8(p.wstring());
}

} // namespace

namespace wwise_music {

const wchar_t* SwitchName(std::uint32_t switchId) noexcept {
    switch (switchId) {
        case 0U: return L"<none>";
        case kSwitchM1Intro: return L"m1_intro";
        case kSwitchM2Hebeth: return L"m2_hebeth";
        case kSwitchM2bHebethAtlan: return L"m2b_hebeth_atlan";
        case kSwitchM3HolyCity: return L"m3_holy_city";
        case kSwitchM3bHolyCityDragon: return L"m3b_holy_city_dragon";
        case kSwitchM4Siege: return L"m4_siege";
        case kSwitchM5Forge: return L"m5_forge";
        case kSwitchM6Hell: return L"m6_hell";
        case kSwitchM7Armada: return L"m7_armada";
        case kSwitchM8TerrorBelow: return L"m8_terror_below";
        case kSwitchM9CosmicRealmA: return L"m9_cosmic_realm_a";
        case kSwitchM10CosmicRealmB: return L"m10_cosmic_realm_b";
        case kSwitchM11Styx: return L"m11_styx";
        case kSwitchM12ArgentReturn: return L"m12_argent_return";
        case kSwitchM13FinalBattle: return L"m13_final_battle";
        case kSwitchM14HellBoss: return L"m14_hell_boss";
        case kSwitchCrusaderJukebox: return L"crusader_jukebox";
        case kSwitchApotheosisJukebox: return L"apotheosis_jukebox";
        case kSwitchTheomachyJukebox: return L"theomachy_jukebox";
        case kSwitchBloodspillJukebox: return L"bloodspill_jukebox";
        case kSwitchDivineRetributionJukebox: return L"divine_retribution_jukebox";
        case kSwitchFromTheAshesJukebox: return L"from_the_ashes_jukebox";
        case kSwitchWitherAndWritheJukebox: return L"wither_and_writhe_jukebox";
        case kSwitchM15Hub: return L"m15_hub";
        case kSwitchM16UpperHell: return L"m16_upper_hell";
        case kSwitchM17IceHell: return L"m17_ice_hell";
        case kSwitchM18CosmicMaze: return L"m18_cosmic_maze";
        case kSwitchM20BoneCity: return L"m20_bone_city";
        case kSwitchM21ArgentDnur: return L"m21_argent_dnur";
        case kSwitchM22MasterArenas: return L"m22_master_arenas";
        case kSwitchAbominationFirstJukebox: return L"abomination_first_fight_jukebox";
        case kSwitchMarokBossJukebox: return L"marok_boss_fight_jukebox";
        case kSwitchAbominationSecondJukebox: return L"abomination_second_fight_jukebox";
        case kSwitchMenuMusic: return L"menu_music";
        case kSwitchEndCreditsMusic: return L"end_credits_music";
        case kSwitchNoMusic: return L"no_music";
        default: return L"jukebox_or_other";
    }
}

const wchar_t* StateName(std::uint32_t stateId) noexcept {
    switch (stateId) {
        case 0U: return L"<none>";
        case kStateNone: return L"None";
        case kStateMainAmbient: return L"main_ambient";
        case kStateSecretAmbient: return L"secret_ambient";
        case kStateMainPreCombat: return L"main_pre_combat";
        case kStateMainLight: return L"main_light";
        case kStateMainHeavyLow: return L"main_heavy_low";
        case kStateMainHeavy: return L"main_heavy";
        case kStateMainHeavyHigh: return L"main_heavy_high";
        case kStateJukeboxHeavy: return L"jukebox_heavy";
        case kStateAtlanLightCombatLow: return L"atlan_light_combat_low";
        case kStateAtlanLightCombat: return L"atlan_light_combat";
        case kStateDragonFlight: return L"dragon_flight";
        case kStateBossStart: return L"boss_start";
        case kStateBossPhase1: return L"boss_phase_1";
        case kStateBossPhase2: return L"boss_phase_2";
        case kStateBossPhase3: return L"boss_phase_3";
        case kStateBossEnd: return L"boss_end";
        case kStateUberBoss: return L"uber_boss";
        case kStateSilent: return L"silent";
        case kStateEndOfLevel: return L"end_of_level";
        case kStateStingerPositive: return L"stinger_positive";
        case kStateStingerNegative: return L"stinger_negative";
        case kStateMainClassic: return L"main_classic";
        case kStateCinematic01Start: return L"cinematic_01_start";
        case kStateArenaPortal1: return L"arena_portal_1";
        case kStateArenaPortal2: return L"arena_portal_2";
        case kStateArenaPortal3: return L"arena_portal_3";
        case kStateArenaPortal4: return L"arena_portal_4";
        case kStateArenaPortal5: return L"arena_portal_5";
        default: return L"other_state";
    }
}

std::uint32_t InferSwitchFromMapName(std::string_view mapName) noexcept {
    if (mapName.empty()) {
        return 0U;
    }
    auto has = [mapName](std::string_view needle) noexcept {
        if (needle.empty() || needle.size() > mapName.size()) {
            return false;
        }
        for (std::size_t i = 0; i + needle.size() <= mapName.size(); ++i) {
            bool match = true;
            for (std::size_t j = 0; j < needle.size(); ++j) {
                char a = mapName[i + j];
                char b = needle[j];
                if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + ('a' - 'A'));
                if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + ('a' - 'A'));
                if (a != b) {
                    match = false;
                    break;
                }
            }
            if (match) {
                return true;
            }
        }
        return false;
    };

    if (has("shell")) return kSwitchMenuMusic;
    if (has("m22_master_arenas")) return kSwitchM22MasterArenas;
    if (has("m21_argent_dnur") || has("m21_demon_forge")) return kSwitchM21ArgentDnur;
    if (has("m20_bone")) return kSwitchM20BoneCity;
    if (has("m18_cosmic_maze")) return kSwitchM18CosmicMaze;
    if (has("m17_ice_hell")) return kSwitchM17IceHell;
    if (has("m16_upper_hell")) return kSwitchM16UpperHell;
    if (has("m15_hub")) return kSwitchM15Hub;
    if (has("m14_hell_boss")) return kSwitchM14HellBoss;
    if (has("m13_final_battle")) return kSwitchM13FinalBattle;
    if (has("m12_argent")) return kSwitchM12ArgentReturn;
    if (has("m11_styx")) return kSwitchM11Styx;
    if (has("m10_cosmic") || has("m10b_cosmic")) return kSwitchM10CosmicRealmB;
    if (has("m9_cosmic") || has("m9b_cosmic")) return kSwitchM9CosmicRealmA;
    if (has("m8_terror")) return kSwitchM8TerrorBelow;
    if (has("m7_armada") || has("m7b_armada")) return kSwitchM7Armada;
    if (has("m6_hell") || has("m6b_hell")) return kSwitchM6Hell;
    if (has("m5_forge") || has("m5b_forge")) return kSwitchM5Forge;
    if (has("m4_siege") || has("m4b_siege")) return kSwitchM4Siege;
    if (has("m3b_holy_city_dragon")) return kSwitchM3bHolyCityDragon;
    if (has("m3_holy_city")) return kSwitchM3HolyCity;
    if (has("m2b_hebeth_atlan")) return kSwitchM2bHebethAtlan;
    if (has("m2_hebeth")) return kSwitchM2Hebeth;
    if (has("m1_intro")) return kSwitchM1Intro;
    return 0U;
}

} // namespace wwise_music

std::span<const MusicCatalogEntry> GetMusicCatalog() noexcept {
    return kMusicCatalog;
}

const MusicCatalogEntry* FindMusicCatalogById(std::string_view id) noexcept {
    const std::string key = NormalizeTrackKey(id);
    if (key.empty()) {
        return nullptr;
    }
    for (const auto& entry : kMusicCatalog) {
        if (key == entry.id) {
            return &entry;
        }
    }
    return nullptr;
}

const MusicCatalogEntry* FindMusicCatalogBySwitch(std::uint32_t switchId) noexcept {
    if (switchId == 0U) {
        return nullptr;
    }
    for (const auto& entry : kMusicCatalog) {
        if (entry.switchId == switchId) {
            return &entry;
        }
    }
    return nullptr;
}

double ResolveCustomLoopRestartSec(double startSec, double durationSec) noexcept {
    if (!std::isfinite(startSec) || startSec < 0.0) {
        startSec = 0.0;
    }
    if (!std::isfinite(durationSec) || durationSec < 0.0) {
        durationSec = 0.0;
    }
    if (startSec > 0.01) {
        if (durationSec > 0.5) {
            return std::clamp(startSec, 0.0, std::max(0.0, durationSec - 0.5));
        }
        return startSec;
    }
    // Player did not set a custom start point -> fall back to second 1 (1.0s).
    if (durationSec > 0.0 && durationSec <= 1.5) {
        return 0.0;
    }
    return 1.0;
}

double ResolveCustomLoopEndSec(double startSec, double loopEndSec, double durationSec) noexcept {
    if (!std::isfinite(startSec) || startSec < 0.0) {
        startSec = 0.0;
    }
    if (!std::isfinite(loopEndSec) || loopEndSec < 0.0) {
        loopEndSec = 0.0;
    }
    if (!std::isfinite(durationSec) || durationSec < 0.0) {
        durationSec = 0.0;
    }
    if (loopEndSec > startSec + 0.5 && (durationSec <= 0.0 || loopEndSec < durationSec)) {
        return loopEndSec;
    }
    return (durationSec > 0.0) ? durationSec : 0.0;
}

std::string WideToUtf8(std::wstring_view ws) {
    if (ws.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

bool IsSupportedCustomAudioExtension(const std::filesystem::path& p) noexcept {
    std::wstring ext = p.extension().wstring();
    for (wchar_t& ch : ext) {
        if (ch >= L'A' && ch <= L'Z') {
            ch = static_cast<wchar_t>(ch + (L'a' - L'A'));
        }
    }
    return ext == L".mp3" || ext == L".wav" || ext == L".flac" ||
           ext == L".m4a" || ext == L".aac" || ext == L".wma";
}

RocolaConfigStore::RocolaConfigStore(std::wstring filePath) : path_(std::move(filePath)) {}

void RocolaConfigStore::SetPath(std::wstring filePath) {
    std::lock_guard lock(mutex_);
    path_ = std::move(filePath);
}

std::wstring RocolaConfigStore::Path() const {
    std::lock_guard lock(mutex_);
    return path_;
}

bool RocolaConfigStore::Load() {
    std::lock_guard lock(mutex_);
    config_ = RocolaConfig{};
    if (path_.empty()) {
        return false;
    }
    std::ifstream file(std::filesystem::path(path_), std::ios::binary);
    if (!file) {
        return false;
    }
    const std::string json((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::size_t pos = 0;
    SkipWs(json, pos);
    if (pos >= json.size() || json[pos] != '{') {
        return false;
    }
    ++pos;

    auto parseIdArray = [&](std::vector<std::string>& outList) {
        outList.clear();
        SkipWs(json, pos);
        if (pos >= json.size() || json[pos] != '[') {
            SkipJsonValue(json, pos);
            return;
        }
        ++pos;
        while (pos < json.size()) {
            SkipWs(json, pos);
            if (pos < json.size() && json[pos] == ']') {
                ++pos;
                return;
            }
            if (pos < json.size() && json[pos] == ',') {
                ++pos;
                continue;
            }
            std::string id;
            if (!ParseJsonString(json, pos, id)) {
                SkipJsonValue(json, pos);
                continue;
            }
            if (const auto* entry = FindMusicCatalogById(id)) {
                if (std::find(outList.begin(), outList.end(), entry->id) == outList.end()) {
                    outList.emplace_back(entry->id);
                }
            }
        }
    };

    auto parseCustomArray = [&](std::vector<CustomMusicTrack>& outTracks) {
        outTracks.clear();
        SkipWs(json, pos);
        if (pos >= json.size() || json[pos] != '[') {
            SkipJsonValue(json, pos);
            return;
        }
        ++pos;
        while (pos < json.size()) {
            SkipWs(json, pos);
            if (pos < json.size() && json[pos] == ']') {
                ++pos;
                return;
            }
            if (pos < json.size() && json[pos] == ',') {
                ++pos;
                continue;
            }
            if (json[pos] != '{') {
                SkipJsonValue(json, pos);
                continue;
            }
            ++pos;
            CustomMusicTrack tr{};
            while (pos < json.size()) {
                SkipWs(json, pos);
                if (pos < json.size() && json[pos] == '}') {
                    ++pos;
                    break;
                }
                if (pos < json.size() && json[pos] == ',') {
                    ++pos;
                    continue;
                }
                std::string k;
                if (!ParseJsonString(json, pos, k)) {
                    ++pos;
                    continue;
                }
                SkipWs(json, pos);
                if (pos >= json.size() || json[pos] != ':') {
                    continue;
                }
                ++pos;
                if (k == "file") {
                    ParseJsonString(json, pos, tr.fileNameUtf8);
                } else if (k == "supercharge") {
                    ParseJsonBool(json, pos, tr.enabledSupercharge);
                } else if (k == "combat") {
                    ParseJsonBool(json, pos, tr.enabledCombat);
                } else if (k == "startSec") {
                    ParseJsonDouble(json, pos, tr.startSec);
                    tr.startSec = std::max(0.0, tr.startSec);
                } else if (k == "loopEnabled") {
                    ParseJsonBool(json, pos, tr.loopEnabled);
                } else if (k == "loopEndSec") {
                    ParseJsonDouble(json, pos, tr.loopEndSec);
                    tr.loopEndSec = std::max(0.0, tr.loopEndSec);
                } else if (k == "durationSec") {
                    ParseJsonDouble(json, pos, tr.cachedDurationSec);
                    tr.cachedDurationSec = std::max(0.0, tr.cachedDurationSec);
                } else {
                    SkipJsonValue(json, pos);
                }
            }
            if (!tr.fileNameUtf8.empty()) {
                outTracks.push_back(std::move(tr));
            }
        }
    };

    while (pos < json.size()) {
        SkipWs(json, pos);
        if (pos < json.size() && json[pos] == '}') {
            break;
        }
        if (pos < json.size() && json[pos] == ',') {
            ++pos;
            continue;
        }
        std::string key;
        if (!ParseJsonString(json, pos, key)) {
            ++pos;
            continue;
        }
        SkipWs(json, pos);
        if (pos >= json.size() || json[pos] != ':') {
            continue;
        }
        ++pos;

        if (key == "musicEnabled") {
            ParseJsonBool(json, pos, config_.musicEnabled);
        } else if (key == "shuffleSupercharge") {
            ParseJsonBool(json, pos, config_.shuffleSupercharge);
        } else if (key == "superchargeHoldSec") {
            double v = 30.0;
            if (ParseJsonDouble(json, pos, v)) {
                config_.superchargeHoldSec = std::clamp(static_cast<int>(std::lround(v)), 5, 300);
            }
        } else if (key == "customVolume") {
            double v = 80.0;
            if (ParseJsonDouble(json, pos, v)) {
                config_.customVolume = std::clamp(static_cast<int>(std::lround(v)), 0, 100);
            }
        } else if (key == "combatOverrideEnabled") {
            ParseJsonBool(json, pos, config_.combatOverrideEnabled);
        } else if (key == "selectedOfficialIds") {
            parseIdArray(config_.selectedOfficialIds);
        } else if (key == "combatOfficialIds") {
            parseIdArray(config_.combatOfficialIds);
        } else if (key == "customTracks") {
            parseCustomArray(config_.customTracks);
        } else {
            SkipJsonValue(json, pos);
        }
    }
    return true;
}

bool RocolaConfigStore::Save() const {
    std::lock_guard lock(mutex_);
    return SaveLocked();
}

bool RocolaConfigStore::SaveLocked() const {
    if (path_.empty()) {
        return false;
    }
    const std::filesystem::path target(path_);
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
        return false;
    }
    const std::wstring tempPath = path_ + L".tmp";
    {
        std::ofstream file(std::filesystem::path(tempPath), std::ios::binary | std::ios::trunc);
        if (!file) {
            return false;
        }
        auto writeIdArray = [&](const char* name, const std::vector<std::string>& ids) {
            file << "  \"" << name << "\": [";
            bool first = true;
            for (const auto& entry : kMusicCatalog) {
                if (std::find(ids.begin(), ids.end(), entry.id) == ids.end()) {
                    continue;
                }
                if (!first) {
                    file << ",";
                }
                file << "\n    \"" << entry.id << "\"";
                first = false;
            }
            if (!first) {
                file << "\n  ";
            }
            file << "]";
        };

        file << "{\n";
        file << "  \"musicEnabled\": " << (config_.musicEnabled ? "true" : "false") << ",\n";
        file << "  \"shuffleSupercharge\": " << (config_.shuffleSupercharge ? "true" : "false") << ",\n";
        file << "  \"superchargeHoldSec\": " << std::clamp(config_.superchargeHoldSec, 5, 300) << ",\n";
        file << "  \"customVolume\": " << std::clamp(config_.customVolume, 0, 100) << ",\n";
        file << "  \"combatOverrideEnabled\": " << (config_.combatOverrideEnabled ? "true" : "false") << ",\n";
        writeIdArray("selectedOfficialIds", config_.selectedOfficialIds);
        file << ",\n";
        writeIdArray("combatOfficialIds", config_.combatOfficialIds);
        file << ",\n  \"customTracks\": [";
        for (std::size_t i = 0; i < config_.customTracks.size(); ++i) {
            const auto& tr = config_.customTracks[i];
            if (i > 0) {
                file << ",";
            }
            char numBuf[128]{};
            snprintf(numBuf, sizeof(numBuf),
                     "%.2f, \"loopEnabled\": %s, \"loopEndSec\": %.2f, \"durationSec\": %.2f",
                     std::max(0.0, tr.startSec),
                     tr.loopEnabled ? "true" : "false",
                     std::max(0.0, tr.loopEndSec),
                     std::max(0.0, tr.cachedDurationSec));
            file << "\n    {\"file\": \"" << EscapeJsonString(tr.fileNameUtf8)
                 << "\", \"supercharge\": " << (tr.enabledSupercharge ? "true" : "false")
                 << ", \"combat\": " << (tr.enabledCombat ? "true" : "false")
                 << ", \"startSec\": " << numBuf << "}";
        }
        if (!config_.customTracks.empty()) {
            file << "\n  ";
        }
        file << "]\n}\n";
        file.flush();
        if (!file) {
            return false;
        }
    }
    return MoveFileExW(tempPath.c_str(), path_.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

RocolaConfig RocolaConfigStore::Snapshot() const {
    std::lock_guard lock(mutex_);
    return config_;
}

void RocolaConfigStore::Apply(RocolaConfig cfg, bool saveToDisk) {
    cfg.superchargeHoldSec = std::clamp(cfg.superchargeHoldSec, 5, 300);
    cfg.customVolume = std::clamp(cfg.customVolume, 0, 100);
    {
        std::lock_guard lock(mutex_);
        config_ = std::move(cfg);
        if (saveToDisk) {
            SaveLocked();
        }
    }
}

bool RocolaConfigStore::IsOfficialSelected(std::string_view id, bool forCombat) const {
    const auto* entry = FindMusicCatalogById(id);
    if (entry == nullptr) {
        return false;
    }
    std::lock_guard lock(mutex_);
    const auto& list = forCombat ? config_.combatOfficialIds : config_.selectedOfficialIds;
    return std::find(list.begin(), list.end(), entry->id) != list.end();
}

bool RocolaConfigStore::SetOfficialSelected(std::string_view id, bool selected, bool forCombat) {
    const auto* entry = FindMusicCatalogById(id);
    if (entry == nullptr) {
        return false;
    }
    std::lock_guard lock(mutex_);
    auto& list = forCombat ? config_.combatOfficialIds : config_.selectedOfficialIds;
    const auto it = std::find(list.begin(), list.end(), entry->id);
    const bool already = (it != list.end());
    if (already == selected) {
        return true;
    }
    if (selected) {
        list.emplace_back(entry->id);
    } else {
        list.erase(it);
    }
    return SaveLocked();
}

bool RocolaConfigStore::ScanMusicFolder(const std::filesystem::path& musicDir) {
    if (musicDir.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(musicDir, ec) || !std::filesystem::is_directory(musicDir, ec)) {
        return false;
    }

    std::vector<std::string> foundNames;
    for (const auto& entry : std::filesystem::directory_iterator(musicDir, ec)) {
        if (ec) {
            break;
        }
        if (!entry.is_regular_file(ec)) {
            continue;
        }
        if (!IsSupportedCustomAudioExtension(entry.path())) {
            continue;
        }
        const std::string utf8 = WideToUtf8(entry.path().filename().wstring());
        if (!utf8.empty()) {
            foundNames.push_back(utf8);
        }
    }
    std::sort(foundNames.begin(), foundNames.end());

    std::lock_guard lock(mutex_);
    bool addedAny = false;
    for (const auto& fn : foundNames) {
        bool exists = false;
        for (const auto& existing : config_.customTracks) {
            if (EqualsIgnoreCaseAscii(existing.fileNameUtf8, fn)) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            CustomMusicTrack tr{};
            tr.fileNameUtf8 = fn;
            tr.enabledSupercharge = true;
            tr.enabledCombat = false;
            tr.startSec = 0.0;
            tr.loopEnabled = true;
            tr.loopEndSec = 0.0;
            config_.customTracks.push_back(std::move(tr));
            addedAny = true;
        }
    }
    if (addedAny) {
        SaveLocked();
    }
    return addedAny;
}

std::vector<MusicPlaylistChoice> RocolaConfigStore::BuildSuperchargePlaylist(
    bool dlc1Owned, const std::filesystem::path& musicDir) const {
    std::lock_guard lock(mutex_);
    std::vector<MusicPlaylistChoice> out;
    for (const auto& entry : kMusicCatalog) {
        if (entry.requiresDlc1 && !dlc1Owned) {
            continue;
        }
        if (std::find(config_.selectedOfficialIds.begin(),
                      config_.selectedOfficialIds.end(),
                      entry.id) != config_.selectedOfficialIds.end()) {
            MusicPlaylistChoice c{};
            c.isCustom = false;
            c.idOrFileUtf8 = entry.id;
            c.switchId = entry.switchId;
            c.peakStateId = entry.peakStateId;
            out.push_back(std::move(c));
        }
    }
    std::error_code ec;
    for (const auto& tr : config_.customTracks) {
        if (!tr.enabledSupercharge || tr.fileNameUtf8.empty()) {
            continue;
        }
        if (!musicDir.empty()) {
            const auto full = musicDir / std::filesystem::path(Utf8ToWide(tr.fileNameUtf8));
            if (!std::filesystem::exists(full, ec)) {
                continue;
            }
        }
        MusicPlaylistChoice c{};
        c.isCustom = true;
        c.idOrFileUtf8 = MakeFullOrRelativeMusicPathUtf8(musicDir, tr.fileNameUtf8);
        c.startSec = tr.startSec;
        c.loopEnabled = tr.loopEnabled;
        c.loopEndSec = tr.loopEndSec;
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<MusicPlaylistChoice> RocolaConfigStore::BuildCombatPlaylist(
    bool dlc1Owned, const std::filesystem::path& musicDir) const {
    std::lock_guard lock(mutex_);
    std::vector<MusicPlaylistChoice> out;
    if (!config_.combatOverrideEnabled) {
        return out;
    }
    for (const auto& entry : kMusicCatalog) {
        if (entry.requiresDlc1 && !dlc1Owned) {
            continue;
        }
        if (std::find(config_.combatOfficialIds.begin(),
                      config_.combatOfficialIds.end(),
                      entry.id) != config_.combatOfficialIds.end()) {
            MusicPlaylistChoice c{};
            c.isCustom = false;
            c.idOrFileUtf8 = entry.id;
            c.switchId = entry.switchId;
            c.peakStateId = entry.peakStateId;
            out.push_back(std::move(c));
        }
    }
    std::error_code ec;
    for (const auto& tr : config_.customTracks) {
        if (!tr.enabledCombat || tr.fileNameUtf8.empty()) {
            continue;
        }
        if (!musicDir.empty()) {
            const auto full = musicDir / std::filesystem::path(Utf8ToWide(tr.fileNameUtf8));
            if (!std::filesystem::exists(full, ec)) {
                continue;
            }
        }
        MusicPlaylistChoice c{};
        c.isCustom = true;
        c.idOrFileUtf8 = MakeFullOrRelativeMusicPathUtf8(musicDir, tr.fileNameUtf8);
        c.startSec = tr.startSec;
        c.loopEnabled = tr.loopEnabled;
        c.loopEndSec = tr.loopEndSec;
        out.push_back(std::move(c));
    }
    return out;
}

std::wstring DefaultRocolaConfigPath() {
    const auto dir = SettingsStore::StorageDirectory();
    return dir.empty() ? std::wstring{} : (dir / L"music_rocola.json").wstring();
}

std::filesystem::path ResolveMusicFolderPath(const std::filesystem::path& anchorDir) {
    std::error_code ec;
    if (!anchorDir.empty()) {
        const auto sibling = anchorDir.parent_path() / L"music";
        if (std::filesystem::exists(anchorDir.parent_path() / L"mods", ec) ||
            std::filesystem::exists(sibling, ec)) {
            std::filesystem::create_directories(sibling, ec);
            return sibling;
        }
        const auto child = anchorDir / L"music";
        if (std::filesystem::exists(anchorDir / L"mods", ec) ||
            std::filesystem::exists(child, ec)) {
            std::filesystem::create_directories(child, ec);
            return child;
        }
    }
    wchar_t exeBuf[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exeBuf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        const std::filesystem::path exeDir = std::filesystem::path(exeBuf).parent_path();
        const auto parentMusic = exeDir.parent_path() / L"music";
        if (std::filesystem::exists(exeDir.parent_path() / L"mods", ec) ||
            std::filesystem::exists(parentMusic, ec)) {
            std::filesystem::create_directories(parentMusic, ec);
            return parentMusic;
        }
    }
    const auto storeDir = SettingsStore::StorageDirectory();
    if (!storeDir.empty()) {
        const auto fallback = storeDir / L"music";
        std::filesystem::create_directories(fallback, ec);
        return fallback;
    }
    return {};
}

RocolaConfigStore& SharedRocolaConfig() {
    static RocolaConfigStore instance(DefaultRocolaConfigPath());
    return instance;
}

MusicTrackTier MusicController::ClassifyTrack(std::uint32_t switchId) noexcept {
    using namespace wwise_music;
    switch (switchId) {
        case 0U:
        case kSwitchM22MasterArenas:
        case kSwitchMenuMusic:
        case kSwitchEndCreditsMusic:
        case kSwitchNoMusic:
            return MusicTrackTier::Unsupported;

        case kSwitchM1Intro:
        case kSwitchM2Hebeth:
        case kSwitchM2bHebethAtlan:
        case kSwitchM3HolyCity:
        case kSwitchM3bHolyCityDragon:
        case kSwitchM4Siege:
        case kSwitchM5Forge:
        case kSwitchM6Hell:
        case kSwitchM7Armada:
        case kSwitchM8TerrorBelow:
        case kSwitchM9CosmicRealmA:
        case kSwitchM10CosmicRealmB:
        case kSwitchM11Styx:
        case kSwitchM12ArgentReturn:
        case kSwitchM13FinalBattle:
        case kSwitchM14HellBoss:
        case kSwitchM15Hub:
            return MusicTrackTier::VanillaHeavyHigh;

        case kSwitchM16UpperHell:
        case kSwitchM21ArgentDnur:
            return MusicTrackTier::Dlc1HeavyOrBoss;

        case kSwitchM17IceHell:
        case kSwitchM18CosmicMaze:
        case kSwitchM20BoneCity:
            return MusicTrackTier::Dlc1HeavyOnly;

        default:
            return MusicTrackTier::Jukebox;
    }
}

bool MusicController::IsBoostableState(std::uint32_t stateId) noexcept {
    using namespace wwise_music;
    switch (stateId) {
        case kStateMainAmbient:
        case kStateSecretAmbient:
        case kStateMainPreCombat:
        case kStateMainLight:
        case kStateMainHeavyLow:
        case kStateMainHeavy:
        case kStateMainHeavyHigh:
        case kStateJukeboxHeavy:
        case kStateAtlanLightCombatLow:
        case kStateAtlanLightCombat:
            return true;
        default:
            return false;
    }
}

bool MusicController::IsActiveCombatState(std::uint32_t stateId) noexcept {
    using namespace wwise_music;
    switch (stateId) {
        case kStateMainLight:
        case kStateMainHeavyLow:
        case kStateMainHeavy:
        case kStateMainHeavyHigh:
        case kStateJukeboxHeavy:
        case kStateAtlanLightCombatLow:
        case kStateAtlanLightCombat:
            return true;
        default:
            return false;
    }
}

bool MusicController::IsArenaPortalState(std::uint32_t stateId) noexcept {
    using namespace wwise_music;
    switch (stateId) {
        case kStateArenaPortal1:
        case kStateArenaPortal2:
        case kStateArenaPortal3:
        case kStateArenaPortal4:
        case kStateArenaPortal5:
            return true;
        default:
            return false;
    }
}

bool MusicController::IsGameplayTrackForPlaylist(std::uint32_t switchId) noexcept {
    using namespace wwise_music;
    switch (switchId) {
        case 0U:
        case kSwitchMenuMusic:
        case kSwitchEndCreditsMusic:
        case kSwitchNoMusic:
            return false;
        default:
            return true;
    }
}

std::uint32_t MusicController::ResolvePeakState(std::uint32_t switchId,
                                                std::uint32_t gameDesiredState) noexcept {
    using namespace wwise_music;
    if (!IsBoostableState(gameDesiredState)) {
        return 0U;
    }
    switch (ClassifyTrack(switchId)) {
        case MusicTrackTier::VanillaHeavyHigh:
            return kStateMainHeavyHigh;

        case MusicTrackTier::Dlc1HeavyOrBoss:
            return (gameDesiredState == kStateMainHeavy ||
                    gameDesiredState == kStateJukeboxHeavy)
                       ? kStateBossPhase1
                       : kStateMainHeavy;

        case MusicTrackTier::Dlc1HeavyOnly:
            return kStateMainHeavy;

        case MusicTrackTier::Jukebox:
            return kStateJukeboxHeavy;

        case MusicTrackTier::Unsupported:
        default:
            return 0U;
    }
}

void MusicController::SetRngState(std::uint64_t seed) {
    std::lock_guard lock(mutex_);
    rngState_ = (seed != 0ULL) ? seed : 0x9E3779B97F4A7C15ULL;
    rngSeeded_ = true;
}

void MusicController::SetBoostHoldMs(std::uint64_t holdMs) {
    std::lock_guard lock(mutex_);
    boostHoldMs_ = holdMs;
}

std::uint64_t MusicController::BoostHoldMs() const {
    std::lock_guard lock(mutex_);
    return boostHoldMs_;
}

std::uint64_t MusicController::BoostExpiresAtMs() const {
    std::lock_guard lock(mutex_);
    return boostExpiresAtMs_;
}

void MusicController::SetShuffleEnabled(bool shuffle) {
    std::lock_guard lock(mutex_);
    shuffleEnabled_ = shuffle;
}

const MusicPlaylistChoice* MusicController::PickChoiceLocked(
    const std::vector<MusicPlaylistChoice>& playlist) noexcept {
    if (playlist.empty()) {
        return nullptr;
    }
    if (playlist.size() == 1U) {
        return &playlist[0];
    }
    if (!shuffleEnabled_) {
        const std::size_t idx = sequentialCursor_ % playlist.size();
        sequentialCursor_ = (idx + 1U) % playlist.size();
        return &playlist[idx];
    }
    if (!rngSeeded_) {
        rngState_ ^= static_cast<std::uint64_t>(GetTickCount64()) * 0xBF58476D1CE4E5B9ULL;
        rngState_ ^= static_cast<std::uint64_t>(GetCurrentProcessId()) * 0x94D049BB133111EBULL;
        if (rngState_ == 0ULL) {
            rngState_ = 0x9E3779B97F4A7C15ULL;
        }
        rngSeeded_ = true;
    }

    std::uint64_t x = rngState_;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rngState_ = x;
    const std::uint64_t rnd = x * 0x2545F4914F6CDD1DULL;

    std::size_t eligibleCount = 0U;
    for (const auto& item : playlist) {
        if (item.idOrFileUtf8 != lastPickedKey_) {
            ++eligibleCount;
        }
    }
    if (eligibleCount == 0U) {
        return &playlist[static_cast<std::size_t>(rnd % playlist.size())];
    }
    std::size_t pickIdx = static_cast<std::size_t>(rnd % eligibleCount);
    for (const auto& item : playlist) {
        if (item.idOrFileUtf8 != lastPickedKey_) {
            if (pickIdx == 0U) {
                return &item;
            }
            --pickIdx;
        }
    }
    return &playlist[0];
}

bool MusicController::CanBoostCurrentStateLocked(bool hasCustomOrPlaylist) const noexcept {
    if (IsBoostableState(gameDesiredState_)) {
        return true;
    }
    if (hasCustomOrPlaylist &&
        currentSwitch_ == wwise_music::kSwitchM22MasterArenas &&
        IsArenaPortalState(gameDesiredState_)) {
        return true;
    }
    return false;
}

MusicAction MusicController::OnGameSetSwitch(std::uint32_t switchId) {
    std::lock_guard lock(mutex_);
    MusicAction action{};
    action.callOriginal = true;
    action.activeTrack = switchId;

    if (switchId == currentSwitch_) {
        if (boostReason_ != BoostReason::None && !customActive_ &&
            activeBoostTrack_ != 0U && activeBoostTrack_ != currentSwitch_) {
            action.callOriginal = false;
            action.targetSwitch = activeBoostTrack_;
            action.transition = MusicTransition::SuppressedGameSwitch;
        }
        return action;
    }

    action.previousSwitch = currentSwitch_;
    action.stopCustomAudio = customActive_;
    currentSwitch_ = switchId;
    gameDesiredState_ = 0U;
    lastEmittedGameState_ = 0U;
    pendingPreCombatSinceMs_ = 0ULL;
    activeBoostTrack_ = 0U;
    activeBoostState_ = 0U;
    activeKey_.clear();
    boostExpiresAtMs_ = 0ULL;
    boostReason_ = BoostReason::None;
    customActive_ = false;
    lastWantSupercharge_ = false;
    playerDead_ = false;
    action.transition = MusicTransition::TrackChanged;
    return action;
}

MusicAction MusicController::OnGameSetState(std::uint32_t stateId) {
    return OnGameSetState(stateId, static_cast<std::uint64_t>(GetTickCount64()), true);
}

MusicAction MusicController::OnGameSetState(std::uint32_t stateId,
                                            std::uint64_t nowMs,
                                            bool encounterActive) {
    std::lock_guard lock(mutex_);
    MusicAction action{};
    action.activeTrack = currentSwitch_;
    action.previousState = gameDesiredState_;

    const bool isTransientStinger =
        (stateId == wwise_music::kStateStingerPositive ||
         stateId == wwise_music::kStateStingerNegative);
    const bool boostActive = (boostReason_ != BoostReason::None);
    if (!boostActive || !isTransientStinger) {
        gameDesiredState_ = stateId;
    }

    if (!boostActive) {
        // Passive anti-flicker guard for vanilla combat music (fixes 1-second
        // heavy <-> pre_combat resets when AI temporarily loses player LoS
        // during staggers/parries inside an active encounter).
        if (stateId == wwise_music::kStateMainPreCombat &&
            encounterActive &&
            IsActiveCombatState(lastEmittedGameState_)) {
            if (pendingPreCombatSinceMs_ == 0ULL) {
                pendingPreCombatSinceMs_ = nowMs;
            }
            action.callOriginal = false;
            action.targetState = lastEmittedGameState_;
            action.transition = MusicTransition::SuppressedPreCombatFlicker;
            return action;
        }
        if (pendingPreCombatSinceMs_ != 0ULL && IsActiveCombatState(stateId)) {
            pendingPreCombatSinceMs_ = 0ULL;
            if (stateId == lastEmittedGameState_) {
                action.callOriginal = false;
                action.targetState = stateId;
                action.transition = MusicTransition::SuppressedRedundantCombatState;
                return action;
            }
        }
        if (!isTransientStinger) {
            pendingPreCombatSinceMs_ = 0ULL;
            lastEmittedGameState_ = stateId;
        }
        action.callOriginal = true;
        return action;
    }

    // Active boost or combat override: maintain boost across brief pre_combat blinks!
    if (stateId == wwise_music::kStateMainPreCombat && encounterActive) {
        if (pendingPreCombatSinceMs_ == 0ULL) {
            pendingPreCombatSinceMs_ = nowMs;
        }
    } else if (!isTransientStinger) {
        pendingPreCombatSinceMs_ = 0ULL;
    }

    const bool usingExternalTrack =
        customActive_ || (activeBoostTrack_ != 0U && activeBoostTrack_ != currentSwitch_);
    const bool allowed =
        IsBoostableState(stateId) ||
        isTransientStinger ||
        (usingExternalTrack &&
         currentSwitch_ == wwise_music::kSwitchM22MasterArenas &&
         IsArenaPortalState(stateId));

    if (!allowed) {
        if (!customActive_ && activeBoostTrack_ != 0U &&
            activeBoostTrack_ != currentSwitch_ && currentSwitch_ != 0U) {
            action.emitSwitch = true;
            action.targetSwitch = currentSwitch_;
            action.previousSwitch = activeBoostTrack_;
        }
        action.stopCustomAudio = customActive_;
        boostReason_ = BoostReason::None;
        customActive_ = false;
        activeBoostTrack_ = 0U;
        activeBoostState_ = 0U;
        activeKey_.clear();
        boostExpiresAtMs_ = 0ULL;
        lastWantSupercharge_ = false;
        lastEmittedGameState_ = stateId;
        action.callOriginal = true;
        action.targetState = stateId;
        action.transition = MusicTransition::YieldToProtected;
        return action;
    }

    action.callOriginal = false;
    action.targetSwitch = customActive_ ? currentSwitch_ : activeBoostTrack_;
    action.targetState = customActive_ ? wwise_music::kStateSilent : activeBoostState_;
    action.transition = MusicTransition::SuppressedGameState;
    return action;
}

MusicAction MusicController::PollDeferredPreCombat(std::uint64_t nowMs, bool encounterActive) {
    std::lock_guard lock(mutex_);
    MusicAction action{};
    if (boostReason_ != BoostReason::None || pendingPreCombatSinceMs_ == 0ULL) {
        return action;
    }
    const bool timedOut = (nowMs >= pendingPreCombatSinceMs_ &&
                           (nowMs - pendingPreCombatSinceMs_) >= kPreCombatDebounceMs);
    if (!encounterActive || timedOut) {
        pendingPreCombatSinceMs_ = 0ULL;
        if (gameDesiredState_ == wwise_music::kStateMainPreCombat &&
            lastEmittedGameState_ != wwise_music::kStateMainPreCombat) {
            lastEmittedGameState_ = wwise_music::kStateMainPreCombat;
            action.emitState = true;
            action.targetState = wwise_music::kStateMainPreCombat;
            action.activeTrack = currentSwitch_;
            action.transition = MusicTransition::CommitDeferredPreCombat;
        }
    }
    return action;
}

MusicAction MusicController::StartChoiceLocked(const MusicPlaylistChoice& choice,
                                               std::uint64_t nowMs,
                                               BoostReason reason) {
    MusicAction action{};
    const std::uint32_t prevSw = customActive_ ? currentSwitch_ : activeBoostTrack_;
    const std::uint32_t prevSt = customActive_ ? wwise_music::kStateSilent : activeBoostState_;
    const bool wasCustom = customActive_;

    action.previousSwitch = (prevSw != 0U) ? prevSw : currentSwitch_;
    action.previousState = (prevSt != 0U) ? prevSt : gameDesiredState_;

    boostReason_ = reason;
    boostExpiresAtMs_ = (reason == BoostReason::Supercharge) ? (nowMs + boostHoldMs_) : 0ULL;
    lastWantSupercharge_ = (reason == BoostReason::Supercharge);
    activeKey_ = choice.idOrFileUtf8;
    lastPickedKey_ = choice.idOrFileUtf8;
    pendingPreCombatSinceMs_ = 0ULL;

    if (choice.isCustom) {
        customActive_ = true;
        activeBoostTrack_ = 0U;
        activeBoostState_ = wwise_music::kStateSilent;
        action.useCustomAudio = true;
        action.customTrack.fileNameUtf8 = choice.idOrFileUtf8;
        action.customTrack.startSec = choice.startSec;
        action.customTrack.loopEnabled = choice.loopEnabled;
        action.customTrack.loopEndSec = choice.loopEndSec;
        action.activeTrack = currentSwitch_;
        action.targetSwitch = currentSwitch_;
        action.targetState = wwise_music::kStateSilent;
        action.emitSwitch = (!wasCustom && prevSw != 0U && currentSwitch_ != 0U && prevSw != currentSwitch_);
        action.emitState = (prevSt != wwise_music::kStateSilent) || action.emitSwitch;
        action.transition = MusicTransition::BoostOn;
        return action;
    }

    customActive_ = false;
    activeBoostTrack_ = choice.switchId;
    activeBoostState_ = choice.peakStateId;
    action.stopCustomAudio = wasCustom;
    action.activeTrack = choice.switchId;
    action.targetSwitch = choice.switchId;
    action.targetState = choice.peakStateId;
    const std::uint32_t effectiveCurSwitch = (prevSw != 0U) ? prevSw : currentSwitch_;
    action.emitSwitch = (choice.switchId != effectiveCurSwitch && choice.switchId != 0U);
    action.emitState = (choice.peakStateId != action.previousState) || action.emitSwitch || wasCustom;
    action.transition = MusicTransition::BoostOn;
    return action;
}

MusicAction MusicController::BuildBoostOffLocked() noexcept {
    MusicAction action{};
    action.activeTrack = currentSwitch_;
    const std::uint32_t prevTrack = activeBoostTrack_;
    const std::uint32_t prevBoost = activeBoostState_;
    const bool wasCustom = customActive_;

    boostReason_ = BoostReason::None;
    customActive_ = false;
    activeBoostTrack_ = 0U;
    activeBoostState_ = 0U;
    activeKey_.clear();
    boostExpiresAtMs_ = 0ULL;
    lastWantSupercharge_ = false;
    pendingPreCombatSinceMs_ = 0ULL;

    action.stopCustomAudio = wasCustom;
    action.previousSwitch = prevTrack;
    action.previousState = prevBoost;
    action.targetSwitch = currentSwitch_;
    action.targetState = gameDesiredState_;
    action.emitSwitch = (!wasCustom && prevTrack != 0U && currentSwitch_ != 0U && prevTrack != currentSwitch_);
    action.emitState =
        (gameDesiredState_ != 0U &&
         (wasCustom || gameDesiredState_ != prevBoost || action.emitSwitch));
    if (action.emitState) {
        lastEmittedGameState_ = gameDesiredState_;
    }
    action.transition = MusicTransition::BoostOff;
    return action;
}

MusicAction MusicController::Sync(bool wantSupercharge) {
    static const std::vector<MusicPlaylistChoice> kEmpty;
    return Sync(wantSupercharge, static_cast<std::uint64_t>(GetTickCount64()), kEmpty);
}

MusicAction MusicController::Sync(bool wantSupercharge,
                                  const std::vector<MusicPlaylistChoice>& superchargePlaylist) {
    return Sync(wantSupercharge, static_cast<std::uint64_t>(GetTickCount64()), superchargePlaylist);
}

MusicAction MusicController::Sync(bool wantSupercharge,
                                  std::uint64_t nowMs,
                                  const std::vector<MusicPlaylistChoice>& superchargePlaylist,
                                  bool wantCombatOverride,
                                  const std::vector<MusicPlaylistChoice>& combatPlaylist,
                                  bool encounterActive) {
    std::lock_guard lock(mutex_);
    MusicAction action{};
    action.activeTrack = currentSwitch_;

    // 1) Supercharge (100% score) always takes highest priority.
    if (wantSupercharge && !playerDead_) {
        if (boostReason_ == BoostReason::Supercharge) {
            boostExpiresAtMs_ = nowMs + boostHoldMs_;
            if (!lastWantSupercharge_) {
                lastWantSupercharge_ = true;
                action.activeTrack = customActive_ ? currentSwitch_ : activeBoostTrack_;
                action.targetSwitch = customActive_ ? currentSwitch_ : activeBoostTrack_;
                action.targetState = customActive_ ? wwise_music::kStateSilent : activeBoostState_;
                action.transition = MusicTransition::BoostExtended;
            }
            return action;
        }
        if (!superchargePlaylist.empty()) {
            if (!IsGameplayTrackForPlaylist(currentSwitch_) ||
                !CanBoostCurrentStateLocked(true)) {
                return action;
            }
            const MusicPlaylistChoice* chosen = PickChoiceLocked(superchargePlaylist);
            if (chosen == nullptr) {
                return action;
            }
            return StartChoiceLocked(*chosen, nowMs, BoostReason::Supercharge);
        }

        const std::uint32_t peak = ResolvePeakState(currentSwitch_, gameDesiredState_);
        if (peak == 0U) {
            return action;
        }
        const bool wasCustom = customActive_;
        const std::uint32_t prevSw = customActive_ ? currentSwitch_ : activeBoostTrack_;
        const std::uint32_t prevSt =
            (boostReason_ != BoostReason::None) ? activeBoostState_ : gameDesiredState_;

        boostReason_ = BoostReason::Supercharge;
        customActive_ = false;
        lastWantSupercharge_ = true;
        boostExpiresAtMs_ = nowMs + boostHoldMs_;
        activeBoostTrack_ = currentSwitch_;
        activeBoostState_ = peak;
        activeKey_.clear();

        action.stopCustomAudio = wasCustom;
        action.previousSwitch = (prevSw != 0U) ? prevSw : currentSwitch_;
        action.previousState = prevSt;
        action.targetSwitch = currentSwitch_;
        action.targetState = peak;
        action.emitSwitch = (!wasCustom && prevSw != 0U && prevSw != currentSwitch_);
        action.emitState = (peak != prevSt) || action.emitSwitch || wasCustom;
        action.transition = MusicTransition::BoostOn;
        return action;
    }

    lastWantSupercharge_ = false;
    if (boostReason_ == BoostReason::Supercharge) {
        if (boostHoldMs_ > 0ULL && nowMs < boostExpiresAtMs_) {
            return action;
        }
        // Hold expired -> fall back either to combat override (if enabled & still fighting) or vanilla.
        if (wantCombatOverride && !playerDead_ && !combatPlaylist.empty() &&
            IsGameplayTrackForPlaylist(currentSwitch_) &&
            IsActiveCombatState(gameDesiredState_)) {
            const MusicPlaylistChoice* chosen = PickChoiceLocked(combatPlaylist);
            if (chosen != nullptr) {
                // Keep playing seamlessly if same track was already active? Otherwise transition.
                if (chosen->idOrFileUtf8 == activeKey_ &&
                    chosen->isCustom == customActive_) {
                    boostReason_ = BoostReason::CombatOverride;
                    boostExpiresAtMs_ = 0ULL;
                    return action;
                }
                return StartChoiceLocked(*chosen, nowMs, BoostReason::CombatOverride);
            }
        }
        return BuildBoostOffLocked();
    }

    // 2) Optional Combat Override when not supercharged.
    if (wantCombatOverride && !playerDead_ && !combatPlaylist.empty()) {
        if (boostReason_ == BoostReason::CombatOverride) {
            const bool combatPersisting =
                IsActiveCombatState(gameDesiredState_) ||
                (gameDesiredState_ == wwise_music::kStateMainPreCombat &&
                 encounterActive &&
                 pendingPreCombatSinceMs_ != 0ULL &&
                 nowMs >= pendingPreCombatSinceMs_ &&
                 (nowMs - pendingPreCombatSinceMs_) < kPreCombatDebounceMs);
            if (!combatPersisting) {
                return BuildBoostOffLocked();
            }
            return action;
        }
        if (IsGameplayTrackForPlaylist(currentSwitch_) &&
            IsActiveCombatState(gameDesiredState_)) {
            const MusicPlaylistChoice* chosen = PickChoiceLocked(combatPlaylist);
            if (chosen != nullptr) {
                return StartChoiceLocked(*chosen, nowMs, BoostReason::CombatOverride);
            }
        }
    } else if (boostReason_ == BoostReason::CombatOverride) {
        return BuildBoostOffLocked();
    }

    return action;
}

MusicAction MusicController::ForceStop() {
    std::lock_guard lock(mutex_);
    if (boostReason_ == BoostReason::None) {
        lastWantSupercharge_ = false;
        boostExpiresAtMs_ = 0ULL;
        return MusicAction{};
    }
    return BuildBoostOffLocked();
}

MusicAction MusicController::OnDeathOrReload() {
    std::lock_guard lock(mutex_);
    const bool wasActive = (boostReason_ != BoostReason::None);
    const std::uint32_t prevTrack = activeBoostTrack_;
    const std::uint32_t prevBoost = activeBoostState_;
    const bool wasCustom = customActive_;

    boostReason_ = BoostReason::None;
    customActive_ = false;
    activeBoostTrack_ = 0U;
    activeBoostState_ = 0U;
    activeKey_.clear();
    boostExpiresAtMs_ = 0ULL;
    lastWantSupercharge_ = false;
    gameDesiredState_ = 0U;
    lastEmittedGameState_ = 0U;
    pendingPreCombatSinceMs_ = 0ULL;

    if (!wasActive) {
        return MusicAction{};
    }

    MusicAction action{};
    action.activeTrack = currentSwitch_;
    action.previousSwitch = prevTrack;
    action.previousState = prevBoost;
    action.targetSwitch = currentSwitch_;
    action.targetState = 0U;
    action.stopCustomAudio = wasCustom;
    action.emitSwitch = (!wasCustom && prevTrack != 0U && currentSwitch_ != 0U && prevTrack != currentSwitch_);
    action.emitState = false;
    action.transition = MusicTransition::DeathOrReloadStop;
    return action;
}

void MusicController::SetPlayerDead(bool dead) {
    std::lock_guard lock(mutex_);
    playerDead_ = dead;
}

bool MusicController::IsPlayerDead() const {
    std::lock_guard lock(mutex_);
    return playerDead_;
}

bool MusicController::SeedTrackIfUnknown(std::uint32_t switchId) {
    if (switchId == 0U) {
        return false;
    }
    std::lock_guard lock(mutex_);
    if (currentSwitch_ != 0U) {
        return false;
    }
    currentSwitch_ = switchId;
    return true;
}

bool MusicController::SeedStateIfUnknown(std::uint32_t stateId) {
    if (stateId == 0U) {
        return false;
    }
    std::lock_guard lock(mutex_);
    if (gameDesiredState_ != 0U) {
        return false;
    }
    gameDesiredState_ = stateId;
    lastEmittedGameState_ = stateId;
    return true;
}

void MusicController::Reset() {
    std::lock_guard lock(mutex_);
    currentSwitch_ = 0U;
    gameDesiredState_ = 0U;
    lastEmittedGameState_ = 0U;
    pendingPreCombatSinceMs_ = 0ULL;
    activeBoostTrack_ = 0U;
    activeBoostState_ = 0U;
    activeKey_.clear();
    lastPickedKey_.clear();
    sequentialCursor_ = 0U;
    boostExpiresAtMs_ = 0ULL;
    boostReason_ = BoostReason::None;
    customActive_ = false;
    lastWantSupercharge_ = false;
    playerDead_ = false;
}

std::uint32_t MusicController::CurrentSwitch() const {
    std::lock_guard lock(mutex_);
    return currentSwitch_;
}

std::uint32_t MusicController::GameDesiredState() const {
    std::lock_guard lock(mutex_);
    return gameDesiredState_;
}

std::uint32_t MusicController::ActiveBoostTrack() const {
    std::lock_guard lock(mutex_);
    return activeBoostTrack_;
}

std::uint32_t MusicController::ActiveBoostState() const {
    std::lock_guard lock(mutex_);
    return activeBoostState_;
}

bool MusicController::IsBoostActive() const {
    std::lock_guard lock(mutex_);
    return boostReason_ != BoostReason::None;
}

bool MusicController::IsCustomBoostActive() const {
    std::lock_guard lock(mutex_);
    return boostReason_ != BoostReason::None && customActive_;
}

} // namespace survival_shield
