#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace survival_shield {

// Verified Audiokinetic Wwise FNV-1 32-bit IDs from Update 5
// base\sound\soundbanks\pc\{soundmetadata.bin, Titan.pck -> play_music_titan_switch.bnk}.
namespace wwise_music {

constexpr std::uint32_t kGroupMusicTitanSwitch = 0xCBF31C78U; // "music_titan_switch"
constexpr std::uint32_t kGroupMusicTitanStates = 0xB52EAC72U; // "music_titan_states"

// Player death & level transition Wwise state groups (verified in soundmetadata.bin)
constexpr std::uint32_t kGroupPlayerDeath = 0xB7C42F1DU;      // "player_death"
constexpr std::uint32_t kStatePlayerDeathAlive = 0x270E8F60U; // "alive"
constexpr std::uint32_t kStatePlayerDeathDead = 0x2E72D6B1U;  // "death"

constexpr std::uint32_t kGroupLevelTransition = 0x89705411U;  // "level_transition"
constexpr std::uint32_t kStateLevelLoading = 0xD505DEBBU;     // "loading"
constexpr std::uint32_t kStateLevelLoaded = 0xD7D04C12U;      // "loaded"

// Track switches (music_titan_switch) — Base Campaign & Jukebox
constexpr std::uint32_t kSwitchM1Intro = 0xF4BF1F38U;
constexpr std::uint32_t kSwitchM2Hebeth = 0x40608A19U;
constexpr std::uint32_t kSwitchM2bHebethAtlan = 0xBC95CFEAU;
constexpr std::uint32_t kSwitchM3HolyCity = 0x5DEED99CU;
constexpr std::uint32_t kSwitchM3bHolyCityDragon = 0xD4F1DC06U;
constexpr std::uint32_t kSwitchM4Siege = 0xB92171AAU;
constexpr std::uint32_t kSwitchM5Forge = 0x7EEC8F97U;
constexpr std::uint32_t kSwitchM6Hell = 0x1B43A20AU;
constexpr std::uint32_t kSwitchM7Armada = 0x3ECBA13AU;
constexpr std::uint32_t kSwitchM8TerrorBelow = 0x73833551U;
constexpr std::uint32_t kSwitchM9CosmicRealmA = 0xF686AEA8U;
constexpr std::uint32_t kSwitchM10CosmicRealmB = 0x02E378D9U;
constexpr std::uint32_t kSwitchM11Styx = 0x7A4F1CFDU;
constexpr std::uint32_t kSwitchM12ArgentReturn = 0x339F5796U;
constexpr std::uint32_t kSwitchM13FinalBattle = 0x20672174U;
constexpr std::uint32_t kSwitchM14HellBoss = 0xA78A347FU;
constexpr std::uint32_t kSwitchCrusaderJukebox = 0xA6120B8BU;
constexpr std::uint32_t kSwitchApotheosisJukebox = 0x0C9AD807U;
constexpr std::uint32_t kSwitchTheomachyJukebox = 0x12FF76A0U;
constexpr std::uint32_t kSwitchBloodspillJukebox = 0x5ADC8414U;
constexpr std::uint32_t kSwitchDivineRetributionJukebox = 0x6B4967FDU;
constexpr std::uint32_t kSwitchFromTheAshesJukebox = 0x4655B8A3U;
constexpr std::uint32_t kSwitchWitherAndWritheJukebox = 0x85E985E3U;

// Track switches — DLC1 Revelations
constexpr std::uint32_t kSwitchM15Hub = 0xD8091ECCU;
constexpr std::uint32_t kSwitchM16UpperHell = 0x21269EDCU;
constexpr std::uint32_t kSwitchM17IceHell = 0xC7C0007CU;
constexpr std::uint32_t kSwitchM18CosmicMaze = 0x072E4B3CU;
constexpr std::uint32_t kSwitchM20BoneCity = 0x1DA3A759U;
constexpr std::uint32_t kSwitchM21ArgentDnur = 0x032AC191U;
constexpr std::uint32_t kSwitchM22MasterArenas = 0x833128BAU;
constexpr std::uint32_t kSwitchAbominationFirstJukebox = 0xC9F7A167U;
constexpr std::uint32_t kSwitchMarokBossJukebox = 0x2DB60483U;
constexpr std::uint32_t kSwitchAbominationSecondJukebox = 0x39DD34D3U;

// Track switches — Non-gameplay
constexpr std::uint32_t kSwitchMenuMusic = 0xF1BB0AD4U;
constexpr std::uint32_t kSwitchEndCreditsMusic = 0xC3A7120BU;
constexpr std::uint32_t kSwitchNoMusic = 0xE08BF318U;

// Intensity / segment states (music_titan_states)
constexpr std::uint32_t kStateNone = 0x2CA33BDBU;
constexpr std::uint32_t kStateMainAmbient = 0x9E1AE137U;
constexpr std::uint32_t kStateSecretAmbient = 0x2631DD18U;
constexpr std::uint32_t kStateMainPreCombat = 0x6F0EB5CFU;
constexpr std::uint32_t kStateMainLight = 0xD725923FU;
constexpr std::uint32_t kStateMainHeavyLow = 0xC8540921U;
constexpr std::uint32_t kStateMainHeavy = 0x8BDFA13AU;
constexpr std::uint32_t kStateMainHeavyHigh = 0xCB1A5755U;
constexpr std::uint32_t kStateJukeboxHeavy = 0x1AF85731U;
constexpr std::uint32_t kStateAtlanLightCombatLow = 0x4921BEA6U;
constexpr std::uint32_t kStateAtlanLightCombat = 0x73B954E5U;
constexpr std::uint32_t kStateDragonFlight = 0x4B990E11U;
constexpr std::uint32_t kStateBossStart = 0xB1FA5BE3U;
constexpr std::uint32_t kStateBossPhase1 = 0xE9CF99EAU;
constexpr std::uint32_t kStateBossPhase2 = 0xE9CF99E9U;
constexpr std::uint32_t kStateBossPhase3 = 0xE9CF99E8U;
constexpr std::uint32_t kStateBossEnd = 0x6938A838U;
constexpr std::uint32_t kStateUberBoss = 0xCC46793FU;
constexpr std::uint32_t kStateSilent = 0xBC634832U;
constexpr std::uint32_t kStateEndOfLevel = 0x51473FEBU;
constexpr std::uint32_t kStateStingerPositive = 0xC03DB561U;
constexpr std::uint32_t kStateStingerNegative = 0xF03C1725U;
constexpr std::uint32_t kStateMainClassic = 0x72F074D7U;
constexpr std::uint32_t kStateCinematic01Start = 0x54064CAFU;
constexpr std::uint32_t kStateArenaPortal1 = 0xE397542BU;
constexpr std::uint32_t kStateArenaPortal2 = 0xE3975428U;
constexpr std::uint32_t kStateArenaPortal3 = 0xE3975429U;
constexpr std::uint32_t kStateArenaPortal4 = 0xE397542EU;
constexpr std::uint32_t kStateArenaPortal5 = 0xE397542FU;

const wchar_t* SwitchName(std::uint32_t switchId) noexcept;
const wchar_t* StateName(std::uint32_t stateId) noexcept;
std::uint32_t InferSwitchFromMapName(std::string_view mapName) noexcept;

} // namespace wwise_music

// Official 28-track Ripatorium Jukebox catalog (20 Base + 8 DLC1 Revelations),
// 1:1 with common_patch2.resources jukebox.decl & play_music_titan_switch.bnk.
struct MusicCatalogEntry {
    const char* id = nullptr;
    const wchar_t* displayTitleEs = nullptr;
    const wchar_t* artist = nullptr;
    std::uint32_t switchId = 0U;
    std::uint32_t peakStateId = 0U;
    std::uint32_t accentArgb = 0xFF3E7B79U;
    bool requiresDlc1 = false;
};

std::span<const MusicCatalogEntry> GetMusicCatalog() noexcept;
const MusicCatalogEntry* FindMusicCatalogById(std::string_view id) noexcept;
const MusicCatalogEntry* FindMusicCatalogBySwitch(std::uint32_t switchId) noexcept;

struct CustomMusicTrack {
    std::string fileNameUtf8;         // Basename inside SurvivalShieldMod\music\ (UTF-8)
    bool enabledSupercharge = true;   // Eligible when Hellwalker hits 100%
    bool enabledCombat = false;       // Eligible during general combat encounters
    double startSec = 0.0;            // 0 = no custom start set (loop falls back to 1.0s)
    bool loopEnabled = true;          // Seamlessly loop when reaching loopEndSec / EOF
    double loopEndSec = 0.0;          // <= 0 = natural end of track
    double cachedDurationSec = 0.0;   // Optional UI duration cache (seconds)
};

// Pure helpers implementing the player's exact Rocola loop specification:
// - If startSec > 0.01, loop jumps back to startSec.
// - If the player did NOT set a startSec, loop jumps back to second 1 (1.0s),
//   clamped safely if durationSec is shorter.
double ResolveCustomLoopRestartSec(double startSec, double durationSec) noexcept;
double ResolveCustomLoopEndSec(double startSec, double loopEndSec, double durationSec) noexcept;

// Unified playlist item (either an official Wwise track or a custom audio file).
struct MusicPlaylistChoice {
    bool isCustom = false;
    std::string idOrFileUtf8;         // Official id or custom basename/full-path UTF-8
    std::uint32_t switchId = 0U;      // Official track switch
    std::uint32_t peakStateId = 0U;   // Official peak state
    double startSec = 0.0;            // Custom track start point
    bool loopEnabled = true;          // Custom track loop toggle
    double loopEndSec = 0.0;          // Custom track loop end point
};

struct RocolaConfig {
    bool musicEnabled = true;
    bool shuffleSupercharge = true;
    int superchargeHoldSec = 30;
    int customVolume = 80;            // 0..100
    bool combatOverrideEnabled = false;
    std::vector<std::string> selectedOfficialIds;
    std::vector<std::string> combatOfficialIds;
    std::vector<CustomMusicTrack> customTracks;
};

// Thread-safe persistence and folder scanner for %LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\music_rocola.json.
class RocolaConfigStore {
public:
    RocolaConfigStore() = default;
    explicit RocolaConfigStore(std::wstring filePath);

    void SetPath(std::wstring filePath);
    std::wstring Path() const;

    bool Load();
    bool Save() const;

    RocolaConfig Snapshot() const;
    void Apply(RocolaConfig cfg, bool saveToDisk = true);

    bool IsOfficialSelected(std::string_view id, bool forCombat = false) const;
    bool SetOfficialSelected(std::string_view id, bool selected, bool forCombat = false);

    // Discovers audio files (.mp3, .wav, .flac, .m4a, .aac, .wma) inside musicDir,
    // preserving existing timing/loop settings for known filenames. Returns true if
    // any tracks were added.
    bool ScanMusicFolder(const std::filesystem::path& musicDir);

    std::vector<MusicPlaylistChoice> BuildSuperchargePlaylist(
        bool dlc1Owned, const std::filesystem::path& musicDir = {}) const;
    std::vector<MusicPlaylistChoice> BuildCombatPlaylist(
        bool dlc1Owned, const std::filesystem::path& musicDir = {}) const;

private:
    bool SaveLocked() const;

    mutable std::mutex mutex_;
    std::wstring path_;
    RocolaConfig config_{};
};

std::wstring DefaultRocolaConfigPath();
std::filesystem::path ResolveMusicFolderPath(const std::filesystem::path& anchorDir = {});
RocolaConfigStore& SharedRocolaConfig();

bool IsSupportedCustomAudioExtension(const std::filesystem::path& p) noexcept;
std::string WideToUtf8(std::wstring_view ws);
std::wstring Utf8ToWide(std::string_view s);

enum class MusicTrackTier : std::uint8_t {
    Unsupported = 0,
    VanillaHeavyHigh,
    Dlc1HeavyOrBoss,
    Dlc1HeavyOnly,
    Jukebox,
};

enum class MusicTransition : std::uint8_t {
    None = 0,
    TrackChanged,
    BoostOn,
    BoostExtended,
    BoostOff,
    SuppressedGameState,
    SuppressedGameSwitch,
    SuppressedPreCombatFlicker,
    SuppressedRedundantCombatState,
    CommitDeferredPreCombat,
    YieldToProtected,
    DeathOrReloadStop,
};

struct MusicAction {
    bool callOriginal = true;
    bool emitSwitch = false;
    std::uint32_t targetSwitch = 0;
    bool emitState = false;
    std::uint32_t targetState = 0;
    std::uint32_t previousSwitch = 0;
    std::uint32_t previousState = 0;
    std::uint32_t activeTrack = 0;
    bool useCustomAudio = false;
    bool stopCustomAudio = false;
    CustomMusicTrack customTrack{};
    MusicTransition transition = MusicTransition::None;
};

class MusicController {
public:
    static constexpr std::uint64_t kDefaultBoostHoldMs = 30000ULL;
    static constexpr std::uint64_t kPreCombatDebounceMs = 3500ULL;

    static MusicTrackTier ClassifyTrack(std::uint32_t switchId) noexcept;
    static bool IsBoostableState(std::uint32_t stateId) noexcept;
    static bool IsActiveCombatState(std::uint32_t stateId) noexcept;
    static bool IsArenaPortalState(std::uint32_t stateId) noexcept;
    static bool IsGameplayTrackForPlaylist(std::uint32_t switchId) noexcept;
    static std::uint32_t ResolvePeakState(std::uint32_t switchId,
                                          std::uint32_t gameDesiredState) noexcept;

    void SetRngState(std::uint64_t seed);
    void SetBoostHoldMs(std::uint64_t holdMs);
    std::uint64_t BoostHoldMs() const;
    std::uint64_t BoostExpiresAtMs() const;
    void SetShuffleEnabled(bool shuffle);

    MusicAction OnGameSetSwitch(std::uint32_t switchId);
    MusicAction OnGameSetState(std::uint32_t stateId);
    MusicAction OnGameSetState(std::uint32_t stateId,
                               std::uint64_t nowMs,
                               bool encounterActive = true);

    MusicAction Sync(bool wantSupercharge);
    MusicAction Sync(bool wantSupercharge,
                     const std::vector<MusicPlaylistChoice>& superchargePlaylist);
    MusicAction Sync(bool wantSupercharge,
                     std::uint64_t nowMs,
                     const std::vector<MusicPlaylistChoice>& superchargePlaylist,
                     bool wantCombatOverride = false,
                     const std::vector<MusicPlaylistChoice>& combatPlaylist = {},
                     bool encounterActive = true);

    MusicAction PollDeferredPreCombat(std::uint64_t nowMs, bool encounterActive);

    MusicAction ForceStop();
    MusicAction OnDeathOrReload();

    void SetPlayerDead(bool dead);
    bool IsPlayerDead() const;

    bool SeedTrackIfUnknown(std::uint32_t switchId);
    bool SeedStateIfUnknown(std::uint32_t stateId);

    void Reset();

    std::uint32_t CurrentSwitch() const;
    std::uint32_t GameDesiredState() const;
    std::uint32_t ActiveBoostTrack() const;
    std::uint32_t ActiveBoostState() const;
    bool IsBoostActive() const;
    bool IsCustomBoostActive() const;

private:
    enum class BoostReason : std::uint8_t {
        None = 0,
        CombatOverride,
        Supercharge,
    };

    const MusicPlaylistChoice* PickChoiceLocked(
        const std::vector<MusicPlaylistChoice>& playlist) noexcept;
    bool CanBoostCurrentStateLocked(bool hasCustomOrPlaylist) const noexcept;
    MusicAction StartChoiceLocked(const MusicPlaylistChoice& choice,
                                  std::uint64_t nowMs,
                                  BoostReason reason);
    MusicAction BuildBoostOffLocked() noexcept;

    mutable std::mutex mutex_;
    std::uint32_t currentSwitch_ = 0;
    std::uint32_t gameDesiredState_ = 0;
    std::uint32_t lastEmittedGameState_ = 0;
    std::uint64_t pendingPreCombatSinceMs_ = 0ULL;
    std::uint32_t activeBoostTrack_ = 0;
    std::uint32_t activeBoostState_ = 0;
    std::string activeKey_;
    std::string lastPickedKey_;
    std::size_t sequentialCursor_ = 0U;
    std::uint64_t rngState_ = 0x9E3779B97F4A7C15ULL;
    std::uint64_t boostHoldMs_ = kDefaultBoostHoldMs;
    std::uint64_t boostExpiresAtMs_ = 0ULL;
    bool rngSeeded_ = false;
    bool shuffleEnabled_ = true;
    BoostReason boostReason_ = BoostReason::None;
    bool customActive_ = false;
    bool lastWantSupercharge_ = false;
    bool playerDead_ = false;
};

} // namespace survival_shield
