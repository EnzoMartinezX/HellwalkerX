#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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

// Normalized Purga difficulty tiers:
//   None        = Standard vanilla difficulty (0..5)
//   Purga       = Purga over Nightmare (saves as DIFFICULTY_NIGHTMARE=3)
//   JuicioFinal = Purga over Ultra-Nightmare (permadeath, saves as DIFFICULTY_ULTRA_NIGHTMARE=5)
enum class PurgaTier : std::uint8_t {
    None = 0,
    Purga = 1,
    JuicioFinal = 2,
};

// Persistent per-save-slot Purga difficulty registry stored under
// %LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\purga_slots.json so vanilla
// DOOM save files remain 100% vanilla-compatible on disk.
class PurgaSlotStore {
public:
    explicit PurgaSlotStore(std::wstring filePath = {});

    void SetPath(std::wstring filePath);
    const std::wstring& Path() const noexcept { return path_; }

    bool Load();
    bool Save() const;

    // Tier-aware API (supports None, Purga, and JuicioFinal permadeath).
    bool SetSlotTier(std::string_view rawSlot, PurgaTier tier);
    PurgaTier GetSlotTier(std::string_view rawSlot) const;
    void SetPendingNewGameTier(PurgaTier tier);
    bool ConsumePendingTierIfApplicable(std::string_view rawSlot, PurgaTier* outAppliedTier = nullptr);

    // Legacy boolean wrappers: true if slot is Purga OR JuicioFinal.
    bool SetSlotPurga(std::string_view rawSlot, bool isPurga);
    bool IsSlotPurga(std::string_view rawSlot) const;

    // Tracks a brand-new campaign difficulty selection until the game assigns
    // the active save slot name (handles cases where the slot name is empty
    // during the Difficulty screen and populated on mission launch).
    void SetPendingNewGamePurga(bool isPurga);
    bool ConsumePendingIfApplicable(std::string_view rawSlot, bool* outAppliedPurga = nullptr);
    bool HasPendingNewGamePurga() const;
    PurgaTier PendingNewGameTier() const;

private:
    bool SaveUnlocked() const;

    mutable std::mutex mutex_;
    std::wstring path_;
    std::unordered_map<std::string, PurgaTier> slots_;
    int pendingTier_ = 0; // 0 = none, 1 = pending None, 2 = pending Purga, 3 = pending JuicioFinal
};

std::wstring DefaultPurgaSlotsPath();

struct PurgaRewardState {
    bool purgaCompleted = false;
    bool juicioFinalCompleted = false;
    bool debugUnlockAll = false;
};

// Returns true iff mapName refers to a Base Campaign map (e.g. m14_hell_boss)
// and NOT DLC1 (m15..m22 / dlc), Horde, or Ripatorium.
bool IsBaseCampaignMapName(std::string_view mapName) noexcept;

// Persistent profile-wide unlock state for Hellwalker Slayer & Shield skins:
//   - "Hellwalker"        unlocked on completing Base Campaign on Purga (or Juicio Final)
//   - "Hellwalker Dorado" unlocked on completing Base Campaign on Juicio Final
// Persisted under %LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\purga_rewards.json.
class PurgaRewardStore {
public:
    explicit PurgaRewardStore(std::wstring filePath = {});

    void SetPath(std::wstring filePath);
    const std::wstring& Path() const noexcept { return path_; }

    bool Load();
    bool Save() const;

    PurgaRewardState Snapshot() const;
    bool IsHellwalkerUnlocked() const noexcept;
    bool IsHellwalkerGoldUnlocked() const noexcept;
    bool OnBaseCampaignCompleted(PurgaTier activeTier, std::string_view mapName);

private:
    bool SaveUnlocked() const;

    mutable std::mutex mutex_;
    std::wstring path_;
    PurgaRewardState state_{};
};

std::wstring DefaultPurgaRewardsPath();

// Returns true if rawPerkName identifies a Demonic Essence capacity upgrade
// perk (Health / Armor / Ammo capacity, Base Campaign or DLC1 Revelations:
// "perk/slayer/essence/*").
bool IsDemonicEssencePerkName(std::string_view rawPerkName) noexcept;
bool IsDemonicEssencePerkName(std::wstring_view rawPerkName) noexcept;

// Verified Update 5 Leader execution anim-logic event ID fired by every Base +
// DLC1 Leader archetype in front_leader_execute ("ae_logicEvent"):
//   decl = "idDeclLogicLibrary:ai/leader_events"
//   id   = 1369839315 (0x51A607D3, "logicLibrary:ai/leader_events:giveEssence")
constexpr std::uint32_t kLeaderGiveEssenceEventId = 0x51A607D3U;
bool IsLeaderGiveEssenceEvent(std::uint32_t eventId, std::string_view declName = {}) noexcept;

// Pure readiness evaluator for delayed Purga twin spawning (prevents frame-0
// Havok capsule overlap and high-speed physics launches in narrow arenas).
enum class PurgaDelayedSpawnAction : std::uint8_t {
    Wait = 0,
    SpawnAtPrimary,       // Twin #1 moved clear of spawner (or died early)
    SpawnPreferAlternate, // Twin #1 pinned on spawner during combat
    DropExpired,          // Safety cap exceeded without combat or movement
};

struct PurgaDelayedSpawnState {
    std::uint64_t elapsedMs = 0ULL;
    float movedDistXY = 0.0F;
    bool origAlive = true;
    bool origTookDamage = false;
};

constexpr std::uint64_t kPurgaTwinMinDelayMs = 1500ULL;
constexpr float kPurgaTwinClearanceMeters = 2.2F;
constexpr std::uint64_t kPurgaTwinPinnedFallbackMs = 3500ULL;
constexpr std::uint64_t kPurgaTwinMaxWaitMs = 600000ULL;

PurgaDelayedSpawnAction EvaluatePurgaDelayedSpawn(const PurgaDelayedSpawnState& state) noexcept;

enum class PurgaTwinDecision : std::uint8_t {
    Allow = 0,
    Suppress,
};

struct DeferredTwinKillAll {
    bool valid = false;
    float f0 = 0.0F;
    float f1 = 0.0F;
    float f2 = 0.0F;
    std::int32_t flags = 0;
};

struct DeferredTwinLogicEvent {
    bool valid = false;
    void* logicSystem = nullptr;
    void* decl = nullptr;
    std::uint32_t eventId = 0U;
};

struct DeferredTwinEssencePerk {
    bool valid = false;
    void* perkComp = nullptr;
    void* perkDecl = nullptr;
    std::uint8_t arg3 = 0;
    std::uint8_t arg4 = 0;
    std::uint8_t arg5 = 0;
    std::uint8_t arg6 = 0;
    std::string perkName;
};

struct PurgaTwinReplayActions {
    bool replayKillAll = false;
    DeferredTwinKillAll killAll{};
    std::vector<std::string> replayUserFlags;
    bool replayGiveEssence = false;
    DeferredTwinLogicEvent giveEssence{};
    bool replayEssence = false;
    DeferredTwinEssencePerk essence{};
};

// Coordinates Purga Mode twin pairs so that killing/executing the FIRST twin
// of a stat-upgrade / Morale Shield Leader (Health / Armor / Ammo Demonic
// Essence) does NOT wipe the surviving twin or arena demons, keeps Morale
// Shield invulnerability synchronized across both twins, and ONLY awards the
// single Essence capacity upgrade when the LAST surviving twin dies.
enum class PurgaMoraleKillAction : std::uint8_t {
    NoAction = 0,
    SuppressCaptainDeathAndPromote, // Twin #1 died while Twin #2 lives: keep encounter alive & promote Twin #2
    AllowFinalCaptainDeath,         // Last surviving Morale Champion twin died: finish encounter cleanly
};

struct PurgaMoraleKillResult {
    PurgaMoraleKillAction action = PurgaMoraleKillAction::NoAction;
    void* survivingTwin = nullptr;
};

class PurgaTwinCoordinator {
public:
    using IsAliveFn = std::function<bool(void*)>;

    void RegisterPair(void* origAi,
                      void* twinAi,
                      std::string_view defName = {},
                      void* encMgr = nullptr,
                      bool isMoraleChampion = false,
                      std::uint32_t origHandle = 0U,
                      std::uint32_t twinHandle = 0U);
    void Clear();

    PurgaTwinDecision OnKillAllInEncounter(void* aiEntity,
                                           float f0,
                                           float f1,
                                           float f2,
                                           std::int32_t flags,
                                           std::uint64_t nowMs,
                                           const IsAliveFn& isAlive,
                                           void** outSibling = nullptr);

    PurgaTwinDecision OnRaiseUserFlag(void* aiEntity,
                                      std::string_view flagName,
                                      std::uint64_t nowMs,
                                      const IsAliveFn& isAlive,
                                      void** outSibling = nullptr);

    // Gates the root anim-logic event logicLibrary:ai/leader_events:giveEssence
    // (id 0x51A607D3) dispatched by idLogicSystemLocal::HandleAnimLogicEvent.
    // Suppresses the entire Demonic Essence reward graph (stat/perk + HUD toast
    // + sound + DLC1 rewards) on Twin #1 and allows it ONCE on the last twin.
    PurgaTwinDecision OnLeaderGiveEssence(void* logicSystem,
                                          void* aiEntity,
                                          void* decl,
                                          std::uint32_t eventId,
                                          std::uint64_t nowMs,
                                          const IsAliveFn& isAlive,
                                          void** outSibling = nullptr);

    // Universal CentralLogicDispatch (0x00809340) gate for "giveEssence" logic
    // messages (covers ALL 39 logic event call sites including syncmelee anim
    // events and leader death scripts). Matches by sender entity handle first,
    // with safe fallback to active twin pairs if dispatched by sync_entity.
    PurgaTwinDecision OnLeaderGiveEssenceByHandle(std::uint32_t senderHandle,
                                                  std::uint64_t nowMs,
                                                  const IsAliveFn& isAlive,
                                                  void** outSibling = nullptr);

    PurgaTwinDecision OnAddEssencePerk(void* perkComp,
                                       void* perkDecl,
                                       std::uint8_t arg3,
                                       std::uint8_t arg4,
                                       std::uint8_t arg5,
                                       std::uint8_t arg6,
                                       std::string_view perkName,
                                       std::uint64_t nowMs,
                                       const IsAliveFn& isAlive,
                                       void** outWaitingSibling = nullptr);

    // Returns all currently tracked twin AI pointers (both origAi and twinAi)
    // belonging to encMgr so BreakMoraleShield can disable leader_armor on both
    // twins in lockstep.
    std::vector<void*> GetTwinsForEncounter(void* encMgr, const IsAliveFn& isAlive) const;
    bool IsTrackedTwin(void* aiEntity) const;

    // Called from idEncounterManager::Notice_AIKill after original runs.
    // Prevents Twin #1's death from setting encMgr->moraleCaptainDead (+0x838)
    // (which would otherwise make idMoraleManager::Think wipe all arena demons
    // and Twin #2 on the next tick!), promotes encMgr->moraleChampion (+0x840)
    // to the surviving twin, and cleanly allows completion when the last twin falls.
    PurgaMoraleKillResult OnEncounterAIKill(void* encMgr,
                                            void* killedAi,
                                            const IsAliveFn& isAlive,
                                            bool captainDeadFlagWasSet = false);

    PurgaTwinReplayActions OnAiDead(void* aiEntity, const IsAliveFn& isAlive);

    std::size_t ActivePairCount() const;

private:
    struct TwinPair {
        void* origAi = nullptr;
        void* twinAi = nullptr;
        void* encMgr = nullptr;
        std::uint32_t origHandle = 0U;
        std::uint32_t twinHandle = 0U;
        bool isMoraleChampion = false;
        bool origDead = false;
        bool twinDead = false;
        bool firstEndSuppressed = false;
        std::uint64_t firstEndMs = 0ULL;
        bool secondTwinEnding = false;
        bool killAllExecuted = false;
        bool giveEssenceExecuted = false;
        bool essenceGranted = false;
        DeferredTwinKillAll deferredKillAll{};
        std::vector<std::string> deferredUserFlags;
        std::vector<std::string> raisedUserFlags;
        DeferredTwinLogicEvent deferredGiveEssence{};
        DeferredTwinEssencePerk deferredEssence{};
        std::string defName;
    };

    TwinPair* FindPairLocked(void* aiEntity) noexcept;
    TwinPair* FindPairByHandleLocked(std::uint32_t entityHandle) noexcept;

    mutable std::mutex mutex_;
    std::vector<TwinPair> pairs_;
    std::unordered_set<void*> grantedEssenceDecls_;
};

// --- Purga Mode v4 Extra Wave ("Una Tanda Mas") System ---
// Injects ONE additional wave of zone-native regular demons into combat
// encounters (non-boss zones, unique-boss zones, and twin-miniboss zones) right
// as the regular wave's WaitAIRemaining is about to complete — strictly
// excluding all bosses, minibosses, leaders, champions, superheavies, NPCs,
// ambient, tentacles, turrets, and titans, and staying well within PC / entity
// limits via staggered CanSpawnAI-gated spawning.

constexpr std::uint64_t kEncounterSpawnAnyBit = (1ULL << 49);
constexpr std::uint64_t kEncounterSpawnAllMask = (1ULL << 49) - 1ULL;
constexpr std::size_t kPurgaExtraWaveMaxTotal = 8U;
constexpr std::size_t kPurgaExtraWaveMaxImmediateAnchors = 2U;
constexpr std::size_t kPurgaExtraWaveMaxRecordedPerEnc = 32U;
constexpr std::uint64_t kPurgaExtraWaveStaggerMs = 350ULL;
constexpr std::uint64_t kPurgaExtraWaveMaxRetryMs = 15000ULL;

// Returns true iff an AI entityDef is a regular combat demon eligible to be
// cloned as part of a zone's extra wave ("tanda"). Strictly returns false for
// bosses, minibosses, leaders, champions, empowered spawns, superheavies,
// titans, vehicles, NPCs, ambient entities, tentacles, turrets, and hazards.
bool IsEligibleForPurgaExtraWave(std::string_view rawEntityName,
                                 bool isEmpoweredSpawn,
                                 bool isMoraleChampion);

// Returns true if the normalized regular combat demon def is a medium/heavy
// unit (prioritized over pure fodder when capping large waves to 8 demons).
bool IsPurgaExtraWaveHeavyDemon(std::string_view rawEntityName);

struct PurgaWaveTemplateMeta {
    std::uint64_t aiTypeMask = 0ULL;
    std::string groupLabel;
    void* targetSpawner = nullptr;
    bool isHeavy = false;
};

struct PurgaExtraWavePlan {
    // Indices into the recorded template vector:
    //   - immediateIndices: 1..2 anchor demons matching the WaitAIRemaining
    //     filter (spawned synchronously on distinct spawners so WaitAIRemaining
    //     natively stays open).
    //   - staggeredIndices: remaining demons of the extra tanda (spawned one
    //     by one every kPurgaExtraWaveStaggerMs on GlobalEncUpdate, gated by
    //     GlobalEncMgr::CanSpawnAI).
    std::vector<std::size_t> immediateIndices;
    std::vector<std::size_t> staggeredIndices;

    bool Empty() const noexcept {
        return immediateIndices.empty() && staggeredIndices.empty();
    }
    std::size_t TotalCount() const noexcept {
        return immediateIndices.size() + staggeredIndices.size();
    }
};

// Pure planner deciding which recorded regular wave templates form the single
// extra tanda for a WaitAIRemaining condition (waitMask, waitGroupLabel).
// Returns an empty plan if zero eligible regular templates match the wait
// (which naturally skips boss-only / leader-only / ambient waits).
PurgaExtraWavePlan PlanPurgaExtraWave(const std::vector<PurgaWaveTemplateMeta>& templates,
                                      std::uint64_t waitMask,
                                      std::string_view waitGroupLabel,
                                      std::size_t maxTotal = kPurgaExtraWaveMaxTotal,
                                      std::size_t maxImmediate = kPurgaExtraWaveMaxImmediateAnchors);

// Pure predicate for whether an active WaitAIRemaining condition is about to
// complete on the current kill (curCount > 0 and curCount <= targetRemaining + 1,
// and the dying AI actually belongs to this wait's tracked list).
bool ShouldTriggerPurgaExtraWaveOnKill(bool alreadyInjected,
                                       bool entityInWaitList,
                                       std::int32_t currentWaitCount,
                                       std::int32_t targetRemainingCount) noexcept;

// Pure predicate matching an AI's (aiTypeMask, aiGroupLabel) against an engine
// WaitKillCount / WaitAIRemaining filter (waitMask, waitGroupLabel).
bool MatchesPurgaWaitFilter(std::uint64_t waitMask,
                            std::string_view waitGroupLabel,
                            std::uint64_t aiTypeMask,
                            std::string_view aiGroupLabel) noexcept;

// Pure predicate for whether an active WaitKillCount condition is about to
// reach targetKillCount on this matching kill (curKills == targetKillCount - 1).
bool ShouldTriggerPurgaExtraWaveOnKillCount(bool alreadyInjected,
                                            bool killMatchesWait,
                                            std::int32_t currentKillCount,
                                            std::int32_t targetKillCount) noexcept;

} // namespace survival_shield
