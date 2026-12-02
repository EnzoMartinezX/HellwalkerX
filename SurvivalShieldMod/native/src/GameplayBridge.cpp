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
#include "PurgaMode.hpp"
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
constexpr std::uint32_t kTrampCampaignDiffRva = 0x00855DD0;
constexpr std::uint32_t kSlotCampaignDiffRva = 0x0B613068;
constexpr std::uint32_t kTrampSpawnAiRva = 0x008BE780;
constexpr std::uint32_t kSlotSpawnAiRva = 0x0B613070;
constexpr std::uint32_t kTrampSpawnEmpoweredRva = 0x008BFDA0;
constexpr std::uint32_t kSlotSpawnEmpoweredRva = 0x0B613078;
constexpr std::uint32_t kTrampCollClearRva = 0x0097EF10;
constexpr std::uint32_t kSlotCollClearRva = 0x0B613080;
constexpr std::uint32_t kTrampCollSlotRva = 0x009B6AD0;
constexpr std::uint32_t kSlotCollSlotRva = 0x0B613088;
constexpr std::uint32_t kTrampTargetSpawnRva = 0x009C5600;
constexpr std::uint32_t kSlotTargetSpawnRva = 0x0B613090;
constexpr std::uint32_t kTrampLogicSpawnFxRva = 0x009F8390;
constexpr std::uint32_t kSlotLogicSpawnFxRva = 0x0B613098;
constexpr std::uint32_t kTrampBossHudShowRva = 0x009FC930;
constexpr std::uint32_t kSlotBossHudShowRva = 0x0B6130A0;
constexpr std::uint32_t kTrampBossHudHideRva = 0x00A3CE20;
constexpr std::uint32_t kSlotBossHudHideRva = 0x0B6130A8;
constexpr std::uint32_t kTrampBossHudDtorRva = 0x00B15980;
constexpr std::uint32_t kSlotBossHudDtorRva = 0x0B6130B0;
constexpr std::uint32_t kTrampBossHudUpdRva = 0x00B24DC0;
constexpr std::uint32_t kSlotBossHudUpdRva = 0x0B6130B8;
constexpr std::uint32_t kTrampHudScrPreUpdRva = 0x00B47EE0;
constexpr std::uint32_t kSlotHudScrPreUpdRva = 0x0B6130C0;
constexpr std::uint32_t kTrampBossScrDtorRva = 0x00B5A010;
constexpr std::uint32_t kSlotBossScrDtorRva = 0x0B6130C8;
constexpr std::uint32_t kTrampBossBarBcastRva = 0x00B89020;
constexpr std::uint32_t kSlotBossBarBcastRva = 0x0B6130D0;
constexpr std::uint32_t kTrampBossBarDeactRva = 0x00B8B360;
constexpr std::uint32_t kSlotBossBarDeactRva = 0x0B6130D8;

// Native Stacked Multi-Boss Health Bar HUD RVAs & offsets (Update 5 verified):
//   - idUIDataSet_Morale_Data lives at [g_uiDataStore (0x0A5600C8)] + 0x2890
//   - idUIWidget_Hud_Screen_Boss vtable @ 0x03C73E50, healthBar weakPtr @ +0x260
constexpr std::uint32_t kUiDataStorePtrRva = 0x0A5600C8;
constexpr std::size_t kMoraleDataSetOffset = 0x2890;
constexpr std::uint32_t kBossScreenVtableRva = 0x03C73E50;
constexpr std::uint32_t kInvalidShapeHandleRva = 0x07871730;
constexpr std::uint32_t kCtrlBlockFreeRva = 0x0046FDC0;
constexpr std::uint32_t kAiGetStaggerOwnerRva = 0x00E6C310;
constexpr std::uint32_t kStaggerGetCurrentDazeRva = 0x00FA3AD0;
constexpr std::uint32_t kStaggerGetMaxDazeRva = 0x00FA3B70;
constexpr std::size_t kAiHealthComponentOffset = 0x2FE0;
constexpr std::size_t kStaggerCompOffset = 0x900;
constexpr std::uint32_t kMoraleSetVisibleRva = 0x01D8E710;
constexpr std::uint32_t kMoraleSetNameRva = 0x01D8E680;
constexpr std::uint32_t kMoraleSetCompassRva = 0x01D7B120;
constexpr std::uint32_t kMoraleSetHealthRva = 0x01D7A3E0;
constexpr std::uint32_t kMoraleSetMaxHealthRva = 0x01D8E5F0;
constexpr std::uint32_t kMoraleSetDazeRva = 0x01D8E8D0;
constexpr std::uint32_t kMoraleSetMaxDazeRva = 0x01D8E840;
constexpr std::uint32_t kUiWidgetGetViewShapeRva = 0x01D304B0;
constexpr std::uint32_t kUiWidgetArgsCopyCtorRva = 0x01D30DC0;
constexpr std::uint32_t kWeakPtrAssignRva = 0x00D58F00;
constexpr std::uint32_t kUiWidgetCreateRva = 0x01D33B70;
constexpr std::uint32_t kUiWidgetAddChildRva = 0x01D31EB0;
constexpr std::uint32_t kUiWidgetRemoveChildRva = 0x01D3A820;
constexpr std::uint32_t kUiViewSetShapeHandleRva = 0x01D475B0;
constexpr std::uint32_t kUiWidgetSetStateRva = 0x01D3D4F0;
constexpr std::uint32_t kUiWidgetShowRva = 0x01D3D6C0;
constexpr std::uint32_t kUiWidgetHideRva = 0x01D372B0;
constexpr std::uint32_t kUiWidgetMarkDirtyRva = 0x01D38FC0;
constexpr std::uint32_t kBossBarGetModelIfRva = 0x01E6D180;
constexpr std::uint32_t kUiModelSetFloatRva = 0x01D4AE90;
constexpr std::uint32_t kUiModelSetBoolRva = 0x01D4AF30;
constexpr std::uint32_t kUiModelSetStringDeclRva = 0x01D4AEE0;
constexpr std::uint32_t kIdStrCtorCStrRva = 0x021CC710;
constexpr std::uint32_t kIdStrDtorRva = 0x021CD390;
constexpr std::uint32_t kHashIdStrRva = 0x021D5620;
constexpr std::uint32_t kAtomicStrSetRva = 0x021BDEA0;
constexpr std::uint32_t kSplitPathAtomicListRva = 0x004F7C00;
constexpr std::uint32_t kAppendAtomicListRva = 0x00488E10;
constexpr std::uint32_t kCreateShapeFromTemplateRva = 0x005B1C30;
constexpr std::uint32_t kDestroyShapeNodeRva = 0x005B5270;
constexpr std::uint32_t kGetNodePivotRva = 0x007BAD60;
constexpr std::uint32_t kSetNodePivotRva = 0x007BFDA0;
constexpr std::uint32_t kGetNodeSize4Rva = 0x007BADA0;
constexpr std::uint32_t kSetNodeSize4Rva = 0x007BFEC0;
constexpr std::uint32_t kGetNodePos4Rva = 0x007BADE0;
constexpr std::uint32_t kSetNodePos4Rva = 0x007BFFE0;
constexpr std::uint32_t kGetNodeComputedSizeRva = 0x005B8940;

// Purga Mode (v3.0) Update 5 offsets:
//   - idSaveGameManager* @ 0x0A560070, GetActiveSaveSlotName @ 0x01BC9EC0
//   - idUICommand_CampaignSetDifficulty::difficulty @ +0x148 (3=NIGHTMARE, 6=NIGHTMARE_PLUS -> Purga)
//   - idEntity::GetName vtable slot @ +0x100, GetEntityDef @ [[ent+0x40]+0x30] (vtable +0x140)
//   - idTarget_Spawn::maxSpawnCount @ +0x570, boundsTestType @ +0x580, lastSpawnedEntity @ +0x6F8
//   - idEncounterManager::ApplyEmpoweredUpgrade @ 0x013B6940
constexpr std::uint32_t kSaveGameMgrPtrRva = 0x0A560070;
constexpr std::uint32_t kGetActiveSaveSlotNameRva = 0x01BC9EC0;
constexpr std::uint32_t kApplyEmpoweredUpgradeRva = 0x013B6940;
constexpr std::uint32_t kManagedClassPtrAssignRva = 0x00D984A0;
constexpr std::size_t kCampaignSetDiffFieldOffset = 0x148;
constexpr std::int32_t kDifficultyNightmare = 3;
constexpr std::int32_t kDifficultyPurgaSentinel = 6; // DIFFICULTY_NIGHTMARE_PLUS (unused in vanilla SP)
constexpr std::size_t kEntityGetNameVtableOffset = 0x100;
constexpr std::size_t kTargetSpawnMaxCountOffset = 0x570;
constexpr std::size_t kTargetSpawnBoundsTestOffset = 0x580;
constexpr std::size_t kTargetSpawnLastEntityOffset = 0x6F8;
constexpr std::size_t kTargetSpawnCountOffset = 0x718;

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

// Native LogicFX status-effect burn + Hellwalker Blue Fire VFX helpers (Update 5).
constexpr std::uint32_t kLogicFxCtxCtorRva = 0x01750710;
constexpr std::uint32_t kLogicFxActivateRva = 0x029ABFF0;
constexpr std::uint32_t kLogicFxDeactivateRva = 0x029AC0C0;
constexpr std::uint32_t kHeapManagerPtrRva = 0x07AB4208;
constexpr std::int32_t kLogicFxTypeBurn = 1;
constexpr std::int32_t kLogicFxBurnTierFull = 2;
constexpr std::uint32_t kDeclListParticleRva = 0x0773E7E0;
constexpr std::uint32_t kSpawnParticleCallbackRva = 0x01804D70;
constexpr std::uint32_t kSpawnLightCallbackRva = 0x01802CC0;
constexpr std::uint32_t kLogicCtxGetWorldRva = 0x0081E920;
constexpr std::size_t kLogicFxMgrWorldOffset = 0xD8018;
constexpr std::uint32_t kIsValidLightHandleRva = 0x02C5C600;
constexpr std::uint32_t kGetRenderLightRva = 0x02C5C360;
constexpr std::uint32_t kMarkLightDirtyRva = 0x0089D3D0;
constexpr std::size_t kRenderLightColorOffset = 0x50;
constexpr std::uint32_t kDeclSetTextRva = 0x00477E50;
// idDeclParticle::PostParse compiles stages (+0x170) into runtimeStageReferences (+0x188,
// num @ +0x190) and strips stages (+0x178 = 0) in shipped builds (verified @ 0x008FEA4E & 0x009346EF).
constexpr std::size_t kDeclParticleRuntimeStagesNumOffset = 0x190;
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
constexpr std::size_t kUiNodeParentHandlesOffset = 0x80;
constexpr std::size_t kUiNodeDirtyFlagsOffset = 0x140;
constexpr std::uint32_t kUiNameTablesPtrRva = 0x04A66EA8;
constexpr std::uint32_t kUiDirtyTreePtrRva = 0x07A4BB10;
constexpr std::size_t kUiDirtyTreeStride = 0x98;
constexpr std::size_t kUiDirtyTreeSummaryOffset = 0x10;
constexpr std::size_t kUiDirtyTreeLeafOffset = 0x18;
constexpr std::uint16_t kUiNodeDirtyColorFlag = 0x0400U;

// Zero-collision per-node uiColorProxy_t override for vanilla Shield lock-on
// reticle (ui/templates/hud_poi_lockon_shield: all 25 non-"text" nodes including
// mid ring, inner pins, outer quarters, and spinning saw + glow).
constexpr std::uint32_t kUiTemplateKeysPtrRva = 0x07A4BCE0;
constexpr std::uint32_t kUiTemplateCountRva = 0x07A4BCE8;
constexpr std::uint32_t kUiTemplateValuesPtrRva = 0x07A4BCF8;
constexpr std::size_t kUiTemplateEntryStride = 0x48;
constexpr std::size_t kUiTemplateNodeStride = 0x30;
constexpr std::size_t kUiTemplateCompStride = 0x20;
constexpr std::size_t kUiTemplatePropStride = 0x18;
constexpr std::uint32_t kUiTemplateInstPoolsPtrRva = 0x04A66BD0;
constexpr std::uint32_t kUiTemplateInstPoolCountRva = 0x04A66BD8;
constexpr std::size_t kUiTemplateInstPoolStride = 0xE8;
constexpr std::size_t kUiTemplateInstNodeHandlesOffset = 0x78;
constexpr std::size_t kUiTemplateInstNameHashesOffset = 0x88;
constexpr std::uint32_t kUiTweenPropPoolsPtrRva = 0x04A66B88;
constexpr std::uint32_t kUiTweenPropPoolCountRva = 0x04A66B90;
constexpr std::size_t kUiTweenPropPoolStride = 0xE0;
constexpr std::size_t kUiTweenPropDescendantNamesOffset = 0x88;
constexpr std::size_t kUiTweenPropPropertyNamesOffset = 0x90;
constexpr std::size_t kUiTweenPropTargetValuesOffset = 0xA8;
constexpr std::uint32_t kShieldLockonNormalColorTweenIdx = 7789U;
constexpr std::uint32_t kShieldLockonChargedSawAlphaTweenIdx = 7792U;
constexpr std::uint32_t kHashTemplateShieldLockon = 0xC82D8D05U; // "ui/templates/hud_poi_lockon_shield"
constexpr std::uint32_t kHashNodeShieldLockonText = 0xE71F5C42U; // "text" (_shieldCharge white prompt)
constexpr std::uint32_t kHashNodeShieldLockonSaw = 0x30BEEE34U;  // "saw" (spinning outer saw teeth + child glow)
constexpr std::uint32_t kHashPropColorDefinition = 0x65FC72C1U;  // "ColorDefinition"
constexpr std::uint32_t kHashPropAlpha = 0xFA008CC9U;            // "Alpha"
constexpr std::uint32_t kHashColorDeathScreenRed = 0xA8E0247EU;  // "death_screen_red"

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
std::uintptr_t g_trampolineCampaignDiff = 0;
std::uintptr_t g_trampolineSpawnAi = 0;
std::uintptr_t g_trampolineSpawnEmpowered = 0;
std::uintptr_t g_trampolineCollClear = 0;
std::uintptr_t g_trampolineCollSlot = 0;
std::uintptr_t g_trampolineTargetSpawn = 0;
std::uintptr_t g_trampolineLogicSpawnFx = 0;
std::uintptr_t g_trampolineBossHudShow = 0;
std::uintptr_t g_trampolineBossHudHide = 0;
std::uintptr_t g_trampolineBossHudDtor = 0;
std::uintptr_t g_trampolineBossHudUpd = 0;
std::uintptr_t g_trampolineHudScrPreUpd = 0;
std::uintptr_t g_trampolineBossScrDtor = 0;
std::uintptr_t g_trampolineBossBarBcast = 0;
std::uintptr_t g_trampolineBossBarDeact = 0;

// Native Stacked Multi-Boss Health Bar state (supports up to 4 simultaneous boss bars
// so Purga Mode twins never collide on the single vanilla idUIDataSet_Morale_Data slot).
constexpr int kMaxBossBars = 4;

struct BossHudSlot {
    void* hudComp = nullptr;
    void* ownerAi = nullptr;
    void* widgetDecl = nullptr;
    void* nameDecl = nullptr;
    float curHealth = 0.0F;
    float maxHealth = 1.0F;
    float curDaze = 0.0F;
    float maxDaze = 1.0F;
    bool active = false;
};

struct ExtraBossBarUi {
    void* widget = nullptr;
    void* widgetDecl = nullptr;
    std::uint64_t shapeHandle = 0ULL;
    float prevHealth = 0.0F;
    float lastAppliedY = -99999.0F;
    bool visible = false;
};

std::mutex g_bossHudMutex;
BossHudSlot g_bossSlots[kMaxBossBars]{};
std::atomic<std::uint64_t> g_bossHudGen{0ULL};
void* g_bossScreen = nullptr;
ExtraBossBarUi g_extraBars[kMaxBossBars]{};
std::uint64_t g_lastSyncedBossUiGen = 0ULL;
std::uint64_t g_lastBar0ShapeHandle = 0ULL;
std::uint32_t g_extraBarNameSeq = 0U;

// Hellwalker-exclusive Blue Fire VFX state:
// Only entities ignited by Hellwalker (Shield Dash or Chain Spear slam/stab/throw)
// live in g_blueBurnEntities. LogicNodeSpawnFX_Execute intercepts particle + light
// spawns for those entities ONLY, keeping all vanilla/world fire 100% orange.
struct BlueFireDeclPair {
    const void* vanillaDecl = nullptr;
    const void* blueDecl = nullptr;
};
constexpr std::size_t kBlueFirePairCount = 14U;
std::mutex g_blueBurnMutex;
std::unordered_set<void*> g_blueBurnEntities;
std::atomic<std::size_t> g_blueBurnCount{0U};
BlueFireDeclPair g_blueFirePairs[kBlueFirePairCount]{};
int g_blueFireResolvedCount = 0;
bool g_blueFireDeclAttempted = false;
std::atomic<unsigned> g_blueFireParticleSwaps{0U};
std::atomic<unsigned> g_blueFireLightRecolors{0U};

// Vanilla Shield spinning-saw reticle tint state (zero-collision per-node literal override).
std::mutex g_shieldSawColorMutex;
bool g_shieldSawBlueApplied = false;
int g_shieldSawMarkedNodes = 0;
ULONGLONG g_shieldSawLastRefreshMs = 0ULL;
unsigned g_shieldSawTransitionLogs = 0U;

// Extra vanilla campaign save slots (AUTOSAVE10..AUTOSAVE13):
// Vanilla idCollectibleManager allocates a fixed inline array for slots 0..9
// (10 * 0x1C8 bytes, each holding 19 idList<idDeclCollectible*> entries).
// Providing matching 0x1C8-byte blocks for slots 10..13 lets AUTOSAVE10 and
// AUTOSAVE11 track/save/load collectibles cleanly without touching vanilla slots.
struct IdTechCollectibleList {
    void* ptr = nullptr;
    std::int32_t num = 0;
    std::int32_t size = 0;
    std::uint32_t flags = 0x50000U; // granularity=5, allocFlags=0 (matches 0x004FCC00)
    std::uint32_t pad = 0;
};
static_assert(sizeof(IdTechCollectibleList) == 0x18, "idList size mismatch");

struct ExtraSlotCollectibleBlock {
    IdTechCollectibleList categories[19]{};
};
static_assert(sizeof(ExtraSlotCollectibleBlock) == 0x1C8, "per-slot collectible block size mismatch");

constexpr int kExtraCollectibleFirstSlot = 10;
constexpr int kMaxExtraCollectibleSlots = 4; // AUTOSAVE10 .. AUTOSAVE13
alignas(16) ExtraSlotCollectibleBlock g_extraSlotCollectibles[kMaxExtraCollectibleSlots]{};
std::atomic<bool> g_extraSlotCollectibleLogged[kMaxExtraCollectibleSlots]{};

PurgaSlotStore g_purgaSlots;
std::atomic<bool> g_purgaModeActive{false};
std::atomic<unsigned> g_purgaTwinsSpawned{0};
std::mutex g_purgaLogMutex;
int g_lastLoggedPurgaActive = -1;
std::string g_lastLoggedPurgaSlot;
std::string g_lastObservedMapName;
std::unordered_set<std::string> g_purgaObsSeen;
constexpr std::size_t kPurgaObsMaxUnique = 40U;

thread_local bool tl_inPurgaTwinSpawn = false;
thread_local bool tl_inEncounterSpawnAi = false;
thread_local int tl_empoweredSpawnDepth = 0;
thread_local std::int32_t tl_empoweredType = 0;
thread_local void* tl_pendingEmpoweredTwin = nullptr;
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

bool TryReadUiNodeNameHash(std::uintptr_t moduleBase,
                           std::uint64_t nodeHandle,
                           std::uint32_t* outHash) noexcept {
    if (moduleBase == 0 || outHash == nullptr || nodeHandle == 0ULL) {
        return false;
    }
    const std::uint32_t nodeIdx = static_cast<std::uint32_t>(nodeHandle & 0xFFFFFFULL);
    const std::uint32_t poolIdx = static_cast<std::uint32_t>((nodeHandle >> 32) & 0xFFFFULL);
    const std::uint32_t typeId = static_cast<std::uint32_t>((nodeHandle >> 48) & 0x3FFULL);
    if (nodeIdx == 0xFFFFFFU || typeId >= 128U) {
        return false;
    }
    std::uintptr_t nameTablesBase = 0;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kUiNameTablesPtrRva),
                  &nameTablesBase, sizeof(nameTablesBase)) ||
        nameTablesBase == 0) {
        return false;
    }
    const std::uintptr_t typeEntry = nameTablesBase + static_cast<std::size_t>(typeId) * 24U;
    std::uintptr_t poolArray = 0;
    std::int32_t poolCount = 0;
    if (!SafeRead(reinterpret_cast<const void*>(typeEntry), &poolArray, sizeof(poolArray)) ||
        poolArray == 0 ||
        !SafeRead(reinterpret_cast<const void*>(typeEntry + 8U), &poolCount, sizeof(poolCount)) ||
        poolCount <= 0 || poolIdx >= static_cast<std::uint32_t>(poolCount)) {
        return false;
    }
    std::uintptr_t nameArray = 0;
    if (!SafeRead(reinterpret_cast<const void*>(poolArray + static_cast<std::size_t>(poolIdx) * 8U),
                  &nameArray, sizeof(nameArray)) ||
        nameArray == 0) {
        return false;
    }
    std::uint32_t hash = 0;
    if (!SafeRead(reinterpret_cast<const void*>(nameArray + static_cast<std::size_t>(nodeIdx) * 4U),
                  &hash, sizeof(hash))) {
        return false;
    }
    *outHash = hash;
    return true;
}

bool TryReadUiNodeParentHandle(std::uintptr_t moduleBase,
                               std::uint64_t nodeHandle,
                               std::uint64_t* outParent) noexcept {
    if (moduleBase == 0 || outParent == nullptr || nodeHandle == 0ULL) {
        return false;
    }
    const std::uint32_t nodeIdx = static_cast<std::uint32_t>(nodeHandle & 0xFFFFFFULL);
    const std::uint16_t nodePoolIdx = static_cast<std::uint16_t>((nodeHandle >> 32) & 0xFFFFULL);
    if (nodeIdx == 0xFFFFFFU) {
        return false;
    }
    std::int32_t nodePoolCount = 0;
    std::uintptr_t nodePoolsBase = 0;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kUiNodePoolCountRva),
                  &nodePoolCount, sizeof(nodePoolCount)) ||
        nodePoolCount <= 0 || nodePoolIdx >= static_cast<std::uint32_t>(nodePoolCount) ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiNodePoolsPtrRva),
                  &nodePoolsBase, sizeof(nodePoolsBase)) ||
        nodePoolsBase == 0) {
        return false;
    }
    const std::uintptr_t nodePool =
        nodePoolsBase + static_cast<std::size_t>(nodePoolIdx) * kUiNodePoolStride;
    std::uint8_t state = 0;
    std::int32_t capacity = 0;
    std::uintptr_t parentsAddr = 0;
    if (!SafeRead(reinterpret_cast<const void*>(nodePool + kUiPoolStateOffset), &state, sizeof(state)) ||
        state < 2U ||
        !SafeRead(reinterpret_cast<const void*>(nodePool + kUiPoolCapacityOffset), &capacity, sizeof(capacity)) ||
        capacity <= 0 || capacity > 262144 ||
        nodeIdx >= static_cast<std::uint32_t>(capacity) ||
        !SafeRead(reinterpret_cast<const void*>(nodePool + kUiNodeParentHandlesOffset),
                  &parentsAddr, sizeof(parentsAddr)) ||
        parentsAddr == 0) {
        return false;
    }
    std::uint64_t parent = 0ULL;
    if (!SafeRead(reinterpret_cast<const void*>(parentsAddr + static_cast<std::size_t>(nodeIdx) * 8U),
                  &parent, sizeof(parent))) {
        return false;
    }
    *outParent = parent;
    return parent != 0ULL;
}

bool WriteUiColorProxyLiteral(std::uintptr_t proxyAddr,
                              bool wantBlue,
                              bool isSawNode = false) noexcept {
    if (proxyAddr == 0) {
        return false;
    }
    std::uint8_t proxy[16]{};
    if (!SafeRead(reinterpret_cast<const void*>(proxyAddr), proxy, sizeof(proxy))) {
        return false;
    }
    // Variant-matched linear RGB pure incandescent electric blue (mirrors kBlueOn
    // from the Chain Spear reticle: [0]base, [1]lightest hot core, [2]lighter,
    // [3]light, [4]dark, [5]darker, [6]darkest bloom).
    static constexpr std::uint16_t kBlueVariants[kUiColorVariants][4] = {
        {3277U, 22937U, 65535U, 65535U},  // [0] base/glow: (0.05, 0.35, 1.00) vivid electric aura
        {22937U, 47185U, 65535U, 65535U}, // [1] lightest: (0.35, 0.72, 1.00) hot white-blue edge/pins
        {6554U, 27525U, 65535U, 65535U},  // [2] lighter: (0.10, 0.42, 1.00)
        {1966U, 18350U, 65535U, 65535U},  // [3] light: (0.03, 0.28, 1.00)
        {0U, 6554U, 65535U, 65535U},      // [4] dark: (0.00, 0.10, 1.00)
        {0U, 3277U, 60293U, 65535U},      // [5] darker: (0.00, 0.05, 0.92)
        {0U, 5243U, 65535U, 65535U},      // [6] darkest: (0.00, 0.08, 1.00)
    };
    // Spinning outer saw teeth + child saw/glow: luminous incandescent electric blue
    // (0.30, 0.70, 1.00 linear) so the spinning blades shine majestically around the ring!
    static constexpr std::uint16_t kSawRadiantBlue[4] = {19660U, 45875U, 65535U, 65535U};
    static constexpr std::uint16_t kWhiteRgba[4] = {65535U, 65535U, 65535U, 65535U};
    const std::uint8_t variant = proxy[0x0C] < kUiColorVariants ? proxy[0x0C] : 0U;
    const std::uint16_t* chosen = !wantBlue
        ? kWhiteRgba
        : (isSawNode ? kSawRadiantBlue : kBlueVariants[variant]);
    std::memcpy(proxy, chosen, sizeof(kWhiteRgba));
    proxy[0x0E] = wantBlue ? 1U : 0U;
    SIZE_T written = 0;
    return WriteProcessMemory(GetCurrentProcess(),
                              reinterpret_cast<void*>(proxyAddr),
                              proxy, sizeof(proxy), &written) != FALSE &&
           written == sizeof(proxy);
}

int PatchShieldLockonTemplateProxies(std::uintptr_t moduleBase, bool wantBlue) noexcept {
    std::int32_t numTemplates = 0;
    std::uintptr_t keysAddr = 0;
    std::uintptr_t valuesAddr = 0;
    if (moduleBase == 0 ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiTemplateCountRva),
                  &numTemplates, sizeof(numTemplates)) ||
        numTemplates <= 0 || numTemplates > 16384 ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiTemplateKeysPtrRva),
                  &keysAddr, sizeof(keysAddr)) ||
        keysAddr == 0 ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiTemplateValuesPtrRva),
                  &valuesAddr, sizeof(valuesAddr)) ||
        valuesAddr == 0) {
        return 0;
    }
    int foundIdx = -1;
    for (int i = 0; i < numTemplates; ++i) {
        std::uint32_t key = 0;
        if (!SafeRead(reinterpret_cast<const void*>(keysAddr + static_cast<std::size_t>(i) * 4U),
                      &key, sizeof(key))) {
            return 0;
        }
        if (key == kHashTemplateShieldLockon) {
            foundIdx = i;
            break;
        }
    }
    if (foundIdx < 0) {
        return 0;
    }
    const std::uintptr_t entry =
        valuesAddr + static_cast<std::size_t>(foundIdx) * kUiTemplateEntryStride;
    std::int32_t numNodes = 0;
    std::uintptr_t nodesAddr = 0;
    if (!SafeRead(reinterpret_cast<const void*>(entry + 0x18U), &numNodes, sizeof(numNodes)) ||
        numNodes <= 0 || numNodes > 512 ||
        !SafeRead(reinterpret_cast<const void*>(entry + 0x20U), &nodesAddr, sizeof(nodesAddr)) ||
        nodesAddr == 0) {
        return 0;
    }
    // Patch ALL non-"text" ColorDefinitions across the 28-node template (root, mid
    // ring+glow, outer quarters+glow, inner pins+glow, and spinning saw — saw/glow
    // inherits automatically) because ColorConfig::Resolve (0x00704430) copies only
    // namedColorHash from parent, not useLiteral.
    int patched = 0;
    for (int ni = 0; ni < numNodes; ++ni) {
        const std::uintptr_t node = nodesAddr + static_cast<std::size_t>(ni) * kUiTemplateNodeStride;
        std::uint32_t nodeNameHash = 0;
        if (!SafeRead(reinterpret_cast<const void*>(node), &nodeNameHash, sizeof(nodeNameHash)) ||
            nodeNameHash == kHashNodeShieldLockonText) {
            continue;
        }
        const bool isSawNode = (nodeNameHash == kHashNodeShieldLockonSaw);
        std::int32_t numComps = 0;
        std::uintptr_t compsAddr = 0;
        if (!SafeRead(reinterpret_cast<const void*>(node + 0x24U), &numComps, sizeof(numComps)) ||
            numComps <= 0 || numComps > 64 ||
            !SafeRead(reinterpret_cast<const void*>(node + 0x28U), &compsAddr, sizeof(compsAddr)) ||
            compsAddr == 0) {
            continue;
        }
        for (int ci = 0; ci < numComps; ++ci) {
            const std::uintptr_t comp = compsAddr + static_cast<std::size_t>(ci) * kUiTemplateCompStride;
            std::int32_t numProps = 0;
            std::uintptr_t propsAddr = 0;
            if (!SafeRead(reinterpret_cast<const void*>(comp + 0x10U), &numProps, sizeof(numProps)) ||
                numProps <= 0 || numProps > 64 ||
                !SafeRead(reinterpret_cast<const void*>(comp + 0x18U), &propsAddr, sizeof(propsAddr)) ||
                propsAddr == 0) {
                continue;
            }
            for (int pi = 0; pi < numProps; ++pi) {
                const std::uintptr_t prop =
                    propsAddr + static_cast<std::size_t>(pi) * kUiTemplatePropStride;
                std::uint32_t propHash = 0;
                std::uintptr_t propData = 0;
                std::uint16_t propType = 0;
                if (!SafeRead(reinterpret_cast<const void*>(prop), &propHash, sizeof(propHash)) ||
                    propHash != kHashPropColorDefinition ||
                    !SafeRead(reinterpret_cast<const void*>(prop + 0x08U), &propData, sizeof(propData)) ||
                    propData == 0 ||
                    !SafeRead(reinterpret_cast<const void*>(prop + 0x10U), &propType, sizeof(propType)) ||
                    propType != 24U) {
                    continue;
                }
                if (WriteUiColorProxyLiteral(propData + 8U, wantBlue, isSawNode)) {
                    ++patched;
                }
            }
        }
    }
    return patched;
}

void PatchShieldLockonTweens(std::uintptr_t moduleBase,
                             bool wantBlue,
                             bool* outColorPatched,
                             bool* outSawAlphaPatched) noexcept {
    if (outColorPatched != nullptr) {
        *outColorPatched = false;
    }
    if (outSawAlphaPatched != nullptr) {
        *outSawAlphaPatched = false;
    }
    std::int32_t poolCount = 0;
    std::uintptr_t poolsBase = 0;
    if (moduleBase == 0 ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiTweenPropPoolCountRva),
                  &poolCount, sizeof(poolCount)) ||
        poolCount <= 0 || poolCount > 1024 ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiTweenPropPoolsPtrRva),
                  &poolsBase, sizeof(poolsBase)) ||
        poolsBase == 0) {
        return;
    }
    for (int p = 0; p < poolCount; ++p) {
        const std::uintptr_t pool =
            poolsBase + static_cast<std::size_t>(p) * kUiTweenPropPoolStride;
        std::uint8_t state = 0;
        std::int32_t capacity = 0;
        std::uintptr_t descNamesAddr = 0;
        std::uintptr_t propNamesAddr = 0;
        std::uintptr_t targetValsAddr = 0;
        if (!SafeRead(reinterpret_cast<const void*>(pool + kUiPoolStateOffset), &state, sizeof(state)) ||
            state < 2U ||
            !SafeRead(reinterpret_cast<const void*>(pool + kUiPoolCapacityOffset), &capacity, sizeof(capacity)) ||
            capacity <= static_cast<std::int32_t>(kShieldLockonChargedSawAlphaTweenIdx) ||
            !SafeRead(reinterpret_cast<const void*>(pool + kUiTweenPropDescendantNamesOffset),
                      &descNamesAddr, sizeof(descNamesAddr)) ||
            descNamesAddr == 0 ||
            !SafeRead(reinterpret_cast<const void*>(pool + kUiTweenPropPropertyNamesOffset),
                      &propNamesAddr, sizeof(propNamesAddr)) ||
            propNamesAddr == 0 ||
            !SafeRead(reinterpret_cast<const void*>(pool + kUiTweenPropTargetValuesOffset),
                      &targetValsAddr, sizeof(targetValsAddr)) ||
            targetValsAddr == 0) {
            continue;
        }

        // 1) TP[7789]: * -> "normal" ColorDefinition -> death_screen_red
        {
            std::uint32_t descHash = 1U;
            std::uint32_t propHash = 0U;
            std::uint32_t valType = 0U;
            std::uint32_t colorHash = 0U;
            const std::uintptr_t valAddr =
                targetValsAddr + static_cast<std::size_t>(kShieldLockonNormalColorTweenIdx) * 24U;
            if (SafeRead(reinterpret_cast<const void*>(descNamesAddr + static_cast<std::size_t>(kShieldLockonNormalColorTweenIdx) * 4U),
                         &descHash, sizeof(descHash)) &&
                descHash == 0U &&
                SafeRead(reinterpret_cast<const void*>(propNamesAddr + static_cast<std::size_t>(kShieldLockonNormalColorTweenIdx) * 4U),
                         &propHash, sizeof(propHash)) &&
                propHash == kHashPropColorDefinition &&
                SafeRead(reinterpret_cast<const void*>(valAddr), &valType, sizeof(valType)) &&
                valType == 12U &&
                SafeRead(reinterpret_cast<const void*>(valAddr + 16U), &colorHash, sizeof(colorHash)) &&
                colorHash == kHashColorDeathScreenRed) {
                if (WriteUiColorProxyLiteral(valAddr + 8U, wantBlue, false) &&
                    outColorPatched != nullptr) {
                    *outColorPatched = true;
                }
            }
        }

        // 2) TP[7792]: * -> "charged" saw.Alpha -> 0.5f (boost to 1.0f when supercharged
        // so the spinning electric-blue saw teeth shine at full vivid opacity!)
        {
            std::uint32_t descHash = 0U;
            std::uint32_t propHash = 0U;
            std::uint32_t valType = 0U;
            float curAlpha = 0.0F;
            const std::uintptr_t valAddr =
                targetValsAddr + static_cast<std::size_t>(kShieldLockonChargedSawAlphaTweenIdx) * 24U;
            if (SafeRead(reinterpret_cast<const void*>(descNamesAddr + static_cast<std::size_t>(kShieldLockonChargedSawAlphaTweenIdx) * 4U),
                         &descHash, sizeof(descHash)) &&
                descHash == kHashNodeShieldLockonSaw &&
                SafeRead(reinterpret_cast<const void*>(propNamesAddr + static_cast<std::size_t>(kShieldLockonChargedSawAlphaTweenIdx) * 4U),
                         &propHash, sizeof(propHash)) &&
                propHash == kHashPropAlpha &&
                SafeRead(reinterpret_cast<const void*>(valAddr), &valType, sizeof(valType)) &&
                valType == 7U &&
                SafeRead(reinterpret_cast<const void*>(valAddr + 8U), &curAlpha, sizeof(curAlpha)) &&
                curAlpha >= 0.45F && curAlpha <= 1.05F) {
                const float desiredAlpha = wantBlue ? 1.0F : 0.5F;
                SIZE_T written = 0;
                if (WriteProcessMemory(GetCurrentProcess(),
                                       reinterpret_cast<void*>(valAddr + 8U),
                                       &desiredAlpha, sizeof(desiredAlpha), &written) != FALSE &&
                    written == sizeof(desiredAlpha) &&
                    outSawAlphaPatched != nullptr) {
                    *outSawAlphaPatched = true;
                }
            }
        }
    }
}

int CollectLiveShieldLockonRoots(std::uintptr_t moduleBase,
                                 std::uint64_t* outRoots,
                                 int maxRoots) noexcept {
    if (moduleBase == 0 || outRoots == nullptr || maxRoots <= 0) {
        return 0;
    }
    std::int32_t poolCount = 0;
    std::uintptr_t poolsBase = 0;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kUiTemplateInstPoolCountRva),
                  &poolCount, sizeof(poolCount)) ||
        poolCount <= 0 || poolCount > 4096 ||
        !SafeRead(reinterpret_cast<const void*>(moduleBase + kUiTemplateInstPoolsPtrRva),
                  &poolsBase, sizeof(poolsBase)) ||
        poolsBase == 0) {
        return 0;
    }
    int count = 0;
    constexpr int kChunk = 256;
    std::uint64_t handles[kChunk]{};
    for (int p = 0; p < poolCount && count < maxRoots; ++p) {
        const std::uintptr_t pool =
            poolsBase + static_cast<std::size_t>(p) * kUiTemplateInstPoolStride;
        std::uint8_t state = 0;
        std::int32_t capacity = 0;
        std::int32_t activeCount = 0;
        std::uintptr_t activeHandlesAddr = 0;
        std::uintptr_t nodeHandlesAddr = 0;
        std::uintptr_t nameHashesAddr = 0;
        if (!SafeRead(reinterpret_cast<const void*>(pool + kUiPoolStateOffset), &state, sizeof(state)) ||
            state < 2U ||
            !SafeRead(reinterpret_cast<const void*>(pool + kUiPoolCapacityOffset), &capacity, sizeof(capacity)) ||
            capacity <= 0 || capacity > 65536 ||
            !SafeRead(reinterpret_cast<const void*>(pool + kUiPoolActiveCountOffset), &activeCount, sizeof(activeCount)) ||
            activeCount <= 0 || activeCount > capacity ||
            !SafeRead(reinterpret_cast<const void*>(pool + kUiPoolActiveHandlesOffset),
                      &activeHandlesAddr, sizeof(activeHandlesAddr)) ||
            activeHandlesAddr == 0 ||
            !SafeRead(reinterpret_cast<const void*>(pool + kUiTemplateInstNodeHandlesOffset),
                      &nodeHandlesAddr, sizeof(nodeHandlesAddr)) ||
            nodeHandlesAddr == 0 ||
            !SafeRead(reinterpret_cast<const void*>(pool + kUiTemplateInstNameHashesOffset),
                      &nameHashesAddr, sizeof(nameHashesAddr)) ||
            nameHashesAddr == 0) {
            continue;
        }
        for (int base = 0; base < activeCount && count < maxRoots; base += kChunk) {
            const int n = std::min(kChunk, activeCount - base);
            if (!SafeRead(reinterpret_cast<const void*>(
                              activeHandlesAddr + static_cast<std::size_t>(base) * sizeof(std::uint64_t)),
                          handles, static_cast<std::size_t>(n) * sizeof(std::uint64_t))) {
                break;
            }
            for (int i = 0; i < n && count < maxRoots; ++i) {
                const std::uint32_t idx = static_cast<std::uint32_t>(handles[i] & 0xFFFFFFULL);
                if (idx >= static_cast<std::uint32_t>(capacity)) {
                    continue;
                }
                std::uint32_t tmplHash = 0;
                if (!SafeRead(reinterpret_cast<const void*>(nameHashesAddr + static_cast<std::size_t>(idx) * 4U),
                              &tmplHash, sizeof(tmplHash)) ||
                    tmplHash != kHashTemplateShieldLockon) {
                    continue;
                }
                std::uint64_t rootNode = 0ULL;
                if (SafeRead(reinterpret_cast<const void*>(nodeHandlesAddr + static_cast<std::size_t>(idx) * 8U),
                             &rootNode, sizeof(rootNode)) &&
                    rootNode != 0ULL) {
                    outRoots[count++] = rootNode;
                }
            }
        }
    }
    return count;
}

void SyncShieldSawReticleColor(bool wantBlue) noexcept {
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return;
    }

    std::lock_guard lock(g_shieldSawColorMutex);
    const ULONGLONG now = GetTickCount64();
    const bool stateChanged = (wantBlue != g_shieldSawBlueApplied);
    const bool periodicRecheck =
        wantBlue && g_shieldSawMarkedNodes == 0 && (now - g_shieldSawLastRefreshMs >= 1500ULL);
    if (!stateChanged && !periodicRecheck) {
        return;
    }

    const int tmplPatched = PatchShieldLockonTemplateProxies(moduleBase, wantBlue);
    bool tweenColorPatched = false;
    bool sawAlphaPatched = false;
    PatchShieldLockonTweens(moduleBase, wantBlue, &tweenColorPatched, &sawAlphaPatched);

    // Match live instances by their TemplateInstance component (TemplateName ==
    // hud_poi_lockon_shield), because CreatePOIWidget renames Node[0] to "Item%i" /
    // "PrecachedItem%i" at instantiation time.
    constexpr int kMaxLiveRoots = 32;
    std::uint64_t liveRoots[kMaxLiveRoots]{};
    const int rootCount = CollectLiveShieldLockonRoots(moduleBase, liveRoots, kMaxLiveRoots);

    int matched = 0;
    int marked = 0;
    if (rootCount > 0) {
        std::int32_t poolCount = 0;
        std::uintptr_t poolsBase = 0;
        if (SafeRead(reinterpret_cast<const void*>(moduleBase + kUiColorCompPoolCountRva),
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
                        std::uint64_t nodeHandle = 0ULL;
                        if (!SafeRead(reinterpret_cast<const void*>(
                                          nodeHandlesAddr + static_cast<std::size_t>(idx) * sizeof(std::uint64_t)),
                                      &nodeHandle, sizeof(nodeHandle)) ||
                            nodeHandle == 0ULL) {
                            continue;
                        }
                        std::uint32_t nodeHash = 0;
                        if (TryReadUiNodeNameHash(moduleBase, nodeHandle, &nodeHash) &&
                            nodeHash == kHashNodeShieldLockonText) {
                            continue; // Keep "_shieldCharge" keybind text crisp white.
                        }
                        bool belongsToLockon = false;
                        std::uint64_t cur = nodeHandle;
                        for (int depth = 0; depth < 4 && !belongsToLockon; ++depth) {
                            for (int r = 0; r < rootCount; ++r) {
                                if (cur == liveRoots[r]) {
                                    belongsToLockon = true;
                                    break;
                                }
                            }
                            if (belongsToLockon) {
                                break;
                            }
                            std::uint64_t nextParent = 0ULL;
                            if (!TryReadUiNodeParentHandle(moduleBase, cur, &nextParent) ||
                                nextParent == cur) {
                                break;
                            }
                            cur = nextParent;
                        }
                        if (!belongsToLockon) {
                            continue;
                        }
                        ++matched;
                        const bool isSawNode = (nodeHash == kHashNodeShieldLockonSaw);
                        if (WriteUiColorProxyLiteral(
                                colorInfosAddr + static_cast<std::size_t>(idx) * 16U,
                                wantBlue, isSawNode) &&
                            TryMarkUiNodeColorDirty(moduleBase, nodeHandle)) {
                            ++marked;
                        }
                    }
                }
            }
        }
    }

    if (tmplPatched > 0 || matched > 0 || !wantBlue) {
        g_shieldSawBlueApplied = wantBlue;
        g_shieldSawMarkedNodes = marked;
        g_shieldSawLastRefreshMs = now;
        if ((stateChanged || marked > 0) && g_shieldSawTransitionLogs < 24U) {
            ++g_shieldSawTransitionLogs;
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[shield-ui] lockon reticle -> %s (tmplNodes=%d tweenColor=%d sawAlpha=%d roots=%d liveMatched=%d markedDirty=%d)",
                       wantBlue ? L"INCANDESCENT_BLUE" : L"VANILLA",
                       tmplPatched, tweenColorPatched ? 1 : 0, sawAlphaPatched ? 1 : 0,
                       rootCount, matched, marked);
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
            {
                std::lock_guard lock(g_spearColorMutex);
                g_spearColorMarkedNodes = 0;
                g_spearColorLastRefreshMs = 0ULL;
            }
            {
                std::lock_guard lock(g_shieldSawColorMutex);
                g_shieldSawMarkedNodes = 0;
                g_shieldSawLastRefreshMs = 0ULL;
            }
            {
                std::lock_guard lock(g_purgaLogMutex);
                if (mapName != g_lastObservedMapName) {
                    g_lastObservedMapName = mapName;
                    g_purgaObsSeen.clear();
                }
            }
        } else {
            SyncSpearReticleColor(false);
            SyncShieldSawReticleColor(false);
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
            {
                std::lock_guard lock(g_blueBurnMutex);
                g_blueBurnEntities.clear();
                g_blueBurnCount.store(0U, std::memory_order_relaxed);
                g_blueFireDeclAttempted = false;
                g_blueFireResolvedCount = 0;
            }
            {
                std::lock_guard lock(g_bossHudMutex);
                for (int i = 0; i < kMaxBossBars; ++i) {
                    g_bossSlots[i] = BossHudSlot{};
                }
                g_bossHudGen.fetch_add(1ULL, std::memory_order_relaxed);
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

// --- Hellwalker-Exclusive Blue Fire VFX (LogicNodeSpawnFX_Execute @ 0x017FBB70) ---

void* TryFindDeclParticleSeh(std::uintptr_t moduleBase, const char* declName) noexcept {
    if (moduleBase == 0 || declName == nullptr || declName[0] == '\0') {
        return nullptr;
    }
    using FindDeclFn = void*(__fastcall*)(void* declList, const char* name, std::int32_t mode);
    void* declList = reinterpret_cast<void*>(moduleBase + kDeclListParticleRva);
    __try {
        return reinterpret_cast<FindDeclFn>(moduleBase + kFindDeclRva)(declList, declName, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool ParseBlueFireDeclFromTextSeh(std::uintptr_t moduleBase,
                                  void* declPtr,
                                  const char* textPtr,
                                  int textLen,
                                  const char* virtualPath) noexcept {
    if (moduleBase == 0 || declPtr == nullptr || textPtr == nullptr || textLen <= 0 ||
        virtualPath == nullptr) {
        return false;
    }
    using FreeDataFn = void(__fastcall*)(void* decl);
    using SetTextFn = void(__fastcall*)(void* decl, const char* text, int len);
    using ParseFn = bool(__fastcall*)(void* decl, const char* fileName);
    using PostParseFn = void(__fastcall*)(void* decl);
    using FreeTextFn = void(__fastcall*)(void* decl);

    __try {
        auto** vtbl = *reinterpret_cast<void***>(declPtr);
        if (vtbl == nullptr) {
            return false;
        }
        // Mirror idDecl::LoadFromFile (0x00476B26 & 0x00476C6B..0x00476C9C) verbatim:
        // FreeData (+0xD8) -> SetText -> Parse (+0xC8) -> PostParse (+0x88) -> FreeText (+0x110).
        reinterpret_cast<FreeDataFn>(vtbl[0xD8 / 8])(declPtr);
        reinterpret_cast<SetTextFn>(moduleBase + kDeclSetTextRva)(declPtr, textPtr, textLen);
        const bool ok = reinterpret_cast<ParseFn>(vtbl[0xC8 / 8])(declPtr, virtualPath);
        reinterpret_cast<PostParseFn>(vtbl[0x88 / 8])(declPtr);
        reinterpret_cast<FreeTextFn>(vtbl[0x110 / 8])(declPtr);
        return ok;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadBlueFireDeclTextFromDisk(const char* declName, std::string* outText) {
    if (declName == nullptr || outText == nullptr) {
        return false;
    }
    outText->clear();
    wchar_t localApp[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return false;
    }
    std::wstring path(localApp, n);
    path += L"\\DOOMTheDarkAges\\SurvivalShield\\purga-art\\HellwalkerPurgaArt\\decls\\particle\\";
    for (const char* p = declName; *p != '\0'; ++p) {
        path.push_back(*p == '/' ? L'\\' : static_cast<wchar_t>(static_cast<unsigned char>(*p)));
    }
    path += L".decl";

    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER sz{};
    bool ok = false;
    if (GetFileSizeEx(h, &sz) != FALSE && sz.QuadPart > 8 && sz.QuadPart <= 512 * 1024) {
        std::string raw(static_cast<std::size_t>(sz.QuadPart), '\0');
        DWORD read = 0;
        if (ReadFile(h, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr) != FALSE &&
            read == raw.size()) {
            const std::size_t brace = raw.find('{');
            if (brace != std::string::npos) {
                *outText = raw.substr(brace);
                ok = !outText->empty();
            }
        }
    }
    CloseHandle(h);
    return ok;
}

void EnsureBlueFireDeclMapOnGameThread(std::uintptr_t moduleBase) noexcept {
    if (moduleBase == 0) {
        return;
    }
    {
        std::lock_guard lock(g_blueBurnMutex);
        if (g_blueFireDeclAttempted) {
            return;
        }
        g_blueFireDeclAttempted = true;
    }

    static constexpr const char* kVanillaNames[kBlueFirePairCount] = {
        "character/generic/on_fire_start_l",
        "character/generic/on_fire_fully_torso_s",
        "character/generic/on_fire_fully_torso_l",
        "character/generic/on_fire_fully_torso_stupid_huge",
        "character/generic/on_fire_fully_head_s",
        "character/generic/on_fire_fully_head_l",
        "character/generic/on_fire_fully_legs_s",
        "character/generic/on_fire_fully_legs_l",
        "character/generic/on_fire_embers_s",
        "character/generic/on_fire_boom",
        "character/generic/on_fire_warmup_torso_s",
        "character/generic/on_fire_warmup_head_s",
        "character/generic/on_fire_warmup_legs_s",
        "character/generic/on_fire_embers_warmup_s",
    };
    static constexpr const char* kBlueNames[kBlueFirePairCount] = {
        "character/generic/hellwalker_blue_fire_start_l",
        "character/generic/hellwalker_blue_fire_fully_torso_s",
        "character/generic/hellwalker_blue_fire_fully_torso_l",
        "character/generic/hellwalker_blue_fire_fully_torso_stupid_huge",
        "character/generic/hellwalker_blue_fire_fully_head_s",
        "character/generic/hellwalker_blue_fire_fully_head_l",
        "character/generic/hellwalker_blue_fire_fully_legs_s",
        "character/generic/hellwalker_blue_fire_fully_legs_l",
        "character/generic/hellwalker_blue_fire_embers_s",
        "character/generic/hellwalker_blue_fire_boom",
        "character/generic/hellwalker_blue_fire_warmup_torso_s",
        "character/generic/hellwalker_blue_fire_warmup_head_s",
        "character/generic/hellwalker_blue_fire_warmup_legs_s",
        "character/generic/hellwalker_blue_fire_embers_warmup_s",
    };

    BlueFireDeclPair resolved[kBlueFirePairCount]{};
    int count = 0;
    int parsedFromDisk = 0;
    int diskMiss = 0;
    int parseFail = 0;
    int vanNull = 0;
    int bluNull = 0;
    int rtZero = 0;
    for (std::size_t i = 0; i < kBlueFirePairCount; ++i) {
        void* van = TryFindDeclParticleSeh(moduleBase, kVanillaNames[i]);
        void* blu = TryFindDeclParticleSeh(moduleBase, kBlueNames[i]);
        if (van == nullptr) {
            ++vanNull;
            continue;
        }
        if (blu == nullptr || van == blu) {
            ++bluNull;
            continue;
        }
        std::int32_t rtStageCount = 0;
        const bool alreadyCompiled =
            SafeRead(static_cast<const char*>(blu) + kDeclParticleRuntimeStagesNumOffset,
                     &rtStageCount, sizeof(rtStageCount)) &&
            rtStageCount > 0 && rtStageCount <= 64;
        if (!alreadyCompiled) {
            std::string declText;
            if (!ReadBlueFireDeclTextFromDisk(kBlueNames[i], &declText)) {
                ++diskMiss;
                continue;
            }
            char vpath[256]{};
            snprintf(vpath, sizeof(vpath), "generated/decls/particle/%s.decl", kBlueNames[i]);
            if (!ParseBlueFireDeclFromTextSeh(moduleBase, blu, declText.c_str(),
                                              static_cast<int>(declText.size()), vpath)) {
                ++parseFail;
                continue;
            }
            ++parsedFromDisk;
            rtStageCount = 0;
            SafeRead(static_cast<const char*>(blu) + kDeclParticleRuntimeStagesNumOffset,
                     &rtStageCount, sizeof(rtStageCount));
        }
        if (rtStageCount <= 0 || rtStageCount > 64) {
            ++rtZero;
            continue;
        }
        resolved[count].vanillaDecl = van;
        resolved[count].blueDecl = blu;
        ++count;
    }

    {
        std::lock_guard lock(g_blueBurnMutex);
        for (int i = 0; i < count; ++i) {
            g_blueFirePairs[i] = resolved[i];
        }
        g_blueFireResolvedCount = count;
    }

    wchar_t line[256]{};
    swprintf_s(line,
               L"[blue-fire] resolved %d/%llu electric-blue particle decl pairs (parsedDisk=%d diskMiss=%d parseFail=%d vanNull=%d bluNull=%d rtZero=%d)",
               count, static_cast<unsigned long long>(kBlueFirePairCount),
               parsedFromDisk, diskMiss, parseFail, vanNull, bluNull, rtZero);
    LogLine(line);
}

const void* LookupBlueFireDecl(const void* vanillaDecl) noexcept {
    if (vanillaDecl == nullptr) {
        return nullptr;
    }
    std::lock_guard lock(g_blueBurnMutex);
    for (int i = 0; i < g_blueFireResolvedCount; ++i) {
        if (g_blueFirePairs[i].vanillaDecl == vanillaDecl) {
            return g_blueFirePairs[i].blueDecl;
        }
    }
    return nullptr;
}

void* ResolveLogicCtxHostEntity(void* logicCtx) noexcept {
    if (logicCtx == nullptr) {
        return nullptr;
    }
    void* inner = nullptr;
    void* hostObj = nullptr;
    void* entity = nullptr;
    if (!SafeRead(logicCtx, &inner, sizeof(inner)) || inner == nullptr ||
        !SafeRead(static_cast<const char*>(inner) + 0x30, &hostObj, sizeof(hostObj)) ||
        hostObj == nullptr ||
        !SafeRead(static_cast<const char*>(hostObj) + 0x20, &entity, sizeof(entity))) {
        return nullptr;
    }
    return entity;
}

bool IsEntityBlueBurning(void* entity) noexcept {
    if (entity == nullptr || g_blueBurnCount.load(std::memory_order_relaxed) == 0U) {
        return false;
    }
    std::lock_guard lock(g_blueBurnMutex);
    return g_blueBurnEntities.find(entity) != g_blueBurnEntities.end();
}

void RecolorSpawnedFireLightsBlueSeh(std::uintptr_t moduleBase,
                                     void* logicCtx,
                                     void* userData,
                                     int* outRecolored) noexcept {
    if (outRecolored != nullptr) {
        *outRecolored = 0;
    }
    if (moduleBase == 0 || logicCtx == nullptr || userData == nullptr) {
        return;
    }
    void* lightList = nullptr;
    if (!SafeRead(userData, &lightList, sizeof(lightList)) || lightList == nullptr) {
        return;
    }
    const std::uint64_t* handlesData = nullptr;
    std::int32_t numHandles = 0;
    if (!SafeRead(lightList, &handlesData, sizeof(handlesData)) || handlesData == nullptr ||
        !SafeRead(static_cast<const char*>(lightList) + 8, &numHandles, sizeof(numHandles)) ||
        numHandles <= 0 || numHandles > 64) {
        return;
    }

    using GetWorldFn = void*(__fastcall*)(void* ctx);
    using IsValidLightFn = bool(__fastcall*)(void* mgr, std::uint64_t handle);
    using GetRenderLightFn = void*(__fastcall*)(void* mgr, std::uint64_t handle);
    using MarkLightDirtyFn = void(__fastcall*)(void* renderLight);

    int recolored = 0;
    __try {
        void* world = reinterpret_cast<GetWorldFn>(moduleBase + kLogicCtxGetWorldRva)(logicCtx);
        if (world == nullptr) {
            return;
        }
        void* logicFxMgr = static_cast<char*>(world) + kLogicFxMgrWorldOffset;
        auto isValidFn = reinterpret_cast<IsValidLightFn>(moduleBase + kIsValidLightHandleRva);
        auto getLightFn = reinterpret_cast<GetRenderLightFn>(moduleBase + kGetRenderLightRva);
        auto markDirtyFn = reinterpret_cast<MarkLightDirtyFn>(moduleBase + kMarkLightDirtyRva);

        for (std::int32_t i = 0; i < numHandles; ++i) {
            const std::uint64_t handle = handlesData[i];
            if (handle == 0ULL || !isValidFn(logicFxMgr, handle)) {
                continue;
            }
            void* renderLight = getLightFn(logicFxMgr, handle);
            if (renderLight == nullptr) {
                continue;
            }
            auto* rgba = reinterpret_cast<float*>(
                static_cast<char*>(renderLight) + kRenderLightColorOffset);
            // Recolor ONLY warm/orange burn lights so shock/pin/other lights stay untouched.
            if (rgba[0] > 0.45F && rgba[0] > rgba[2] * 1.4F) {
                rgba[0] = 0.04F;
                rgba[1] = 0.45F;
                rgba[2] = 1.00F;
                rgba[3] = 1.00F;
                markDirtyFn(renderLight);
                ++recolored;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    if (outRecolored != nullptr) {
        *outRecolored = recolored;
    }
}

using LogicSpawnFxFn = void(__fastcall*)(void* logicCtx,
                                         const void* opts,
                                         void* callback,
                                         void* userData,
                                         void* outHandles,
                                         std::int64_t dur);

void __fastcall SlotDetour_LogicSpawnFx(void* logicCtx,
                                        const void* opts,
                                        void* callback,
                                        void* userData,
                                        void* outHandles,
                                        std::int64_t dur) {
    auto original = reinterpret_cast<LogicSpawnFxFn>(g_trampolineLogicSpawnFx);
    if (g_blueBurnCount.load(std::memory_order_relaxed) == 0U ||
        logicCtx == nullptr || userData == nullptr) {
        original(logicCtx, opts, callback, userData, outHandles, dur);
        return;
    }

    void* hostEntity = ResolveLogicCtxHostEntity(logicCtx);
    if (!IsEntityBlueBurning(hostEntity)) {
        original(logicCtx, opts, callback, userData, outHandles, dur);
        return;
    }

    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto cbAddr = reinterpret_cast<std::uintptr_t>(callback);

    if (moduleBase != 0 && cbAddr == moduleBase + kSpawnParticleCallbackRva) {
        EnsureBlueFireDeclMapOnGameThread(moduleBase);
        const void* origDecl = nullptr;
        if (SafeRead(static_cast<const char*>(userData) + 0x08, &origDecl, sizeof(origDecl))) {
            const void* blueDecl = LookupBlueFireDecl(origDecl);
            if (blueDecl != nullptr) {
                float savedColor[4] = {1.0F, 1.0F, 1.0F, 1.0F};
                bool swappedColor = false;
                if (SafeRead(static_cast<const char*>(userData) + 0x10, savedColor, sizeof(savedColor)) &&
                    savedColor[0] > 0.70F && savedColor[2] < 0.35F &&
                    (savedColor[0] - savedColor[2]) > 0.40F) {
                    const float neutral[4] = {1.0F, 1.0F, 1.0F, savedColor[3]};
                    std::memcpy(static_cast<char*>(userData) + 0x10, neutral, sizeof(neutral));
                    swappedColor = true;
                }
                *reinterpret_cast<const void**>(static_cast<char*>(userData) + 0x08) = blueDecl;
                original(logicCtx, opts, callback, userData, outHandles, dur);
                *reinterpret_cast<const void**>(static_cast<char*>(userData) + 0x08) = origDecl;
                if (swappedColor) {
                    std::memcpy(static_cast<char*>(userData) + 0x10, savedColor, sizeof(savedColor));
                }
                const unsigned n = g_blueFireParticleSwaps.fetch_add(1U, std::memory_order_relaxed) + 1U;
                if (n <= 12U) {
                    wchar_t line[160]{};
                    swprintf_s(line,
                               L"[blue-fire] particle swap #%u -> electric blue (ent=0x%llX)",
                               n, static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(hostEntity)));
                    LogLine(line);
                }
                return;
            }
        }
    }

    original(logicCtx, opts, callback, userData, outHandles, dur);

    if (moduleBase != 0 && cbAddr == moduleBase + kSpawnLightCallbackRva) {
        int recolored = 0;
        RecolorSpawnedFireLightsBlueSeh(moduleBase, logicCtx, userData, &recolored);
        if (recolored > 0) {
            const unsigned n = g_blueFireLightRecolors.fetch_add(1U, std::memory_order_relaxed) + 1U;
            if (n <= 12U) {
                wchar_t line[160]{};
                swprintf_s(line,
                           L"[blue-fire] light recolor #%u (%d light(s) -> electric blue, ent=0x%llX)",
                           n, recolored,
                           static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(hostEntity)));
                LogLine(line);
            }
        }
    }
}

const wchar_t* StartOrRefreshBurnVfx(void* aiEntity, float maxHealth) {
    if (aiEntity == nullptr) {
        return L"none";
    }

    // Mark entity for Hellwalker-exclusive Blue Fire BEFORE activating LogicFX burn
    // so LogicNodeSpawnFX_Execute intercepts both immediate and ticked spawns.
    bool alreadyBlue = false;
    {
        std::lock_guard lock(g_blueBurnMutex);
        alreadyBlue = (g_blueBurnEntities.find(aiEntity) != g_blueBurnEntities.end());
        g_blueBurnEntities.insert(aiEntity);
        g_blueBurnCount.store(g_blueBurnEntities.size(), std::memory_order_relaxed);
    }

    // If the demon was already burning with vanilla orange fire (e.g., Flail /
    // Incendiary Shotgun), deactivate first so ai/generic/status replaces the
    // orange emitters & lights cleanly with Hellwalker Blue Fire.
    if (!alreadyBlue) {
        TryTriggerLogicBurnVfx(aiEntity, false, kLogicFxBurnTierFull);
    }

    // Use LogicFX burn only (skip legacy FX_MAN_ON_FIRE which adds Eternal orange
    // flames on 5 legacy demons on top of our Blue Fire).
    const bool logicOk = TryTriggerLogicBurnVfx(aiEntity, true, kLogicFxBurnTierFull);
    if (!logicOk) {
        if (!alreadyBlue) {
            std::lock_guard lock(g_blueBurnMutex);
            g_blueBurnEntities.erase(aiEntity);
            g_blueBurnCount.store(g_blueBurnEntities.size(), std::memory_order_relaxed);
        }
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
                entry.logicActive = true;
                entry.fxActive = false;
                updated = true;
                break;
            }
        }
        if (!updated && g_activeBurnVfx.size() < kMaxActiveBurnVfx) {
            g_activeBurnVfx.push_back(ActiveBurnVfx{
                aiEntity, maxHealth, expiresAt, true, false});
        }
        g_activeBurnVfxCount.store(g_activeBurnVfx.size(), std::memory_order_relaxed);
    }

    return L"blue-logic";
}

void StopBurnVfxEntryOnGameThread(const ActiveBurnVfx& entry) {
    if (entry.entity == nullptr) {
        return;
    }
    {
        std::lock_guard lock(g_blueBurnMutex);
        g_blueBurnEntities.erase(entry.entity);
        g_blueBurnCount.store(g_blueBurnEntities.size(), std::memory_order_relaxed);
    }
    if (!g_storyModeActive.load(std::memory_order_relaxed)) {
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
}

void StopBurnVfxForEntity(void* aiEntity) {
    if (aiEntity == nullptr) {
        return;
    }
    if (g_blueBurnCount.load(std::memory_order_relaxed) != 0U) {
        std::lock_guard lock(g_blueBurnMutex);
        if (g_blueBurnEntities.erase(aiEntity) > 0U) {
            g_blueBurnCount.store(g_blueBurnEntities.size(), std::memory_order_relaxed);
        }
    }
    if (g_activeBurnVfxCount.load(std::memory_order_relaxed) == 0U) {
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
                SyncShieldSawReticleColor(false);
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
            SyncShieldSawReticleColor(false);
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
    // In DLC1 (Revelations) the player wields the Chain Spear, whose slash-parries
    // and perfect dodges are already credited via SlotDetour_MeterAddCharge.
    const int gt = g_lastLoggedGameType.load(std::memory_order_relaxed);
    if (gt == kGameTypeDlc1 || gt == kGameTypeRipatoriumDlc) {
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
// Returns float meleeChargeAwarded (frequently 0.0f on real parries when melee charge
// is full or the parried attack does not award melee charge!). Verified directly in
// 0x01AD78DD / 0x01AD78FA / 0x01AD791A / 0x01AD85F7: every real parry updates one or
// more of the mechanic's parry timestamps (+0x30, +0x38, +0x2C0, +0x318), whereas
// early-exit/failed parry checks jump straight to 0x01AD8A78 without modifying them.
using ShieldParryFn = float(__fastcall*)(void* mechanic, void* attacker, void* inflictor,
                                         void* damageDecl, void* parryInfo, bool flag6);
std::atomic<long long> g_lastParryCreditMs{-100000};

float __fastcall SlotDetour_ShieldParry(void* mechanic, void* attacker, void* inflictor,
                                        void* damageDecl, void* parryInfo, bool flag6) {
    std::int64_t t30Before = 0, t38Before = 0, t2c0Before = 0, t318Before = 0;
    bool hasBefore = false;
    if (mechanic != nullptr) {
        const auto* base = static_cast<const char*>(mechanic);
        hasBefore = SafeRead(base + 0x30, &t30Before, sizeof(t30Before)) &&
                    SafeRead(base + 0x38, &t38Before, sizeof(t38Before)) &&
                    SafeRead(base + 0x2C0, &t2c0Before, sizeof(t2c0Before)) &&
                    SafeRead(base + 0x318, &t318Before, sizeof(t318Before));
    }

    const float result = reinterpret_cast<ShieldParryFn>(g_trampolineParry)(
        mechanic, attacker, inflictor, damageDecl, parryInfo, flag6);

    if (g_storyModeActive.load(std::memory_order_relaxed)) {
        DrainExpiredBurnVfx();
        bool stateUpdated = false;
        if (hasBefore && mechanic != nullptr) {
            std::int64_t t30After = 0, t38After = 0, t2c0After = 0, t318After = 0;
            const auto* base = static_cast<const char*>(mechanic);
            if (SafeRead(base + 0x30, &t30After, sizeof(t30After)) &&
                SafeRead(base + 0x38, &t38After, sizeof(t38After)) &&
                SafeRead(base + 0x2C0, &t2c0After, sizeof(t2c0After)) &&
                SafeRead(base + 0x318, &t318After, sizeof(t318After))) {
                stateUpdated = (t30After != t30Before) || (t38After != t38Before) ||
                               (t2c0After != t2c0Before) || (t318After != t318Before);
            }
        }
        const unsigned idx = g_rawParry.fetch_add(1, std::memory_order_relaxed);
        if (idx < 32U) {
            wchar_t line[180]{};
            swprintf_s(line, L"[parry-raw] #%u ret=%.3f updated=%d attacker=0x%p",
                       idx + 1U, static_cast<double>(result), stateUpdated ? 1 : 0, attacker);
            LogLine(line);
        }
        if (result > 0.0F || stateUpdated) {
            const ULONGLONG now = GetTickCount64();
            long long prev = g_lastParryCreditMs.load(std::memory_order_relaxed);
            if (now - prev >= 350ULL &&
                g_lastParryCreditMs.compare_exchange_strong(
                    prev, static_cast<long long>(now), std::memory_order_relaxed)) {
                TryCreditParry(result > 0.0F ? 1ULL : 2ULL);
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

// --- Purga Mode (v3.0): Difficulty Selection, Save Slot Tracking & Boss Twin Spawner ---

using CampaignSetDifficultyFn = std::uint8_t(__fastcall*)(void* cmd);
using SpawnAiInternalFn = void*(__fastcall*)(void* encMgr,
                                             void* spawnData,
                                             void* targetSpawner,
                                             void* extraParam,
                                             std::uint64_t spawnFlags,
                                             std::uint64_t arg6,
                                             std::uint64_t arg7);
using SpawnSingleEmpoweredAiFn = std::uint64_t(__fastcall*)(void* encMgr,
                                                            std::uint64_t aiType,
                                                            void* spawnGroup,
                                                            void* targetSpawner,
                                                            void* label,
                                                            std::int32_t empoweredType,
                                                            std::uint64_t arg7,
                                                            std::uint64_t arg8,
                                                            std::uint64_t arg9,
                                                            std::uint64_t arg10);
using GetActiveSaveSlotNameFn = const char*(__fastcall*)(void* saveMgr, std::int32_t userId);
using ApplyEmpoweredUpgradeFn = void(__fastcall*)(void* encMgr, void* ai, std::int32_t empoweredType);
using EntityGetNameFn = const char*(__fastcall*)(void* entity);

bool ReadPrimaryLocalUserId(std::uintptr_t moduleBase, std::int32_t* outUserId) noexcept {
    if (outUserId == nullptr || moduleBase == 0) {
        return false;
    }
    *outUserId = 0;
    const void* userMgr = nullptr;
    const void* p1 = nullptr;
    const void* p2 = nullptr;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kLocalUserMgrPtrRva), &userMgr, sizeof(userMgr)) ||
        userMgr == nullptr ||
        !SafeRead(static_cast<const char*>(userMgr) + 0x18, &p1, sizeof(p1)) || p1 == nullptr ||
        !SafeRead(static_cast<const char*>(p1) + 0x08, &p2, sizeof(p2)) || p2 == nullptr) {
        return false;
    }
    std::int32_t uid = 0;
    if (!SafeRead(static_cast<const char*>(p2) + 0x04, &uid, sizeof(uid))) {
        return false;
    }
    *outUserId = uid;
    return true;
}

bool CallGetActiveSaveSlotNameSeh(std::uintptr_t moduleBase,
                                  std::int32_t userId,
                                  char* outBuf,
                                  std::size_t outBufSize) noexcept {
    if (moduleBase == 0 || outBuf == nullptr || outBufSize < 2U) {
        return false;
    }
    outBuf[0] = '\0';
    void* saveMgr = nullptr;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kSaveGameMgrPtrRva),
                  &saveMgr, sizeof(saveMgr)) ||
        saveMgr == nullptr) {
        return false;
    }
    const char* raw = nullptr;
    __try {
        auto fn = reinterpret_cast<GetActiveSaveSlotNameFn>(moduleBase + kGetActiveSaveSlotNameRva);
        raw = fn(saveMgr, userId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (raw == nullptr) {
        return false;
    }
    char temp[128]{};
    if (!SafeRead(raw, temp, sizeof(temp) - 1U)) {
        return false;
    }
    std::size_t len = 0;
    while (len + 1U < outBufSize && len < sizeof(temp) - 1U && temp[len] != '\0') {
        const auto ch = static_cast<unsigned char>(temp[len]);
        if (ch < 0x20U || ch > 0x7EU) {
            outBuf[0] = '\0';
            return false;
        }
        outBuf[len] = temp[len];
        ++len;
    }
    outBuf[len] = '\0';
    return len > 0U;
}

bool ReadActiveSaveSlotNameBuf(char* outBuf, std::size_t outBufSize) noexcept {
    if (outBuf == nullptr || outBufSize < 2U) {
        return false;
    }
    outBuf[0] = '\0';
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return false;
    }
    std::int32_t userId = 0;
    if (!ReadPrimaryLocalUserId(moduleBase, &userId)) {
        return false;
    }
    return CallGetActiveSaveSlotNameSeh(moduleBase, userId, outBuf, outBufSize);
}

std::string ReadActiveSaveSlotName() {
    char buf[128]{};
    if (!ReadActiveSaveSlotNameBuf(buf, sizeof(buf))) {
        return {};
    }
    return std::string(buf);
}

int ParseAutosaveSlotNumber(const char* slotName) noexcept {
    if (slotName == nullptr) {
        return -1;
    }
    constexpr const char kPrefix[] = "AUTOSAVE";
    for (int i = 0; i < 8; ++i) {
        char c = slotName[i];
        if (c == '\0') {
            return -1;
        }
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
        if (c != kPrefix[i]) {
            return -1;
        }
    }
    if (slotName[8] < '0' || slotName[8] > '9') {
        return -1;
    }
    int val = 0;
    for (int i = 8; slotName[i] != '\0'; ++i) {
        const char ch = slotName[i];
        if (ch < '0' || ch > '9') {
            return -1;
        }
        val = val * 10 + (ch - '0');
        if (val > 99) {
            return -1;
        }
    }
    return val;
}

void ClearExtraSlotCollectibleBlockSeh(std::uintptr_t moduleBase,
                                       ExtraSlotCollectibleBlock* block) noexcept {
    if (block == nullptr) {
        return;
    }
    using HeapFreeFn = void(__fastcall*)(void* heapMgr, void* ptr, std::uint32_t alignTag);
    void* heapMgr = nullptr;
    void** heapVtable = nullptr;
    if (moduleBase != 0 &&
        SafeRead(reinterpret_cast<const void*>(moduleBase + kHeapManagerPtrRva),
                 &heapMgr, sizeof(heapMgr)) &&
        heapMgr != nullptr) {
        SafeRead(heapMgr, &heapVtable, sizeof(heapVtable));
    }
    __try {
        for (int i = 0; i < 19; ++i) {
            IdTechCollectibleList& list = block->categories[i];
            const auto allocFlags = static_cast<std::uint8_t>((list.flags >> 24U) & 0xFFU);
            if (list.ptr != nullptr &&
                (allocFlags == 0U || allocFlags == 3U || allocFlags == 4U) &&
                heapMgr != nullptr && heapVtable != nullptr &&
                heapVtable[0x40 / sizeof(void*)] != nullptr) {
                reinterpret_cast<HeapFreeFn>(heapVtable[0x40 / sizeof(void*)])(
                    heapMgr, list.ptr, 0x10U);
            }
            list.ptr = nullptr;
            list.num = 0;
            list.size = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

using CollectibleClearPerSlotFn = void(__fastcall*)(void* collectibleMgr);
using CollectibleGetCurrentSlotListFn = void*(__fastcall*)(void* collectibleMgr);

void __fastcall SlotDetour_CollectibleClearPerSlot(void* collectibleMgr) {
    auto original = reinterpret_cast<CollectibleClearPerSlotFn>(g_trampolineCollClear);
    original(collectibleMgr);
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    for (int i = 0; i < kMaxExtraCollectibleSlots; ++i) {
        ClearExtraSlotCollectibleBlockSeh(moduleBase, &g_extraSlotCollectibles[i]);
    }
}

void* __fastcall SlotDetour_CollectibleGetCurrentSlotList(void* collectibleMgr) {
    char slotBuf[64]{};
    if (ReadActiveSaveSlotNameBuf(slotBuf, sizeof(slotBuf))) {
        const int slotNum = ParseAutosaveSlotNumber(slotBuf);
        if (slotNum >= kExtraCollectibleFirstSlot &&
            slotNum < kExtraCollectibleFirstSlot + kMaxExtraCollectibleSlots) {
            const int idx = slotNum - kExtraCollectibleFirstSlot;
            if (!g_extraSlotCollectibleLogged[idx].exchange(true, std::memory_order_relaxed)) {
                wchar_t line[160]{};
                swprintf_s(line,
                           L"[slots] dedicated collectible table active for AUTOSAVE%d",
                           slotNum);
                LogLine(line);
            }
            return &g_extraSlotCollectibles[idx];
        }
    }
    auto original = reinterpret_cast<CollectibleGetCurrentSlotListFn>(g_trampolineCollSlot);
    return original(collectibleMgr);
}

bool CallEntityGetNameSeh(void* entity, char* outBuf, std::size_t outBufSize) noexcept {
    if (entity == nullptr || outBuf == nullptr || outBufSize < 2U) {
        return false;
    }
    outBuf[0] = '\0';
    std::uintptr_t vtable = 0;
    std::uintptr_t fnAddr = 0;
    if (!SafeRead(entity, &vtable, sizeof(vtable)) || vtable == 0 ||
        !SafeRead(reinterpret_cast<const void*>(vtable + kEntityGetNameVtableOffset),
                  &fnAddr, sizeof(fnAddr)) ||
        fnAddr == 0) {
        return false;
    }
    const char* raw = nullptr;
    __try {
        raw = reinterpret_cast<EntityGetNameFn>(fnAddr)(entity);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (raw == nullptr) {
        return false;
    }
    char temp[256]{};
    if (!SafeRead(raw, temp, sizeof(temp) - 1U)) {
        return false;
    }
    std::size_t len = 0;
    while (len + 1U < outBufSize && len < sizeof(temp) - 1U && temp[len] != '\0') {
        const auto ch = static_cast<unsigned char>(temp[len]);
        if (ch < 0x20U || ch > 0x7EU) {
            outBuf[0] = '\0';
            return false;
        }
        outBuf[len] = temp[len];
        ++len;
    }
    outBuf[len] = '\0';
    return len > 0U;
}

bool CallApplyEmpoweredUpgradeSeh(std::uintptr_t moduleBase,
                                  void* encMgr,
                                  void* ai,
                                  std::int32_t empoweredType) noexcept {
    if (moduleBase == 0 || encMgr == nullptr || ai == nullptr || empoweredType == 0) {
        return false;
    }
    __try {
        auto fn = reinterpret_cast<ApplyEmpoweredUpgradeFn>(moduleBase + kApplyEmpoweredUpgradeRva);
        fn(encMgr, ai, empoweredType);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SwapTargetSpawnerInt32Seh(void* targetSpawner,
                               std::size_t offset,
                               std::int32_t newValue,
                               std::int32_t* outOldValue) noexcept {
    if (targetSpawner == nullptr || outOldValue == nullptr) {
        return false;
    }
    auto* ptr = reinterpret_cast<std::int32_t*>(static_cast<char*>(targetSpawner) + offset);
    if (!SafeRead(ptr, outOldValue, sizeof(*outOldValue))) {
        return false;
    }
    __try {
        *ptr = newValue;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void RestoreTargetSpawnerInt32Seh(void* targetSpawner,
                                  std::size_t offset,
                                  std::int32_t oldValue) noexcept {
    if (targetSpawner == nullptr) {
        return;
    }
    auto* ptr = reinterpret_cast<std::int32_t*>(static_cast<char*>(targetSpawner) + offset);
    __try {
        *ptr = oldValue;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void* CallSpawnAiInternalSeh(std::uintptr_t trampAddr,
                             void* encMgr,
                             void* spawnData,
                             void* targetSpawner,
                             void* extraParam,
                             std::uint64_t spawnFlags,
                             std::uint64_t arg6,
                             std::uint64_t arg7) noexcept {
    if (trampAddr == 0) {
        return nullptr;
    }
    __try {
        return reinterpret_cast<SpawnAiInternalFn>(trampAddr)(
            encMgr, spawnData, targetSpawner, extraParam, spawnFlags, arg6, arg7);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool WriteCampaignDiffFieldSeh(void* cmd, std::int32_t value) noexcept {
    if (cmd == nullptr) {
        return false;
    }
    auto* ptr = reinterpret_cast<std::int32_t*>(static_cast<char*>(cmd) + kCampaignSetDiffFieldOffset);
    __try {
        *ptr = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void RefreshPurgaModeState(bool storyActive) {
    const int gt = g_lastLoggedGameType.load(std::memory_order_relaxed);
    // Purga Mode is strictly scoped to vanilla story campaign (GAME_TYPE_CAMPAIGN).
    const bool vanillaCampaignPlayable = storyActive && (gt == kGameTypeCampaign);
    const std::string activeSlot = ReadActiveSaveSlotName();

    if (vanillaCampaignPlayable && !activeSlot.empty()) {
        bool appliedPurga = false;
        if (g_purgaSlots.ConsumePendingIfApplicable(activeSlot, &appliedPurga)) {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga] bound new campaign slot='%S' -> %s (saved to purga_slots.json)",
                       activeSlot.c_str(), appliedPurga ? L"PURGA_ON" : L"PURGA_OFF");
            LogLine(line);
        }
    }

    const bool slotIsPurga = !activeSlot.empty()
                                 ? g_purgaSlots.IsSlotPurga(activeSlot)
                                 : g_purgaSlots.HasPendingNewGamePurga();
    const bool activeNow = vanillaCampaignPlayable && slotIsPurga;
    g_purgaModeActive.store(activeNow, std::memory_order_relaxed);

    const int activeInt = activeNow ? 1 : 0;
    bool shouldLog = false;
    {
        std::lock_guard lock(g_purgaLogMutex);
        if (activeInt != g_lastLoggedPurgaActive ||
            (vanillaCampaignPlayable && activeSlot != g_lastLoggedPurgaSlot)) {
            g_lastLoggedPurgaActive = activeInt;
            g_lastLoggedPurgaSlot = activeSlot;
            shouldLog = true;
        }
    }
    if (shouldLog) {
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[purga] state=%s slot='%S' gameType=%d vanillaCampaign=%d",
                   activeNow ? L"PURGA_ACTIVE" : L"OFF",
                   activeSlot.empty() ? "(none)" : activeSlot.c_str(),
                   gt, vanillaCampaignPlayable ? 1 : 0);
        LogLine(line);
    }
}

std::uint8_t __fastcall SlotDetour_CampaignSetDifficulty(void* cmd) {
    auto original = reinterpret_cast<CampaignSetDifficultyFn>(g_trampolineCampaignDiff);
    if (cmd == nullptr) {
        return original(cmd);
    }

    std::int32_t diff = -1;
    if (!SafeRead(static_cast<const char*>(cmd) + kCampaignSetDiffFieldOffset, &diff, sizeof(diff))) {
        return original(cmd);
    }

    const std::string activeSlot = ReadActiveSaveSlotName();
    if (diff == kDifficultyPurgaSentinel) {
        g_purgaSlots.SetPendingNewGamePurga(true);
        if (!activeSlot.empty()) {
            g_purgaSlots.SetSlotPurga(activeSlot, true);
        }
        {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga] difficulty selected: PURGA (DIFFICULTY_NIGHTMARE_PLUS=6 -> Nightmare=3), slot='%S'",
                       activeSlot.empty() ? "(pending)" : activeSlot.c_str());
            LogLine(line);
        }
        // Forward to the engine as vanilla DIFFICULTY_NIGHTMARE (3) so save files
        // remain 100% vanilla-compatible on disk, then restore the command field.
        WriteCampaignDiffFieldSeh(cmd, kDifficultyNightmare);
        const std::uint8_t result = original(cmd);
        WriteCampaignDiffFieldSeh(cmd, kDifficultyPurgaSentinel);
        return result;
    }

    if (diff >= 0 && diff <= 5) {
        g_purgaSlots.SetPendingNewGamePurga(false);
        if (!activeSlot.empty()) {
            g_purgaSlots.SetSlotPurga(activeSlot, false);
        }
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[purga] standard difficulty selected (%d) -> Purga OFF for slot='%S'",
                   diff, activeSlot.empty() ? "(pending)" : activeSlot.c_str());
        LogLine(line);
    }
    return original(cmd);
}

std::uint64_t __fastcall SlotDetour_SpawnSingleEmpoweredAI(void* encMgr,
                                                           std::uint64_t aiType,
                                                           void* spawnGroup,
                                                           void* targetSpawner,
                                                           void* label,
                                                           std::int32_t empoweredType,
                                                           std::uint64_t arg7,
                                                           std::uint64_t arg8,
                                                           std::uint64_t arg9,
                                                           std::uint64_t arg10) {
    auto original = reinterpret_cast<SpawnSingleEmpoweredAiFn>(g_trampolineSpawnEmpowered);
    const std::int32_t prevType = tl_empoweredType;
    void* prevTwin = tl_pendingEmpoweredTwin;
    ++tl_empoweredSpawnDepth;
    tl_empoweredType = empoweredType;
    tl_pendingEmpoweredTwin = nullptr;

    const std::uint64_t ret = original(
        encMgr, aiType, spawnGroup, targetSpawner, label, empoweredType, arg7, arg8, arg9, arg10);

    void* twinToEmpower = tl_pendingEmpoweredTwin;
    --tl_empoweredSpawnDepth;
    tl_empoweredType = prevType;
    tl_pendingEmpoweredTwin = prevTwin;

    if (twinToEmpower != nullptr && empoweredType != 0 && g_purgaModeActive.load(std::memory_order_relaxed)) {
        const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        const bool ok = CallApplyEmpoweredUpgradeSeh(moduleBase, encMgr, twinToEmpower, empoweredType);
        wchar_t line[192]{};
        swprintf_s(line,
                   L"[purga] ApplyEmpoweredUpgrade(type=%d) on twin=0x%llX -> %s",
                   empoweredType,
                   static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(twinToEmpower)),
                   ok ? L"OK" : L"FAILED");
        LogLine(line);
    }
    return ret;
}

// Canonical idEntity::GetEntityDefName() (verified Update 5 @ 0x00EA1E80 / 0x00EA1E90):
//   [[entity + 0x40] + 0x30] -> idDeclEntityDef*, name string pointer at +0x08.
// Always returns canonical slash paths like "ai/behemoth/vagary_boss" or
// "ai/heavy/champion/mancubus_fire" regardless of map spawner instance names.
bool ReadEntityDefNameSeh(void* entity, char* outBuf, std::size_t outBufSize) noexcept {
    if (entity == nullptr || outBuf == nullptr || outBufSize < 2U) {
        return false;
    }
    outBuf[0] = '\0';
    void* stateBlock = nullptr;
    if (!SafeRead(static_cast<const char*>(entity) + 0x40, &stateBlock, sizeof(stateBlock)) ||
        stateBlock == nullptr) {
        return false;
    }
    void* entityDef = nullptr;
    if (!SafeRead(static_cast<const char*>(stateBlock) + 0x30, &entityDef, sizeof(entityDef)) ||
        entityDef == nullptr) {
        return false;
    }
    const char* namePtr = nullptr;
    if (!SafeRead(static_cast<const char*>(entityDef) + 0x08, &namePtr, sizeof(namePtr)) ||
        namePtr == nullptr) {
        return false;
    }
    char temp[256]{};
    const std::size_t maxCopy = std::min<std::size_t>(outBufSize - 1U, sizeof(temp) - 1U);
    if (!SafeRead(namePtr, temp, maxCopy)) {
        // Fallback byte-by-byte near page boundaries.
        std::size_t len = 0;
        while (len < maxCopy) {
            char ch = '\0';
            if (!SafeRead(namePtr + len, &ch, 1U) || ch == '\0') {
                break;
            }
            if (static_cast<unsigned char>(ch) < 0x20U || static_cast<unsigned char>(ch) > 0x7EU) {
                outBuf[0] = '\0';
                return false;
            }
            outBuf[len++] = ch;
        }
        outBuf[len] = '\0';
        return len > 0U;
    }
    std::size_t len = 0;
    while (len < maxCopy && temp[len] != '\0') {
        const auto ch = static_cast<unsigned char>(temp[len]);
        if (ch < 0x20U || ch > 0x7EU) {
            outBuf[0] = '\0';
            return false;
        }
        outBuf[len] = temp[len];
        ++len;
    }
    outBuf[len] = '\0';
    return len > 0U;
}

using ManagedPtrAssignFn = void(__fastcall*)(void* managedPtr, void* entity);

bool CallManagedPtrAssignSeh(std::uintptr_t moduleBase,
                             void* managedPtr,
                             void* entity) noexcept {
    if (moduleBase == 0 || managedPtr == nullptr) {
        return false;
    }
    __try {
        reinterpret_cast<ManagedPtrAssignFn>(moduleBase + kManagedClassPtrAssignRva)(
            managedPtr, entity);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

using TargetSpawnEntityFn = void*(__fastcall*)(void* targetSpawner,
                                               std::int32_t spawnIndex,
                                               void* spawnGroup,
                                               void* overrideSpawner,
                                               std::uint8_t flag);

void* CallTargetSpawnEntitySeh(std::uintptr_t trampAddr,
                               void* targetSpawner,
                               std::int32_t spawnIndex,
                               void* spawnGroup,
                               void* overrideSpawner,
                               std::uint8_t flag) noexcept {
    if (trampAddr == 0) {
        return nullptr;
    }
    __try {
        return reinterpret_cast<TargetSpawnEntityFn>(trampAddr)(
            targetSpawner, spawnIndex, spawnGroup, overrideSpawner, flag);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool ShouldClonePurgaEntity(void* aiEntity,
                            bool isEmpowered,
                            bool requireAiPrefix,
                            const wchar_t* srcTag,
                            char* outDef,
                            std::size_t defCap,
                            char* outInst,
                            std::size_t instCap) {
    if (outDef != nullptr && defCap > 0U) {
        outDef[0] = '\0';
    }
    if (outInst != nullptr && instCap > 0U) {
        outInst[0] = '\0';
    }
    if (aiEntity == nullptr) {
        return false;
    }

    char defBuf[256]{};
    char instBuf[256]{};
    const bool hasDef = ReadEntityDefNameSeh(aiEntity, defBuf, sizeof(defBuf));
    const bool hasInst = CallEntityGetNameSeh(aiEntity, instBuf, sizeof(instBuf));
    if (outDef != nullptr && defCap > 0U) {
        strncpy_s(outDef, defCap, defBuf, _TRUNCATE);
    }
    if (outInst != nullptr && instCap > 0U) {
        strncpy_s(outInst, instCap, instBuf, _TRUNCATE);
    }
    if (!hasDef && !hasInst) {
        return false;
    }

    const std::string normDef = hasDef ? NormalizePurgaEntityName(defBuf) : std::string{};
    if (requireAiPrefix) {
        // Direct idTarget_Spawn::SpawnEntity can spawn non-AI map objects (props,
        // pickups, triggers); strictly restrict direct twin cloning to AI defs
        // (both canonical "ai/..." and map-inlined "ai3_ai_..." / "..._ai_...").
        const bool isAiDef =
            (normDef.size() >= 3U && normDef.compare(0, 3, "ai/") == 0) ||
            (normDef.size() >= 4U && normDef.compare(0, 4, "ai3_") == 0) ||
            (normDef.find("_ai_") != std::string::npos);
        if (!isAiDef) {
            return false;
        }
    }

    const bool shouldClone = hasDef
        ? ShouldClonePurgaBoss(defBuf, isEmpowered)
        : ShouldClonePurgaBoss(instBuf, isEmpowered);

    {
        std::string obsKey = !normDef.empty() ? normDef : NormalizePurgaEntityName(instBuf);
        if (obsKey.empty()) {
            obsKey = hasDef ? defBuf : instBuf;
        }
        bool logObs = false;
        {
            std::lock_guard lock(g_purgaLogMutex);
            if (g_purgaObsSeen.size() < kPurgaObsMaxUnique && g_purgaObsSeen.insert(obsKey).second) {
                logObs = true;
            }
        }
        if (logObs) {
            wchar_t line[384]{};
            swprintf_s(line,
                       L"[purga-obs] def='%S' inst='%S' empowered=%d clone=%d src=%s",
                       hasDef ? defBuf : "(none)",
                       hasInst ? instBuf : "(none)",
                       isEmpowered ? 1 : 0,
                       shouldClone ? 1 : 0,
                       srcTag != nullptr ? srcTag : L"?");
            LogLine(line);
        }
    }
    return shouldClone;
}

void* __fastcall SlotDetour_SpawnAIInternal(void* encMgr,
                                            void* spawnData,
                                            void* targetSpawner,
                                            void* extraParam,
                                            std::uint64_t spawnFlags,
                                            std::uint64_t arg6,
                                            std::uint64_t arg7) {
    auto original = reinterpret_cast<SpawnAiInternalFn>(g_trampolineSpawnAi);
    const bool prevInEnc = tl_inEncounterSpawnAi;
    tl_inEncounterSpawnAi = true;
    void* originalAi = original(encMgr, spawnData, targetSpawner, extraParam, spawnFlags, arg6, arg7);
    if (originalAi == nullptr || tl_inPurgaTwinSpawn) {
        tl_inEncounterSpawnAi = prevInEnc;
        return originalAi;
    }
    if (!g_purgaModeActive.load(std::memory_order_relaxed) &&
        g_purgaSlots.HasPendingNewGamePurga()) {
        RefreshPurgaModeState(RefreshGameModeState());
    }
    if (!g_purgaModeActive.load(std::memory_order_relaxed) ||
        targetSpawner == nullptr || spawnData == nullptr) {
        tl_inEncounterSpawnAi = prevInEnc;
        return originalAi;
    }

    const bool isEmpowered = (tl_empoweredSpawnDepth > 0 && tl_empoweredType != 0);
    char origDef[256]{};
    char origInst[256]{};
    if (!ShouldClonePurgaEntity(originalAi, isEmpowered, false, L"enc",
                                origDef, sizeof(origDef), origInst, sizeof(origInst))) {
        tl_inEncounterSpawnAi = prevInEnc;
        return originalAi;
    }

    tl_inPurgaTwinSpawn = true;
    std::int32_t savedMaxCount = 0;
    std::int32_t savedBoundsTest = 0;
    std::int32_t savedSpawnCount = 0;
    const bool swappedMax = SwapTargetSpawnerInt32Seh(
        targetSpawner, kTargetSpawnMaxCountOffset, 0, &savedMaxCount);
    const bool swappedBounds = SwapTargetSpawnerInt32Seh(
        targetSpawner, kTargetSpawnBoundsTestOffset, 0, &savedBoundsTest);
    const bool hasSavedSpawnCount = SafeRead(
        static_cast<const char*>(targetSpawner) + kTargetSpawnCountOffset,
        &savedSpawnCount, sizeof(savedSpawnCount));

    // spawnFlags = 0 skips cooldown check (r8b) and sight/cooldown gate (0x1413c5ec0);
    // zeroing maxSpawnCount & boundsTestType lets the twin spawn immediately from the
    // exact same navmesh-valid spawner and encounter manager.
    void* twinAi = CallSpawnAiInternalSeh(
        g_trampolineSpawnAi, encMgr, spawnData, targetSpawner, extraParam, 0ULL, arg6, arg7);

    if (swappedBounds) {
        RestoreTargetSpawnerInt32Seh(targetSpawner, kTargetSpawnBoundsTestOffset, savedBoundsTest);
    }
    if (swappedMax) {
        RestoreTargetSpawnerInt32Seh(targetSpawner, kTargetSpawnMaxCountOffset, savedMaxCount);
    }
    if (hasSavedSpawnCount) {
        RestoreTargetSpawnerInt32Seh(targetSpawner, kTargetSpawnCountOffset, savedSpawnCount);
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    CallManagedPtrAssignSeh(moduleBase,
                            static_cast<char*>(targetSpawner) + kTargetSpawnLastEntityOffset,
                            originalAi);
    tl_inPurgaTwinSpawn = false;
    tl_inEncounterSpawnAi = prevInEnc;

    if (twinAi != nullptr) {
        if (isEmpowered) {
            tl_pendingEmpoweredTwin = twinAi;
        }
        char twinInst[256]{};
        CallEntityGetNameSeh(twinAi, twinInst, sizeof(twinInst));
        const unsigned count = g_purgaTwinsSpawned.fetch_add(1, std::memory_order_relaxed) + 1U;
        wchar_t line[384]{};
        swprintf_s(line,
                   L"[purga] twin #%u spawned (enc)! def='%S' orig='%S' twin='%S' empowered=%d",
                   count,
                   origDef[0] ? origDef : "(none)",
                   origInst[0] ? origInst : "(unnamed)",
                   twinInst[0] ? twinInst : "(unnamed)",
                   isEmpowered ? 1 : 0);
        LogLine(line);
    } else {
        wchar_t line[320]{};
        swprintf_s(line,
                   L"[purga] twin spawn returned null (enc) for def='%S' orig='%S' (empowered=%d)",
                   origDef[0] ? origDef : "(none)",
                   origInst[0] ? origInst : "(unnamed)",
                   isEmpowered ? 1 : 0);
        LogLine(line);
    }

    return originalAi;
}

// Catches direct/cineractive idTarget_Spawn::SpawnEntity calls that bypass
// idEncounterManager::SpawnAIInternal (e.g., Campeon Vagary in m3_holy_city,
// scripted arena mini-bosses, and direct idTarget_Spawn::Activate triggers).
void* __fastcall SlotDetour_TargetSpawnEntity(void* targetSpawner,
                                              std::int32_t spawnIndex,
                                              void* spawnGroup,
                                              void* overrideSpawner,
                                              std::uint8_t flag) {
    auto original = reinterpret_cast<TargetSpawnEntityFn>(g_trampolineTargetSpawn);
    void* originalAi = original(targetSpawner, spawnIndex, spawnGroup, overrideSpawner, flag);
    if (originalAi == nullptr || targetSpawner == nullptr ||
        tl_inPurgaTwinSpawn || tl_inEncounterSpawnAi) {
        return originalAi;
    }
    if (!g_purgaModeActive.load(std::memory_order_relaxed) &&
        g_purgaSlots.HasPendingNewGamePurga()) {
        RefreshPurgaModeState(RefreshGameModeState());
    }
    if (!g_purgaModeActive.load(std::memory_order_relaxed)) {
        return originalAi;
    }

    const bool isEmpowered = (tl_empoweredSpawnDepth > 0 && tl_empoweredType != 0);
    char origDef[256]{};
    char origInst[256]{};
    if (!ShouldClonePurgaEntity(originalAi, isEmpowered, true, L"direct",
                                origDef, sizeof(origDef), origInst, sizeof(origInst))) {
        return originalAi;
    }

    tl_inPurgaTwinSpawn = true;
    std::int32_t savedMaxCount = 0;
    std::int32_t savedBoundsTest = 0;
    std::int32_t savedSpawnCount = 0;
    const bool swappedMax = SwapTargetSpawnerInt32Seh(
        targetSpawner, kTargetSpawnMaxCountOffset, 0, &savedMaxCount);
    const bool swappedBounds = SwapTargetSpawnerInt32Seh(
        targetSpawner, kTargetSpawnBoundsTestOffset, 0, &savedBoundsTest);
    const bool hasSavedSpawnCount = SafeRead(
        static_cast<const char*>(targetSpawner) + kTargetSpawnCountOffset,
        &savedSpawnCount, sizeof(savedSpawnCount));

    void* twinAi = CallTargetSpawnEntitySeh(
        g_trampolineTargetSpawn, targetSpawner, spawnIndex, spawnGroup, overrideSpawner, flag);

    if (swappedBounds) {
        RestoreTargetSpawnerInt32Seh(targetSpawner, kTargetSpawnBoundsTestOffset, savedBoundsTest);
    }
    if (swappedMax) {
        RestoreTargetSpawnerInt32Seh(targetSpawner, kTargetSpawnMaxCountOffset, savedMaxCount);
    }
    if (hasSavedSpawnCount) {
        RestoreTargetSpawnerInt32Seh(targetSpawner, kTargetSpawnCountOffset, savedSpawnCount);
    }
    // Restore targetSpawner->lastSpawnedEntity (+0x6F8) back to originalAi so any
    // cineractive / map script reading lastSpawnedEntity still tracks the original boss.
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    CallManagedPtrAssignSeh(moduleBase,
                            static_cast<char*>(targetSpawner) + kTargetSpawnLastEntityOffset,
                            originalAi);
    tl_inPurgaTwinSpawn = false;

    if (twinAi != nullptr) {
        if (isEmpowered) {
            tl_pendingEmpoweredTwin = twinAi;
        }
        char twinInst[256]{};
        CallEntityGetNameSeh(twinAi, twinInst, sizeof(twinInst));
        const unsigned count = g_purgaTwinsSpawned.fetch_add(1, std::memory_order_relaxed) + 1U;
        wchar_t line[384]{};
        swprintf_s(line,
                   L"[purga] twin #%u spawned (direct)! def='%S' orig='%S' twin='%S' empowered=%d",
                   count,
                   origDef[0] ? origDef : "(none)",
                   origInst[0] ? origInst : "(unnamed)",
                   twinInst[0] ? twinInst : "(unnamed)",
                   isEmpowered ? 1 : 0);
        LogLine(line);
    } else {
        wchar_t line[320]{};
        swprintf_s(line,
                   L"[purga] twin spawn returned null (direct) for def='%S' orig='%S'",
                   origDef[0] ? origDef : "(none)",
                   origInst[0] ? origInst : "(unnamed)");
        LogLine(line);
    }

    return originalAi;
}

// --- Native Stacked Multi-Boss Health Bar HUD (Update 5 verified) ---
// Prevents twin bosses in Purga Mode from colliding on the single global
// idUIDataSet_Morale_Data singleton ([g_uiDataStore] + 0x2890) by keeping slot 0
// on the native vanilla bar and dynamically instantiating stacked native
// idUIWidget_Hud_Boss_HealthBar children on idUIWidget_Hud_Screen_Boss for slots 1..3.

struct IdAtomicStrList {
    const char** list = nullptr;
    std::int32_t num = 0;
    std::int32_t size = 0;
    std::uint32_t flags = 0x50000U;
    std::uint32_t pad = 0;
};
static_assert(sizeof(IdAtomicStrList) == 0x18, "idList<idAtomicString> size mismatch");

void ReleaseWeakCtrlBlockSeh(std::uintptr_t moduleBase, void*& ctrlBlock) noexcept {
    if (ctrlBlock == nullptr) {
        return;
    }
    void* blk = ctrlBlock;
    ctrlBlock = nullptr;
    using FreeCtrlFn = void(__fastcall*)(void* ptr, std::size_t sz);
    __try {
        auto* weakPtr = reinterpret_cast<volatile long*>(static_cast<char*>(blk) + 4);
        const long prev = _InterlockedExchangeAdd(weakPtr, -1);
        if (prev <= 1L && moduleBase != 0) {
            reinterpret_cast<FreeCtrlFn>(moduleBase + kCtrlBlockFreeRva)(blk, 0x18U);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void ReleaseSharedCtrlBlockSeh(std::uintptr_t moduleBase, void*& ctrlBlock) noexcept {
    if (ctrlBlock == nullptr) {
        return;
    }
    void* blk = ctrlBlock;
    ctrlBlock = nullptr;
    using DeleterFn = void(__fastcall*)(void* obj);
    using FreeCtrlFn = void(__fastcall*)(void* ptr, std::size_t sz);
    __try {
        auto* strongPtr = reinterpret_cast<volatile long*>(blk);
        const long prevStrong = _InterlockedExchangeAdd(strongPtr, -1);
        if (prevStrong <= 1L) {
            auto* objSlot = reinterpret_cast<void* volatile*>(static_cast<char*>(blk) + 8);
            void* obj = InterlockedExchangePointer(objSlot, nullptr);
            auto deleter = *reinterpret_cast<DeleterFn*>(static_cast<char*>(blk) + 0x10);
            if (deleter != nullptr) {
                deleter(obj);
            }
        }
        auto* weakPtr = reinterpret_cast<volatile long*>(static_cast<char*>(blk) + 4);
        const long prevWeak = _InterlockedExchangeAdd(weakPtr, -1);
        if (prevWeak <= 1L && moduleBase != 0) {
            reinterpret_cast<FreeCtrlFn>(moduleBase + kCtrlBlockFreeRva)(blk, 0x18U);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void FreeAtomicStrListSeh(std::uintptr_t moduleBase, IdAtomicStrList& list) noexcept {
    if (list.list == nullptr) {
        list.num = 0;
        list.size = 0;
        return;
    }
    const std::uint8_t allocFlags = static_cast<std::uint8_t>((list.flags >> 24) & 0xFFU);
    if (allocFlags == 0U || allocFlags == 3U || allocFlags == 4U) {
        void* heapMgr = nullptr;
        if (moduleBase != 0 &&
            SafeRead(reinterpret_cast<const void*>(moduleBase + kHeapManagerPtrRva),
                     &heapMgr, sizeof(heapMgr)) &&
            heapMgr != nullptr) {
            using HeapFreeFn = void(__fastcall*)(void* heap, void* ptr, std::uint32_t tag);
            __try {
                auto** vtbl = *reinterpret_cast<void***>(heapMgr);
                reinterpret_cast<HeapFreeFn>(vtbl[0x40 / 8])(heapMgr, list.list, 0x10U);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
    }
    list.list = nullptr;
    list.num = 0;
    list.size = 0;
}

void PushBossSlotToMoraleSingletonSeh(std::uintptr_t moduleBase, const BossHudSlot& slot) noexcept {
    if (moduleBase == 0 || !slot.active) {
        return;
    }
    std::uintptr_t uiStore = 0;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kUiDataStorePtrRva),
                  &uiStore, sizeof(uiStore)) ||
        uiStore == 0) {
        return;
    }
    void* ds = reinterpret_cast<void*>(uiStore + kMoraleDataSetOffset);
    using SetVisibleFn = void(__fastcall*)(void* ds, std::uint8_t visible, void* widgetDecl);
    using SetNameFn = void(__fastcall*)(void* ds, void* nameDecl);
    using SetCompassFn = void(__fastcall*)(void* ds, std::uint8_t visible);
    using SetFloatFn = void(__fastcall*)(void* ds, float value);
    __try {
        reinterpret_cast<SetVisibleFn>(moduleBase + kMoraleSetVisibleRva)(ds, 1U, slot.widgetDecl);
        reinterpret_cast<SetNameFn>(moduleBase + kMoraleSetNameRva)(ds, slot.nameDecl);
        reinterpret_cast<SetCompassFn>(moduleBase + kMoraleSetCompassRva)(ds, 0U);
        reinterpret_cast<SetFloatFn>(moduleBase + kMoraleSetDazeRva)(ds, slot.curDaze);
        reinterpret_cast<SetFloatFn>(moduleBase + kMoraleSetMaxDazeRva)(ds, slot.maxDaze);
        reinterpret_cast<SetFloatFn>(moduleBase + kMoraleSetHealthRva)(ds, slot.curHealth);
        reinterpret_cast<SetFloatFn>(moduleBase + kMoraleSetMaxHealthRva)(ds, slot.maxHealth);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool CheckBossOwnerIsDeadSeh(void* ownerAi) noexcept {
    if (ownerAi == nullptr) {
        return true;
    }
    using IsDeadFn = bool(__fastcall*)(void* ai);
    __try {
        auto** vtbl = *reinterpret_cast<void***>(ownerAi);
        if (vtbl == nullptr || vtbl[kAiIsDeadVtableOffset / 8] == nullptr) {
            return false;
        }
        return reinterpret_cast<IsDeadFn>(vtbl[kAiIsDeadVtableOffset / 8])(ownerAi);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadBossVitalsSeh(std::uintptr_t moduleBase,
                       void* hudComp,
                       void* updateArg,
                       float* outCurHp,
                       float* outMaxHp,
                       float* outCurDaze,
                       float* outMaxDaze) noexcept {
    if (moduleBase == 0 || hudComp == nullptr || outCurHp == nullptr || outMaxHp == nullptr ||
        outCurDaze == nullptr || outMaxDaze == nullptr) {
        return false;
    }
    void* owner = nullptr;
    void* decl = nullptr;
    if (!SafeRead(static_cast<const char*>(hudComp) + 0x08, &owner, sizeof(owner)) ||
        owner == nullptr ||
        !SafeRead(static_cast<const char*>(hudComp) + 0x10, &decl, sizeof(decl)) ||
        decl == nullptr) {
        return false;
    }
    using GetFloatVFn = float(__fastcall*)(void* healthComp);
    using GetStaggerOwnerFn = void*(__fastcall*)(void* ai);
    using GetCurDazeFn = float(__fastcall*)(void* staggerComp, void* updateCtx);
    using GetMaxDazeFn = float(__fastcall*)(void* staggerComp);

    __try {
        void* healthComp = static_cast<char*>(owner) + kAiHealthComponentOffset;
        auto** healthVtbl = *reinterpret_cast<void***>(healthComp);
        if (healthVtbl == nullptr) {
            return false;
        }
        float maxHp = reinterpret_cast<GetFloatVFn>(healthVtbl[0x108 / 8])(healthComp);
        float curHp = reinterpret_cast<GetFloatVFn>(healthVtbl[0x100 / 8])(healthComp);

        const float minPct = *reinterpret_cast<const float*>(static_cast<const char*>(decl) + 0xA4);
        const float maxPct = *reinterpret_cast<const float*>(static_cast<const char*>(decl) + 0xA8);
        if (minPct > 0.0F && maxHp > 0.0F && (curHp / maxHp) <= minPct) {
            curHp = 0.0F;
        }
        if (maxPct < 1.0F && maxPct > 0.0F) {
            maxHp = maxPct;
        }

        float curDaze = 0.0F;
        float maxDaze = 1.0F;
        void* staggerOwner = reinterpret_cast<GetStaggerOwnerFn>(moduleBase + kAiGetStaggerOwnerRva)(owner);
        if (staggerOwner != nullptr && updateArg != nullptr) {
            void* updateCtx = *reinterpret_cast<void**>(updateArg);
            void* staggerComp = static_cast<char*>(staggerOwner) + kStaggerCompOffset;
            curDaze = reinterpret_cast<GetCurDazeFn>(moduleBase + kStaggerGetCurrentDazeRva)(
                staggerComp, updateCtx);
            maxDaze = reinterpret_cast<GetMaxDazeFn>(moduleBase + kStaggerGetMaxDazeRva)(staggerComp);
        }

        if (!std::isfinite(maxHp) || maxHp <= 0.0F) {
            maxHp = 1.0F;
        }
        if (!std::isfinite(curHp) || curHp < 0.0F) {
            curHp = 0.0F;
        }
        if (!std::isfinite(curDaze) || curDaze < 0.0F) {
            curDaze = 0.0F;
        }
        if (!std::isfinite(maxDaze) || maxDaze < 0.0F) {
            maxDaze = 0.0F;
        }

        *outCurHp = curHp;
        *outMaxHp = maxHp;
        *outCurDaze = curDaze;
        *outMaxDaze = maxDaze;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteHudCompByteSeh(void* hudComp, std::size_t offset, std::uint8_t val) noexcept {
    if (hudComp == nullptr) {
        return false;
    }
    __try {
        *reinterpret_cast<std::uint8_t*>(static_cast<char*>(hudComp) + offset) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsExtraBossBarWidget(void* widget) noexcept {
    if (widget == nullptr) {
        return false;
    }
    std::lock_guard lock(g_bossHudMutex);
    for (int i = 1; i < kMaxBossBars; ++i) {
        if (g_extraBars[i].widget == widget) {
            return true;
        }
    }
    return false;
}

using BossHudShowFn = void(__fastcall*)(void* comp);
using BossHudHideFn = void(__fastcall*)(void* comp);
using BossHudDtorFn = void*(__fastcall*)(void* comp, std::uint32_t flags);
using BossHudUpdateFn = void(__fastcall*)(void* comp, void* updateArg);

void __fastcall SlotDetour_BossHudShow(void* comp) {
    auto original = reinterpret_cast<BossHudShowFn>(g_trampolineBossHudShow);
    if (comp == nullptr) {
        original(comp);
        return;
    }
    std::uint8_t isShowing = 0U;
    if (!SafeRead(static_cast<const char*>(comp) + 0x18, &isShowing, sizeof(isShowing)) ||
        isShowing != 0U) {
        return;
    }

    void* owner = nullptr;
    void* decl = nullptr;
    void* widgetDecl = nullptr;
    void* nameDecl = nullptr;
    SafeRead(static_cast<const char*>(comp) + 0x08, &owner, sizeof(owner));
    SafeRead(static_cast<const char*>(comp) + 0x10, &decl, sizeof(decl));
    if (decl != nullptr) {
        SafeRead(static_cast<const char*>(decl) + 0x90, &widgetDecl, sizeof(widgetDecl));
        SafeRead(static_cast<const char*>(decl) + 0x98, &nameDecl, sizeof(nameDecl));
    }

    int assignedSlot = -1;
    {
        std::lock_guard lock(g_bossHudMutex);
        for (int i = 0; i < kMaxBossBars; ++i) {
            if (g_bossSlots[i].active && g_bossSlots[i].hudComp == comp) {
                assignedSlot = i;
                break;
            }
        }
        if (assignedSlot < 0) {
            for (int i = 0; i < kMaxBossBars; ++i) {
                if (!g_bossSlots[i].active) {
                    assignedSlot = i;
                    break;
                }
            }
        }
        if (assignedSlot >= 0) {
            BossHudSlot& s = g_bossSlots[assignedSlot];
            s.hudComp = comp;
            s.ownerAi = owner;
            s.widgetDecl = widgetDecl;
            s.nameDecl = nameDecl;
            s.curHealth = 1.0F;
            s.maxHealth = 1.0F;
            s.curDaze = 0.0F;
            s.maxDaze = 1.0F;
            s.active = true;
            g_bossHudGen.fetch_add(1ULL, std::memory_order_relaxed);
        }
    }

    if (assignedSlot <= 0) {
        original(comp);
        if (assignedSlot == 0) {
            wchar_t line[160]{};
            swprintf_s(line,
                       L"[purga-hud] boss bar #0 shown (comp=0x%llX ai=0x%llX)",
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(comp)),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(owner)));
            LogLine(line);
        }
        return;
    }

    // Extra boss (slot 1..3): mark comp->isShowing = 1 WITHOUT touching the
    // single vanilla morale singleton so Bar 0 never flickers or collides!
    WriteHudCompByteSeh(comp, 0x18, 1U);
    wchar_t line[180]{};
    swprintf_s(line,
               L"[purga-hud] extra boss bar #%d registered (comp=0x%llX ai=0x%llX)",
               assignedSlot,
               static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(comp)),
               static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(owner)));
    LogLine(line);
}

bool RemoveBossSlotAndCompact(void* comp,
                              int* outRemovedIdx,
                              int* outRemainingCount,
                              BossHudSlot* outPromotedSlot0) noexcept {
    int removedIdx = -1;
    int remaining = 0;
    BossHudSlot promoted{};
    {
        std::lock_guard lock(g_bossHudMutex);
        for (int i = 0; i < kMaxBossBars; ++i) {
            if (g_bossSlots[i].active && g_bossSlots[i].hudComp == comp) {
                removedIdx = i;
                g_bossSlots[i] = BossHudSlot{};
                break;
            }
        }
        if (removedIdx >= 0) {
            int writeIdx = 0;
            for (int i = 0; i < kMaxBossBars; ++i) {
                if (g_bossSlots[i].active) {
                    if (writeIdx != i) {
                        g_bossSlots[writeIdx] = g_bossSlots[i];
                        g_bossSlots[i] = BossHudSlot{};
                    }
                    ++writeIdx;
                }
            }
            remaining = writeIdx;
            if (remaining > 0) {
                promoted = g_bossSlots[0];
            }
            g_bossHudGen.fetch_add(1ULL, std::memory_order_relaxed);
        } else {
            for (int i = 0; i < kMaxBossBars; ++i) {
                if (g_bossSlots[i].active) {
                    ++remaining;
                }
            }
        }
    }
    if (outRemovedIdx != nullptr) {
        *outRemovedIdx = removedIdx;
    }
    if (outRemainingCount != nullptr) {
        *outRemainingCount = remaining;
    }
    if (outPromotedSlot0 != nullptr) {
        *outPromotedSlot0 = promoted;
    }
    return removedIdx >= 0;
}

void __fastcall SlotDetour_BossHudHide(void* comp) {
    auto original = reinterpret_cast<BossHudHideFn>(g_trampolineBossHudHide);
    if (comp == nullptr) {
        original(comp);
        return;
    }
    int removedIdx = -1;
    int remaining = 0;
    BossHudSlot promoted{};
    const bool wasTracked = RemoveBossSlotAndCompact(comp, &removedIdx, &remaining, &promoted);
    if (!wasTracked || remaining == 0) {
        original(comp);
        return;
    }

    // Another boss twin is still alive: clear this component's isShowing flag
    // without wiping the shared morale singleton, and promote slot 1 -> Bar 0 if needed.
    WriteHudCompByteSeh(comp, 0x18, 0U);
    if (removedIdx == 0 && promoted.active) {
        const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        PushBossSlotToMoraleSingletonSeh(moduleBase, promoted);
    }
    wchar_t line[160]{};
    swprintf_s(line, L"[purga-hud] boss bar #%d hidden (%d remaining alive)", removedIdx, remaining);
    LogLine(line);
}

void* __fastcall SlotDetour_BossHudDtor(void* comp, std::uint32_t flags) {
    auto original = reinterpret_cast<BossHudDtorFn>(g_trampolineBossHudDtor);
    if (comp == nullptr) {
        return original(comp, flags);
    }
    int removedIdx = -1;
    int remaining = 0;
    BossHudSlot promoted{};
    const bool wasTracked = RemoveBossSlotAndCompact(comp, &removedIdx, &remaining, &promoted);
    if (wasTracked && remaining > 0) {
        // Setting +0x18 = 0 lets ~idAIComponent_HUD skip the singleton wipe while
        // still running its base destructor and freeing the 0x20-byte component.
        WriteHudCompByteSeh(comp, 0x18, 0U);
        if (removedIdx == 0 && promoted.active) {
            const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
            PushBossSlotToMoraleSingletonSeh(moduleBase, promoted);
        }
    }
    return original(comp, flags);
}

void __fastcall SlotDetour_BossHudUpdate(void* comp, void* updateArg) {
    auto original = reinterpret_cast<BossHudUpdateFn>(g_trampolineBossHudUpd);
    if (comp == nullptr) {
        original(comp, updateArg);
        return;
    }

    int slotIdx = -1;
    void* owner = nullptr;
    {
        std::lock_guard lock(g_bossHudMutex);
        for (int i = 0; i < kMaxBossBars; ++i) {
            if (g_bossSlots[i].active && g_bossSlots[i].hudComp == comp) {
                slotIdx = i;
                owner = g_bossSlots[i].ownerAi;
                break;
            }
        }
    }

    if (slotIdx <= 0) {
        original(comp, updateArg);
        return;
    }

    std::uint8_t hasActiveControl = 0U;
    if (!SafeRead(static_cast<const char*>(comp) + 0x19, &hasActiveControl, sizeof(hasActiveControl)) ||
        hasActiveControl == 0U) {
        return;
    }

    if (owner == nullptr) {
        SafeRead(static_cast<const char*>(comp) + 0x08, &owner, sizeof(owner));
    }
    if (CheckBossOwnerIsDeadSeh(owner)) {
        SlotDetour_BossHudHide(comp);
        return;
    }

    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    float curHp = 0.0F;
    float maxHp = 1.0F;
    float curDaze = 0.0F;
    float maxDaze = 1.0F;
    if (!ReadBossVitalsSeh(moduleBase, comp, updateArg, &curHp, &maxHp, &curDaze, &maxDaze)) {
        return;
    }

    {
        std::lock_guard lock(g_bossHudMutex);
        if (slotIdx < kMaxBossBars && g_bossSlots[slotIdx].active &&
            g_bossSlots[slotIdx].hudComp == comp) {
            BossHudSlot& s = g_bossSlots[slotIdx];
            const bool changed =
                std::fabs(s.curHealth - curHp) > 0.05F ||
                std::fabs(s.maxHealth - maxHp) > 0.05F ||
                std::fabs(s.curDaze - curDaze) > 0.002F ||
                std::fabs(s.maxDaze - maxDaze) > 0.002F;
            s.curHealth = curHp;
            s.maxHealth = maxHp;
            s.curDaze = curDaze;
            s.maxDaze = maxDaze;
            if (changed) {
                g_bossHudGen.fetch_add(1ULL, std::memory_order_relaxed);
            }
        }
    }
}

bool TryReadWidgetShapeHandleSeh(std::uintptr_t moduleBase,
                                 void* widget,
                                 std::uint64_t* outHandle) noexcept {
    if (moduleBase == 0 || widget == nullptr || outHandle == nullptr) {
        return false;
    }
    std::uint64_t invalidHandle = 0ULL;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kInvalidShapeHandleRva),
                  &invalidHandle, sizeof(invalidHandle))) {
        return false;
    }
    *outHandle = invalidHandle;
    using GetViewShapeFn = void*(__fastcall*)(void* w, void** outViewWeak);
    void* viewWeak = nullptr;
    bool ok = false;
    __try {
        reinterpret_cast<GetViewShapeFn>(moduleBase + kUiWidgetGetViewShapeRva)(widget, &viewWeak);
        if (viewWeak != nullptr) {
            void* view = *reinterpret_cast<void**>(static_cast<char*>(viewWeak) + 8);
            if (view != nullptr) {
                const std::uint64_t h =
                    *reinterpret_cast<const std::uint64_t*>(static_cast<const char*>(view) + 0x30);
                if (h != 0ULL && h != invalidHandle) {
                    *outHandle = h;
                    ok = true;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    ReleaseWeakCtrlBlockSeh(moduleBase, viewWeak);
    return ok;
}

bool CreateExtraBossBarWidgetSeh(std::uintptr_t moduleBase,
                                 void* screen,
                                 std::uint64_t parentShape,
                                 void* widgetDecl,
                                 const char* nodeName,
                                 void** outWidget,
                                 std::uint64_t* outShape) noexcept {
    if (moduleBase == 0 || screen == nullptr || widgetDecl == nullptr ||
        nodeName == nullptr || outWidget == nullptr || outShape == nullptr) {
        return false;
    }
    *outWidget = nullptr;
    *outShape = 0ULL;

    std::int32_t tmplLen = 0;
    if (!SafeRead(static_cast<const char*>(widgetDecl) + 0x118, &tmplLen, sizeof(tmplLen)) ||
        tmplLen <= 0) {
        return false;
    }
    std::uint64_t invalidHandle = 0ULL;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kInvalidShapeHandleRva),
                  &invalidHandle, sizeof(invalidHandle))) {
        return false;
    }

    using IdStrCtorFn = void*(__fastcall*)(void* self, const char* s);
    using IdStrDtorFn = void(__fastcall*)(void* self);
    using HashIdStrFn = std::uint32_t*(__fastcall*)(std::uint32_t* outHash, const void* idStr);
    using CreateShapeFn = std::uint32_t(__fastcall*)(std::uint64_t* outShape,
                                                     const std::uint64_t* parent,
                                                     const std::uint32_t* tmplHash,
                                                     const std::uint32_t* nameHash);
    using DestroyShapeFn = void(__fastcall*)(const std::uint64_t* shape, std::uint8_t recursive);
    using AtomicSetFn = const char**(__fastcall*)(const char** outAtomic, const char* s);
    using SplitPathFn = void(__fastcall*)(IdAtomicStrList* outList, const char* atomicStr);
    using ArgsCopyCtorFn = void(__fastcall*)(void* dstArgs, const void* srcArgs);
    using WeakAssignFn = void(__fastcall*)(void* dstWeak, const void* srcWeak);
    using AppendListFn = void(__fastcall*)(void* dstList, const IdAtomicStrList* srcList);
    using WidgetCreateFn = void*(__fastcall*)(void** outShared, const void* args);
    using WidgetAddChildFn = void*(__fastcall*)(void* parent, void** outWeak, void** inShared);
    using GetViewShapeFn = void*(__fastcall*)(void* w, void** outViewWeak);
    using SetShapeHandleFn = void(__fastcall*)(void* view, const std::uint64_t* shape);

    alignas(16) std::uint8_t nameStr[0x40]{};
    alignas(16) std::uint8_t args[0x50]{};
    IdAtomicStrList suffixList{};
    void* sharedBar = nullptr;
    void* weakBar = nullptr;
    void* viewWeak = nullptr;
    std::uint64_t newShape = invalidHandle;
    bool nameStrInit = false;
    bool argsInit = false;
    bool ok = false;

    __try {
        reinterpret_cast<IdStrCtorFn>(moduleBase + kIdStrCtorCStrRva)(nameStr, nodeName);
        nameStrInit = true;

        std::uint32_t nameHash = 0U;
        std::uint32_t tmplHash = 0U;
        reinterpret_cast<HashIdStrFn>(moduleBase + kHashIdStrRva)(&nameHash, nameStr);
        reinterpret_cast<HashIdStrFn>(moduleBase + kHashIdStrRva)(
            &tmplHash, static_cast<const char*>(widgetDecl) + 0x110);

        const std::uint32_t rc = reinterpret_cast<CreateShapeFn>(
            moduleBase + kCreateShapeFromTemplateRva)(&newShape, &parentShape, &tmplHash, &nameHash);
        if (rc == 0U && newShape != 0ULL && newShape != invalidHandle) {
            const char* atomicName = nullptr;
            reinterpret_cast<AtomicSetFn>(moduleBase + kAtomicStrSetRva)(&atomicName, nodeName);
            reinterpret_cast<SplitPathFn>(moduleBase + kSplitPathAtomicListRva)(
                &suffixList, atomicName);

            reinterpret_cast<ArgsCopyCtorFn>(moduleBase + kUiWidgetArgsCopyCtorRva)(
                args, static_cast<const char*>(screen) + 0x20);
            argsInit = true;
            *reinterpret_cast<void**>(args + 0x00) = widgetDecl;
            *reinterpret_cast<void**>(args + 0x38) = nullptr; // own independent BossHealthBar model
            reinterpret_cast<WeakAssignFn>(moduleBase + kWeakPtrAssignRva)(
                args + 0x48, static_cast<const char*>(screen) + 0x90);
            reinterpret_cast<AppendListFn>(moduleBase + kAppendAtomicListRva)(
                args + 0x18, &suffixList);

            reinterpret_cast<WidgetCreateFn>(moduleBase + kUiWidgetCreateRva)(&sharedBar, args);
            if (sharedBar != nullptr) {
                void* barPtr = *reinterpret_cast<void**>(static_cast<char*>(sharedBar) + 8);
                if (barPtr != nullptr) {
                    reinterpret_cast<WidgetAddChildFn>(moduleBase + kUiWidgetAddChildRva)(
                        screen, &weakBar, &sharedBar);
                    reinterpret_cast<GetViewShapeFn>(moduleBase + kUiWidgetGetViewShapeRva)(
                        barPtr, &viewWeak);
                    if (viewWeak != nullptr) {
                        void* view = *reinterpret_cast<void**>(static_cast<char*>(viewWeak) + 8);
                        if (view != nullptr) {
                            const std::uint64_t curH = *reinterpret_cast<const std::uint64_t*>(
                                static_cast<const char*>(view) + 0x30);
                            if (curH != newShape) {
                                reinterpret_cast<SetShapeHandleFn>(
                                    moduleBase + kUiViewSetShapeHandleRva)(view, &newShape);
                            }
                            *reinterpret_cast<std::uint32_t*>(static_cast<char*>(view) + 0x20) |= 4U;
                        }
                    }
                    *outWidget = barPtr;
                    *outShape = newShape;
                    ok = true;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }

    ReleaseWeakCtrlBlockSeh(moduleBase, viewWeak);
    ReleaseWeakCtrlBlockSeh(moduleBase, weakBar);
    ReleaseSharedCtrlBlockSeh(moduleBase, sharedBar);
    if (argsInit) {
        void* parentWeak = *reinterpret_cast<void**>(args + 0x48);
        ReleaseWeakCtrlBlockSeh(moduleBase, parentWeak);
        *reinterpret_cast<void**>(args + 0x48) = nullptr;
        auto& argsPath = *reinterpret_cast<IdAtomicStrList*>(args + 0x18);
        FreeAtomicStrListSeh(moduleBase, argsPath);
    }
    FreeAtomicStrListSeh(moduleBase, suffixList);
    if (nameStrInit) {
        __try {
            reinterpret_cast<IdStrDtorFn>(moduleBase + kIdStrDtorRva)(nameStr);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    if (!ok && newShape != 0ULL && newShape != invalidHandle) {
        __try {
            reinterpret_cast<DestroyShapeFn>(moduleBase + kDestroyShapeNodeRva)(&newShape, 0U);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return ok;
}

void DestroyExtraBossBarWidgetSeh(std::uintptr_t moduleBase,
                                  void* screen,
                                  void* widget,
                                  std::uint64_t shapeHandle) noexcept {
    if (moduleBase == 0) {
        return;
    }
    using WeakAssignFn = void(__fastcall*)(void* dstWeak, const void* srcWeak);
    using RemoveChildFn = void(__fastcall*)(void* parent, void** childWeak);
    using DestroyShapeFn = void(__fastcall*)(const std::uint64_t* shape, std::uint8_t recursive);

    if (screen != nullptr && widget != nullptr) {
        void* tmpWeak = nullptr;
        __try {
            reinterpret_cast<WeakAssignFn>(moduleBase + kWeakPtrAssignRva)(
                &tmpWeak, static_cast<const char*>(widget) + 0x90);
            if (tmpWeak != nullptr) {
                reinterpret_cast<RemoveChildFn>(moduleBase + kUiWidgetRemoveChildRva)(
                    screen, &tmpWeak);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        ReleaseWeakCtrlBlockSeh(moduleBase, tmpWeak);
    }
    std::uint64_t invalidHandle = 0ULL;
    SafeRead(reinterpret_cast<const void*>(moduleBase + kInvalidShapeHandleRva),
             &invalidHandle, sizeof(invalidHandle));
    if (shapeHandle != 0ULL && shapeHandle != invalidHandle) {
        __try {
            reinterpret_cast<DestroyShapeFn>(moduleBase + kDestroyShapeNodeRva)(&shapeHandle, 0U);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

bool PositionExtraBossBarSeh(std::uintptr_t moduleBase,
                             std::uint64_t bar0Shape,
                             std::uint64_t extraShape,
                             int slotIdx,
                             float* outAppliedY,
                             float* outPitchY) noexcept {
    if (moduleBase == 0 || bar0Shape == 0ULL || extraShape == 0ULL) {
        return false;
    }
    using GetPivotFn = std::uint8_t(__fastcall*)(const std::uint64_t* h);
    using SetPivotFn = std::uint32_t(__fastcall*)(const std::uint64_t* h, std::uint8_t pivot);
    using GetVec4Fn = const float*(__fastcall*)(const std::uint64_t* h);
    using SetVec4Fn = std::uint32_t(__fastcall*)(const std::uint64_t* h, const float vec4[4]);
    using GetSizeFn = void(__fastcall*)(float outWH[2], const std::uint64_t* h);

    __try {
        const std::uint8_t pivot =
            reinterpret_cast<GetPivotFn>(moduleBase + kGetNodePivotRva)(&bar0Shape);
        const float* size4Ptr =
            reinterpret_cast<GetVec4Fn>(moduleBase + kGetNodeSize4Rva)(&bar0Shape);
        const float* pos4Ptr =
            reinterpret_cast<GetVec4Fn>(moduleBase + kGetNodePos4Rva)(&bar0Shape);
        if (size4Ptr == nullptr || pos4Ptr == nullptr) {
            return false;
        }
        float wh[2] = {0.0F, 0.0F};
        reinterpret_cast<GetSizeFn>(moduleBase + kGetNodeComputedSizeRva)(wh, &bar0Shape);
        const float barH = (std::isfinite(wh[1]) && wh[1] > 16.0F && wh[1] < 400.0F)
                               ? wh[1]
                               : 92.0F;
        // Include room for Bar 0's purple stun bar + boss name text below it so Bar 1
        // sits cleanly underneath without overlapping the name label.
        const float pitchY = barH + 80.0F;

        float size4[4] = {size4Ptr[0], size4Ptr[1], size4Ptr[2], size4Ptr[3]};
        float pos4[4] = {pos4Ptr[0], pos4Ptr[1], pos4Ptr[2],
                         pos4Ptr[3] + static_cast<float>(slotIdx) * pitchY};

        reinterpret_cast<SetPivotFn>(moduleBase + kSetNodePivotRva)(&extraShape, pivot);
        reinterpret_cast<SetVec4Fn>(moduleBase + kSetNodeSize4Rva)(&extraShape, size4);
        reinterpret_cast<SetVec4Fn>(moduleBase + kSetNodePos4Rva)(&extraShape, pos4);
        if (outAppliedY != nullptr) {
            *outAppliedY = pos4[3];
        }
        if (outPitchY != nullptr) {
            *outPitchY = pitchY;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void PushExtraBossBarModelSeh(std::uintptr_t moduleBase,
                              void* barWidget,
                              const BossHudSlot& snap,
                              bool triggerDamageFlash) noexcept {
    if (moduleBase == 0 || barWidget == nullptr) {
        return;
    }
    using GetModelIfFn = void*(__fastcall*)(void* bar, void** outCtrl);
    using SetFloatPropFn = void(__fastcall*)(void* prop, float val);
    using SetBoolPropFn = void(__fastcall*)(void* prop, std::uint8_t val);
    using SetStringPropFn = void(__fastcall*)(void* prop, void* declStr);
    using AtomicSetFn = const char**(__fastcall*)(const char** outAtomic, const char* s);
    using SetStateFn = void(__fastcall*)(void* w, const char* stateAtomic, std::uint8_t force);
    using ShowHideFn = void(__fastcall*)(void* w, std::uint8_t immediate);
    using MarkDirtyFn = void(__fastcall*)(void* w);

    void* modelCtrl = nullptr;
    __try {
        reinterpret_cast<GetModelIfFn>(moduleBase + kBossBarGetModelIfRva)(barWidget, &modelCtrl);
        if (modelCtrl != nullptr) {
            void* model = *reinterpret_cast<void**>(static_cast<char*>(modelCtrl) + 8);
            if (model != nullptr) {
                auto setFloat = reinterpret_cast<SetFloatPropFn>(moduleBase + kUiModelSetFloatRva);
                auto setBool = reinterpret_cast<SetBoolPropFn>(moduleBase + kUiModelSetBoolRva);
                auto setStr = reinterpret_cast<SetStringPropFn>(moduleBase + kUiModelSetStringDeclRva);
                setFloat(static_cast<char*>(model) + 0x1A0, snap.curHealth);
                setFloat(static_cast<char*>(model) + 0x1E0, snap.maxHealth);
                setFloat(static_cast<char*>(model) + 0x220, snap.curDaze);
                setFloat(static_cast<char*>(model) + 0x260, snap.maxDaze);
                setBool(static_cast<char*>(model) + 0x310, snap.active ? 1U : 0U);
                setStr(static_cast<char*>(model) + 0x348, snap.active ? snap.nameDecl : nullptr);
            }
        }

        auto setAtomic = reinterpret_cast<AtomicSetFn>(moduleBase + kAtomicStrSetRva);
        auto setState = reinterpret_cast<SetStateFn>(moduleBase + kUiWidgetSetStateRva);

        const char* barState = nullptr;
        setAtomic(&barState, snap.active ? "normal" : "hidden");
        setState(barWidget, barState, 0U);

        if (snap.active) {
            const char* noShieldState = nullptr;
            setAtomic(&noShieldState, "no_shield");
            void* bgWeak = *reinterpret_cast<void**>(static_cast<char*>(barWidget) + 0x260);
            if (bgWeak != nullptr) {
                void* bgWidget = *reinterpret_cast<void**>(static_cast<char*>(bgWeak) + 8);
                if (bgWidget != nullptr) {
                    setState(bgWidget, noShieldState, 0U);
                }
            }
            void* iconWeak = *reinterpret_cast<void**>(static_cast<char*>(barWidget) + 0x258);
            if (iconWeak != nullptr) {
                void* iconWidget = *reinterpret_cast<void**>(static_cast<char*>(iconWeak) + 8);
                if (iconWidget != nullptr) {
                    setState(iconWidget, noShieldState, 0U);
                }
            }
            if (triggerDamageFlash) {
                const char* dmgAtomic = nullptr;
                setAtomic(&dmgAtomic, "damage");
                *reinterpret_cast<const char**>(static_cast<char*>(barWidget) + 0x1F8) = dmgAtomic;
            }
            reinterpret_cast<ShowHideFn>(moduleBase + kUiWidgetShowRva)(barWidget, 0U);
        } else {
            reinterpret_cast<ShowHideFn>(moduleBase + kUiWidgetHideRva)(barWidget, 0U);
        }

        reinterpret_cast<MarkDirtyFn>(moduleBase + kUiWidgetMarkDirtyRva)(barWidget);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    ReleaseWeakCtrlBlockSeh(moduleBase, modelCtrl);
}

void SyncExtraBossBarsOnUiThread(std::uintptr_t moduleBase, void* screen) noexcept {
    if (moduleBase == 0 || screen == nullptr) {
        return;
    }

    BossHudSlot snap[kMaxBossBars]{};
    bool hasAnyExtra = false;
    bool hasAnyLiveExtraUi = false;
    const std::uint64_t curGen = g_bossHudGen.load(std::memory_order_relaxed);
    {
        std::lock_guard lock(g_bossHudMutex);
        g_bossScreen = screen;
        for (int i = 0; i < kMaxBossBars; ++i) {
            snap[i] = g_bossSlots[i];
            if (i >= 1 && snap[i].active) {
                hasAnyExtra = true;
            }
            if (i >= 1 && (g_extraBars[i].widget != nullptr && g_extraBars[i].visible)) {
                hasAnyLiveExtraUi = true;
            }
        }
    }

    if (!hasAnyExtra && !hasAnyLiveExtraUi && curGen == g_lastSyncedBossUiGen) {
        return;
    }

    // Read Bar 0 weak pointer at screen + 0x260 and its shape handle.
    void* bar0Weak = nullptr;
    void* bar0Widget = nullptr;
    if (SafeRead(static_cast<const char*>(screen) + 0x260, &bar0Weak, sizeof(bar0Weak)) &&
        bar0Weak != nullptr) {
        SafeRead(static_cast<const char*>(bar0Weak) + 8, &bar0Widget, sizeof(bar0Widget));
    }

    std::uint64_t screenShape = 0ULL;
    std::uint64_t bar0Shape = 0ULL;
    const bool hasShapes =
        TryReadWidgetShapeHandleSeh(moduleBase, screen, &screenShape) &&
        TryReadWidgetShapeHandleSeh(moduleBase, bar0Widget, &bar0Shape);

    if (hasAnyExtra && !hasShapes) {
        // Wait for Screen_Boss::Update_Impl to finish swapping/creating Bar 0.
        return;
    }

    const bool bar0ShapeChanged = hasShapes && (bar0Shape != g_lastBar0ShapeHandle);
    if (!bar0ShapeChanged && curGen == g_lastSyncedBossUiGen) {
        return;
    }

    for (int i = 1; i < kMaxBossBars; ++i) {
        ExtraBossBarUi curUi{};
        {
            std::lock_guard lock(g_bossHudMutex);
            curUi = g_extraBars[i];
        }

        if (!snap[i].active) {
            if (curUi.widget != nullptr && curUi.visible) {
                BossHudSlot hiddenSnap{};
                PushExtraBossBarModelSeh(moduleBase, curUi.widget, hiddenSnap, false);
                std::lock_guard lock(g_bossHudMutex);
                g_extraBars[i].visible = false;
                g_extraBars[i].prevHealth = 0.0F;
            }
            continue;
        }

        if (!hasShapes || snap[i].widgetDecl == nullptr) {
            continue;
        }

        bool justCreated = false;
        if (curUi.widget != nullptr && curUi.widgetDecl != snap[i].widgetDecl) {
            void* oldWidget = curUi.widget;
            const std::uint64_t oldShape = curUi.shapeHandle;
            {
                std::lock_guard lock(g_bossHudMutex);
                g_extraBars[i] = ExtraBossBarUi{};
            }
            DestroyExtraBossBarWidgetSeh(moduleBase, screen, oldWidget, oldShape);
            curUi = ExtraBossBarUi{};
        }

        if (curUi.widget == nullptr) {
            char nodeName[48]{};
            const unsigned seq = ++g_extraBarNameSeq;
            snprintf(nodeName, sizeof(nodeName), "PurgaBossBar_%d_%u", i, seq);
            void* newWidget = nullptr;
            std::uint64_t newShape = 0ULL;
            if (!CreateExtraBossBarWidgetSeh(moduleBase, screen, screenShape,
                                             snap[i].widgetDecl, nodeName,
                                             &newWidget, &newShape)) {
                continue;
            }
            curUi.widget = newWidget;
            curUi.widgetDecl = snap[i].widgetDecl;
            curUi.shapeHandle = newShape;
            curUi.prevHealth = snap[i].curHealth;
            curUi.lastAppliedY = -99999.0F;
            curUi.visible = false;
            justCreated = true;
            {
                std::lock_guard lock(g_bossHudMutex);
                g_extraBars[i] = curUi;
            }
        }

        float appliedY = curUi.lastAppliedY;
        float pitchY = 0.0F;
        if (justCreated || bar0ShapeChanged || !curUi.visible) {
            PositionExtraBossBarSeh(moduleBase, bar0Shape, curUi.shapeHandle, i,
                                    &appliedY, &pitchY);
        }

        const bool dmgFlash =
            curUi.visible &&
            (snap[i].curHealth + snap[i].maxHealth * 0.01F < curUi.prevHealth);
        PushExtraBossBarModelSeh(moduleBase, curUi.widget, snap[i], dmgFlash);

        {
            std::lock_guard lock(g_bossHudMutex);
            if (g_extraBars[i].widget == curUi.widget) {
                g_extraBars[i].prevHealth = snap[i].curHealth;
                g_extraBars[i].lastAppliedY = appliedY;
                g_extraBars[i].visible = true;
            }
        }

        if (justCreated) {
            wchar_t line[192]{};
            swprintf_s(line,
                       L"[purga-hud] spawned native stacked boss bar #%d (shape=0x%llX pitchY=%.1f)",
                       i,
                       static_cast<unsigned long long>(curUi.shapeHandle),
                       static_cast<double>(pitchY));
            LogLine(line);
        }
    }

    g_lastSyncedBossUiGen = curGen;
    if (hasShapes) {
        g_lastBar0ShapeHandle = bar0Shape;
    }
}

using HudScreenPreUpdateFn = void(__fastcall*)(void* screen);
using BossScreenDtorFn = void*(__fastcall*)(void* screen, std::uint32_t flags);
using BossBarBcastFn = void(__fastcall*)(void* a1, void* widget, void* a3, void* a4);
using BossBarDeactFn = void(__fastcall*)(void* widget);

void __fastcall SlotDetour_HudScreenPreUpdate(void* screen) {
    auto original = reinterpret_cast<HudScreenPreUpdateFn>(g_trampolineHudScrPreUpd);
    original(screen);
    if (screen == nullptr) {
        return;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return;
    }
    std::uintptr_t vtbl = 0;
    if (!SafeRead(screen, &vtbl, sizeof(vtbl)) || vtbl != moduleBase + kBossScreenVtableRva) {
        return;
    }
    SyncExtraBossBarsOnUiThread(moduleBase, screen);
}

void* __fastcall SlotDetour_BossScreenDtor(void* screen, std::uint32_t flags) {
    auto original = reinterpret_cast<BossScreenDtorFn>(g_trampolineBossScrDtor);
    {
        std::lock_guard lock(g_bossHudMutex);
        if (screen == g_bossScreen) {
            g_bossScreen = nullptr;
            for (int i = 0; i < kMaxBossBars; ++i) {
                g_extraBars[i] = ExtraBossBarUi{};
            }
            g_lastBar0ShapeHandle = 0ULL;
            g_lastSyncedBossUiGen = 0ULL;
        }
    }
    return original(screen, flags);
}

void __fastcall SlotDetour_BossBarBroadcast(void* a1, void* widget, void* a3, void* a4) {
    if (IsExtraBossBarWidget(widget)) {
        return;
    }
    reinterpret_cast<BossBarBcastFn>(g_trampolineBossBarBcast)(a1, widget, a3, a4);
}

void __fastcall SlotDetour_BossBarDeactivate(void* widget) {
    if (IsExtraBossBarWidget(widget)) {
        const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        if (moduleBase != 0 && widget != nullptr) {
            using HideFn = void(__fastcall*)(void* w, std::uint8_t immediate);
            __try {
                reinterpret_cast<HideFn>(moduleBase + kUiWidgetHideRva)(widget, 1U);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
        return;
    }
    reinterpret_cast<BossBarDeactFn>(g_trampolineBossBarDeact)(widget);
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
constexpr std::size_t kReassertSlotCount = 22;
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
        RefreshPurgaModeState(storyActive);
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
        SyncShieldSawReticleColor(storyActive && v.enabled && isSupercharged);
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
    g_purgaSlots.SetPath(DefaultPurgaSlotsPath());
    g_purgaSlots.Load();
    const bool initStoryActive = RefreshGameModeState();
    RefreshDlc1OwnershipState(g_lastLoggedGameType.load(std::memory_order_relaxed));
    RefreshPurgaModeState(initStoryActive);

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

    const std::uintptr_t slotCampaignDiff = moduleBase + kSlotCampaignDiffRva;
    std::uintptr_t curCampaignDiff = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotCampaignDiff), &curCampaignDiff, sizeof(curCampaignDiff)) ||
        (curCampaignDiff != 0 &&
         curCampaignDiff != reinterpret_cast<std::uintptr_t>(&SlotDetour_CampaignSetDifficulty))) {
        LogLine(L"[gameplay] campaign_diff slot unreadable; refusing.");
        return false;
    }
    g_trampolineCampaignDiff = moduleBase + kTrampCampaignDiffRva;

    const std::uintptr_t slotSpawnAi = moduleBase + kSlotSpawnAiRva;
    std::uintptr_t curSpawnAi = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotSpawnAi), &curSpawnAi, sizeof(curSpawnAi)) ||
        (curSpawnAi != 0 &&
         curSpawnAi != reinterpret_cast<std::uintptr_t>(&SlotDetour_SpawnAIInternal))) {
        LogLine(L"[gameplay] spawn_ai slot unreadable; refusing.");
        return false;
    }
    g_trampolineSpawnAi = moduleBase + kTrampSpawnAiRva;

    const std::uintptr_t slotSpawnEmpowered = moduleBase + kSlotSpawnEmpoweredRva;
    std::uintptr_t curSpawnEmpowered = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotSpawnEmpowered), &curSpawnEmpowered, sizeof(curSpawnEmpowered)) ||
        (curSpawnEmpowered != 0 &&
         curSpawnEmpowered != reinterpret_cast<std::uintptr_t>(&SlotDetour_SpawnSingleEmpoweredAI))) {
        LogLine(L"[gameplay] spawn_empowered slot unreadable; refusing.");
        return false;
    }
    g_trampolineSpawnEmpowered = moduleBase + kTrampSpawnEmpoweredRva;

    const std::uintptr_t slotCollClear = moduleBase + kSlotCollClearRva;
    std::uintptr_t curCollClear = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotCollClear), &curCollClear, sizeof(curCollClear)) ||
        (curCollClear != 0 &&
         curCollClear != reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleClearPerSlot))) {
        LogLine(L"[gameplay] coll_clear slot unreadable; refusing.");
        return false;
    }
    g_trampolineCollClear = moduleBase + kTrampCollClearRva;

    const std::uintptr_t slotCollSlot = moduleBase + kSlotCollSlotRva;
    std::uintptr_t curCollSlot = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotCollSlot), &curCollSlot, sizeof(curCollSlot)) ||
        (curCollSlot != 0 &&
         curCollSlot != reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleGetCurrentSlotList))) {
        LogLine(L"[gameplay] coll_slot slot unreadable; refusing.");
        return false;
    }
    g_trampolineCollSlot = moduleBase + kTrampCollSlotRva;

    const std::uintptr_t slotTargetSpawn = moduleBase + kSlotTargetSpawnRva;
    std::uintptr_t curTargetSpawn = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotTargetSpawn), &curTargetSpawn, sizeof(curTargetSpawn)) ||
        (curTargetSpawn != 0 &&
         curTargetSpawn != reinterpret_cast<std::uintptr_t>(&SlotDetour_TargetSpawnEntity))) {
        LogLine(L"[gameplay] target_spawn slot unreadable; refusing.");
        return false;
    }
    g_trampolineTargetSpawn = moduleBase + kTrampTargetSpawnRva;

    const std::uintptr_t slotLogicSpawnFx = moduleBase + kSlotLogicSpawnFxRva;
    std::uintptr_t curLogicSpawnFx = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotLogicSpawnFx), &curLogicSpawnFx, sizeof(curLogicSpawnFx)) ||
        (curLogicSpawnFx != 0 &&
         curLogicSpawnFx != reinterpret_cast<std::uintptr_t>(&SlotDetour_LogicSpawnFx))) {
        LogLine(L"[gameplay] logic_spawn_fx slot unreadable; refusing.");
        return false;
    }
    g_trampolineLogicSpawnFx = moduleBase + kTrampLogicSpawnFxRva;

    const std::uintptr_t slotBossHudShow = moduleBase + kSlotBossHudShowRva;
    std::uintptr_t curBossHudShow = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotBossHudShow), &curBossHudShow, sizeof(curBossHudShow)) ||
        (curBossHudShow != 0 &&
         curBossHudShow != reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudShow))) {
        LogLine(L"[gameplay] boss_hud_show slot unreadable; refusing.");
        return false;
    }
    g_trampolineBossHudShow = moduleBase + kTrampBossHudShowRva;

    const std::uintptr_t slotBossHudHide = moduleBase + kSlotBossHudHideRva;
    std::uintptr_t curBossHudHide = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotBossHudHide), &curBossHudHide, sizeof(curBossHudHide)) ||
        (curBossHudHide != 0 &&
         curBossHudHide != reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudHide))) {
        LogLine(L"[gameplay] boss_hud_hide slot unreadable; refusing.");
        return false;
    }
    g_trampolineBossHudHide = moduleBase + kTrampBossHudHideRva;

    const std::uintptr_t slotBossHudDtor = moduleBase + kSlotBossHudDtorRva;
    std::uintptr_t curBossHudDtor = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotBossHudDtor), &curBossHudDtor, sizeof(curBossHudDtor)) ||
        (curBossHudDtor != 0 &&
         curBossHudDtor != reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudDtor))) {
        LogLine(L"[gameplay] boss_hud_dtor slot unreadable; refusing.");
        return false;
    }
    g_trampolineBossHudDtor = moduleBase + kTrampBossHudDtorRva;

    const std::uintptr_t slotBossHudUpd = moduleBase + kSlotBossHudUpdRva;
    std::uintptr_t curBossHudUpd = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotBossHudUpd), &curBossHudUpd, sizeof(curBossHudUpd)) ||
        (curBossHudUpd != 0 &&
         curBossHudUpd != reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudUpdate))) {
        LogLine(L"[gameplay] boss_hud_upd slot unreadable; refusing.");
        return false;
    }
    g_trampolineBossHudUpd = moduleBase + kTrampBossHudUpdRva;

    const std::uintptr_t slotHudScrPreUpd = moduleBase + kSlotHudScrPreUpdRva;
    std::uintptr_t curHudScrPreUpd = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotHudScrPreUpd), &curHudScrPreUpd, sizeof(curHudScrPreUpd)) ||
        (curHudScrPreUpd != 0 &&
         curHudScrPreUpd != reinterpret_cast<std::uintptr_t>(&SlotDetour_HudScreenPreUpdate))) {
        LogLine(L"[gameplay] hud_scr_preupd slot unreadable; refusing.");
        return false;
    }
    g_trampolineHudScrPreUpd = moduleBase + kTrampHudScrPreUpdRva;

    const std::uintptr_t slotBossScrDtor = moduleBase + kSlotBossScrDtorRva;
    std::uintptr_t curBossScrDtor = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotBossScrDtor), &curBossScrDtor, sizeof(curBossScrDtor)) ||
        (curBossScrDtor != 0 &&
         curBossScrDtor != reinterpret_cast<std::uintptr_t>(&SlotDetour_BossScreenDtor))) {
        LogLine(L"[gameplay] boss_scr_dtor slot unreadable; refusing.");
        return false;
    }
    g_trampolineBossScrDtor = moduleBase + kTrampBossScrDtorRva;

    const std::uintptr_t slotBossBarBcast = moduleBase + kSlotBossBarBcastRva;
    std::uintptr_t curBossBarBcast = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotBossBarBcast), &curBossBarBcast, sizeof(curBossBarBcast)) ||
        (curBossBarBcast != 0 &&
         curBossBarBcast != reinterpret_cast<std::uintptr_t>(&SlotDetour_BossBarBroadcast))) {
        LogLine(L"[gameplay] boss_bar_bcast slot unreadable; refusing.");
        return false;
    }
    g_trampolineBossBarBcast = moduleBase + kTrampBossBarBcastRva;

    const std::uintptr_t slotBossBarDeact = moduleBase + kSlotBossBarDeactRva;
    std::uintptr_t curBossBarDeact = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotBossBarDeact), &curBossBarDeact, sizeof(curBossBarDeact)) ||
        (curBossBarDeact != 0 &&
         curBossBarDeact != reinterpret_cast<std::uintptr_t>(&SlotDetour_BossBarDeactivate))) {
        LogLine(L"[gameplay] boss_bar_deact slot unreadable; refusing.");
        return false;
    }
    g_trampolineBossBarDeact = moduleBase + kTrampBossBarDeactRva;

    if (!WriteSlot(slotScore, reinterpret_cast<std::uintptr_t>(&SlotDetour_AddScore)) ||
        !WriteSlot(slotDamage, reinterpret_cast<std::uintptr_t>(&SlotDetour_DeferredDamage)) ||
        !WriteSlot(slotParry, reinterpret_cast<std::uintptr_t>(&SlotDetour_ShieldParry)) ||
        !WriteSlot(slotKilled, reinterpret_cast<std::uintptr_t>(&SlotDetour_AIKilled)) ||
        !WriteSlot(slotHud, reinterpret_cast<std::uintptr_t>(&SlotDetour_BroadcastNow)) ||
        !WriteSlot(slotPacket, reinterpret_cast<std::uintptr_t>(&SlotDetour_DamagePacketCtor)) ||
        !WriteSlot(slotMeterAdd, reinterpret_cast<std::uintptr_t>(&SlotDetour_MeterAddCharge)) ||
        !WriteSlot(slotCampaignDiff, reinterpret_cast<std::uintptr_t>(&SlotDetour_CampaignSetDifficulty)) ||
        !WriteSlot(slotSpawnAi, reinterpret_cast<std::uintptr_t>(&SlotDetour_SpawnAIInternal)) ||
        !WriteSlot(slotSpawnEmpowered, reinterpret_cast<std::uintptr_t>(&SlotDetour_SpawnSingleEmpoweredAI)) ||
        !WriteSlot(slotCollClear, reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleClearPerSlot)) ||
        !WriteSlot(slotCollSlot, reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleGetCurrentSlotList)) ||
        !WriteSlot(slotTargetSpawn, reinterpret_cast<std::uintptr_t>(&SlotDetour_TargetSpawnEntity)) ||
        !WriteSlot(slotLogicSpawnFx, reinterpret_cast<std::uintptr_t>(&SlotDetour_LogicSpawnFx)) ||
        !WriteSlot(slotBossHudShow, reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudShow)) ||
        !WriteSlot(slotBossHudHide, reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudHide)) ||
        !WriteSlot(slotBossHudDtor, reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudDtor)) ||
        !WriteSlot(slotBossHudUpd, reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudUpdate)) ||
        !WriteSlot(slotHudScrPreUpd, reinterpret_cast<std::uintptr_t>(&SlotDetour_HudScreenPreUpdate)) ||
        !WriteSlot(slotBossScrDtor, reinterpret_cast<std::uintptr_t>(&SlotDetour_BossScreenDtor)) ||
        !WriteSlot(slotBossBarBcast, reinterpret_cast<std::uintptr_t>(&SlotDetour_BossBarBroadcast)) ||
        !WriteSlot(slotBossBarDeact, reinterpret_cast<std::uintptr_t>(&SlotDetour_BossBarDeactivate))) {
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
    g_slotAddrs[7] = slotCampaignDiff;
    g_slotValues[7] = reinterpret_cast<std::uintptr_t>(&SlotDetour_CampaignSetDifficulty);
    g_slotAddrs[8] = slotSpawnAi;
    g_slotValues[8] = reinterpret_cast<std::uintptr_t>(&SlotDetour_SpawnAIInternal);
    g_slotAddrs[9] = slotSpawnEmpowered;
    g_slotValues[9] = reinterpret_cast<std::uintptr_t>(&SlotDetour_SpawnSingleEmpoweredAI);
    g_slotAddrs[10] = slotCollClear;
    g_slotValues[10] = reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleClearPerSlot);
    g_slotAddrs[11] = slotCollSlot;
    g_slotValues[11] = reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleGetCurrentSlotList);
    g_slotAddrs[12] = slotTargetSpawn;
    g_slotValues[12] = reinterpret_cast<std::uintptr_t>(&SlotDetour_TargetSpawnEntity);
    g_slotAddrs[13] = slotLogicSpawnFx;
    g_slotValues[13] = reinterpret_cast<std::uintptr_t>(&SlotDetour_LogicSpawnFx);
    g_slotAddrs[14] = slotBossHudShow;
    g_slotValues[14] = reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudShow);
    g_slotAddrs[15] = slotBossHudHide;
    g_slotValues[15] = reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudHide);
    g_slotAddrs[16] = slotBossHudDtor;
    g_slotValues[16] = reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudDtor);
    g_slotAddrs[17] = slotBossHudUpd;
    g_slotValues[17] = reinterpret_cast<std::uintptr_t>(&SlotDetour_BossHudUpdate);
    g_slotAddrs[18] = slotHudScrPreUpd;
    g_slotValues[18] = reinterpret_cast<std::uintptr_t>(&SlotDetour_HudScreenPreUpdate);
    g_slotAddrs[19] = slotBossScrDtor;
    g_slotValues[19] = reinterpret_cast<std::uintptr_t>(&SlotDetour_BossScreenDtor);
    g_slotAddrs[20] = slotBossBarBcast;
    g_slotValues[20] = reinterpret_cast<std::uintptr_t>(&SlotDetour_BossBarBroadcast);
    g_slotAddrs[21] = slotBossBarDeact;
    g_slotValues[21] = reinterpret_cast<std::uintptr_t>(&SlotDetour_BossBarDeactivate);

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

    wchar_t line[256]{};
    swprintf_s(line,
               L"[gameplay] active (AddScore + DeferredDamage + ShieldParry + AIKilled + HUD + Damage + SpearMeter + PurgaMode + TargetSpawn + BlueFire + MultiBossHUD), stage %d.",
               g_gameplayStage.load());
    LogLine(line);

    StartRuntimePublisher();
    return true;
}

} // namespace survival_shield
