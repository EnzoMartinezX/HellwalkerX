#include "GameplayBridge.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <intrin.h>

#include "Log.hpp"
#include "BridgeConfig.hpp"
#include "BurnEngine.hpp"
#include "DlcDetector.hpp"
#include "HudShared.hpp"
#include "SurvivalShieldCore.hpp"
#include "UiBridge.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace survival_shield {
namespace {

// Installed by native/tools/patch_u5.py (Update 5, 2026-11-12).
constexpr std::uint32_t kEntryAddScoreRva = 0x019C4B90;
constexpr std::uint32_t kTrampAddScoreRva = 0x004C7470;
constexpr std::uint32_t kTrampDamageRva = 0x00001CEF;
constexpr std::uint32_t kSlotAddScoreRva = 0x0B613020;
constexpr std::uint32_t kSlotDamageRva = 0x0B613028;
constexpr std::uint32_t kTrampParryRva = 0x0051ECF0;
constexpr std::uint32_t kSlotParryRva = 0x0B613030;
constexpr std::uint32_t kTrampKilledRva = 0x0071FC70;
constexpr std::uint32_t kSlotKilledRva = 0x0B613038;
constexpr std::uint32_t kTrampHudRva = 0x007CFF80;
constexpr std::uint32_t kSlotHudRva = 0x0B613040;
constexpr std::uint32_t kTrampPacketRva = 0x02CD7487;
constexpr std::uint32_t kSlotPacketRva = 0x0B613048;
constexpr std::uint32_t kTrampMeterAddRva = 0x00855320;
constexpr std::uint32_t kSlotMeterAddRva = 0x0B613060;

// DLC Chain Spear Empowerment Meter (idAmpedMeter embedded at idPlayer + 0x17D20).
constexpr std::uint32_t kAmpedMeterVtableRva = 0x0383F988;
constexpr std::size_t kPlayerSpearMeterOffset = 0x17D20;
constexpr std::size_t kMeterOwnerManagedPtrOffset = 0xF8;
constexpr std::uint32_t kManagedPtrResolveRva = 0x00D9F0F0;
constexpr std::uint32_t kMeterGetMaxPipsRva = 0x019D44F0;
constexpr std::uint32_t kAmpedMeterGetMaxChargeRva = 0x019CE150;

// Native idDeclDamage lookup + idMapInstanceLocal::RadiusDamage (Update 5,
// verified from 0x01624BD6 and idChainSpear::OnStabRadialDamageTriggered @ 0x01FB84A6).
constexpr std::uint32_t kGetDeclDamageListRva = 0x01D1B780;
constexpr std::uint32_t kFindDeclRva = 0x004872F0;
constexpr std::uint32_t kRadiusDamageRva = 0x00E2C980;
constexpr std::size_t kDeclDamageParmsOffset = 0xD98;
constexpr std::size_t kDamageInfoInflictorPtrOffset = 0x28;
constexpr std::size_t kDamageInfoAttackerPtrOffset = 0x48;

// Cast helper (CastToIdPlayer) and idAI / idAI::Killed / VFX offsets (Update 5).
constexpr std::uint32_t kCastToIdPlayerRva = 0x02965770; // Update 5 CastToIdPlayer (idPlayer::Type @ 0x0B261970)
constexpr std::size_t kAiMonsterDataPtrOffset = 0x2A40;
constexpr std::size_t kAiMonsterTypeOffset = 0x2A8;
constexpr std::size_t kDeathInfoAttackerPtrOffset = 0x30C8;
constexpr std::size_t kAiIsDeadVtableOffset = 0xED0; // idAI::IsDead() (verified @ 0x00EEFCA9 / 0x00F28410)

// Native LogicFX status-effect burn + idEntity::StartFX helpers (Update 5).
constexpr std::uint32_t kLogicFxCtxCtorRva = 0x01750710;
constexpr std::uint32_t kLogicFxActivateRva = 0x029ABFF0;
constexpr std::uint32_t kLogicFxDeactivateRva = 0x029AC0C0;
constexpr std::uint32_t kHeapManagerPtrRva = 0x07AB4208;
constexpr std::int32_t kLogicFxTypeBurn = 1;
constexpr std::int32_t kLogicFxBurnTierFull = 2;
constexpr std::uint32_t kFxConditionParmsCtorRva = 0x02C65A70;
constexpr std::size_t kEntityGetOriginVtableOffset = 0x288;
constexpr std::size_t kEntityGetAxisVtableOffset = 0x820;
constexpr std::size_t kEntityStartFxVtableOffset = 0xA70;
constexpr std::int32_t kFxConditionManOnFire = 719;     // FX_MAN_ON_FIRE @ 0x3A6FC40
constexpr std::int32_t kFxConditionManOnFireStop = 722; // FX_MAN_ON_FIRE_STOP @ 0x3A6FC70

// aiMonsterType_t bitmasks (verified in Update 5 rdata enum table @ 0x03A844F0).
constexpr std::uint64_t kMonsterMaskFodder = 0x00000000000000FFULL;
constexpr std::uint64_t kMonsterMaskHeavy = 0x00000000001FFF00ULL;
constexpr std::uint64_t kMonsterMaskSuperheavy =
    0x000000003FE00000ULL | 0x0000002000000000ULL |
    0x0000008000000000ULL | 0x0FE0000000000000ULL;

// Read-only mode detection: idMapInstanceLocal* global + subType / gameType_t / mapName.
// Verified in Update 5 @ 0x00DEF477 (gameType table 0x03548BF0), 0x00DEF50F
// (subType table 0x03548C40), and 0x00E09A30 (GetMapName -> [mapInstance + 0x247608]).
constexpr std::uint32_t kMapInstancePtrRva = 0x0A564640;
constexpr std::size_t kMapSubTypeOffset = 0x14E8;
constexpr std::size_t kMapGameTypeOffset = 0x14EC;
constexpr std::size_t kMapNamePtrOffset = 0x247608;

// Native idUIColorManager + UI ColorComponent globals (verified in Update 5 @
// 0x004F71D0, 0x004F7460, 0x004F7630, 0x005AD740, 0x005BF606, 0x006AF7E0, 0x00704430).
// Used to recolor hud_slayer_spear_empowered_on/off live into pure incandescent
// electric blue whenever Hellwalker is supercharged, and mark their owning UI
// nodes dirty (0x400) so the engine's own UI thread refreshes ColorComponent caches.
constexpr std::uint32_t kUiColorGenRva = 0x04A48DA0;
constexpr std::uint32_t kUiColorNumProfilesRva = 0x04A48DB0;
constexpr std::uint32_t kUiColorNumNamedRva = 0x04A48DB4;
constexpr std::uint32_t kUiColorTableRva = 0x04A48DB8;
constexpr std::uint32_t kUiColorNamesRva = 0x04A65BB8;
constexpr std::int32_t kUiColorMaxNamed = 0x84; // 132
constexpr std::int32_t kUiColorVariants = 7;

constexpr std::uint32_t kUiColorCompPoolsPtrRva = 0x04A67E90;
constexpr std::uint32_t kUiColorCompPoolCountRva = 0x04A67E98;
constexpr std::size_t kUiColorCompPoolStride = 0xE0;
constexpr std::size_t kUiPoolStateOffset = 0x08;
constexpr std::size_t kUiPoolCapacityOffset = 0x18;
constexpr std::size_t kUiPoolActiveHandlesOffset = 0x28;
constexpr std::size_t kUiPoolActiveCountOffset = 0x38;
constexpr std::size_t kUiColorCompNodeHandlesOffset = 0x78;
constexpr std::size_t kUiColorCompInfosOffset = 0x80;
constexpr std::size_t kUiColorCompFlagsOffset = 0xA0;

constexpr std::uint32_t kUiNodePoolsPtrRva = 0x04A48C78;
constexpr std::uint32_t kUiNodePoolCountRva = 0x04A48C80;
constexpr std::size_t kUiNodePoolStride = 0x188;
constexpr std::size_t kUiNodeDirtyFlagsOffset = 0x140;
constexpr std::uint32_t kUiDirtyTreePtrRva = 0x07A4BB10;
constexpr std::size_t kUiDirtyTreeStride = 0x98;
constexpr std::size_t kUiDirtyTreeSummaryOffset = 0x10;
constexpr std::size_t kUiDirtyTreeLeafOffset = 0x18;
constexpr std::uint16_t kUiNodeDirtyColorFlag = 0x0400U;

// Native synchronous DLC1 ownership check (verified from idUICommand_IsDLC1Available @ 0x01D50180):
//   localUser  = GetPrimaryLocalUser(*(moduleBase + 0x07AB49A0)) [0x00A6A7A0]
//   globalDecl = *(moduleBase + 0x0A55EA30 + 0x1610) = *(moduleBase + 0x0A560040) [0x00DE9700]
//   dlc1Marker = *(globalDecl + 0x5B8)
//   HasWarehouseItem(localUser + 0x2B8, dlc1Marker) [0x0160C500]
constexpr std::uint32_t kLocalUserMgrPtrRva = 0x07AB49A0;
constexpr std::uint32_t kGameGlobalDeclPtrRva = 0x0A560040;
constexpr std::size_t kGlobalDeclDlc1MarkerOffset = 0x5B8;
constexpr std::size_t kLocalUserWarehouseOffset = 0x2B8;

// Update 5 damage layout: idDeclDamage* lives at +0x350 (damageParms + 0x2F0),
// damage amount float at +0x358.
constexpr std::size_t kDamageParmsDeclOffset = 0x2F0;
constexpr std::size_t kDamagePacketDeclOffset = 0x350;

constexpr int kGameTypeNone = 0;
constexpr int kGameTypeCampaign = 1;
constexpr int kGameTypeBattleArena = 2;
constexpr int kGameTypeBattleArenaTutorial = 3;
constexpr int kGameTypeHorde = 4; // Slaughter Mode
constexpr int kGameTypeRipatorium = 5;
constexpr int kGameTypeDlc1 = 6;
constexpr int kGameTypeRipatoriumDlc = 7;
constexpr int kGameTypeDlc2 = 8;

constexpr int kSubTypeNone = 0;
constexpr int kSubTypeCampaign = 1;
constexpr int kSubTypeMissionSelect = 2;
constexpr int kSubTypeGatedArea = 3;
constexpr int kSubTypeTutorial = 4;
constexpr int kSubTypeMainMenu = 5;
constexpr int kSubTypeMasterLevel = 6;
constexpr int kSubTypeBenchmark = 7;

// Vanilla base scores per category (decls/scoringitem_demon/*.decl).
constexpr double kBaseFodder = 100.0;
constexpr double kBaseHeavy = 300.0;
constexpr double kBaseSuperheavy = 1000.0;

// gameplaystage.txt: 0 = observe only (default, logs everything, writes
// nothing), 1 = supercharged bash applies the configured damage.
std::atomic<int> g_gameplayStage{0};

std::mutex g_scoreMutex;
double g_scorePoints = 0.0;
bool g_superchargedLatch = false;
std::atomic<unsigned> g_loggedKills{0};
std::atomic<unsigned> g_loggedDamages{0};
std::atomic<bool> g_freezeLogged{false};
// Kill/parry flash counter for the HUD overlay: bumped once per credited event.
std::atomic<std::uint64_t> g_hudKillSeq{0};

BurnEngine g_burn;

std::uintptr_t g_trampolineAddScore = 0;
std::uintptr_t g_trampolineDamage = 0;
std::uintptr_t g_trampolineParry = 0;
std::atomic<unsigned> g_rawParry{0};
std::atomic<unsigned> g_rawAiKill{0};
std::uintptr_t g_trampolineHud = 0;
std::uintptr_t g_trampolineKilled = 0;
std::uintptr_t g_trampolinePacket = 0;
std::uintptr_t g_trampolineMeterAdd = 0;
std::atomic<int> g_lastLoggedGameType{-1};
std::atomic<int> g_lastLoggedSubType{-1};
std::atomic<int> g_lastLoggedShell{-1};
std::atomic<bool> g_storyModeActive{false};
std::atomic<bool> g_dlc1Available{false};
std::atomic<bool> g_dlc1Verified{false};
std::atomic<bool> g_dlc1DiskFiles{false};
ULONGLONG g_gameplayInstalledMs = 0ULL;
ULONGLONG g_lastDlcProbeMs = 0ULL;
int g_lastLoggedDlcState = -1; // -1=unlogged, 0=not owned, 1=owned(disk), 2=owned(verified), 3=not owned(verified)

struct UiColorRgba {
    float r;
    float g;
    float b;
    float a;
};

struct SpearColorSlot {
    int colorIdx = -1;
    bool isOff = false;
    std::vector<UiColorRgba> orig; // [profileCount * 7]
};

std::mutex g_spearColorMutex;
bool g_spearColorResolved = false;
int g_spearColorProfileCount = 0;
bool g_spearColorBlueApplied = false;
int g_spearColorMarkedNodes = 0;
ULONGLONG g_spearColorLastRefreshMs = 0ULL;
unsigned g_spearColorTransitionLogs = 0U;
std::vector<SpearColorSlot> g_spearColorSlots;

enum class SpearAttackKind : std::uint8_t {
    None = 0,
    Stab,
    Throw,
    Slam,
};

// Short multi-target burst window opened when a supercharged Spear attack
// (Stab, Throw, or Slam) consumes the shared Hellwalker charge. 400 ms covers
// expanding 20-30 m radial waves (Slam, Wall-Break, Spectre-Break, and Stab
// follow-up Shock + break_spectre explosions).
constexpr ULONGLONG kSpearBurstWindowMs = 400ULL;
SpearAttackKind g_spearBurstKind = SpearAttackKind::None;
ULONGLONG g_spearBurstExpiresMs = 0ULL;
int g_spearBurstConfiguredDamage = 2000;
int g_spearBurstFirePct = 25;
bool g_spearBurstIncludesStabFollowups = false;
std::unordered_set<const void*> g_spearBurstBoostedEntities;
thread_local bool tl_inSyntheticRadiusDamage = false;
std::atomic<void*> g_cachedLocalSlayer{nullptr};
std::atomic<long long> g_lastSpearDodgeCreditMs{-100000};
std::atomic<unsigned> g_loggedSpearCharges{0};
std::atomic<unsigned> g_loggedSpearHits{0};

struct ActiveBurnVfx {
    void* entity;
    float expectedMaxHealth;
    ULONGLONG expiresAtMs;
    bool logicActive;
    bool fxActive;
};

constexpr std::size_t kMaxActiveBurnVfx = 32U;
constexpr ULONGLONG kBurnVfxDurationMs = 4000ULL;

std::mutex g_burnVfxMutex;
std::vector<ActiveBurnVfx> g_activeBurnVfx;
std::atomic<std::size_t> g_activeBurnVfxCount{0};

bool SafeRead(const void* address, void* buffer, std::size_t bytes) noexcept {
    SIZE_T bytesRead = 0;
    return ReadProcessMemory(GetCurrentProcess(), address, buffer, bytes, &bytesRead) != FALSE &&
           bytesRead == bytes;
}

int ReadMapInstanceInt32(std::size_t offset, int fallback) noexcept {
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return fallback;
    }
    const void* mapInstance = nullptr;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kMapInstancePtrRva),
                  &mapInstance, sizeof(mapInstance)) ||
        mapInstance == nullptr) {
        return fallback;
    }
    std::int32_t value = fallback;
    if (!SafeRead(static_cast<const char*>(mapInstance) + offset, &value, sizeof(value))) {
        return fallback;
    }
    return value;
}

int ReadCurrentGameType() noexcept {
    return ReadMapInstanceInt32(kMapGameTypeOffset, kGameTypeNone);
}

int ReadCurrentSubType() noexcept {
    return ReadMapInstanceInt32(kMapSubTypeOffset, kSubTypeNone);
}

std::string ReadCurrentMapName() {
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return {};
    }
    const void* mapInstance = nullptr;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kMapInstancePtrRva),
                  &mapInstance, sizeof(mapInstance)) ||
        mapInstance == nullptr) {
        return {};
    }
    const void* strPtr = nullptr;
    if (!SafeRead(static_cast<const char*>(mapInstance) + kMapNamePtrOffset,
                  &strPtr, sizeof(strPtr)) ||
        strPtr == nullptr) {
        return {};
    }
    char buf[128]{};
    if (!SafeRead(strPtr, buf, sizeof(buf) - 1U)) {
        return {};
    }
    std::string name;
    for (const char c : buf) {
        if (c == '\0') {
            break;
        }
        const auto raw = static_cast<unsigned char>(c);
        if (raw < 0x20U || raw > 0x7EU) {
            return {};
        }
        name.push_back(c);
    }
    return name;
}

bool IsShellMapName(const std::string& mapName) noexcept {
    if (mapName.empty()) {
        return false;
    }
    std::string lower;
    lower.reserve(mapName.size());
    for (const char c : mapName) {
        lower.push_back(static_cast<char>((c >= 'A' && c <= 'Z') ? (c + ('a' - 'A')) : c));
    }
    return lower.find("shell") != std::string::npos;
}

const wchar_t* GameTypeName(int gt) noexcept {
    switch (gt) {
        case kGameTypeNone: return L"GAME_TYPE_NONE";
        case kGameTypeCampaign: return L"GAME_TYPE_CAMPAIGN";
        case kGameTypeBattleArena: return L"GAME_TYPE_BATTLEARENA";
        case kGameTypeBattleArenaTutorial: return L"GAME_TYPE_BATTLEARENA_TUTORIAL";
        case kGameTypeHorde: return L"GAME_TYPE_HORDE (Slaughter)";
        case kGameTypeRipatorium: return L"GAME_TYPE_RIPATORIUM";
        case kGameTypeDlc1: return L"GAME_TYPE_DLC1";
        case kGameTypeRipatoriumDlc: return L"GAME_TYPE_RIPATORIUM_DLC";
        case kGameTypeDlc2: return L"GAME_TYPE_DLC2";
        default: return L"GAME_TYPE_UNKNOWN";
    }
}

const wchar_t* SubTypeName(int st) noexcept {
    switch (st) {
        case kSubTypeNone: return L"ST_NONE";
        case kSubTypeCampaign: return L"ST_CAMPAIGN";
        case kSubTypeMissionSelect: return L"ST_MISSION_SELECT";
        case kSubTypeGatedArea: return L"ST_GATED_AREA";
        case kSubTypeTutorial: return L"ST_TUTORIAL";
        case kSubTypeMainMenu: return L"ST_MAIN_MENU";
        case kSubTypeMasterLevel: return L"ST_MASTER_LEVEL";
        case kSubTypeBenchmark: return L"ST_BENCHMARK";
        default: return L"ST_UNKNOWN";
    }
}

bool IsStoryModeGameType(int gt) noexcept {
    return gt == kGameTypeCampaign || gt == kGameTypeDlc1 || gt == kGameTypeDlc2;
}

bool IsPlayableStorySubType(int st) noexcept {
    return st == kSubTypeCampaign || st == kSubTypeMissionSelect ||
           st == kSubTypeGatedArea || st == kSubTypeTutorial ||
           st == kSubTypeMasterLevel;
}

bool IsSpearFeatureActive(const BridgeValues& v) noexcept {
    return v.spearEnabled && g_dlc1Available.load(std::memory_order_relaxed);
}

// Pure read-only replica of idUICommand_IsDLC1Available (0x01D50180) +
// HasWarehouseItem (0x0160C500). Uses only SafeRead so it can never crash
// or race with game threads.
bool ProbeNativeDlc1Ownership(std::uintptr_t moduleBase,
                              bool* outOwned,
                              int* outItemCount) noexcept {
    if (outOwned != nullptr) {
        *outOwned = false;
    }
    if (outItemCount != nullptr) {
        *outItemCount = 0;
    }
    if (moduleBase == 0) {
        return false;
    }

    // 1. GetPrimaryLocalUser(*(moduleBase + kLocalUserMgrPtrRva)) [0x00A6A7A0]
    const void* userMgr = nullptr;
    const void* p1 = nullptr;
    const void* p2 = nullptr;
    const void* p3 = nullptr;
    const void* localUser = nullptr;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kLocalUserMgrPtrRva), &userMgr, sizeof(userMgr)) ||
        userMgr == nullptr ||
        !SafeRead(static_cast<const char*>(userMgr) + 0x18, &p1, sizeof(p1)) || p1 == nullptr ||
        !SafeRead(static_cast<const char*>(p1) + 0x08, &p2, sizeof(p2)) || p2 == nullptr ||
        !SafeRead(static_cast<const char*>(p2) + 0x08, &p3, sizeof(p3)) || p3 == nullptr ||
        !SafeRead(static_cast<const char*>(p3) + 0x08, &localUser, sizeof(localUser)) || localUser == nullptr) {
        return false;
    }

    // 2. dlc1Marker = (*(moduleBase + kGameGlobalDeclPtrRva))->+0x5B8 [0x00DE9700]
    const void* globalDecl = nullptr;
    const void* dlc1Marker = nullptr;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kGameGlobalDeclPtrRva),
                  &globalDecl, sizeof(globalDecl)) ||
        globalDecl == nullptr ||
        !SafeRead(static_cast<const char*>(globalDecl) + kGlobalDeclDlc1MarkerOffset,
                  &dlc1Marker, sizeof(dlc1Marker)) ||
        dlc1Marker == nullptr) {
        return false;
    }

    // 3. HasWarehouseItem(localUser + 0x2B8, dlc1Marker) [0x0160C500]
    const char* warehouse = static_cast<const char*>(localUser) + kLocalUserWarehouseOffset;
    std::int32_t count1 = 0;
    const void* array1 = nullptr;
    std::uint64_t count2 = 0;
    const void* array2 = nullptr;
    if (!SafeRead(warehouse + 0x50, &count1, sizeof(count1)) ||
        !SafeRead(warehouse + 0x48, &array1, sizeof(array1)) ||
        !SafeRead(warehouse + 0x30, &count2, sizeof(count2)) ||
        !SafeRead(warehouse + 0x28, &array2, sizeof(array2))) {
        return false;
    }

    constexpr std::int32_t kMaxScan = 4096;
    const int safeCount1 = (count1 > 0 && count1 <= kMaxScan) ? count1 : 0;
    const int safeCount2 = (count2 > 0 && count2 <= static_cast<std::uint64_t>(kMaxScan))
        ? static_cast<int>(count2)
        : 0;
    const int totalItems = safeCount1 + safeCount2;
    if (outItemCount != nullptr) {
        *outItemCount = totalItems;
    }

    bool found = false;
    constexpr int kChunkCount = 256;
    const void* chunk[kChunkCount]{};
    if (safeCount1 > 0 && array1 != nullptr) {
        for (int base = 0; base < safeCount1 && !found; base += kChunkCount) {
            const int n = std::min(kChunkCount, safeCount1 - base);
            if (!SafeRead(static_cast<const char*>(array1) + static_cast<std::size_t>(base) * 8U,
                          chunk, static_cast<std::size_t>(n) * sizeof(void*))) {
                break;
            }
            for (int i = 0; i < n; ++i) {
                if (chunk[i] == dlc1Marker) {
                    found = true;
                    break;
                }
            }
        }
    }
    if (!found && safeCount2 > 0 && array2 != nullptr) {
        for (int base = 0; base < safeCount2 && !found; base += kChunkCount) {
            const int n = std::min(kChunkCount, safeCount2 - base);
            if (!SafeRead(static_cast<const char*>(array2) + static_cast<std::size_t>(base) * 8U,
                          chunk, static_cast<std::size_t>(n) * sizeof(void*))) {
                break;
            }
            for (int i = 0; i < n; ++i) {
                const void* node = chunk[i];
                if (node == nullptr) {
                    continue;
                }
                const void* inner = nullptr;
                const void* item = nullptr;
                if (SafeRead(static_cast<const char*>(node) + 0x08, &inner, sizeof(inner)) &&
                    inner != nullptr &&
                    SafeRead(inner, &item, sizeof(item)) &&
                    item == dlc1Marker) {
                    found = true;
                    break;
                }
            }
        }
    }

    if (outOwned != nullptr) {
        *outOwned = found;
    }
    // Authoritative as soon as the DLC1 marker is present, or once the
    // warehouse contains items, or after an 8 s grace period for offline
    // accounts with zero warehouse items.
    const ULONGLONG elapsed = GetTickCount64() - g_gameplayInstalledMs;
    return found || totalItems > 0 || elapsed >= 8000ULL;
}

void InitializeDiskDlcDetection() {
    wchar_t exePath[MAX_PATH]{};
    bool hasFiles = false;
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) != 0) {
        const auto gameDir = std::filesystem::path(exePath).parent_path();
        hasFiles = DetectDlc1FilesOnDisk(gameDir);
    }
    g_dlc1DiskFiles.store(hasFiles, std::memory_order_relaxed);
    g_dlc1Available.store(hasFiles, std::memory_order_relaxed);
}

// Ultra-lightweight one-shot DLC1 check: once verified at startup, stops
// probing memory permanently (zero background polling, zero heap allocs,
// zero disk I/O — the menu itself is locked natively via idUICommand_IsDLC1Available).
void RefreshDlc1OwnershipState(int currentGameType) {
    if (g_dlc1Verified.load(std::memory_order_relaxed)) {
        if (currentGameType == kGameTypeDlc1 &&
            !g_dlc1Available.load(std::memory_order_relaxed)) {
            g_dlc1Available.store(true, std::memory_order_relaxed);
            LogLine(L"[dlc] DLC1 status: OWNED (verified=1, source=live_dlc1_map) -> Chain Spear features enabled.");
        }
        return;
    }

    const ULONGLONG now = GetTickCount64();
    if (g_lastDlcProbeMs != 0ULL && currentGameType != kGameTypeDlc1 &&
        now - g_lastDlcProbeMs < 2000ULL) {
        return;
    }
    g_lastDlcProbeMs = now;

    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const bool hasDiskFiles = g_dlc1DiskFiles.load(std::memory_order_relaxed);
    const bool inDlc1Map = (currentGameType == kGameTypeDlc1);

    bool engineOwned = false;
    int itemCount = 0;
    const bool engineKnown = inDlc1Map ? true : ProbeNativeDlc1Ownership(moduleBase, &engineOwned, &itemCount);
    const bool verified = engineKnown || inDlc1Map;
    const bool effectiveOwned = ResolveDlc1Availability(engineKnown, engineOwned, hasDiskFiles, inDlc1Map);

    g_dlc1Available.store(effectiveOwned, std::memory_order_relaxed);
    g_dlc1Verified.store(verified, std::memory_order_relaxed);

    const int stateTag = verified ? (effectiveOwned ? 2 : 3) : (effectiveOwned ? 1 : 0);
    if (stateTag != g_lastLoggedDlcState) {
        g_lastLoggedDlcState = stateTag;
        const wchar_t* src = inDlc1Map
            ? L"live_dlc1_map"
            : (engineKnown ? L"engine_entitlement" : L"disk_files");
        wchar_t line[288]{};
        swprintf_s(line,
                   L"[dlc] DLC1 status: %s (verified=%d, source=%s, warehouseItems=%d, diskFiles=%d)%s",
                   effectiveOwned ? L"OWNED" : L"NOT_OWNED",
                   verified ? 1 : 0,
                   src,
                   itemCount,
                   hasDiskFiles ? 1 : 0,
                   verified
                       ? (effectiveOwned ? L" -> Chain Spear features enabled (one-shot check done)."
                                         : L" -> Chain Spear features locked (one-shot check done).")
                       : L" (waiting for profile load...)");
        LogLine(line);
    }
}

void BumpUiColorGeneration(std::uintptr_t moduleBase) noexcept {
    auto* genPtr = reinterpret_cast<std::uint8_t*>(moduleBase + kUiColorGenRva);
    std::uint8_t gen = 1U;
    if (!SafeRead(genPtr, &gen, sizeof(gen))) {
        return;
    }
    // Matches idUIColorManager::InvalidateColorCache @ 0x004F71D0 (valid range 1..127).
    gen = (gen >= 127U || gen == 0U) ? 1U : static_cast<std::uint8_t>(gen + 1U);
    SIZE_T written = 0;
    WriteProcessMemory(GetCurrentProcess(), genPtr, &gen, sizeof(gen), &written);
}

bool ContainsAsciiIcase(const char* haystack, const char* needle) noexcept {
    if (haystack == nullptr || needle == nullptr || *needle == '\0') {
        return false;
    }
    const std::size_t nLen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        if (_strnicmp(p, needle, nLen) == 0) {
            return true;
        }
    }
    return false;
}

bool IsTrackedSpearColorIdxLocked(std::uint8_t colorIdx) noexcept {
    for (const SpearColorSlot& slot : g_spearColorSlots) {
        if (slot.colorIdx == static_cast<int>(colorIdx)) {
            return true;
        }
    }
    return false;
}

// POD-only SEH helper: mirrors MarkNodeDirty(nodeHandle, 0x400) @ 0x005AD740
// using lock-free atomics so the engine's own UI thread refreshes ColorComponent
// caches (0x005BF606 -> 0x00704430) and propagates to all inheriting children.
bool TryMarkUiNodeColorDirty(std::uintptr_t moduleBase, std::uint64_t nodeHandle) {
    if (moduleBase == 0 || nodeHandle == 0ULL) {
        return false;
    }
    const std::uint32_t nodeIdx = static_cast<std::uint32_t>(nodeHandle & 0xFFFFFFULL);
    const std::uint16_t nodePoolIdx = static_cast<std::uint16_t>((nodeHandle >> 32) & 0xFFFFULL);
    if (nodeIdx == 0xFFFFFFU) {
        return false;
    }

    std::int32_t nodePoolCount = 0;
    std::uintptr_t nodePoolsBase = 0;
    std::uintptr_t dirtyTreeBase = 0;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kUiNodePoolCountRva),
                  &nodePoolCount, sizeof(nodePoolCount)) ||
        nodePoolCount <= 0 || nodePoolIdx >= static_cast<std::uint32_t>(nodePoolCount) ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiNodePoolsPtrRva),
                  &nodePoolsBase, sizeof(nodePoolsBase)) ||
        nodePoolsBase == 0 ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiDirtyTreePtrRva),
                  &dirtyTreeBase, sizeof(dirtyTreeBase)) ||
        dirtyTreeBase == 0) {
        return false;
    }

    const std::uintptr_t nodePool =
        nodePoolsBase + static_cast<std::size_t>(nodePoolIdx) * kUiNodePoolStride;
    std::uint8_t state = 0;
    std::int32_t capacity = 0;
    std::uintptr_t dirtyFlagsAddr = 0;
    if (!SafeRead(reinterpret_cast<const void*>(nodePool + kUiPoolStateOffset), &state, sizeof(state)) ||
        state < 2U ||
        !SafeRead(reinterpret_cast<const void*>(nodePool + kUiPoolCapacityOffset), &capacity, sizeof(capacity)) ||
        capacity <= 0 || capacity > 262144 ||
        nodeIdx >= static_cast<std::uint32_t>(capacity) ||
        !SafeRead(reinterpret_cast<const void*>(nodePool + kUiNodeDirtyFlagsOffset),
                  &dirtyFlagsAddr, sizeof(dirtyFlagsAddr)) ||
        dirtyFlagsAddr == 0) {
        return false;
    }

    const std::uintptr_t dirtyTreePool =
        dirtyTreeBase + static_cast<std::size_t>(nodePoolIdx) * kUiDirtyTreeStride;
    std::uintptr_t summaryAddr = 0;
    std::uintptr_t leafAddr = 0;
    if (!SafeRead(reinterpret_cast<const void*>(dirtyTreePool + kUiDirtyTreeSummaryOffset),
                  &summaryAddr, sizeof(summaryAddr)) ||
        summaryAddr == 0 ||
        !SafeRead(reinterpret_cast<const void*>(dirtyTreePool + kUiDirtyTreeLeafOffset),
                  &leafAddr, sizeof(leafAddr)) ||
        leafAddr == 0) {
        return false;
    }

    auto* dirtyFlagsPtr = reinterpret_cast<volatile short*>(
        dirtyFlagsAddr + static_cast<std::size_t>(nodeIdx) * sizeof(std::uint16_t));
    auto* leafPtr = reinterpret_cast<volatile long long*>(
        leafAddr + static_cast<std::size_t>(nodeIdx >> 6U) * sizeof(std::uint64_t));
    auto* summaryPtr = reinterpret_cast<volatile char*>(
        summaryAddr + static_cast<std::size_t>(nodeIdx >> 9U));

    std::uint16_t probeFlags = 0;
    std::uint64_t probeLeaf = 0;
    std::uint8_t probeSummary = 0;
    if (!SafeRead(const_cast<const short*>(dirtyFlagsPtr), &probeFlags, sizeof(probeFlags)) ||
        !SafeRead(const_cast<const long long*>(leafPtr), &probeLeaf, sizeof(probeLeaf)) ||
        !SafeRead(const_cast<const char*>(summaryPtr), &probeSummary, sizeof(probeSummary))) {
        return false;
    }

    const long long leafBit = static_cast<long long>(1ULL << (nodeIdx & 63U));
    const char summaryBit = static_cast<char>(1U << ((nodeIdx >> 6U) & 7U));
    __try {
        _InterlockedOr16(dirtyFlagsPtr, static_cast<short>(kUiNodeDirtyColorFlag));
        _InterlockedOr64(leafPtr, leafBit);
        _InterlockedOr8(summaryPtr, summaryBit);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void RefreshSpearColorComponentsLocked(std::uintptr_t moduleBase,
                                       int* outMatchedComps,
                                       int* outMarkedNodes,
                                       int* outOverriddenComps) noexcept {
    int matched = 0;
    int marked = 0;
    int overridden = 0;

    std::int32_t poolCount = 0;
    std::uintptr_t poolsBase = 0;
    if (moduleBase != 0 &&
        SafeRead(reinterpret_cast<const void*>(moduleBase + kUiColorCompPoolCountRva),
                 &poolCount, sizeof(poolCount)) &&
        poolCount > 0 && poolCount <= 4096 &&
        SafeRead(reinterpret_cast<const void*>(moduleBase + kUiColorCompPoolsPtrRva),
                 &poolsBase, sizeof(poolsBase)) &&
        poolsBase != 0) {
        constexpr int kHandleChunk = 256;
        std::uint64_t handles[kHandleChunk]{};
        for (int p = 0; p < poolCount; ++p) {
            const std::uintptr_t pool =
                poolsBase + static_cast<std::size_t>(p) * kUiColorCompPoolStride;
            std::uint8_t state = 0;
            std::int32_t capacity = 0;
            std::int32_t activeCount = 0;
            std::uintptr_t activeHandlesAddr = 0;
            std::uintptr_t nodeHandlesAddr = 0;
            std::uintptr_t colorInfosAddr = 0;
            std::uintptr_t flagsAddr = 0;
            if (!SafeRead(reinterpret_cast<const void*>(pool + kUiPoolStateOffset), &state, sizeof(state)) ||
                state < 2U ||
                !SafeRead(reinterpret_cast<const void*>(pool + kUiPoolCapacityOffset), &capacity, sizeof(capacity)) ||
                capacity <= 0 || capacity > 65536 ||
                !SafeRead(reinterpret_cast<const void*>(pool + kUiPoolActiveCountOffset), &activeCount, sizeof(activeCount)) ||
                activeCount <= 0 || activeCount > capacity ||
                !SafeRead(reinterpret_cast<const void*>(pool + kUiPoolActiveHandlesOffset),
                          &activeHandlesAddr, sizeof(activeHandlesAddr)) ||
                activeHandlesAddr == 0 ||
                !SafeRead(reinterpret_cast<const void*>(pool + kUiColorCompNodeHandlesOffset),
                          &nodeHandlesAddr, sizeof(nodeHandlesAddr)) ||
                nodeHandlesAddr == 0 ||
                !SafeRead(reinterpret_cast<const void*>(pool + kUiColorCompInfosOffset),
                          &colorInfosAddr, sizeof(colorInfosAddr)) ||
                colorInfosAddr == 0) {
                continue;
            }
            SafeRead(reinterpret_cast<const void*>(pool + kUiColorCompFlagsOffset),
                     &flagsAddr, sizeof(flagsAddr));

            for (int base = 0; base < activeCount; base += kHandleChunk) {
                const int n = std::min(kHandleChunk, activeCount - base);
                if (!SafeRead(reinterpret_cast<const void*>(
                                  activeHandlesAddr + static_cast<std::size_t>(base) * sizeof(std::uint64_t)),
                              handles, static_cast<std::size_t>(n) * sizeof(std::uint64_t))) {
                    break;
                }
                for (int i = 0; i < n; ++i) {
                    const std::uint32_t idx = static_cast<std::uint32_t>(handles[i] & 0xFFFFFFULL);
                    if (idx >= static_cast<std::uint32_t>(capacity)) {
                        continue;
                    }
                    std::uint8_t info[16]{};
                    if (!SafeRead(reinterpret_cast<const void*>(
                                      colorInfosAddr + static_cast<std::size_t>(idx) * 16U),
                                  info, sizeof(info))) {
                        continue;
                    }
                    const std::uint8_t variant = info[0x0C];
                    const std::uint8_t colorIdx = info[0x0D];
                    const std::uint8_t useLiteral = info[0x0E];
                    if (useLiteral != 0U || variant >= kUiColorVariants ||
                        !IsTrackedSpearColorIdxLocked(colorIdx)) {
                        continue;
                    }
                    ++matched;
                    if (flagsAddr != 0) {
                        std::uint8_t f = 0;
                        if (SafeRead(reinterpret_cast<const void*>(flagsAddr + idx), &f, sizeof(f)) &&
                            (f & 0x40U) != 0U) {
                            ++overridden;
                        }
                    }
                    std::uint64_t nodeHandle = 0ULL;
                    if (SafeRead(reinterpret_cast<const void*>(
                                     nodeHandlesAddr + static_cast<std::size_t>(idx) * sizeof(std::uint64_t)),
                                 &nodeHandle, sizeof(nodeHandle)) &&
                        TryMarkUiNodeColorDirty(moduleBase, nodeHandle)) {
                        ++marked;
                    }
                }
            }
        }
    }

    if (outMatchedComps != nullptr) {
        *outMatchedComps = matched;
    }
    if (outMarkedNodes != nullptr) {
        *outMarkedNodes = marked;
    }
    if (outOverriddenComps != nullptr) {
        *outOverriddenComps = overridden;
    }
}

bool EnsureSpearReticleColorCacheLocked(std::uintptr_t moduleBase) {
    if (g_spearColorResolved) {
        return !g_spearColorSlots.empty();
    }
    if (moduleBase == 0) {
        return false;
    }
    std::int32_t numProfiles = 0;
    std::int32_t numNamed = 0;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kUiColorNumProfilesRva),
                  &numProfiles, sizeof(numProfiles)) ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiColorNumNamedRva),
                  &numNamed, sizeof(numNamed)) ||
        numProfiles <= 0 || numProfiles > 32 ||
        numNamed <= 0 || numNamed > kUiColorMaxNamed) {
        return false;
    }

    const auto namesBase = moduleBase + kUiColorNamesRva;
    const auto tableBase = moduleBase + kUiColorTableRva;
    const std::size_t totalSlots = static_cast<std::size_t>(numProfiles) * kUiColorVariants;

    std::vector<SpearColorSlot> discovered;
    std::wstring summary;
    for (int i = 0; i < numNamed; ++i) {
        const void* namePtr = nullptr;
        if (!SafeRead(reinterpret_cast<const void*>(namesBase + static_cast<std::size_t>(i) * 8U),
                      &namePtr, sizeof(namePtr)) ||
            namePtr == nullptr) {
            continue;
        }
        char buf[64]{};
        if (!SafeRead(namePtr, buf, sizeof(buf) - 1U)) {
            continue;
        }
        if (!ContainsAsciiIcase(buf, "spear")) {
            continue;
        }
        SpearColorSlot slot{};
        slot.colorIdx = i;
        slot.isOff = ContainsAsciiIcase(buf, "_off");
        slot.orig.resize(totalSlots);
        bool ok = true;
        for (int p = 0; p < numProfiles && ok; ++p) {
            for (int v = 0; v < kUiColorVariants; ++v) {
                const std::size_t tblSlot =
                    (static_cast<std::size_t>(p) * kUiColorMaxNamed + static_cast<std::size_t>(i)) *
                        kUiColorVariants +
                    static_cast<std::size_t>(v);
                UiColorRgba c{};
                if (!SafeRead(reinterpret_cast<const void*>(tableBase + tblSlot * sizeof(UiColorRgba)),
                              &c, sizeof(c))) {
                    ok = false;
                    break;
                }
                slot.orig[static_cast<std::size_t>(p) * kUiColorVariants +
                          static_cast<std::size_t>(v)] = c;
            }
        }
        if (!ok) {
            continue;
        }
        const UiColorRgba& baseC = slot.orig[0];
        wchar_t entry[160]{};
        std::wstring wideName;
        for (const char c : buf) {
            if (c == '\0') {
                break;
            }
            wideName.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
        }
        swprintf_s(entry, L"%s%s[%d]=(%.2f,%.2f,%.2f,%.2f)",
                   summary.empty() ? L"" : L", ",
                   wideName.c_str(), i,
                   static_cast<double>(baseC.r), static_cast<double>(baseC.g),
                   static_cast<double>(baseC.b), static_cast<double>(baseC.a));
        summary += entry;
        discovered.push_back(std::move(slot));
    }

    if (discovered.empty()) {
        return false;
    }

    g_spearColorSlots = std::move(discovered);
    g_spearColorProfileCount = numProfiles;
    g_spearColorResolved = true;

    wchar_t line[512]{};
    swprintf_s(line,
               L"[spear-ui] captured %llu native spear reticle color(s) (profiles=%d): %s",
               static_cast<unsigned long long>(g_spearColorSlots.size()),
               numProfiles, summary.c_str());
    LogLine(line);
    return true;
}

void SyncSpearReticleColor(bool wantBlue) noexcept {
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return;
    }

    std::lock_guard lock(g_spearColorMutex);
    if (!EnsureSpearReticleColorCacheLocked(moduleBase)) {
        return;
    }

    // Pure incandescent electric blue palette (LINEAR RGB, matching idTech 8
    // g_colorTable gamma space where vanilla fiery orange-red is (0.90, 0.08, 0.03)).
    //   variants: [0]base, [1]lightest, [2]lighter, [3]light, [4]dark, [5]darker, [6]darkest.
    static constexpr float kBlueOn[kUiColorVariants][3] = {
        {0.01F, 0.18F, 1.00F}, // base: pure incandescent electric blue (#1A75FF sRGB)
        {0.35F, 0.72F, 1.00F}, // lightest: blinding incandescent white-blue hot core
        {0.10F, 0.42F, 1.00F}, // lighter: radiant pure electric azure
        {0.03F, 0.28F, 1.00F}, // light: luminous pure electric blue
        {0.00F, 0.10F, 1.00F}, // dark: deep saturated pure blue
        {0.00F, 0.05F, 0.92F}, // darker: intense pure cobalt
        {0.00F, 0.08F, 1.00F}, // darkest: pure blue outer glow/bloom
    };
    static constexpr float kBlueOff[kUiColorVariants][3] = {
        {0.00F, 0.04F, 0.45F}, // base: deep blue track (strong contrast vs filled pips)
        {0.14F, 0.48F, 1.00F}, // lightest: bright incandescent blue rim
        {0.05F, 0.28F, 1.00F}, // lighter: glowing cobalt highlight
        {0.01F, 0.14F, 0.90F}, // light: bright blue edge
        {0.00F, 0.03F, 0.35F}, // dark: midnight blue
        {0.00F, 0.02F, 0.22F}, // darker: deep sapphire
        {0.00F, 0.06F, 0.70F}, // darkest: vivid blue outline
    };

    const auto tableBase = moduleBase + kUiColorTableRva;
    const ULONGLONG now = GetTickCount64();
    const bool stateChanged = (wantBlue != g_spearColorBlueApplied);
    bool needsTableWrite = stateChanged;
    bool needsComponentDirty = stateChanged;

    if (!stateChanged && wantBlue) {
        // Re-assert only if Settings rebuilt the color table back to orange, or
        // if the HUD spawned after we transitioned to blue (markedNodes == 0).
        for (const SpearColorSlot& slot : g_spearColorSlots) {
            if (!slot.isOff) {
                const std::size_t probeSlot =
                    static_cast<std::size_t>(slot.colorIdx) * kUiColorVariants;
                UiColorRgba cur{};
                if (SafeRead(reinterpret_cast<const void*>(tableBase + probeSlot * sizeof(UiColorRgba)),
                             &cur, sizeof(cur)) &&
                    cur.r > 0.35F) {
                    needsTableWrite = true;
                    needsComponentDirty = true;
                }
                break;
            }
        }
        if (!needsComponentDirty && g_spearColorMarkedNodes == 0 &&
            now - g_spearColorLastRefreshMs >= 1500ULL) {
            needsComponentDirty = true;
        }
    }

    if (!needsTableWrite && !needsComponentDirty) {
        return;
    }

    bool wroteAny = !needsTableWrite;
    if (needsTableWrite) {
        wroteAny = false;
        for (const SpearColorSlot& slot : g_spearColorSlots) {
            const auto& palette = slot.isOff ? kBlueOff : kBlueOn;
            for (int p = 0; p < g_spearColorProfileCount; ++p) {
                for (int v = 0; v < kUiColorVariants; ++v) {
                    const std::size_t backupIdx =
                        static_cast<std::size_t>(p) * kUiColorVariants + static_cast<std::size_t>(v);
                    const std::size_t tblSlot =
                        (static_cast<std::size_t>(p) * kUiColorMaxNamed +
                         static_cast<std::size_t>(slot.colorIdx)) *
                            kUiColorVariants +
                        static_cast<std::size_t>(v);
                    UiColorRgba target = slot.orig[backupIdx];
                    if (wantBlue) {
                        target.r = palette[v][0];
                        target.g = palette[v][1];
                        target.b = palette[v][2];
                    }
                    SIZE_T written = 0;
                    if (WriteProcessMemory(GetCurrentProcess(),
                                           reinterpret_cast<void*>(tableBase + tblSlot * sizeof(UiColorRgba)),
                                           &target, sizeof(target), &written) != FALSE &&
                        written == sizeof(target)) {
                        wroteAny = true;
                    }
                }
            }
        }
    }

    if (wroteAny) {
        BumpUiColorGeneration(moduleBase);
        int matchedComps = 0;
        int markedNodes = 0;
        int overriddenComps = 0;
        RefreshSpearColorComponentsLocked(moduleBase, &matchedComps, &markedNodes, &overriddenComps);
        g_spearColorBlueApplied = wantBlue;
        g_spearColorMarkedNodes = markedNodes;
        g_spearColorLastRefreshMs = now;
        if ((stateChanged || markedNodes > 0) && g_spearColorTransitionLogs < 24U) {
            ++g_spearColorTransitionLogs;
            wchar_t line[224]{};
            swprintf_s(line,
                       L"[spear-ui] reticle -> %s (matched=%d markedDirty=%d overridden=%d)",
                       wantBlue ? L"INCANDESCENT_BLUE" : L"VANILLA",
                       matchedComps, markedNodes, overriddenComps);
            LogLine(line);
        }
    }
}

bool RefreshGameModeState() noexcept {
    const int gt = ReadCurrentGameType();
    const int st = ReadCurrentSubType();
    const std::string mapName = ReadCurrentMapName();
    const bool isShell = IsShellMapName(mapName);
    const bool allowed = IsStoryModeGameType(gt) && IsPlayableStorySubType(st) && !isShell;
    g_storyModeActive.store(allowed, std::memory_order_relaxed);
    const int prevGt = g_lastLoggedGameType.exchange(gt, std::memory_order_relaxed);
    const int prevSt = g_lastLoggedSubType.exchange(st, std::memory_order_relaxed);
    const int prevShell = g_lastLoggedShell.exchange(isShell ? 1 : 0, std::memory_order_relaxed);
    if (gt != prevGt || st != prevSt || (isShell ? 1 : 0) != prevShell) {
        if (allowed) {
            std::lock_guard lock(g_spearColorMutex);
            g_spearColorMarkedNodes = 0;
            g_spearColorLastRefreshMs = 0ULL;
        } else {
            SyncSpearReticleColor(false);
            g_burn.StopAll();
            {
                std::lock_guard lock(g_scoreMutex);
                g_spearBurstKind = SpearAttackKind::None;
                g_spearBurstExpiresMs = 0ULL;
                g_spearBurstIncludesStabFollowups = false;
                g_spearBurstBoostedEntities.clear();
            }
            g_cachedLocalSlayer.store(nullptr, std::memory_order_relaxed);
            {
                std::lock_guard lock(g_burnVfxMutex);
                g_activeBurnVfx.clear();
                g_activeBurnVfxCount.store(0U, std::memory_order_relaxed);
            }
        }
        std::wstring wideMap;
        wideMap.reserve(mapName.size());
        for (const char c : mapName) {
            wideMap.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
        }
        wchar_t line[288]{};
        swprintf_s(line, L"[mode] gameType=%d (%s) subType=%d (%s) map=%s -> hellwalker=%s",
                   gt, GameTypeName(gt), st, SubTypeName(st),
                   wideMap.empty() ? L"<none>" : wideMap.c_str(),
                   allowed ? L"ACTIVE_STORY" : (isShell ? L"PAUSED_MAIN_MENU" : L"PAUSED_NON_STORY"));
        LogLine(line);
    }
    return allowed;
}

using CastToIdPlayerFn = void*(__fastcall*)(void* entity);

bool IsLocalSlayer(void* entity) noexcept {
    if (entity == nullptr) {
        return false;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return false;
    }
    return reinterpret_cast<CastToIdPlayerFn>(moduleBase + kCastToIdPlayerRva)(entity) != nullptr;
}

std::uint64_t ReadAiMonsterType(const void* aiEntity) noexcept {
    if (aiEntity == nullptr) {
        return 0;
    }
    const void* dataPtr = nullptr;
    if (!SafeRead(static_cast<const char*>(aiEntity) + kAiMonsterDataPtrOffset,
                  &dataPtr, sizeof(dataPtr)) ||
        dataPtr == nullptr) {
        return 0;
    }
    std::uint64_t mt = 0;
    if (!SafeRead(static_cast<const char*>(dataPtr) + kAiMonsterTypeOffset, &mt, sizeof(mt))) {
        return 0;
    }
    return mt;
}

DemonCategory ClassifyMonsterType(std::uint64_t monsterType) noexcept {
    if ((monsterType & kMonsterMaskSuperheavy) != 0ULL) {
        return DemonCategory::Superheavy;
    }
    if ((monsterType & kMonsterMaskHeavy) != 0ULL) {
        return DemonCategory::Heavy;
    }
    if ((monsterType & kMonsterMaskFodder) != 0ULL) {
        return DemonCategory::Fodder;
    }
    return DemonCategory::Other;
}

bool IsExeCodeAddress(std::uintptr_t moduleBase, std::uintptr_t addr) noexcept {
    return moduleBase != 0 && addr >= moduleBase && addr < moduleBase + 0x10000000ULL;
}

// POD-only SEH helper (no C++ destructors, not noexcept under /EHsc).
bool TryCallVtableBool(void* obj, std::size_t vtableOffset, bool* outValue) {
    if (obj == nullptr || outValue == nullptr) {
        return false;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    std::uintptr_t vtable = 0;
    if (!SafeRead(obj, &vtable, sizeof(vtable)) || vtable == 0) {
        return false;
    }
    std::uintptr_t fnAddr = 0;
    if (!SafeRead(reinterpret_cast<const void*>(vtable + vtableOffset), &fnAddr, sizeof(fnAddr)) ||
        !IsExeCodeAddress(moduleBase, fnAddr)) {
        return false;
    }
    using BoolMethodFn = bool(__fastcall*)(void*);
    __try {
        *outValue = reinterpret_cast<BoolMethodFn>(fnAddr)(obj);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsAiDead(void* aiEntity, float* outHealth) {
    if (outHealth != nullptr) {
        *outHealth = -1.0F;
    }
    if (aiEntity == nullptr) {
        return false;
    }
    float hp = -1.0F;
    if (SafeRead(static_cast<const char*>(aiEntity) + BurnEngine::kHealthFieldOffset,
                 &hp, sizeof(hp))) {
        if (outHealth != nullptr) {
            *outHealth = hp;
        }
        if (std::isfinite(hp) && hp <= 0.0F) {
            return true;
        }
    }
    bool dead = false;
    if (TryCallVtableBool(aiEntity, kAiIsDeadVtableOffset, &dead) && dead) {
        return true;
    }
    return false;
}

// POD-only SEH helper: invokes native Update 5 LogicFX burn status effect
// activation/deactivation directly on an idAI entity (must run on game thread).
bool TryTriggerLogicBurnVfx(void* aiEntity, bool activate, std::int32_t burnTier) {
    if (aiEntity == nullptr) {
        return false;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return false;
    }
    std::uintptr_t vtable = 0;
    if (!SafeRead(aiEntity, &vtable, sizeof(vtable)) || !IsExeCodeAddress(moduleBase, vtable)) {
        return false;
    }
    const void* worldSlot = nullptr;
    if (!SafeRead(static_cast<const char*>(aiEntity) + 0xA8, &worldSlot, sizeof(worldSlot)) ||
        worldSlot == nullptr) {
        return false;
    }
    const void* worldPtr = nullptr;
    if (!SafeRead(worldSlot, &worldPtr, sizeof(worldPtr)) || worldPtr == nullptr) {
        return false;
    }

    using LogicCtxCtorFn = void*(__fastcall*)(void* ctx, void* aiEntity);
    using LogicEventFn = void(__fastcall*)(void* ctx, const std::int32_t* effectType,
                                           const std::int32_t* tier);
    using HeapFreeFn = void(__fastcall*)(void* heapMgr, void* ptr, std::uint32_t alignTag);

    alignas(16) std::uint8_t ctx[0xA0]{};
    const std::int32_t effectType = kLogicFxTypeBurn;
    const std::int32_t tierValue = burnTier;
    const std::uintptr_t eventRva = activate ? kLogicFxActivateRva : kLogicFxDeactivateRva;
    __try {
        void* built = reinterpret_cast<LogicCtxCtorFn>(moduleBase + kLogicFxCtxCtorRva)(
            ctx, aiEntity);
        if (built == nullptr) {
            return false;
        }
        reinterpret_cast<LogicEventFn>(moduleBase + eventRva)(built, &effectType, &tierValue);
        const std::uint8_t allocFlags = ctx[0x43];
        if (allocFlags == 0U || allocFlags == 3U || allocFlags == 4U) {
            void* heapBuf = *reinterpret_cast<void**>(ctx + 0x30);
            if (heapBuf != nullptr) {
                void* heapMgr = *reinterpret_cast<void**>(moduleBase + kHeapManagerPtrRva);
                if (heapMgr != nullptr) {
                    void** heapVtable = *reinterpret_cast<void***>(heapMgr);
                    reinterpret_cast<HeapFreeFn>(heapVtable[0x40 / sizeof(void*)])(
                        heapMgr, heapBuf, 0x10U);
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// POD-only SEH helper: triggers FX_MAN_ON_FIRE / FX_MAN_ON_FIRE_STOP via idEntity::StartFX.
bool TryTriggerEntityFxCondition(void* aiEntity, std::int32_t fxCondition) {
    if (aiEntity == nullptr) {
        return false;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    std::uintptr_t vtable = 0;
    if (!SafeRead(aiEntity, &vtable, sizeof(vtable)) || vtable == 0) {
        return false;
    }
    std::uintptr_t getOriginAddr = 0;
    std::uintptr_t getAxisAddr = 0;
    std::uintptr_t startFxAddr = 0;
    if (!SafeRead(reinterpret_cast<const void*>(vtable + kEntityGetOriginVtableOffset),
                  &getOriginAddr, sizeof(getOriginAddr)) ||
        !SafeRead(reinterpret_cast<const void*>(vtable + kEntityGetAxisVtableOffset),
                  &getAxisAddr, sizeof(getAxisAddr)) ||
        !SafeRead(reinterpret_cast<const void*>(vtable + kEntityStartFxVtableOffset),
                  &startFxAddr, sizeof(startFxAddr)) ||
        !IsExeCodeAddress(moduleBase, getOriginAddr) ||
        !IsExeCodeAddress(moduleBase, getAxisAddr) ||
        !IsExeCodeAddress(moduleBase, startFxAddr)) {
        return false;
    }

    using FxParmsCtorFn = void*(__fastcall*)(void* fxParms);
    using GetOriginFn = const float*(__fastcall*)(void* entity, float* outVec3);
    using GetAxisFn = const float*(__fastcall*)(void* entity, float* outMat3);
    using StartFxFn = void(__fastcall*)(void* entity, const void* fxParms);

    alignas(16) std::uint8_t fxParms[0x80]{};
    float originBuf[3]{};
    float axisBuf[9]{};
    __try {
        reinterpret_cast<FxParmsCtorFn>(moduleBase + kFxConditionParmsCtorRva)(fxParms);
        *reinterpret_cast<std::int32_t*>(fxParms + 0x18) = fxCondition;
        const float* originPtr = reinterpret_cast<GetOriginFn>(getOriginAddr)(aiEntity, originBuf);
        if (originPtr != nullptr) {
            std::memcpy(fxParms + 0x20, originPtr, 12U);
        }
        const float* axisPtr = reinterpret_cast<GetAxisFn>(getAxisAddr)(aiEntity, axisBuf);
        if (axisPtr != nullptr) {
            std::memcpy(fxParms + 0x38, axisPtr, 36U);
        }
        reinterpret_cast<StartFxFn>(startFxAddr)(aiEntity, fxParms);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

const wchar_t* StartOrRefreshBurnVfx(void* aiEntity, float maxHealth) {
    if (aiEntity == nullptr) {
        return L"none";
    }
    const bool logicOk = TryTriggerLogicBurnVfx(aiEntity, true, kLogicFxBurnTierFull);
    const bool fxOk = TryTriggerEntityFxCondition(aiEntity, kFxConditionManOnFire);
    if (!logicOk && !fxOk) {
        return L"none";
    }

    const ULONGLONG expiresAt = GetTickCount64() + kBurnVfxDurationMs;
    {
        std::lock_guard lock(g_burnVfxMutex);
        bool updated = false;
        for (ActiveBurnVfx& entry : g_activeBurnVfx) {
            if (entry.entity == aiEntity) {
                entry.expectedMaxHealth = std::max(entry.expectedMaxHealth, maxHealth);
                entry.expiresAtMs = expiresAt;
                entry.logicActive = entry.logicActive || logicOk;
                entry.fxActive = entry.fxActive || fxOk;
                updated = true;
                break;
            }
        }
        if (!updated && g_activeBurnVfx.size() < kMaxActiveBurnVfx) {
            g_activeBurnVfx.push_back(ActiveBurnVfx{
                aiEntity, maxHealth, expiresAt, logicOk, fxOk});
        }
        g_activeBurnVfxCount.store(g_activeBurnVfx.size(), std::memory_order_relaxed);
    }

    if (logicOk && fxOk) {
        return L"logic+fx";
    }
    return logicOk ? L"logic" : L"fx";
}

void StopBurnVfxEntryOnGameThread(const ActiveBurnVfx& entry) {
    if (entry.entity == nullptr || !g_storyModeActive.load(std::memory_order_relaxed)) {
        return;
    }
    float curMax = 0.0F;
    if (!SafeRead(static_cast<const char*>(entry.entity) + BurnEngine::kMaxHealthFieldOffset,
                  &curMax, sizeof(curMax)) ||
        !std::isfinite(curMax) || std::fabs(curMax - entry.expectedMaxHealth) > 1.0F) {
        return;
    }
    if (entry.logicActive) {
        TryTriggerLogicBurnVfx(entry.entity, false, kLogicFxBurnTierFull);
    }
    if (entry.fxActive) {
        TryTriggerEntityFxCondition(entry.entity, kFxConditionManOnFireStop);
    }
}

void StopBurnVfxForEntity(void* aiEntity) {
    if (aiEntity == nullptr || g_activeBurnVfxCount.load(std::memory_order_relaxed) == 0U) {
        return;
    }
    ActiveBurnVfx stopped{};
    bool found = false;
    {
        std::lock_guard lock(g_burnVfxMutex);
        for (auto it = g_activeBurnVfx.begin(); it != g_activeBurnVfx.end(); ++it) {
            if (it->entity == aiEntity) {
                stopped = *it;
                g_activeBurnVfx.erase(it);
                g_activeBurnVfxCount.store(g_activeBurnVfx.size(), std::memory_order_relaxed);
                found = true;
                break;
            }
        }
    }
    if (found) {
        StopBurnVfxEntryOnGameThread(stopped);
    }
}

void DrainExpiredBurnVfx() {
    if (g_activeBurnVfxCount.load(std::memory_order_relaxed) == 0U ||
        !g_storyModeActive.load(std::memory_order_relaxed)) {
        return;
    }
    const ULONGLONG now = GetTickCount64();
    std::vector<ActiveBurnVfx> expired;
    {
        std::lock_guard lock(g_burnVfxMutex);
        auto it = g_activeBurnVfx.begin();
        while (it != g_activeBurnVfx.end()) {
            if (now >= it->expiresAtMs) {
                expired.push_back(*it);
                it = g_activeBurnVfx.erase(it);
            } else {
                ++it;
            }
        }
        if (!expired.empty()) {
            g_activeBurnVfxCount.store(g_activeBurnVfx.size(), std::memory_order_relaxed);
        }
    }
    for (const ActiveBurnVfx& entry : expired) {
        StopBurnVfxEntryOnGameThread(entry);
    }
}

std::wstring TryReadDeclName(const void* decl) {
    if (decl == nullptr) {
        return {};
    }
    const void* namePointer = nullptr;
    if (!SafeRead(static_cast<const char*>(decl) + 0x08, &namePointer, sizeof(namePointer)) ||
        namePointer == nullptr) {
        return {};
    }
    char text[128]{};
    if (!SafeRead(namePointer, text, sizeof(text) - 1U)) {
        return {};
    }
    std::wstring name;
    for (const char c : text) {
        if (c == '\0') {
            break;
        }
        const auto raw = static_cast<unsigned char>(c);
        if (raw < 0x20U || raw > 0x7EU) {
            return {};
        }
        name.push_back(static_cast<wchar_t>(c));
    }
    return name;
}

bool Contains(const std::wstring& text, const wchar_t* needle) {
    return text.find(needle) != std::wstring::npos;
}

// Score freezes once the Hellwalker charge is held (latch on and threshold
// met): further kills do not accumulate until the bash spends the charge.
// If the player raises the target mid-charge past the current score, the
// freeze releases and accumulation resumes toward the new goal.
bool IsFrozenUnderMutex(int targetScore) {
    double points = 0.0;
    bool frozen = false;
    {
        std::lock_guard lock(g_scoreMutex);
        points = g_scorePoints;
        frozen = g_superchargedLatch && points >= static_cast<double>(targetScore);
    }
    if (frozen && !g_freezeLogged.exchange(true, std::memory_order_relaxed)) {
        wchar_t line[128]{};
        swprintf_s(line, L"[score] FROZEN at %g/%d — bash to spend the charge",
                   points, targetScore);
        LogLine(line);
    }
    return frozen;
}

bool IsShieldBashDecl(const std::wstring& declName) {
    if (declName.empty() || Contains(declName, L"ai/") ||
        Contains(declName, L"splash") || Contains(declName, L"execute")) {
        return false;
    }
    return Contains(declName, L"shield/bash") ||
           Contains(declName, L"shield/charge") ||
           Contains(declName, L"shield/juggernaut_charge") ||
           Contains(declName, L"player/shield_bash");
}

SpearAttackKind ClassifySpearAttack(const std::wstring& declName) {
    if (declName.empty() || Contains(declName, L"ai/") || !Contains(declName, L"spear/")) {
        return SpearAttackKind::None;
    }
    if (Contains(declName, L"spear_thrust") ||
        Contains(declName, L"stab_summon_radial")) {
        return SpearAttackKind::Stab;
    }
    if (Contains(declName, L"throw_charged") ||
        Contains(declName, L"spear_throw_splinter") ||
        Contains(declName, L"throw_headshot_radial") ||
        Contains(declName, L"throw_insta_kill") ||
        Contains(declName, L"spear_break_spectre_splash") ||
        Contains(declName, L"throw_wall_break_splash")) {
        return SpearAttackKind::Throw;
    }
    if (Contains(declName, L"spear_slam") ||
        Contains(declName, L"heaven_splitter_shock_splash")) {
        return SpearAttackKind::Slam;
    }
    return SpearAttackKind::None;
}

bool IsStabFollowupExplosionDecl(const std::wstring& declName) {
    return Contains(declName, L"spear_break_spectre_splash") ||
           Contains(declName, L"throw_charged_level_3_splash");
}

const wchar_t* SpearAttackName(SpearAttackKind kind) noexcept {
    switch (kind) {
        case SpearAttackKind::Stab: return L"stab";
        case SpearAttackKind::Throw: return L"throw";
        case SpearAttackKind::Slam: return L"slam";
        default: return L"none";
    }
}

// Returns vanilla base impact damage for Spear decls that deal substantial
// damage, or 0.0F for micro-falter splashes (which still ignite surviving
// targets without inflating their 1-100 dmg falter multiplier).
float BaseSpearDamageForDecl(const std::wstring& declName) {
    if (Contains(declName, L"throw_charged_level_1_splash") ||
        Contains(declName, L"throw_charged_level_2_splash") ||
        Contains(declName, L"throw_wall_break_splash") ||
        Contains(declName, L"spear_thrust_level_1_splash") ||
        Contains(declName, L"spear_thrust_hellsurge_counter_splash") ||
        Contains(declName, L"spear_thrust_armor_overheat_splash") ||
        Contains(declName, L"spear_thrust_hellsurge_counter_armor_overheat_splash") ||
        Contains(declName, L"throw_headshot_radial") ||
        Contains(declName, L"spear_throw_splinter_splash")) {
        return 0.0F;
    }
    if (Contains(declName, L"spear_thrust_hellsurge_counter")) {
        return 15000.0F;
    }
    if (Contains(declName, L"spear_break_spectre_splash")) {
        return 12000.0F;
    }
    if (Contains(declName, L"spear_thrust_level_3")) {
        return 11000.0F;
    }
    if (Contains(declName, L"spear_thrust_level_2")) {
        return 10000.0F;
    }
    if (Contains(declName, L"spear_thrust_level_1") ||
        Contains(declName, L"spear_thrust_vs_summons")) {
        return 9000.0F;
    }
    if (Contains(declName, L"throw_charged_level_3_splash") ||
        Contains(declName, L"spear_slam_mario_impact")) {
        return 5000.0F;
    }
    if (Contains(declName, L"throw_charged") ||
        Contains(declName, L"spear_throw_splinter")) {
        return 7000.0F;
    }
    if (Contains(declName, L"spear_slam_empowered")) {
        return 4000.0F;
    }
    if (Contains(declName, L"spear_slam") ||
        Contains(declName, L"stab_summon_radial") ||
        Contains(declName, L"heaven_splitter_shock_splash")) {
        return 3000.0F;
    }
    return 0.0F;
}

float BaseShieldDamageForDecl(const std::wstring& declName) {
    if (Contains(declName, L"charge_direct_from_above")) {
        return 3000.0F;
    }
    if (Contains(declName, L"charge_direct")) {
        return 1000.0F;
    }
    if (Contains(declName, L"juggernaut_charge") || Contains(declName, L"bash_sprint")) {
        return 800.0F;
    }
    if (Contains(declName, L"bash_direct") || Contains(declName, L"shield_bash")) {
        return 100.0F;
    }
    return 1000.0F;
}

void ApplyScoreGainLocked(double gained, int targetScore, double* outTotal, bool* outBecame) {
    bool became = false;
    {
        std::lock_guard lock(g_scoreMutex);
        g_scorePoints += gained;
        became = g_scorePoints >= static_cast<double>(targetScore);
        if (became && !g_superchargedLatch) {
            g_superchargedLatch = true;
        }
        *outTotal = g_scorePoints;
        *outBecame = became;
    }
    if (became && g_storyModeActive.load(std::memory_order_relaxed)) {
        BridgeValues v{};
        if (BridgeGetValues(&v) && IsSpearFeatureActive(v)) {
            SyncSpearReticleColor(true);
        }
    }
}

using AddScoreFn = std::uint64_t(__fastcall*)(void*, void*, float, bool, bool);

std::uint64_t SlotDetour_AddScore(void* manager, void* scoringItem, float multiplier,
                                  bool flag1, bool flag2) {
    static std::atomic<unsigned> anyCalls{0};
    const unsigned anyIndex = anyCalls.fetch_add(1, std::memory_order_relaxed);
    if (anyIndex < 30U) {
        const auto ret = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
        const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        const std::wstring name = TryReadDeclName(scoringItem);
        wchar_t line[288]{};
        swprintf_s(line, L"[score-raw] #%u callerRva=0x%llX item=%s",
                   anyIndex + 1U,
                   static_cast<unsigned long long>(base ? ret - base : 0),
                   name.empty() ? L"<unnamed>" : name.c_str());
        LogLine(line);
    }
    return reinterpret_cast<AddScoreFn>(g_trampolineAddScore)(manager, scoringItem,
                                                              multiplier, flag1, flag2);
}

// POD-only SEH helpers to read an entity's 3D world origin, resolve any
// idDeclDamage by decl name, and fire idMapInstanceLocal::RadiusDamage.
bool TryReadEntityOrigin(std::uintptr_t moduleBase, void* entity, float outOrigin[3]) {
    if (moduleBase == 0 || entity == nullptr || outOrigin == nullptr) {
        return false;
    }
    std::uintptr_t vtable = 0;
    if (!SafeRead(entity, &vtable, sizeof(vtable)) || !IsExeCodeAddress(moduleBase, vtable)) {
        return false;
    }
    std::uintptr_t getOriginAddr = 0;
    if (!SafeRead(reinterpret_cast<const void*>(vtable + kEntityGetOriginVtableOffset),
                  &getOriginAddr, sizeof(getOriginAddr)) ||
        !IsExeCodeAddress(moduleBase, getOriginAddr)) {
        return false;
    }
    using GetOriginFn = const float*(__fastcall*)(void* entity, float* outVec3);
    float tmp[3]{};
    __try {
        const float* ptr = reinterpret_cast<GetOriginFn>(getOriginAddr)(entity, tmp);
        if (ptr == nullptr ||
            !std::isfinite(ptr[0]) || !std::isfinite(ptr[1]) || !std::isfinite(ptr[2])) {
            return false;
        }
        outOrigin[0] = ptr[0];
        outOrigin[1] = ptr[1];
        outOrigin[2] = ptr[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* TryFindDeclDamageRaw(std::uintptr_t moduleBase, const char* declName) {
    if (moduleBase == 0 || declName == nullptr) {
        return nullptr;
    }
    using GetDeclListFn = void*(__fastcall*)();
    using FindDeclFn = void*(__fastcall*)(void* declList, const char* name, std::int32_t mode);
    __try {
        void* declList = reinterpret_cast<GetDeclListFn>(moduleBase + kGetDeclDamageListRva)();
        if (declList == nullptr) {
            return nullptr;
        }
        return reinterpret_cast<FindDeclFn>(moduleBase + kFindDeclRva)(declList, declName, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* FindVerifiedDeclDamage(std::uintptr_t moduleBase,
                             const char* declName,
                             const wchar_t* expectedSubstring) {
    void* decl = TryFindDeclDamageRaw(moduleBase, declName);
    if (decl == nullptr) {
        return nullptr;
    }
    const std::wstring resolvedName = TryReadDeclName(decl);
    if (!Contains(resolvedName, expectedSubstring)) {
        return nullptr;
    }
    return decl;
}

bool TryFireRadiusDamage(std::uintptr_t moduleBase,
                         void* mapInstance,
                         const float origin[3],
                         void* attacker,
                         void* damageDecl,
                         float damageScale) {
    if (moduleBase == 0 || mapInstance == nullptr || origin == nullptr ||
        attacker == nullptr || damageDecl == nullptr) {
        return false;
    }
    using RadiusDamageFn = int(__fastcall*)(
        void* mapInstance,
        const float* originVec3,
        void* inflictor,
        void* attacker,
        const void* damageParms,
        float damageScale,
        bool b1,
        void* p1,
        void* ignoreEntity,
        bool b2,
        bool b3,
        bool b4,
        bool b5);
    const void* damageParms = static_cast<const char*>(damageDecl) + kDeclDamageParmsOffset;
    __try {
        reinterpret_cast<RadiusDamageFn>(moduleBase + kRadiusDamageRva)(
            mapInstance, origin, attacker, attacker, damageParms, damageScale,
            true, nullptr, nullptr, false, false, true, false);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void TriggerStabShockAndSpectreBreak(void* targetEntity,
                                     void* mapInstance,
                                     void* attacker,
                                     const float origin[3]) {
    if (tl_inSyntheticRadiusDamage || mapInstance == nullptr || attacker == nullptr ||
        origin == nullptr || !IsLocalSlayer(attacker)) {
        return;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return;
    }

    struct ScopedSyntheticGuard {
        bool& flag;
        explicit ScopedSyntheticGuard(bool& f) noexcept : flag(f) { flag = true; }
        ~ScopedSyntheticGuard() { flag = false; }
    };
    ScopedSyntheticGuard guard(tl_inSyntheticRadiusDamage);

    void* shockDecl = FindVerifiedDeclDamage(
        moduleBase, "damage/spear/throw_charged_level_3_splash", L"throw_charged_level_3_splash");
    void* spectreDecl = FindVerifiedDeclDamage(
        moduleBase, "damage/spear/spear_break_spectre_splash", L"spear_break_spectre_splash");

    const bool shockOk = shockDecl != nullptr &&
                         TryFireRadiusDamage(moduleBase, mapInstance, origin, attacker, shockDecl, 1.0F);
    const bool spectreOk = spectreDecl != nullptr &&
                           TryFireRadiusDamage(moduleBase, mapInstance, origin, attacker, spectreDecl, 1.0F);

    wchar_t line[224]{};
    swprintf_s(line,
               L"[stab] SUPERCHARGED follow-up explosions: shock=%d (decl=0x%p) break_spectre=%d (decl=0x%p) target=0x%p pos=(%.1f,%.1f,%.1f)",
               shockOk ? 1 : 0, shockDecl,
               spectreOk ? 1 : 0, spectreDecl,
               targetEntity,
               static_cast<double>(origin[0]),
               static_cast<double>(origin[1]),
               static_cast<double>(origin[2]));
    LogLine(line);
}

// idAI::DeferredDamage(aiEntity*, damageInfo*) -> float dealt damage.
using DamageFn = float(__fastcall*)(void* entity, void* damageInfo);

float __fastcall SlotDetour_DeferredDamage(void* entity, void* damageInfo) {
    if (!g_storyModeActive.load(std::memory_order_relaxed)) {
        return reinterpret_cast<DamageFn>(g_trampolineDamage)(entity, damageInfo);
    }
    DrainExpiredBurnVfx();

    // Damage packet layout (Update 5): idDeclDamage* at +0x350 (damageParms + 0x2F0),
    // damage amount float at +0x358.
    void* damageDecl = nullptr;
    float dmg = 0.0F;
    if (damageInfo != nullptr) {
        SafeRead(static_cast<const char*>(damageInfo) + kDamagePacketDeclOffset,
                 &damageDecl, sizeof(damageDecl));
        SafeRead(static_cast<const char*>(damageInfo) + 0x358, &dmg, sizeof(dmg));
    }
    const std::wstring rawName = damageDecl != nullptr ? TryReadDeclName(damageDecl)
                                                       : std::wstring{};

    float preHealth = 0.0F;
    float maxHealth = 0.0F;
    if (entity != nullptr) {
        SafeRead(static_cast<const char*>(entity) + BurnEngine::kHealthFieldOffset,
                 &preHealth, sizeof(preHealth));
        SafeRead(static_cast<const char*>(entity) + BurnEngine::kMaxHealthFieldOffset,
                 &maxHealth, sizeof(maxHealth));
    }

    static std::atomic<unsigned> anyDamage{0};
    const unsigned anyIdx = anyDamage.fetch_add(1, std::memory_order_relaxed);
    if (anyIdx < 48U) {
        wchar_t line[320]{};
        swprintf_s(line, L"[dmg-raw] #%u dmg=%.1f hp=%.0f/%.0f decl=%s",
                   anyIdx + 1U,
                   static_cast<double>(dmg),
                   static_cast<double>(preHealth),
                   static_cast<double>(maxHealth),
                   rawName.empty() ? L"<none>" : rawName.c_str());
        LogLine(line);
    }

    bool burnAfterImpact = false;
    double burnTickDamagePct = BurnEngine::kTickDamagePct;
    bool superchargedApplied = false;
    bool triggerStabFollowupExplosions = false;
    void* stabMapInstance = nullptr;
    void* stabAttacker = nullptr;
    float stabOrigin[3]{};
    bool hasStabOrigin = false;
    const wchar_t* superchargeTag = L"dash";
    int configuredDamage = 0;
    float targetDamage = 0.0F;
    float refMaxHealth = 0.0F;
    float baseDmgApplied = 0.0F;
    float targetScaleApplied = 0.0F;
    const SpearAttackKind spearKind = ClassifySpearAttack(rawName);
    if (damageInfo != nullptr && IsShieldBashDecl(rawName)) {
        const unsigned n = g_loggedDamages.fetch_add(1, std::memory_order_relaxed);
        if (n < 60U) {
            wchar_t line[192]{};
            swprintf_s(line, L"[dash] shield damage event %u decl=%s dmg=%.1f",
                       n + 1U, rawName.c_str(), static_cast<double>(dmg));
            LogLine(line);
        }

        bool claimedSupercharge = false;
        double prevScore = 0.0;
        BridgeValues v{};
        if (g_gameplayStage.load(std::memory_order_relaxed) >= 1 && BridgeGetValues(&v)) {
            std::lock_guard lock(g_scoreMutex);
            if (v.enabled && g_superchargedLatch &&
                g_scorePoints >= static_cast<double>(v.targetScore)) {
                prevScore = g_scorePoints;
                configuredDamage = v.poweredDashDamage;
                g_scorePoints = 0.0;
                g_superchargedLatch = false;
                g_spearBurstKind = SpearAttackKind::None;
                g_spearBurstExpiresMs = 0ULL;
                g_spearBurstIncludesStabFollowups = false;
                g_spearBurstBoostedEntities.clear();
                claimedSupercharge = true;
            }
        }
        if (claimedSupercharge) {
            const std::uint64_t monsterType = ReadAiMonsterType(entity);
            const DemonCategory category = ClassifyMonsterType(monsterType);
            refMaxHealth = maxHealth > 1.0F ? maxHealth : preHealth;
            targetDamage = SurvivalShieldCore::SuperchargedBashDamageFor(
                configuredDamage, refMaxHealth, category);
            baseDmgApplied = BaseShieldDamageForDecl(rawName);
            const float incomingScale = dmg > 0.01F ? dmg : 1.0F;
            const float bonusScale = targetDamage / baseDmgApplied;
            const float desiredScale = incomingScale > 1.01F
                ? (incomingScale + bonusScale)
                : std::max(incomingScale, bonusScale);
            targetScaleApplied = std::clamp(desiredScale, incomingScale,
                                            std::max(incomingScale, 500.0F));
            SIZE_T written = 0;
            if (WriteProcessMemory(GetCurrentProcess(),
                                   static_cast<char*>(damageInfo) + 0x358,
                                   &targetScaleApplied, sizeof(targetScaleApplied), &written) != FALSE &&
                written == sizeof(targetScaleApplied)) {
                g_freezeLogged.store(false, std::memory_order_relaxed);
                SyncSpearReticleColor(false);
                burnAfterImpact = true;
                burnTickDamagePct = BurnEngine::kTickDamagePct;
                superchargedApplied = true;
                superchargeTag = L"dash";
            } else {
                std::lock_guard lock(g_scoreMutex);
                g_scorePoints = prevScore;
                g_superchargedLatch = true;
            }
        }
    } else if (damageInfo != nullptr && spearKind != SpearAttackKind::None) {
        const unsigned n = g_loggedSpearHits.fetch_add(1, std::memory_order_relaxed);
        if (n < 60U) {
            wchar_t line[224]{};
            swprintf_s(line, L"[spear] %s damage event %u decl=%s dmg=%.1f",
                       SpearAttackName(spearKind), n + 1U, rawName.c_str(),
                       static_cast<double>(dmg));
            LogLine(line);
        }

        bool spearSuperActive = false;
        bool spearClaimedSupercharge = false;
        bool shouldBoostDamage = false;
        int burstFirePct = 0;
        BridgeValues v{};
        if (g_gameplayStage.load(std::memory_order_relaxed) >= 1 && BridgeGetValues(&v) &&
            IsSpearFeatureActive(v)) {
            const ULONGLONG now = GetTickCount64();
            baseDmgApplied = BaseSpearDamageForDecl(rawName);
            bool isSyntheticStabFollowup = false;
            std::lock_guard lock(g_scoreMutex);
            if (!tl_inSyntheticRadiusDamage &&
                g_superchargedLatch && g_scorePoints >= static_cast<double>(v.targetScore)) {
                g_scorePoints = 0.0;
                g_superchargedLatch = false;
                g_spearBurstKind = spearKind;
                g_spearBurstExpiresMs = now + kSpearBurstWindowMs;
                g_spearBurstConfiguredDamage = v.poweredDashDamage;
                g_spearBurstFirePct = v.spearFirePct;
                g_spearBurstIncludesStabFollowups = (spearKind == SpearAttackKind::Stab);
                g_spearBurstBoostedEntities.clear();
                g_freezeLogged.store(false, std::memory_order_relaxed);
                spearSuperActive = true;
                spearClaimedSupercharge = true;
                if (spearKind == SpearAttackKind::Stab) {
                    triggerStabFollowupExplosions = true;
                }
            } else if (now <= g_spearBurstExpiresMs && g_spearBurstKind == spearKind) {
                spearSuperActive = true;
            } else if (now <= g_spearBurstExpiresMs &&
                       g_spearBurstKind == SpearAttackKind::Stab &&
                       g_spearBurstIncludesStabFollowups &&
                       IsStabFollowupExplosionDecl(rawName)) {
                spearSuperActive = true;
                isSyntheticStabFollowup = true;
            }
            if (spearSuperActive) {
                configuredDamage = g_spearBurstConfiguredDamage;
                burstFirePct = g_spearBurstFirePct;
                // Keep Stab's synthetic Shock + break_spectre follow-up explosions
                // at their native damage (5000 + 8000-12000 + Shock +20%) while still
                // igniting every surviving demon in the blast with Hellwalker fire.
                if (!isSyntheticStabFollowup && baseDmgApplied >= 500.0F && entity != nullptr &&
                    g_spearBurstBoostedEntities.insert(entity).second) {
                    shouldBoostDamage = true;
                }
            }
        }
        if (spearClaimedSupercharge) {
            SyncSpearReticleColor(false);
        }
        if (triggerStabFollowupExplosions && entity != nullptr) {
            const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
            hasStabOrigin = TryReadEntityOrigin(moduleBase, entity, stabOrigin);
            const void* worldSlot = nullptr;
            if (SafeRead(static_cast<const char*>(entity) + 0xA8, &worldSlot, sizeof(worldSlot)) &&
                worldSlot != nullptr) {
                SafeRead(worldSlot, &stabMapInstance, sizeof(stabMapInstance));
            }
            if (stabMapInstance == nullptr && moduleBase != 0) {
                SafeRead(reinterpret_cast<const void*>(moduleBase + kMapInstancePtrRva),
                         &stabMapInstance, sizeof(stabMapInstance));
            }
        }
        if (spearSuperActive) {
            if (shouldBoostDamage) {
                const std::uint64_t monsterType = ReadAiMonsterType(entity);
                const DemonCategory category = ClassifyMonsterType(monsterType);
                refMaxHealth = maxHealth > 1.0F ? maxHealth : preHealth;
                targetDamage = SurvivalShieldCore::SuperchargedBashDamageFor(
                    configuredDamage, refMaxHealth, category);
                const float incomingScale = dmg > 0.01F ? dmg : 1.0F;
                const float bonusScale = targetDamage / baseDmgApplied;
                const float desiredScale = incomingScale + bonusScale;
                targetScaleApplied = std::clamp(desiredScale, incomingScale,
                                                std::max(incomingScale, 250.0F));
                SIZE_T written = 0;
                if (WriteProcessMemory(GetCurrentProcess(),
                                       static_cast<char*>(damageInfo) + 0x358,
                                       &targetScaleApplied, sizeof(targetScaleApplied), &written) != FALSE &&
                    written == sizeof(targetScaleApplied)) {
                    superchargedApplied = true;
                    superchargeTag = SpearAttackName(spearKind);
                }
            }
            const double spearTickPct = SurvivalShieldCore::SpearFireTickPctFor(burstFirePct);
            if (spearTickPct > 0.0) {
                burnAfterImpact = true;
                burnTickDamagePct = spearTickPct;
            }
        }
    }

    const float dealt = reinterpret_cast<DamageFn>(g_trampolineDamage)(entity, damageInfo);
    // If a 0-damage contact bump (e.g. spear_slam_mario_impact) consumed the
    // per-entity damage boost slot without dealing damage, release the slot so
    // the real radial splash arriving moments later still applies the boost.
    if (superchargedApplied && dealt <= 1.0F && entity != nullptr &&
        spearKind != SpearAttackKind::None) {
        std::lock_guard lock(g_scoreMutex);
        g_spearBurstBoostedEntities.erase(entity);
    }
    if (superchargedApplied) {
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[%s] SUPERCHARGED hit: entity=0x%p scale %.2f -> %.2f (cfg=%d, hp=%.0f, target=%.0f, base=%.0f, dealt=%.0f, %s)",
                   superchargeTag, entity, static_cast<double>(dmg),
                   static_cast<double>(targetScaleApplied),
                   configuredDamage, static_cast<double>(refMaxHealth),
                   static_cast<double>(targetDamage), static_cast<double>(baseDmgApplied),
                   static_cast<double>(dealt), rawName.c_str());
        LogLine(line);
    }
    if (burnAfterImpact && entity != nullptr) {
        float postHealth = 0.0F;
        if (!SafeRead(static_cast<const char*>(entity) + BurnEngine::kHealthFieldOffset,
                      &postHealth, sizeof(postHealth))) {
            LogLine(L"[burn] target health unreadable; no burn.");
        } else if (postHealth > 1.0F) {
            const float refMax = maxHealth > 1.0F ? maxHealth
                                                  : (preHealth > 1.0F ? preHealth : postHealth);
            g_burn.StartOrRefresh(entity, refMax, burnTickDamagePct);
            const wchar_t* vfxTag = StartOrRefreshBurnVfx(entity, refMax);
            wchar_t line[192]{};
            swprintf_s(line, L"[burn] applied: entity=0x%p hp=%.0f/%.0f (%.2f%%x8 ticks, vfx=%s)",
                       entity, static_cast<double>(postHealth), static_cast<double>(refMax),
                       burnTickDamagePct * 100.0, vfxTag);
            LogLine(line);
        } else {
            LogLine(L"[burn] target died to the impact; no burn.");
        }
    }
    if (triggerStabFollowupExplosions && hasStabOrigin) {
        // Read attacker/inflictor AFTER g_trampolineDamage so lazy
        // idManagedClassPtr fields at +0x40/+0x20 are already resolved.
        if (damageInfo != nullptr) {
            SafeRead(static_cast<const char*>(damageInfo) + kDamageInfoAttackerPtrOffset,
                     &stabAttacker, sizeof(stabAttacker));
            if (stabAttacker == nullptr || !IsLocalSlayer(stabAttacker)) {
                void* inflictorPtr = nullptr;
                if (SafeRead(static_cast<const char*>(damageInfo) + kDamageInfoInflictorPtrOffset,
                             &inflictorPtr, sizeof(inflictorPtr)) &&
                    inflictorPtr != nullptr && IsLocalSlayer(inflictorPtr)) {
                    stabAttacker = inflictorPtr;
                }
            }
        }
        if (stabAttacker == nullptr || !IsLocalSlayer(stabAttacker)) {
            stabAttacker = g_cachedLocalSlayer.load(std::memory_order_relaxed);
        }
        TriggerStabShockAndSpectreBreak(entity, stabMapInstance, stabAttacker, stabOrigin);
    }
    return dealt;
}

void TryCreditParry(std::uint64_t sourceEvent) {
    if (!g_storyModeActive.load(std::memory_order_relaxed) || sourceEvent == 0) {
        return;
    }
    BridgeValues v{};
    if (!BridgeGetValues(&v) || !v.enabled || v.parryPct <= 0) {
        return;
    }
    g_hudKillSeq.fetch_add(1, std::memory_order_relaxed);
    if (IsFrozenUnderMutex(v.targetScore)) {
        return;
    }
    const double gained =
        static_cast<double>(v.targetScore) * static_cast<double>(v.parryPct) / 100.0;
    if (gained <= 0.0) {
        return;
    }
    double totalNow = 0.0;
    bool became = false;
    ApplyScoreGainLocked(gained, v.targetScore, &totalNow, &became);
    static std::atomic<unsigned> parryLogged{0};
    const unsigned n = parryLogged.fetch_add(1, std::memory_order_relaxed);
    if (n < 60U || became) {
        wchar_t line[192]{};
        swprintf_s(line, L"[parry] +%.0f points (%d%% of %d, ev=0x%llX) total=%.0f/%d%s",
                   gained, v.parryPct, v.targetScore,
                   static_cast<unsigned long long>(sourceEvent),
                   totalNow, v.targetScore, became ? L" SUPERCHARGED" : L"");
        LogLine(line);
    }
}

// idPlayerMechanicShieldParry::ExecuteParry (0x01AD76C0):
// returns > 0.0f on successful parry, 0.0f on miss/early-exit.
using ShieldParryFn = float(__fastcall*)(void* mechanic, void* attacker, void* inflictor,
                                         void* damageDecl, void* parryInfo, bool flag6);
std::atomic<long long> g_lastParryCreditMs{-100000};

float __fastcall SlotDetour_ShieldParry(void* mechanic, void* attacker, void* inflictor,
                                        void* damageDecl, void* parryInfo, bool flag6) {
    const float result = reinterpret_cast<ShieldParryFn>(g_trampolineParry)(
        mechanic, attacker, inflictor, damageDecl, parryInfo, flag6);
    if (g_storyModeActive.load(std::memory_order_relaxed)) {
        DrainExpiredBurnVfx();
        const unsigned idx = g_rawParry.fetch_add(1, std::memory_order_relaxed);
        if (idx < 32U) {
            wchar_t line[160]{};
            swprintf_s(line, L"[parry-raw] #%u ret=%.3f attacker=0x%p",
                       idx + 1U, static_cast<double>(result), attacker);
            LogLine(line);
        }
        if (result > 0.0F) {
            const ULONGLONG now = GetTickCount64();
            long long prev = g_lastParryCreditMs.load(std::memory_order_relaxed);
            if (now - prev >= 350ULL &&
                g_lastParryCreditMs.compare_exchange_strong(
                    prev, static_cast<long long>(now), std::memory_order_relaxed)) {
                TryCreditParry(1);
            }
        }
    }
    return result;
}

bool RecentKillDedup(const void* aiEntity) {
    constexpr std::size_t kDedupSlots = 256U;
    constexpr ULONGLONG kDedupWindowMs = 120000ULL;
    struct RecentKill {
        const void* entity;
        ULONGLONG tickMs;
    };
    static std::mutex dedupMutex;
    static RecentKill recent[kDedupSlots] = {};
    static std::size_t writePos = 0;

    const ULONGLONG now = GetTickCount64();
    std::lock_guard lock(dedupMutex);
    for (const RecentKill& entry : recent) {
        if (entry.entity == aiEntity && now - entry.tickMs < kDedupWindowMs) {
            return true;
        }
    }
    recent[writePos] = RecentKill{aiEntity, now};
    writePos = (writePos + 1U) % kDedupSlots;
    return false;
}

void CreditDemonKill(double basePoints, int pct, const wchar_t* category) {
    BridgeValues v{};
    if (!BridgeGetValues(&v) || (!v.enabled && !IsSpearFeatureActive(v))) {
        return;
    }
    g_hudKillSeq.fetch_add(1, std::memory_order_relaxed);
    if (IsFrozenUnderMutex(v.targetScore)) {
        return;
    }
    const double gained = basePoints * static_cast<double>(pct) / 100.0;
    double totalNow = 0.0;
    bool became = false;
    ApplyScoreGainLocked(gained, v.targetScore, &totalNow, &became);
    const unsigned n = g_loggedKills.fetch_add(1, std::memory_order_relaxed);
    if (n < 200U || became) {
        wchar_t line[192]{};
        swprintf_s(line, L"[score] +%.0f (%s %d%%) total=%.0f/%d%s",
                   gained, category, pct, totalNow, v.targetScore,
                   became ? L" SUPERCHARGED" : L"");
        LogLine(line);
    }
}

// idAI::ProcessDeferredDamageRecord(aiEntity*, damageRecord*) @ 0x00EEFC10 (sole caller 0x00F7DC48).
using AiKilledFn = void(__fastcall*)(void* aiEntity, void* deathInfo);

void __fastcall SlotDetour_AIKilled(void* aiEntity, void* deathInfo) {
    void* attackerPtr = nullptr;
    if (deathInfo != nullptr) {
        SafeRead(static_cast<const char*>(deathInfo) + kDeathInfoAttackerPtrOffset,
                 &attackerPtr, sizeof(attackerPtr));
    }
    const std::uint64_t monsterType = ReadAiMonsterType(aiEntity);

    reinterpret_cast<AiKilledFn>(g_trampolineKilled)(aiEntity, deathInfo);

    if (!g_storyModeActive.load(std::memory_order_relaxed) || aiEntity == nullptr) {
        return;
    }
    DrainExpiredBurnVfx();

    float postHealth = -1.0F;
    if (!IsAiDead(aiEntity, &postHealth)) {
        return;
    }
    StopBurnVfxForEntity(aiEntity);

    if (attackerPtr == nullptr && deathInfo != nullptr) {
        SafeRead(static_cast<const char*>(deathInfo) + kDeathInfoAttackerPtrOffset,
                 &attackerPtr, sizeof(attackerPtr));
    }

    const bool bySlayer = IsLocalSlayer(attackerPtr);
    const bool duplicate = RecentKillDedup(aiEntity);

    const wchar_t* category = nullptr;
    double basePoints = 0.0;
    BridgeValues v{};
    BridgeGetValues(&v);
    int pct = 100;
    switch (ClassifyMonsterType(monsterType)) {
        case DemonCategory::Superheavy:
            category = L"superheavy";
            basePoints = kBaseSuperheavy;
            pct = v.pctSuperheavy;
            break;
        case DemonCategory::Heavy:
            category = L"heavy";
            basePoints = kBaseHeavy;
            pct = v.pctHeavy;
            break;
        case DemonCategory::Fodder:
            category = L"fodder";
            basePoints = kBaseFodder;
            pct = v.pctFodder;
            break;
        case DemonCategory::Other:
        default:
            break;
    }

    const unsigned idx = g_rawAiKill.fetch_add(1, std::memory_order_relaxed);
    if (idx < 64U) {
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[ai-kill] #%u bySlayer=%d dup=%d hp=%.0f mt=0x%llX tier=%s victim=0x%p attacker=0x%p",
                   idx + 1U, bySlayer ? 1 : 0, duplicate ? 1 : 0,
                   static_cast<double>(postHealth),
                   static_cast<unsigned long long>(monsterType),
                   category != nullptr ? category : L"none",
                   aiEntity, attackerPtr);
        LogLine(line);
    }

    if (bySlayer && category != nullptr && !duplicate) {
        CreditDemonKill(basePoints, pct, category);
    }
}

// BroadcastNow(manager*, u64 systemId, u64 eventId, void* payload) — lightweight
// observer only (no kill/parry scoring on HUD events).
using HudFn = void(__fastcall*)(void*, std::uint64_t, std::uint64_t, void*);

void __fastcall SlotDetour_BroadcastNow(void* manager, std::uint64_t systemId,
                                        std::uint64_t eventId, void* payload) {
    if (g_storyModeActive.load(std::memory_order_relaxed)) {
        DrainExpiredBurnVfx();
        static std::mutex seenMutex;
        static std::unordered_set<std::uint64_t> seenIds;
        bool first = false;
        {
            std::lock_guard lock(seenMutex);
            if (seenIds.size() < 64U) {
                first = seenIds.insert(eventId).second;
            }
        }
        if (first) {
            unsigned payload0 = 0;
            if (payload != nullptr) {
                SafeRead(payload, &payload0, sizeof(payload0));
            }
            wchar_t line[160]{};
            swprintf_s(line, L"[hud-id] id=0x%llX sys=%llu payload0=%u",
                       static_cast<unsigned long long>(eventId),
                       static_cast<unsigned long long>(systemId), payload0);
            LogLine(line);
        }
    }
    reinterpret_cast<HudFn>(g_trampolineHud)(manager, systemId, eventId, payload);
}

// idEntity::Damage (0x0142DEC0, Update 5): 7-arg float-returning damage
// pipeline entry point. Observing in Story Mode logs every damage decl & amount
// cleanly without corrupting stack args 5-7 or the XMM0 float return value.
using PacketCtorFn = float(__fastcall*)(void* victim, void* inflictor,
                                        void* attacker, void* damageParms,
                                        float damageAmount, void* dirVec3,
                                        void* hitInfo);

float __fastcall SlotDetour_DamagePacketCtor(void* victim, void* inflictor,
                                             void* attacker, void* damageParms,
                                             float damageAmount, void* dirVec3,
                                             void* hitInfo) {
    if (g_storyModeActive.load(std::memory_order_relaxed)) {
        DrainExpiredBurnVfx();
        static std::atomic<unsigned> packets{0};
        const unsigned idx = packets.fetch_add(1, std::memory_order_relaxed);
        if (idx < 64U) {
            void* decl = nullptr;
            if (damageParms != nullptr) {
                SafeRead(static_cast<const char*>(damageParms) + kDamageParmsDeclOffset,
                         &decl, sizeof(decl));
            }
            const std::wstring name = decl != nullptr ? TryReadDeclName(decl) : std::wstring{};
            wchar_t line[320]{};
            swprintf_s(line,
                       L"[pkt] #%u dmg=%.1f decl=%s victim=0x%p inflictor=0x%p attacker=0x%p",
                       idx + 1U,
                       static_cast<double>(damageAmount),
                       name.empty() ? L"<none>" : name.c_str(),
                       victim, inflictor, attacker);
            LogLine(line);
        }
    }
    return reinterpret_cast<PacketCtorFn>(g_trampolinePacket)(
        victim, inflictor, attacker, damageParms, damageAmount, dirVec3, hitInfo);
}

// POD-only SEH helpers for Spear Empowerment Meter (idAmpedMeter @ idPlayer + 0x17D20).
void* TryResolveMeterOwner(std::uintptr_t moduleBase, void* meter) {
    if (moduleBase == 0 || meter == nullptr) {
        return nullptr;
    }
    using ResolveManagedPtrFn = void*(__fastcall*)(void* managedPtr);
    __try {
        return reinterpret_cast<ResolveManagedPtrFn>(moduleBase + kManagedPtrResolveRva)(
            static_cast<char*>(meter) + kMeterOwnerManagedPtrOffset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

float TryReadSpearOnePipCharge(std::uintptr_t moduleBase, void* meter) {
    if (moduleBase == 0 || meter == nullptr) {
        return 1.0F;
    }
    using GetMaxPipsFn = int(__fastcall*)(void* meter);
    using GetMaxChargeFn = float(__fastcall*)(void* meter);
    __try {
        const int maxPips = reinterpret_cast<GetMaxPipsFn>(
            moduleBase + kMeterGetMaxPipsRva)(meter);
        const float maxCharge = reinterpret_cast<GetMaxChargeFn>(
            moduleBase + kAmpedMeterGetMaxChargeRva)(meter);
        if (maxPips > 0 && std::isfinite(maxCharge) && maxCharge > 0.01F) {
            return maxCharge / static_cast<float>(maxPips);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return 1.0F;
}

const wchar_t* ClassifySpearChargeSource(std::uintptr_t callerRva,
                                         bool* outIsParry,
                                         bool* outIsDodge) noexcept {
    *outIsParry = false;
    *outIsDodge = false;
    if (callerRva >= 0x01FB7290ULL && callerRva < 0x01FB7600ULL) {
        *outIsDodge = true;
        return L"perfect-dodge";
    }
    if (callerRva >= 0x01FB7740ULL && callerRva < 0x01FB7C00ULL) {
        *outIsParry = true;
        return L"slash-parry";
    }
    if (callerRva >= 0x01AD76C0ULL && callerRva < 0x01AD9CA0ULL) {
        *outIsParry = true;
        return L"shield-parry";
    }
    if (callerRva >= 0x01FB9D30ULL && callerRva < 0x01FBA400ULL) {
        *outIsDodge = true;
        return L"hitscan-dodge";
    }
    if (callerRva >= 0x019CFDE0ULL && callerRva < 0x019CFF35ULL) {
        return L"slash-exec";
    }
    if (callerRva >= 0x019CE6C0ULL && callerRva < 0x019CEA00ULL) {
        return L"execute";
    }
    if (callerRva >= 0x0207D160ULL && callerRva < 0x0207D400ULL) {
        return L"prowess-gem";
    }
    return L"spear-meter";
}

// idPlayerMeter::AddCharge(void* meter, float amount, bool force) @ 0x019D47F0.
// Captures every positive charge gain to the local Slayer's Chain Spear
// Empowerment Meter (idAmpedMeter at idPlayer + 0x17D20) — Perfect Dodge,
// Slash/Sweep Parry, Hitscan Deflection, Blood Tax Executions, Flurry/Reaper,
// and Prowess Weapon Gem — even when the Spear's own 2/3 reticle bars are full.
using MeterAddChargeFn = bool(__fastcall*)(void* meter, float amount, bool force);

bool __fastcall SlotDetour_MeterAddCharge(void* meter, float amount, bool force) {
    const auto retAddr = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const bool applied = reinterpret_cast<MeterAddChargeFn>(g_trampolineMeterAdd)(
        meter, amount, force);
    if (!applied || !g_storyModeActive.load(std::memory_order_relaxed) ||
        meter == nullptr || !std::isfinite(amount) || amount <= 0.001F) {
        return applied;
    }

    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return applied;
    }

    std::uintptr_t vtable = 0;
    if (!SafeRead(meter, &vtable, sizeof(vtable)) ||
        vtable != moduleBase + kAmpedMeterVtableRva) {
        return applied;
    }

    // Ignore non-combat item grant initialization (idUseableItemComponent::GiveItem).
    const std::uintptr_t callerRva = retAddr >= moduleBase ? (retAddr - moduleBase) : 0ULL;
    if (callerRva >= 0x014E1E80ULL && callerRva < 0x014E3E00ULL) {
        return applied;
    }

    // Confirm this idAmpedMeter is specifically [localPlayer + 0x17D20] (Spear),
    // never [localPlayer + 0x17688] or another entity's meter.
    void* owner = TryResolveMeterOwner(moduleBase, meter);
    if (owner == nullptr ||
        static_cast<const char*>(meter) !=
            static_cast<const char*>(owner) + kPlayerSpearMeterOffset ||
        !IsLocalSlayer(owner)) {
        return applied;
    }
    g_cachedLocalSlayer.store(owner, std::memory_order_relaxed);

    BridgeValues v{};
    if (!BridgeGetValues(&v) || !IsSpearFeatureActive(v)) {
        return applied;
    }

    bool isParry = false;
    bool isDodge = false;
    const wchar_t* sourceLabel = ClassifySpearChargeSource(callerRva, &isParry, &isDodge);
    const ULONGLONG now = GetTickCount64();
    if (isParry) {
        long long prev = g_lastParryCreditMs.load(std::memory_order_relaxed);
        if (now - prev < 350ULL ||
            !g_lastParryCreditMs.compare_exchange_strong(
                prev, static_cast<long long>(now), std::memory_order_relaxed)) {
            return applied;
        }
    } else if (isDodge) {
        long long prev = g_lastSpearDodgeCreditMs.load(std::memory_order_relaxed);
        if (now - prev < 200ULL ||
            !g_lastSpearDodgeCreditMs.compare_exchange_strong(
                prev, static_cast<long long>(now), std::memory_order_relaxed)) {
            return applied;
        }
    }

    const float onePip = TryReadSpearOnePipCharge(moduleBase, meter);
    float pipFraction = std::clamp(amount / onePip, 0.0F, 1.5F);
    if (isParry || isDodge) {
        pipFraction = std::max(pipFraction, 1.0F);
    }
    if (pipFraction <= 0.001F) {
        return applied;
    }

    int effectivePct = 0;
    if (isParry) {
        effectivePct = v.spearParryPct;
    } else if (isDodge) {
        effectivePct = v.spearDodgePct;
    } else {
        effectivePct = std::max(v.spearParryPct, v.spearDodgePct);
    }
    if (effectivePct <= 0) {
        return applied;
    }

    if (pipFraction >= 0.25F) {
        g_hudKillSeq.fetch_add(1, std::memory_order_relaxed);
    }
    if (IsFrozenUnderMutex(v.targetScore)) {
        return applied;
    }

    const double gained = static_cast<double>(v.targetScore) *
                          (static_cast<double>(effectivePct) / 100.0) *
                          static_cast<double>(pipFraction);
    if (gained <= 0.0) {
        return applied;
    }

    double totalNow = 0.0;
    bool became = false;
    ApplyScoreGainLocked(gained, v.targetScore, &totalNow, &became);
    if (became && pipFraction < 0.25F) {
        g_hudKillSeq.fetch_add(1, std::memory_order_relaxed);
    }

    const unsigned n = g_loggedSpearCharges.fetch_add(1, std::memory_order_relaxed);
    if (n < 60U || became) {
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[spear-charge] +%.1f (%s %d%% of %d, pips=%.2f, amt=%.2f/%.2f, caller=0x%llX) total=%.0f/%d%s",
                   gained, sourceLabel, effectivePct, v.targetScore,
                   static_cast<double>(pipFraction),
                   static_cast<double>(amount), static_cast<double>(onePip),
                   static_cast<unsigned long long>(callerRva),
                   totalNow, v.targetScore, became ? L" SUPERCHARGED" : L"");
        LogLine(line);
    }
    return applied;
}

bool WriteSlot(std::uintptr_t address, std::uintptr_t value) noexcept {
    DWORD oldProtect = 0;
    if (VirtualProtect(reinterpret_cast<void*>(address), 8, PAGE_READWRITE, &oldProtect) == FALSE) {
        return false;
    }
    *reinterpret_cast<std::uintptr_t*>(address) = value;
    DWORD temp = 0;
    VirtualProtect(reinterpret_cast<void*>(address), 8, oldProtect, &temp);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(address), 8);
    return true;
}

// The disk thunks read these slots on every call. Live sessions showed the
// entries being called while the detours stayed silent (the self-test at
// init worked, then nothing): something clears the slots after startup. The
// publisher thread re-asserts them every tick so the chain survives, and
// logs once the first time a slot is found different from what we wrote.
constexpr std::size_t kReassertSlotCount = 7;
std::uintptr_t g_slotAddrs[kReassertSlotCount] = {};
std::uintptr_t g_slotValues[kReassertSlotCount] = {};
std::atomic<bool> g_slotReassertLogged{false};

void ReassertSlots() noexcept {
    for (std::size_t i = 0; i < kReassertSlotCount; ++i) {
        if (g_slotAddrs[i] == 0) {
            continue;
        }
        std::uintptr_t current = 0;
        if (!SafeRead(reinterpret_cast<void*>(g_slotAddrs[i]), &current, sizeof(current))) {
            continue;
        }
        if (current != g_slotValues[i]) {
            if (!g_slotReassertLogged.exchange(true, std::memory_order_relaxed)) {
                wchar_t line[192]{};
                swprintf_s(line,
                           L"[gameplay] slot %llu was 0x%llX (expected 0x%llX); "
                           L"re-asserting every publish tick.",
                           static_cast<unsigned long long>(i),
                           static_cast<unsigned long long>(current),
                           static_cast<unsigned long long>(g_slotValues[i]));
                LogLine(line);
            }
            WriteSlot(g_slotAddrs[i], g_slotValues[i]);
        }
    }
}

int ReadGameplayStageFromDisk() noexcept {
    wchar_t path[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return 1;
    }
    std::wstring file(path, n);
    file += L"\\DOOMTheDarkAges\\SurvivalShield\\gameplaystage.txt";
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }
    char text[8]{};
    DWORD read = 0;
    ReadFile(h, text, sizeof(text) - 1U, &read, nullptr);
    CloseHandle(h);
    return std::clamp(atoi(text), 0, 1);
}

// Publisher half of the HUD bridge: mirrors the score snapshot into the
// named shared section the loader overlay polls. Also ticks the burn engine
// at 10 Hz (its own ticks are 500 ms apart, so this is comfortably exact).
DWORD WINAPI RuntimePublisherThread(LPVOID) noexcept {
    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                        0, sizeof(HudSharedState), kHudSharedName);
    if (mapping == nullptr) {
        LogLine(L"[hud-pub] shared section unavailable; overlay stays dark.");
    }
    auto* shared = mapping != nullptr
        ? static_cast<HudSharedState*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0,
                                                     sizeof(HudSharedState)))
        : nullptr;
    if (shared != nullptr) {
        shared->magic = kHudSharedMagic;
        shared->version = kHudSharedVersion;
    } else {
        LogLine(L"[hud-pub] map view failed; overlay stays dark.");
    }

    bool burnAnnounced = false;
    for (;;) {
        Sleep(150);
        ReassertSlots();
        ReassertUiSlots();
        const bool storyActive = RefreshGameModeState();
        RefreshDlc1OwnershipState(g_lastLoggedGameType.load(std::memory_order_relaxed));
        if (storyActive) {
            g_burn.Tick();
            const int ticksNow = static_cast<int>(g_burn.ActiveCount());
            if (ticksNow > 0 && !burnAnnounced) {
                burnAnnounced = true;
                wchar_t line[96]{};
                swprintf_s(line, L"[burn] active targets: %d", ticksNow);
                LogLine(line);
            } else if (ticksNow == 0) {
                burnAnnounced = false;
            }
        } else {
            burnAnnounced = false;
        }

        if (shared == nullptr) {
            continue;
        }
        BridgeValues v{};
        double points = 0.0;
        bool latched = false;
        if (BridgeGetValues(&v)) {
            std::lock_guard lock(g_scoreMutex);
            points = g_scorePoints;
            latched = g_superchargedLatch;
        } else {
            std::lock_guard lock(g_scoreMutex);
            points = g_scorePoints;
            latched = g_superchargedLatch;
            v.enabled = false;
            v.targetScore = 100;
        }
        const bool spearActive = IsSpearFeatureActive(v);
        const bool modActive = v.enabled || spearActive;
        const bool isSupercharged =
            modActive && storyActive && latched && points >= static_cast<double>(v.targetScore);
        SyncSpearReticleColor(storyActive && spearActive && isSupercharged);
        const double target = static_cast<double>(v.targetScore > 0 ? v.targetScore : 1);
        shared->enabled = (modActive && storyActive) ? 1U : 0U;
        shared->supercharged = isSupercharged ? 1U : 0U;
        shared->scorePoints = static_cast<std::uint64_t>(points);
        shared->targetScore = v.targetScore;
        shared->scoreFraction = static_cast<float>(std::clamp(points / target, 0.0, 1.0));
        shared->killSeq = g_hudKillSeq.load(std::memory_order_relaxed);
        shared->heartbeatMs = GetTickCount64();
    }
}

void StartRuntimePublisher() {
    HANDLE thread = CreateThread(nullptr, 0, RuntimePublisherThread, nullptr, 0, nullptr);
    if (thread != nullptr) {
        CloseHandle(thread); // process-lifetime worker; freeing the handle is safe
    } else {
        LogLine(L"[hud-pub] runtime thread failed to start.");
    }
}

} // namespace

bool GetLiveScore(unsigned long long* scorePoints, int* targetScore, bool* supercharged) {
    if (scorePoints == nullptr || targetScore == nullptr || supercharged == nullptr) {
        return false;
    }
    BridgeValues v{};
    if (!BridgeGetValues(&v)) {
        return false;
    }
    std::lock_guard lock(g_scoreMutex);
    *scorePoints = static_cast<unsigned long long>(g_scorePoints);
    *targetScore = v.targetScore;
    *supercharged = (v.enabled || IsSpearFeatureActive(v)) && g_superchargedLatch &&
                    g_scorePoints >= static_cast<double>(v.targetScore);
    return true;
}

bool GetDlc1Status(bool* owned, bool* verified) noexcept {
    if (owned != nullptr) {
        *owned = g_dlc1Available.load(std::memory_order_relaxed);
    }
    if (verified != nullptr) {
        *verified = g_dlc1Verified.load(std::memory_order_relaxed);
    }
    return true;
}

bool InstallGameplayBridge() {
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        LogLine(L"[gameplay] game module base unavailable.");
        return false;
    }
    g_gameplayInstalledMs = GetTickCount64();
    InitializeDiskDlcDetection();
    RefreshGameModeState();
    RefreshDlc1OwnershipState(g_lastLoggedGameType.load(std::memory_order_relaxed));

    const std::uintptr_t slotScore = moduleBase + kSlotAddScoreRva;
    const std::uintptr_t slotDamage = moduleBase + kSlotDamageRva;
    std::uintptr_t curScore = 0, curDamage = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotScore), &curScore, sizeof(curScore)) ||
        !SafeRead(reinterpret_cast<void*>(slotDamage), &curDamage, sizeof(curDamage))) {
        LogLine(L"[gameplay] slots unreadable; is the EXE v7-patched?");
        return false;
    }
    if (curScore != 0 && curScore != reinterpret_cast<std::uintptr_t>(&SlotDetour_AddScore)) {
        LogLine(L"[gameplay] unexpected AddScore slot; refusing.");
        return false;
    }
    if (curDamage != 0 && curDamage != reinterpret_cast<std::uintptr_t>(&SlotDetour_DeferredDamage)) {
        LogLine(L"[gameplay] unexpected damage slot; refusing.");
        return false;
    }

    g_trampolineAddScore = moduleBase + kTrampAddScoreRva;
    g_trampolineDamage = moduleBase + kTrampDamageRva;
    g_gameplayStage.store(ReadGameplayStageFromDisk(), std::memory_order_relaxed);

    const std::uintptr_t slotParry = moduleBase + kSlotParryRva;
    std::uintptr_t curParry = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotParry), &curParry, sizeof(curParry)) ||
        (curParry != 0 &&
         curParry != reinterpret_cast<std::uintptr_t>(&SlotDetour_ShieldParry))) {
        LogLine(L"[gameplay] parry slot unreadable; refusing.");
        return false;
    }
    g_trampolineParry = moduleBase + kTrampParryRva;

    const std::uintptr_t slotKilled = moduleBase + kSlotKilledRva;
    std::uintptr_t curKilled = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotKilled), &curKilled, sizeof(curKilled)) ||
        (curKilled != 0 &&
         curKilled != reinterpret_cast<std::uintptr_t>(&SlotDetour_AIKilled))) {
        LogLine(L"[gameplay] killed slot unreadable; refusing.");
        return false;
    }
    g_trampolineKilled = moduleBase + kTrampKilledRva;

    const std::uintptr_t slotHud = moduleBase + kSlotHudRva;
    std::uintptr_t curHud = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotHud), &curHud, sizeof(curHud)) ||
        (curHud != 0 && curHud != reinterpret_cast<std::uintptr_t>(&SlotDetour_BroadcastNow))) {
        LogLine(L"[gameplay] hud slot unreadable; refusing.");
        return false;
    }
    g_trampolineHud = moduleBase + kTrampHudRva;

    const std::uintptr_t slotPacket = moduleBase + kSlotPacketRva;
    std::uintptr_t curPacket = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotPacket), &curPacket, sizeof(curPacket)) ||
        (curPacket != 0 &&
         curPacket != reinterpret_cast<std::uintptr_t>(&SlotDetour_DamagePacketCtor))) {
        LogLine(L"[gameplay] packet slot unreadable; refusing.");
        return false;
    }
    g_trampolinePacket = moduleBase + kTrampPacketRva;

    const std::uintptr_t slotMeterAdd = moduleBase + kSlotMeterAddRva;
    std::uintptr_t curMeterAdd = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotMeterAdd), &curMeterAdd, sizeof(curMeterAdd)) ||
        (curMeterAdd != 0 &&
         curMeterAdd != reinterpret_cast<std::uintptr_t>(&SlotDetour_MeterAddCharge))) {
        LogLine(L"[gameplay] meter_add slot unreadable; refusing.");
        return false;
    }
    g_trampolineMeterAdd = moduleBase + kTrampMeterAddRva;

    if (!WriteSlot(slotScore, reinterpret_cast<std::uintptr_t>(&SlotDetour_AddScore)) ||
        !WriteSlot(slotDamage, reinterpret_cast<std::uintptr_t>(&SlotDetour_DeferredDamage)) ||
        !WriteSlot(slotParry, reinterpret_cast<std::uintptr_t>(&SlotDetour_ShieldParry)) ||
        !WriteSlot(slotKilled, reinterpret_cast<std::uintptr_t>(&SlotDetour_AIKilled)) ||
        !WriteSlot(slotHud, reinterpret_cast<std::uintptr_t>(&SlotDetour_BroadcastNow)) ||
        !WriteSlot(slotPacket, reinterpret_cast<std::uintptr_t>(&SlotDetour_DamagePacketCtor)) ||
        !WriteSlot(slotMeterAdd, reinterpret_cast<std::uintptr_t>(&SlotDetour_MeterAddCharge))) {
        LogLine(L"[gameplay] slot write failed.");
        return false;
    }

    g_slotAddrs[0] = slotScore;
    g_slotValues[0] = reinterpret_cast<std::uintptr_t>(&SlotDetour_AddScore);
    g_slotAddrs[1] = slotDamage;
    g_slotValues[1] = reinterpret_cast<std::uintptr_t>(&SlotDetour_DeferredDamage);
    g_slotAddrs[2] = slotParry;
    g_slotValues[2] = reinterpret_cast<std::uintptr_t>(&SlotDetour_ShieldParry);
    g_slotAddrs[3] = slotKilled;
    g_slotValues[3] = reinterpret_cast<std::uintptr_t>(&SlotDetour_AIKilled);
    g_slotAddrs[4] = slotHud;
    g_slotValues[4] = reinterpret_cast<std::uintptr_t>(&SlotDetour_BroadcastNow);
    g_slotAddrs[5] = slotPacket;
    g_slotValues[5] = reinterpret_cast<std::uintptr_t>(&SlotDetour_DamagePacketCtor);
    g_slotAddrs[6] = slotMeterAdd;
    g_slotValues[6] = reinterpret_cast<std::uintptr_t>(&SlotDetour_MeterAddCharge);

    // Self-test: invoke the AddScore entry directly with null arguments (the
    // original rejects a null scoring item early, so this is side-effect free).
    // If the slot chain works, our detour logs [score-raw] #1; if not, the
    // entry path itself is broken. Only run once per process.
    static std::atomic<bool> selfTested{false};
    if (!selfTested.exchange(true)) {
        LogLine(L"[gameplay] self-test: invoking AddScore chain with null args...");
        reinterpret_cast<AddScoreFn>(moduleBase + kEntryAddScoreRva)(nullptr, nullptr, 1.0F, false, false);
        LogLine(L"[gameplay] self-test call returned.");
    }

    wchar_t line[192]{};
    swprintf_s(line,
               L"[gameplay] active (AddScore + idAI::DeferredDamage + ShieldParry + idAI::Killed + HUD + idEntity::Damage + SpearMeter), stage %d.",
               g_gameplayStage.load());
    LogLine(line);

    StartRuntimePublisher();
    return true;
}

} // namespace survival_shield
