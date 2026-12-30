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
#include "MusicController.hpp"
#include "MusicIpc.hpp"
#include "PurgaMode.hpp"
#include "SurvivalShieldCore.hpp"
#include "UiBridge.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>
#include <utility>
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
constexpr std::uint32_t kTrampAeKillAllEncRva = 0x00BA5990;
constexpr std::uint32_t kSlotAeKillAllEncRva = 0x0B6130E0;
constexpr std::uint32_t kTrampAeEncUserFlagRva = 0x00BA84B0;
constexpr std::uint32_t kSlotAeEncUserFlagRva = 0x0B6130E8;
constexpr std::uint32_t kTrampPerkAddRva = 0x00BA85C0;
constexpr std::uint32_t kSlotPerkAddRva = 0x0B6130F0;
constexpr std::uint32_t kTrampAnimLogicEventRva = 0x00BE6DE0;
constexpr std::uint32_t kSlotAnimLogicEventRva = 0x0B6130F8;
constexpr std::uint32_t kTrampGlobalEncUpdateRva = 0x00C29520;
constexpr std::uint32_t kSlotGlobalEncUpdateRva = 0x0B613100;
constexpr std::uint32_t kTrampBreakMoraleShieldRva = 0x00C91C60;
constexpr std::uint32_t kSlotBreakMoraleShieldRva = 0x0B613108;
constexpr std::uint32_t kTrampNoticeAiKillRva = 0x00CA4920;
constexpr std::uint32_t kSlotNoticeAiKillRva = 0x0B613110;
constexpr std::uint32_t kTrampLogicDispatchRva = 0x00CCC7A0;
constexpr std::uint32_t kSlotLogicDispatchRva = 0x0B613118;
constexpr std::uint32_t kTrampAkSetStateRva = 0x00D34B50;
constexpr std::uint32_t kSlotAkSetStateRva = 0x0B613120;
constexpr std::uint32_t kTrampAkSetSwitchRva = 0x00D7C230;
constexpr std::uint32_t kSlotAkSetSwitchRva = 0x0B613128;
constexpr std::uint32_t kTrampHasWarehouseItemRva = 0x00D7F240;
constexpr std::uint32_t kSlotHasWarehouseItemRva = 0x0B613130;
constexpr std::uint32_t kTrampCollListInGameRva = 0x00D855A0;
constexpr std::uint32_t kSlotCollListInGameRva = 0x0B613138;
constexpr std::uint32_t kTrampCollListProfileRva = 0x00D97800;
constexpr std::uint32_t kSlotCollListProfileRva = 0x0B613140;
constexpr std::uint32_t kTrampCampaignCompleteRva = 0x00D9B960;
constexpr std::uint32_t kSlotCampaignCompleteRva = 0x0B613148;
constexpr std::uint32_t kTrampCollPopulateRva = 0x00DAE8C0;
constexpr std::uint32_t kSlotCollPopulateRva = 0x0B613150;
constexpr std::uint32_t kTrampApplyCosmeticSkinRva = 0x00DEA630;
constexpr std::uint32_t kSlotApplyCosmeticSkinRva = 0x0B613158;
constexpr std::uint32_t kTrampFxAllocHandleRva = 0x00E01810;
constexpr std::uint32_t kSlotFxAllocHandleRva = 0x0B613160;
constexpr std::uint32_t kTrampEquippedSerializeRva = 0x00E022A0;
constexpr std::uint32_t kSlotEquippedSerializeRva = 0x0B613168;
constexpr std::uint32_t kTrampSetCosmeticFxRva = 0x00E69180;
constexpr std::uint32_t kSlotSetCosmeticFxRva = 0x0B613170;
constexpr std::uint32_t kTrampFxSetupRva = 0x00F4FEB0;
constexpr std::uint32_t kSlotFxSetupRva = 0x0B613178;
constexpr std::uint32_t kTrampFxStartParticleRva = 0x00F6A3D0;
constexpr std::uint32_t kSlotFxStartParticleRva = 0x0B613180;
constexpr std::uint32_t kTrampFxUpdateParticleRva = 0x00F6C4A0;
constexpr std::uint32_t kSlotFxUpdateParticleRva = 0x0B613188;
constexpr std::uint32_t kTrampFxStartLightRva = 0x00F6CB80;
constexpr std::uint32_t kSlotFxStartLightRva = 0x0B613190;
constexpr std::uint32_t kTrampFxUpdateLightRva = 0x00F77980;
constexpr std::uint32_t kSlotFxUpdateLightRva = 0x0B613198;
constexpr std::uint32_t kTrampFxCbGetTimeGroupRva = 0x00F9EB50;
constexpr std::uint32_t kSlotFxCbGetTimeGroupRva = 0x0B6131A0;
constexpr std::uint32_t kTrampIsInPhotoModeRva = 0x00FEBE90;
constexpr std::uint32_t kSlotIsInPhotoModeRva = 0x0B6131A8;
constexpr std::uint32_t kTrampApplyEquippedSkinsRva = 0x010531D0;
constexpr std::uint32_t kSlotApplyEquippedSkinsRva = 0x0B6131B0;
constexpr std::uint32_t kTrampApplyEquippedCharSkinRva = 0x01055460;
constexpr std::uint32_t kSlotApplyEquippedCharSkinRva = 0x0B6131B8;
constexpr std::uint32_t kTrampWhDtorRva = 0x010A76A0;
constexpr std::uint32_t kSlotWhDtorRva = 0x0B6131C0;
constexpr std::uint32_t kTrampCollScanRva = 0x0112F570;
constexpr std::uint32_t kSlotCollScanRva = 0x0B6131C8;
constexpr std::uint32_t kTrampSaveSlotUpdRva = 0x01132700;
constexpr std::uint32_t kSlotSaveSlotUpdRva = 0x0B6131D0;
constexpr std::uint32_t kTrampDiffSelectUpdRva = 0x01137500;
constexpr std::uint32_t kSlotDiffSelectUpdRva = 0x0B6131D8;
constexpr std::uint32_t kDeclWarehouseItemVtableRva = 0x038BF720U;
constexpr std::uint32_t kExeImageSizeApprox = 0x0B8F1000U;

// Cosmetic FX callback, scoped IsInPhotoMode/GetTimeGroup, & visibility scope RVAs (Update 5 verified):
//   - AssignEntityPtr(idManagedClassPtr<idEntity>*, idEntity*) @ 0x00D984A0
//   - idAnimatedEntity::StartCosmeticSkinFX(entity, condition) @ 0x0137A730
//   - idEntity FX component embedded idFXCallback vtable @ 0x03639078 (vt[+0x28] @ 0x01448250)
//   - idMapInstanceLocal::IsInPhotoMode @ 0x00E0C0E0 reads photoModeActive byte @ +0x561481
//     (never mutated; spoofed to 1 ONLY for the 3 old idFXManager callers below)
//   - idMapInstanceLocal::gameTimeManager @ +0x2CB4E8 (paused byte @ +0x1FD, groups ptr @ +0x10, stride 0x48)
//   - idRenderModel::SetVisibilityScope(rm, enable, scopeMask) @ 0x008A3650
//   - idRenderModel handle page table @ 0x08CF99F0
constexpr std::uint32_t kAssignEntityPtrRva = 0x00D984A0;
constexpr std::uint32_t kResourceSetLifetimeRva = 0x00CFD3E0;
constexpr std::uint32_t kResourceListHeadPtrRva = 0x0A417DA0;
constexpr std::uint32_t kResListLockRva = 0x021B5310;
constexpr std::uint32_t kResListUnlockRva = 0x021B5350;
constexpr std::uint32_t kLockExclRva = 0x021B52E0;
constexpr std::uint32_t kUnlockExclRva = 0x021B5340;
constexpr std::uint32_t kImageStreamerTryLockRva = 0x021B5260;
constexpr std::uint32_t kImageStreamerUnlock1Rva = 0x021B52A0;
constexpr std::uint32_t kImageStreamerFlushRva = 0x00CDD180;
constexpr std::uint32_t kGetDeclStringListRva = 0x00491630;
constexpr std::uint8_t kResourceLifetimePermanent = 2U;
// GPU pool globals used strictly for BEFORE/AFTER delta pinning around Heap-0
// custom Slayer skin preload (never global MarkStatic, which would pin Level-Heap
// shell resources and cause UAF crashes when unloading shell).
constexpr std::uint32_t kGpuMaterialPoolPtrRva = 0x07AB4898;
constexpr std::uint32_t kGpuImageStreamerPtrRva = 0x07AB4978;
constexpr std::uint32_t kGpuBufferPoolPtrRva = 0x07AB48C0;
constexpr std::uint32_t kGpuRenderImagePoolPtrRva = 0x07AB4918;
constexpr std::uint32_t kGpuSamplerTableRva = 0x0996BE40;
constexpr std::uint32_t kGpuShaderStatePoolRva = 0x09335EB8;
constexpr std::uint32_t kMapGetFxManagerRva = 0x00E09400;
constexpr std::uint32_t kStartCosmeticSkinFxRva = 0x0137A730;
constexpr std::uint32_t kFxStopParmsCtorRva = 0x02C65AF0;
constexpr std::uint32_t kFxManagerFreeFxRva = 0x02C67AC0;
constexpr std::uint32_t kFxManagerStopFxRva = 0x02C71DB0;
constexpr std::uint32_t kEntityFxCallbackVtableRva = 0x03639078;
constexpr std::size_t kMapPhotoModeOffset = 0x561481U;
constexpr std::size_t kMapGameTimeMgrOffset = 0x2CB4E8U;
constexpr std::size_t kGameTimePausedOffset = 0x1FDU;
constexpr std::size_t kGameTimeGroupStride = 0x48U;
constexpr std::int32_t kGameTimePhotoMode = 2;
constexpr std::int32_t kGameTimePaused = 4;
constexpr std::uintptr_t kPhotoModeCallerUpdateFxRva = 0x00E545CAU; // MapInstance::UpdateFX -> idFXManager::Update
constexpr std::uintptr_t kPhotoModeCallerStartFxRva = 0x02C7039BU;  // idFXManager::StartFX
constexpr std::uintptr_t kPhotoModeCallerStopFxRva = 0x02C77C1BU;   // idFXManager::StopFX
constexpr std::uintptr_t kFxCbCallerUpdateGroup1Rva = 0x02C77779U;  // idFXManager::UpdateActionGroup (pending)
constexpr std::uintptr_t kFxCbCallerUpdateGroup2Rva = 0x02C7787BU;  // idFXManager::UpdateActionGroup (active)
constexpr std::uintptr_t kFxCbCallerActionTimeRva = 0x02C77EB2U;    // idFXManager action time lookup
constexpr std::uintptr_t kFxCbCallerUpdateLoopRva = 0x02C77FF7U;    // idFXManager action update loop
constexpr std::uint32_t kRenderModelShowRva = 0x008A0A20;
constexpr std::uint32_t kRenderModelSetVisScopeRva = 0x008A3650;
constexpr std::uint32_t kRenderModelHideRva = 0x008A36C0;
constexpr std::uint32_t kRenderModelHandleTableRva = 0x08CF99F0;
constexpr std::size_t kMapFxMgrOffset = 0x21EB40U;
constexpr std::uint8_t kRmvsMenuBit = 0x08U;

// Cosmetic-only idFXManager activation (Update 5 verified):
//   - g_enableOldFxManager idCVar @ 0x0B28DB90 defaults to "0" and gates all 14 idFXManager methods.
//   - idCVar::SetString(cvar, value, force) @ 0x0214C720.
//   - Out of 24 direct idFXManager::AllocHandle (0x02C68020) call sites in the binary, ONLY 3 allocate
//     cosmeticFxActionGroup (+0xE68 / +0x8190); all other 21 are legacy Doom Eternal FX callers.
constexpr std::uint32_t kCvarEnableOldFxManagerRva = 0x0B28DB90;
constexpr std::uint32_t kCVarSetStringRva = 0x0214C720;
constexpr std::uintptr_t kCosmeticAllocCallerSetSkinFxRva = 0x0137493FU;   // idAnimatedEntity::SetCosmeticSkinFX
constexpr std::uintptr_t kCosmeticAllocCallerHandsInitRva = 0x01A80469U;   // idHands::InitCosmeticFX
constexpr std::uintptr_t kCosmeticAllocCallerFxCompInitRva = 0x01A2E163U;  // idAnimatedEntity FX comp +0xE68 init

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
constexpr std::uint32_t kSetChampionShieldRva = 0x013F8460;
constexpr std::uint32_t kGlobalEncCanSpawnAiRva = 0x01416410;
constexpr std::uint32_t kResolveEntitySlotToEntityRva = 0x02685A10;
constexpr std::uint32_t kCastToIdAiRva = 0x02749420;
constexpr std::uint32_t kWaitAIRemainingVtableRva = 0x0361B750;
constexpr std::uint32_t kWaitMultipleConditionsVtableRva = 0x0361B318;
constexpr std::uint32_t kWaitKillCountVtableRva = 0x0361B5E8;
constexpr std::size_t kEncStateOffset = 0x5A8U;
constexpr std::size_t kEncMoraleSpawnDataOffset = 0x6A0U;
constexpr std::size_t kEncMoraleShieldBrokenOffset = 0x7F4U;
constexpr std::size_t kEncMaxMoraleOffset = 0x830U;
constexpr std::size_t kEncCurrentMoraleOffset = 0x834U;
constexpr std::size_t kEncMoraleCaptainDeadOffset = 0x838U;
constexpr std::size_t kEncMoraleChampionPtrOffset = 0x840U;
constexpr std::size_t kEncMoraleChampionRawPtrOffset = 0x848U;
constexpr std::size_t kEncCombatIntensityOffset = 0x860U;
constexpr std::size_t kEncFallbackIntensityOffset = 0x864U;
constexpr std::size_t kMapEncManagersPtrOffset = 0x2CBA48U;
constexpr std::size_t kMapEncManagersNumOffset = 0x2CBA50U;
constexpr std::size_t kEncWaitListPtrOffset = 0xA60U;
constexpr std::size_t kEncWaitListNumOffset = 0xA68U;
constexpr std::size_t kWaitAiRemGroupLabelPtrOffset = 0x50U;
constexpr std::size_t kWaitAiRemSpawnMaskOffset = 0x80U;
constexpr std::size_t kWaitAiRemListPtrOffset = 0xA8U;
constexpr std::size_t kWaitAiRemListNumOffset = 0xB0U;
constexpr std::size_t kWaitAiRemTargetCountOffset = 0xC0U;
constexpr std::size_t kWaitMultiChildrenPtrOffset = 0xB0U;
constexpr std::size_t kWaitMultiChildrenNumOffset = 0xB8U;
constexpr std::size_t kWaitKillCountGroupLabelPtrOffset = 0x50U;
constexpr std::size_t kWaitKillCountSpawnMaskOffset = 0x80U;
constexpr std::size_t kWaitKillCountCurOffset = 0xA8U;
constexpr std::size_t kWaitKillCountTargetOffset = 0xACU;
constexpr std::size_t kGlobalEncInCombatAudioOffset = 0x900U;
constexpr std::size_t kGlobalEncInFallbackAudioOffset = 0x901U;
constexpr std::size_t kGlobalEncCombatEncRawPtrOffset = 0x940U;
constexpr std::size_t kGlobalEncFallbackEncRawPtrOffset = 0x960U;
constexpr std::size_t kGlobalEncSoundEventDeclOffset = 0x9B8U;
constexpr std::size_t kGlobalEncCombatStateDeclOffset = 0x9C0U;
constexpr std::size_t kGlobalEncMusicStateDeclOffset = 0x9C8U;
constexpr std::size_t kSpawnDataAiTypeOffset = 0x00U;
constexpr std::size_t kSpawnDataGroupLabelPtrOffset = 0x30U;
constexpr std::size_t kSpawnDataIsMoraleChampionOffset = 0x140U;
constexpr std::uint32_t kManagedClassPtrAssignRva = 0x00D984A0;
constexpr std::uint32_t kManagedClassPtrUnlinkRva = 0x004D0FF0;
constexpr std::uint32_t kSpawnDataCtorRva = 0x00F8A350;
constexpr std::uint32_t kSpawnDataDtorRva = 0x00F8A460;
constexpr std::uint32_t kIdStrAssignRva = 0x018A36A0;
constexpr std::uint32_t kIdListAssignRva = 0x00488E10;
constexpr std::uint32_t kPhysicsGetOriginRva = 0x0198B050;
constexpr std::size_t kSpawnDataSize = 0x150U;
constexpr std::uint32_t kInvalidSpawnId = 0x1FFFFFEU;
constexpr std::size_t kSpawnGroupSpawnersListOffset = 0x6A0U;
constexpr std::size_t kSpawnGroupSpawnersNumOffset = 0x6A8U;
constexpr std::size_t kSpawnGroupEntryStride = 0x38U;
constexpr std::size_t kCampaignSetDiffFieldOffset = 0x148;
constexpr std::int32_t kDifficultyRocolaSentinel = -2; // DIFFICULTY_NONE (unused in SP -> opens Rocola UI)
constexpr std::int32_t kDifficultyNightmare = 3;
constexpr std::int32_t kDifficultyUltraNightmare = 5;
constexpr std::int32_t kDifficultyPurgaSentinel = 6;       // DIFFICULTY_NIGHTMARE_PLUS (unused in vanilla SP)
constexpr std::int32_t kDifficultyJuicioFinalSentinel = 7; // DIFFICULTY_MAX (unused in SP -> Juicio Final permadeath)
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
constexpr std::uint32_t kGetDeclWarehouseItemListRva = 0x01CED5E0; // returns idDeclTypeInfo* @ 0x0A940320
constexpr std::uint32_t kGetDeclCollectiblesListRva = 0x01CEFA20;  // returns idDeclTypeInfo* @ 0x0A940810
constexpr std::uint32_t kDeclReloadFromFileWrapperRva = 0x00476F30; // 2-arg wrapper (decl, readFromContainer) -> 0x00476FB0
constexpr std::uint32_t kGetProductionRva = 0x0213A850;
constexpr std::uint32_t kSetProductionRva = 0x0213ADC0;
constexpr std::uint32_t kResourceManagerPtrRva = 0x07AB42C8;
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

// Read-only Wwise state table & music object probes (verified in Update 5 @
// 0x00D25920 [GetWwiseStates = +0x4D530], 0x00D25840 [GetMusicSystem = +0x2CB570],
// 0x00D29608 [musicGameObjectId = +0x1A40], and 0x00D5012F..0x00D50184).
constexpr std::uint32_t kSoundSystemPtrRva = 0x07AB4838;
constexpr std::size_t kSoundWwiseStatesOffset = 0x04D530;
constexpr std::size_t kSoundMusicSystemOffset = 0x2CB570;
constexpr std::size_t kMusicSystemGameObjOffset = 0x1A40;
constexpr std::size_t kWwiseStatesArrayPtrOffset = 0x1A40;
constexpr std::size_t kWwiseStatesCountOffset = 0x1A48;
constexpr std::size_t kWwiseStatesEntryStride = 0x128;
constexpr std::size_t kWwiseStatesCurrentOffset = 0x120;

// Wwise MASTER CAkMusicSwitchCntr (0x005B7121) runtime Rule[0] transition tuner (Update 5 verified):
constexpr std::uint32_t kWwiseIdxAudioNodePtrRva = 0x0B120770;
constexpr std::uint32_t kWwiseSampleRateRva = 0x06B4DB88;
constexpr std::uint32_t kWwiseMusicSwitchCntrVtableRva = 0x03B0B900;
constexpr std::uint32_t kWwiseMasterMusicSwitchNodeId = 0x005B7121U;
constexpr std::size_t kWwiseMusicTransAwareRulesPtrOffset = 0x128U;
constexpr std::size_t kWwiseMusicTransAwareRulesCountOffset = 0x130U;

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
std::uintptr_t g_trampolineAeKillAllEnc = 0;
std::uintptr_t g_trampolineAeEncUserFlag = 0;
std::uintptr_t g_trampolinePerkAdd = 0;
std::uintptr_t g_trampolineAnimLogicEvent = 0;
std::uintptr_t g_trampolineGlobalEncUpdate = 0;
std::uintptr_t g_trampolineBreakMoraleShield = 0;
std::uintptr_t g_trampolineNoticeAiKill = 0;
std::uintptr_t g_trampolineLogicDispatch = 0;
std::uintptr_t g_trampolineAkSetState = 0;
std::uintptr_t g_trampolineAkSetSwitch = 0;
std::uintptr_t g_trampolineHasWarehouseItem = 0;
std::uintptr_t g_trampolineCollListInGame = 0;
std::uintptr_t g_trampolineCollListProfile = 0;
std::uintptr_t g_trampolineCampaignComplete = 0;
std::uintptr_t g_trampolineCollPopulate = 0;
std::uintptr_t g_trampolineApplyCosmeticSkin = 0;
std::uintptr_t g_trampolineFxAllocHandle = 0;
std::uintptr_t g_trampolineEquippedSerialize = 0;
std::uintptr_t g_trampolineSetCosmeticFx = 0;
std::uintptr_t g_trampolineFxSetup = 0;
std::uintptr_t g_trampolineFxStartParticle = 0;
std::uintptr_t g_trampolineFxUpdateParticle = 0;
std::uintptr_t g_trampolineFxStartLight = 0;
std::uintptr_t g_trampolineFxUpdateLight = 0;
std::uintptr_t g_trampolineFxCbGetTimeGroup = 0;
std::uintptr_t g_trampolineIsInPhotoMode = 0;
std::uintptr_t g_trampolineApplyEquippedSkins = 0;
std::uintptr_t g_trampolineApplyEquippedCharSkin = 0;
std::uintptr_t g_trampolineWhDtor = 0;
std::uintptr_t g_trampolineCollScan = 0;
std::uintptr_t g_trampolineSaveSlotUpd = 0;
std::uintptr_t g_trampolineDiffSelectUpd = 0;
std::uintptr_t g_cachedModuleBase = 0;
std::atomic<const void*> g_declStrPurga{nullptr};
std::atomic<const void*> g_declStrPurgaModified{nullptr};
std::atomic<const void*> g_declStrUltrapurgatorio{nullptr};
std::atomic<const void*> g_declStrUltrapurgatorioModified{nullptr};
std::atomic<std::uint8_t> g_lastUiDiffSelectTier{0U};
std::atomic<void*> g_lastGlobalEncMgr{nullptr};
std::atomic<std::uint64_t> g_worldGeneration{1ULL};
std::atomic<bool> g_activeEncounterRunning{false};

// Dynamic Music / Rocola state & IPC
MusicController g_music;
std::atomic<std::uint64_t> g_musicGameObjectId{0ULL};
std::atomic<std::uint64_t> g_rocolaOpenReqSeq{0ULL};
std::atomic<bool> g_rocolaPreviewCustomActive{false};
std::atomic<bool> g_rocolaPreviewOfficialActive{false};
std::mutex g_musicIpcMutex;
HANDLE g_musicIpcMapping = nullptr;
MusicIpcState* g_musicIpc = nullptr;
std::uint64_t g_customPlaySeq = 0ULL;
std::filesystem::path g_musicFolderPath;

using AkSetStateFn = std::uint32_t(__fastcall*)(std::uint32_t stateGroup, std::uint32_t state);
using AkSetSwitchFn = std::uint32_t(__fastcall*)(std::uint32_t switchGroup,
                                                 std::uint32_t switchState,
                                                 std::uint64_t gameObjectId);

std::uint32_t TryInvokeAkSetState(std::uintptr_t tramp,
                                  std::uint32_t groupId,
                                  std::uint32_t stateId) noexcept {
    if (tramp == 0) {
        return 0U;
    }
    __try {
        return reinterpret_cast<AkSetStateFn>(tramp)(groupId, stateId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0xFFFFFFFFU;
    }
}

std::uint32_t TryInvokeAkSetSwitch(std::uintptr_t tramp,
                                   std::uint32_t groupId,
                                   std::uint32_t switchId,
                                   std::uint64_t gameObjId) noexcept {
    if (tramp == 0 || gameObjId == 0ULL) {
        return 0U;
    }
    __try {
        return reinterpret_cast<AkSetSwitchFn>(tramp)(groupId, switchId, gameObjId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0xFFFFFFFFU;
    }
}

// Coordinates Purga Mode twin pairs so killing the 1st twin of a stat-upgrade
// Leader does not wipe the surviving twin or prematurely award Demonic Essence.
PurgaTwinCoordinator g_purgaTwins;

using AeKillAllEncFn = void*(__fastcall*)(void* aiEntity,
                                          void* retOut,
                                          void* animEvent,
                                          float f0,
                                          float f1,
                                          float f2,
                                          std::int32_t flags);
using AeEncUserFlagFn = void*(__fastcall*)(void* aiEntity,
                                           void* retOut,
                                           void* animEvent,
                                           const char* flagName);
using PerkAddFn = void(__fastcall*)(void* perkComp,
                                    void* perkDecl,
                                    std::uint8_t arg3,
                                    std::uint8_t arg4,
                                    std::uint8_t arg5,
                                    std::uint8_t arg6);
using AnimLogicEventFn = void(__fastcall*)(void* logicSystem,
                                           void* entity,
                                           void* logicEventProps);
using GlobalEncUpdateFn = void(__fastcall*)(void* globalEncMgr, void* mapInstance);
using BreakMoraleShieldFn = void(__fastcall*)(void* encMgr);
using NoticeAiKillFn = void(__fastcall*)(void* encMgr,
                                         void* a2,
                                         std::uint64_t a3,
                                         std::uint64_t a4,
                                         std::int32_t entityIndex,
                                         std::uint64_t a6,
                                         std::uint64_t a7,
                                         std::uint64_t a8);
using LogicDispatchFn = void(__fastcall*)(void* logicSystem, void* msg);
using SetChampionShieldFn = void(__fastcall*)(void* encMgr, std::uint8_t enable, void* ai);
using GlobalEncCanSpawnAiFn = std::uint8_t(__fastcall*)(void* globalEncMgr, std::int32_t count);

struct AnimLogicEventProps {
    void* decl = nullptr;
    std::uint32_t eventId = 0U;
    std::uint32_t pad = 0U;
};
static_assert(sizeof(AnimLogicEventProps) == 0x10U, "AnimLogicEventProps size mismatch");

bool CallAeKillAllEncSeh(std::uintptr_t tramp,
                         void* aiEntity,
                         float f0,
                         float f1,
                         float f2,
                         std::int32_t flags) noexcept {
    if (tramp == 0 || aiEntity == nullptr) {
        return false;
    }
    std::uint64_t dummyRet[4]{};
    __try {
        reinterpret_cast<AeKillAllEncFn>(tramp)(aiEntity, dummyRet, nullptr, f0, f1, f2, flags);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CallAeEncUserFlagSeh(std::uintptr_t tramp,
                          void* aiEntity,
                          const char* flagName) noexcept {
    if (tramp == 0 || aiEntity == nullptr || flagName == nullptr || flagName[0] == '\0') {
        return false;
    }
    std::uint64_t dummyRet[4]{};
    __try {
        reinterpret_cast<AeEncUserFlagFn>(tramp)(aiEntity, dummyRet, nullptr, flagName);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CallPerkAddSeh(std::uintptr_t tramp,
                    void* perkComp,
                    void* perkDecl,
                    std::uint8_t arg3,
                    std::uint8_t arg4,
                    std::uint8_t arg5,
                    std::uint8_t arg6) noexcept {
    if (tramp == 0 || perkComp == nullptr || perkDecl == nullptr) {
        return false;
    }
    __try {
        reinterpret_cast<PerkAddFn>(tramp)(perkComp, perkDecl, arg3, arg4, arg5, arg6);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CallAnimLogicEventSeh(std::uintptr_t tramp,
                           void* logicSystem,
                           void* entity,
                           void* decl,
                           std::uint32_t eventId) noexcept {
    if (tramp == 0 || logicSystem == nullptr || entity == nullptr || decl == nullptr) {
        return false;
    }
    AnimLogicEventProps props{decl, eventId, 0U};
    __try {
        reinterpret_cast<AnimLogicEventFn>(tramp)(logicSystem, entity, &props);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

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
PurgaRewardStore g_purgaRewards;
std::mutex g_rewardsReloadMutex;
std::atomic<ULONGLONG> g_lastRewardsReloadMs{0ULL};
std::mutex g_customCollListMutex;
std::atomic<bool> g_purgaModeActive{false};
std::atomic<std::uint8_t> g_purgaTierActive{0};
std::atomic<unsigned> g_purgaTwinsSpawned{0};
std::mutex g_purgaLogMutex;
int g_lastLoggedPurgaActive = -1;
std::string g_lastLoggedPurgaSlot;
std::string g_lastObservedMapName;
std::unordered_set<std::string> g_purgaObsSeen;
constexpr std::size_t kPurgaObsMaxUnique = 40U;

thread_local bool tl_inPurgaTwinSpawn = false;
thread_local bool tl_inPurgaExtraWaveSpawn = false;
thread_local bool tl_inEncounterSpawnAi = false;
thread_local int tl_empoweredSpawnDepth = 0;
thread_local std::int32_t tl_empoweredType = -1;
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

std::uint32_t ProbeLiveWwiseMusicState() noexcept {
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return 0U;
    }
    std::uintptr_t soundSystem = 0;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kSoundSystemPtrRva),
                  &soundSystem, sizeof(soundSystem)) ||
        soundSystem == 0) {
        return 0U;
    }
    const std::uintptr_t wwiseStates = soundSystem + kSoundWwiseStatesOffset;
    std::uintptr_t entriesBase = 0;
    std::int32_t entryCount = 0;
    if (!SafeRead(reinterpret_cast<const void*>(wwiseStates + kWwiseStatesArrayPtrOffset),
                  &entriesBase, sizeof(entriesBase)) ||
        entriesBase == 0 ||
        !SafeRead(reinterpret_cast<const void*>(wwiseStates + kWwiseStatesCountOffset),
                  &entryCount, sizeof(entryCount)) ||
        entryCount <= 0 || entryCount > 256) {
        return 0U;
    }
    for (std::int32_t i = 0; i < entryCount; ++i) {
        const std::uintptr_t entry =
            entriesBase + static_cast<std::size_t>(i) * kWwiseStatesEntryStride;
        std::uint32_t groupId = 0U;
        if (!SafeRead(reinterpret_cast<const void*>(entry), &groupId, sizeof(groupId))) {
            break;
        }
        if (groupId == wwise_music::kGroupMusicTitanStates) {
            std::uint32_t currentState = 0U;
            if (SafeRead(reinterpret_cast<const void*>(entry + kWwiseStatesCurrentOffset),
                         &currentState, sizeof(currentState))) {
                return currentState;
            }
            return 0U;
        }
    }
    return 0U;
}

std::uint64_t ResolveMusicGameObjectId() noexcept {
    const std::uint64_t cached = g_musicGameObjectId.load(std::memory_order_relaxed);
    if (cached != 0ULL) {
        return cached;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return 0ULL;
    }
    std::uintptr_t soundSystem = 0;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kSoundSystemPtrRva),
                  &soundSystem, sizeof(soundSystem)) ||
        soundSystem == 0) {
        return 0ULL;
    }
    std::uint64_t gameObjId = 0ULL;
    if (!SafeRead(reinterpret_cast<const void*>(
                      soundSystem + kSoundMusicSystemOffset + kMusicSystemGameObjOffset),
                  &gameObjId, sizeof(gameObjId)) ||
        gameObjId == 0ULL || gameObjId == ~0ULL) {
        return 0ULL;
    }
    if (g_musicGameObjectId.exchange(gameObjId, std::memory_order_relaxed) == 0ULL) {
        wchar_t line[160]{};
        swprintf_s(line, L"[music] probed live musicGameObjectId=0x%llX",
                   static_cast<unsigned long long>(gameObjId));
        LogLine(line);
    }
    return gameObjId;
}

enum class MasterRulePreset : std::uint8_t {
    Vanilla = 0,
    BoostOnImmediate,
    BoostOnBeatSync,
    BoostOffSmooth,
    YieldFast,
};

struct AkMusicTransitionRuleLayout {
    std::uint32_t* srcIDs;          // +0x00
    std::uint32_t srcLen;           // +0x08
    std::uint32_t srcCap;           // +0x0C
    std::uint32_t* dstIDs;          // +0x10
    std::uint32_t dstLen;           // +0x18
    std::uint32_t dstCap;           // +0x1C
    std::int32_t srcTransTime;      // +0x20 (ms)
    std::uint32_t srcFadeCurve;     // +0x24
    std::int32_t srcFadeOffset;     // +0x28 (samples)
    std::uint32_t srcCueFilterHash; // +0x2C
    std::uint32_t srcFlags;         // +0x30
    std::int32_t dstTransTime;      // +0x34 (ms)
    std::uint32_t dstFadeCurve;     // +0x38
    std::int32_t dstFadeOffset;     // +0x3C (samples)
    std::uint32_t dstCueFilterHash; // +0x40
    std::uint32_t dstJumpToID;      // +0x44
    std::uint16_t dstFlags;         // +0x48
    std::uint16_t dstPad;           // +0x4A
    std::uint32_t pad4C;            // +0x4C
    void* pTransObj;                // +0x50
    std::uint64_t pad58;            // +0x58
};
static_assert(sizeof(AkMusicTransitionRuleLayout) == 0x60U,
              "AkMusicTransitionRuleLayout size mismatch");

struct MasterRule0Params {
    std::int32_t srcTransTime = 0;
    std::uint32_t srcFadeCurve = 0U;
    std::int32_t srcFadeOffset = 0;
    std::uint32_t srcFlags = 0U;
    std::int32_t dstTransTime = 0;
    std::uint32_t dstFadeCurve = 0U;
    std::int32_t dstFadeOffset = 0;
    std::uint16_t dstFlags = 0U;
};

std::mutex g_masterRuleMutex;
bool g_masterRuleVanillaCaptured = false;
MasterRule0Params g_masterRuleVanilla{};
MasterRulePreset g_masterRuleCurrent = MasterRulePreset::Vanilla;
bool g_masterRuleVerifyLogged = false;

bool LocateVerifiedMasterRule0Seh(std::uintptr_t moduleBase,
                                  AkMusicTransitionRuleLayout** outRule0,
                                  std::uint32_t* outSampleRate,
                                  std::uint32_t* outRuleCount) noexcept {
    if (moduleBase == 0 || outRule0 == nullptr || outSampleRate == nullptr) {
        return false;
    }
    *outRule0 = nullptr;
    *outSampleRate = 48000U;
    if (outRuleCount != nullptr) {
        *outRuleCount = 0U;
    }
    __try {
        void* idxAudioNode = *reinterpret_cast<void* const*>(
            moduleBase + kWwiseIdxAudioNodePtrRva);
        if (idxAudioNode == nullptr) {
            return false;
        }
        const auto bucketCount = *reinterpret_cast<const std::uint32_t*>(
            static_cast<const char*>(idxAudioNode) + 0x48);
        auto* buckets = *reinterpret_cast<void* const* const*>(
            static_cast<const char*>(idxAudioNode) + 0x40);
        if (bucketCount == 0U || bucketCount > 0x100000U || buckets == nullptr) {
            return false;
        }
        const std::uint32_t bucketIdx = kWwiseMasterMusicSwitchNodeId % bucketCount;
        const char* entry = static_cast<const char*>(buckets[bucketIdx]);
        const char* foundEntry = nullptr;
        for (int step = 0; step < 64 && entry != nullptr; ++step) {
            const auto key = *reinterpret_cast<const std::uint32_t*>(entry + 0x10);
            if (key == kWwiseMasterMusicSwitchNodeId) {
                foundEntry = entry;
                break;
            }
            entry = *reinterpret_cast<const char* const*>(entry + 0x08);
        }
        if (foundEntry == nullptr) {
            return false;
        }
        char* node = const_cast<char*>(foundEntry) - 0x10;
        const auto vtbl = *reinterpret_cast<const std::uintptr_t*>(node);
        if (vtbl != moduleBase + kWwiseMusicSwitchCntrVtableRva) {
            return false;
        }
        auto* rulesPtr = *reinterpret_cast<AkMusicTransitionRuleLayout* const*>(
            node + kWwiseMusicTransAwareRulesPtrOffset);
        const auto rulesCount = *reinterpret_cast<const std::uint32_t*>(
            node + kWwiseMusicTransAwareRulesCountOffset);
        if (rulesPtr == nullptr || rulesCount == 0U || rulesCount > 256U) {
            return false;
        }
        const AkMusicTransitionRuleLayout& r0 = rulesPtr[0];
        if (r0.srcLen != 1U || r0.dstLen != 1U ||
            r0.srcIDs == nullptr || r0.dstIDs == nullptr ||
            r0.pTransObj != nullptr ||
            r0.srcIDs[0] != 0xFFFFFFFFU || r0.dstIDs[0] != 0xFFFFFFFFU) {
            return false;
        }
        std::uint32_t sr = *reinterpret_cast<const std::uint32_t*>(
            moduleBase + kWwiseSampleRateRva);
        if (sr < 22050U || sr > 192000U) {
            sr = 48000U;
        }
        *outRule0 = &rulesPtr[0];
        *outSampleRate = sr;
        if (outRuleCount != nullptr) {
            *outRuleCount = rulesCount;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadMasterRule0ParamsSeh(const AkMusicTransitionRuleLayout* r0,
                              MasterRule0Params* out) noexcept {
    if (r0 == nullptr || out == nullptr) {
        return false;
    }
    __try {
        out->srcTransTime = r0->srcTransTime;
        out->srcFadeCurve = r0->srcFadeCurve;
        out->srcFadeOffset = r0->srcFadeOffset;
        out->srcFlags = r0->srcFlags;
        out->dstTransTime = r0->dstTransTime;
        out->dstFadeCurve = r0->dstFadeCurve;
        out->dstFadeOffset = r0->dstFadeOffset;
        out->dstFlags = r0->dstFlags;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteMasterRule0ParamsSeh(AkMusicTransitionRuleLayout* r0,
                               const MasterRule0Params& p) noexcept {
    if (r0 == nullptr) {
        return false;
    }
    __try {
        r0->srcTransTime = p.srcTransTime;
        r0->srcFadeCurve = p.srcFadeCurve;
        r0->srcFadeOffset = p.srcFadeOffset;
        r0->srcFlags = p.srcFlags;
        r0->dstTransTime = p.dstTransTime;
        r0->dstFadeCurve = p.dstFadeCurve;
        r0->dstFadeOffset = p.dstFadeOffset;
        r0->dstFlags = p.dstFlags;
        _ReadWriteBarrier();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

const wchar_t* MasterRulePresetName(MasterRulePreset preset) noexcept {
    switch (preset) {
        case MasterRulePreset::Vanilla: return L"Vanilla";
        case MasterRulePreset::BoostOnImmediate: return L"BoostOnImmediate";
        case MasterRulePreset::BoostOnBeatSync: return L"BoostOnBeatSync";
        case MasterRulePreset::BoostOffSmooth: return L"BoostOffSmooth";
        case MasterRulePreset::YieldFast: return L"YieldFast";
        default: return L"Unknown";
    }
}

bool TuneWwiseMasterRule0(MasterRulePreset preset) noexcept {
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return false;
    }
    std::lock_guard lock(g_masterRuleMutex);
    if (preset == MasterRulePreset::Vanilla && !g_masterRuleVanillaCaptured) {
        return true;
    }

    AkMusicTransitionRuleLayout* r0 = nullptr;
    std::uint32_t sampleRate = 48000U;
    std::uint32_t ruleCount = 0U;
    if (!LocateVerifiedMasterRule0Seh(moduleBase, &r0, &sampleRate, &ruleCount) || r0 == nullptr) {
        return false;
    }

    if (!g_masterRuleVanillaCaptured) {
        MasterRule0Params orig{};
        if (!ReadMasterRule0ParamsSeh(r0, &orig)) {
            return false;
        }
        g_masterRuleVanilla = orig;
        g_masterRuleVanillaCaptured = true;
        if (!g_masterRuleVerifyLogged) {
            g_masterRuleVerifyLogged = true;
            wchar_t line[320]{};
            swprintf_s(line,
                       L"[music] verified Wwise MASTER Rule[0] (0x%08X, rules=%u, sr=%u): "
                       L"vanilla OUT=%dms/c%u/off=%d/fl=0x%X IN=%dms/c%u/off=%d/fl=0x%X",
                       kWwiseMasterMusicSwitchNodeId, ruleCount, sampleRate,
                       orig.srcTransTime, orig.srcFadeCurve, orig.srcFadeOffset, orig.srcFlags,
                       orig.dstTransTime, orig.dstFadeCurve, orig.dstFadeOffset, orig.dstFlags);
            LogLine(line);
        }
    }

    auto msToSamples = [sampleRate](std::int32_t ms) noexcept -> std::int32_t {
        return static_cast<std::int32_t>(
            (static_cast<std::int64_t>(ms) * static_cast<std::int64_t>(sampleRate)) / 1000LL);
    };

    MasterRule0Params target = g_masterRuleVanilla;
    switch (preset) {
        case MasterRulePreset::Vanilla:
            target = g_masterRuleVanilla;
            break;
        case MasterRulePreset::BoostOnImmediate:
            target.srcTransTime = 750;
            target.srcFadeCurve = 7U;
            target.srcFadeOffset = msToSamples(750);
            target.srcFlags = 0x20U;
            target.dstTransTime = 0;
            target.dstFadeCurve = 1U;
            target.dstFadeOffset = 0;
            target.dstFlags = 0x40U;
            break;
        case MasterRulePreset::BoostOnBeatSync:
            target.srcTransTime = 750;
            target.srcFadeCurve = 7U;
            target.srcFadeOffset = msToSamples(750);
            target.srcFlags = 0x23U;
            target.dstTransTime = 0;
            target.dstFadeCurve = 1U;
            target.dstFadeOffset = 0;
            target.dstFlags = 0x40U;
            break;
        case MasterRulePreset::BoostOffSmooth:
            target.srcTransTime = 1500;
            target.srcFadeCurve = 7U;
            target.srcFadeOffset = msToSamples(1500);
            target.srcFlags = 0x23U;
            target.dstTransTime = 400;
            target.dstFadeCurve = 1U;
            target.dstFadeOffset = 0;
            target.dstFlags = 0x40U;
            break;
        case MasterRulePreset::YieldFast:
            target.srcTransTime = 400;
            target.srcFadeCurve = 7U;
            target.srcFadeOffset = msToSamples(400);
            target.srcFlags = 0x00U;
            target.dstTransTime = 0;
            target.dstFadeCurve = 4U;
            target.dstFadeOffset = 0;
            target.dstFlags = 0x40U;
            break;
    }

    if (!WriteMasterRule0ParamsSeh(r0, target)) {
        return false;
    }
    if (g_masterRuleCurrent != preset) {
        g_masterRuleCurrent = preset;
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[music] tuned Wwise MASTER Rule[0] -> %s (OUT %dms/c%u/fl=0x%X, IN %dms/c%u/fl=0x%X)",
                   MasterRulePresetName(preset),
                   target.srcTransTime, target.srcFadeCurve, target.srcFlags,
                   target.dstTransTime, target.dstFadeCurve, target.dstFlags);
        LogLine(line);
    }
    return true;
}

void PublishCustomAudioStopIpc(std::uint32_t fadeMs) noexcept {
    std::lock_guard lock(g_musicIpcMutex);
    if (g_musicIpc != nullptr) {
        g_musicIpc->customFadeMs = fadeMs;
        g_musicIpc->customActive = 0U;
    }
}

void PublishCustomAudioPlayIpc(const CustomMusicTrack& tr, std::uint32_t fadeMs) noexcept {
    std::lock_guard lock(g_musicIpcMutex);
    if (g_musicIpc == nullptr) {
        return;
    }
    strncpy_s(g_musicIpc->customFileUtf8, sizeof(g_musicIpc->customFileUtf8),
              tr.fileNameUtf8.c_str(), _TRUNCATE);
    g_musicIpc->customStartSec = tr.startSec;
    g_musicIpc->customLoopEnabled = tr.loopEnabled ? 1U : 0U;
    g_musicIpc->customLoopEndSec = tr.loopEndSec;
    g_musicIpc->customFadeMs = fadeMs;
    g_musicIpc->customActive = 1U;
    g_musicIpc->customPlaySeq = ++g_customPlaySeq;
}

void ApplyMusicAction(const MusicAction& action, std::size_t playlistSize) noexcept {
    if (action.transition == MusicTransition::None) {
        return;
    }

    if (action.transition == MusicTransition::CommitDeferredPreCombat) {
        const std::uint32_t st =
            TryInvokeAkSetState(g_trampolineAkSetState,
                                wwise_music::kGroupMusicTitanStates,
                                action.targetState);
        wchar_t line[224]{};
        swprintf_s(line,
                   L"[music] pre_combat settled (>=3.5s) -> %s (0x%08X) [akSt=%u]",
                   wwise_music::StateName(action.targetState), action.targetState, st);
        LogLine(line);
        return;
    }

    if (action.transition == MusicTransition::BoostExtended) {
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[music] BOOST EXTENDED: keeping %s / %s",
                   wwise_music::SwitchName(action.targetSwitch),
                   wwise_music::StateName(action.targetState));
        LogLine(line);
        return;
    }

    const std::uint64_t musObj = action.emitSwitch ? ResolveMusicGameObjectId() : 0ULL;
    std::uint32_t akSt = 1U;
    std::uint32_t akSw = 1U;

    if (action.transition == MusicTransition::BoostOn) {
        if (action.useCustomAudio) {
            TuneWwiseMasterRule0(MasterRulePreset::BoostOnImmediate);
            if (action.emitSwitch && action.targetSwitch != 0U) {
                akSw = TryInvokeAkSetSwitch(g_trampolineAkSetSwitch,
                                            wwise_music::kGroupMusicTitanSwitch,
                                            action.targetSwitch, musObj);
            }
            if (action.emitState && action.targetState != 0U) {
                akSt = TryInvokeAkSetState(g_trampolineAkSetState,
                                           wwise_music::kGroupMusicTitanStates,
                                           action.targetState);
            }
            PublishCustomAudioPlayIpc(action.customTrack, 300U);
            wchar_t line[360]{};
            swprintf_s(line,
                       L"[music] CUSTOM TRACK ON: '%S' start=%.1fs loop=%d end=%.1fs (Wwise->silent akSt=%u)",
                       action.customTrack.fileNameUtf8.c_str(),
                       action.customTrack.startSec,
                       action.customTrack.loopEnabled ? 1 : 0,
                       action.customTrack.loopEndSec,
                       akSt);
            LogLine(line);
            return;
        }

        if (action.stopCustomAudio) {
            PublishCustomAudioStopIpc(400U);
        }
        if (action.emitSwitch) {
            const bool fromAmbient =
                (action.previousState == 0U ||
                 action.previousState == wwise_music::kStateMainAmbient ||
                 action.previousState == wwise_music::kStateSecretAmbient ||
                 action.previousState == wwise_music::kStateMainPreCombat);
            TuneWwiseMasterRule0(fromAmbient ? MasterRulePreset::BoostOnImmediate
                                             : MasterRulePreset::BoostOnBeatSync);
        }
        if (action.emitState && action.targetState != 0U) {
            akSt = TryInvokeAkSetState(g_trampolineAkSetState,
                                       wwise_music::kGroupMusicTitanStates,
                                       action.targetState);
        }
        if (action.emitSwitch && action.targetSwitch != 0U) {
            akSw = TryInvokeAkSetSwitch(g_trampolineAkSetSwitch,
                                        wwise_music::kGroupMusicTitanSwitch,
                                        action.targetSwitch, musObj);
        }
        wchar_t line[320]{};
        swprintf_s(line,
                   L"[music] BOOST ON%s: %s/%s -> %s (0x%08X) / %s (0x%08X) [pl=%llu akSt=%u akSw=%u]",
                   action.emitSwitch ? L" (playlist)" : (action.emitState ? L"" : L" (hold)"),
                   wwise_music::SwitchName(action.previousSwitch),
                   wwise_music::StateName(action.previousState),
                   wwise_music::SwitchName(action.targetSwitch), action.targetSwitch,
                   wwise_music::StateName(action.targetState), action.targetState,
                   static_cast<unsigned long long>(playlistSize), akSt, akSw);
        LogLine(line);
    } else if (action.transition == MusicTransition::BoostOff) {
        if (action.stopCustomAudio) {
            PublishCustomAudioStopIpc(800U);
        }
        if (action.emitSwitch || action.stopCustomAudio) {
            TuneWwiseMasterRule0(MasterRulePreset::BoostOffSmooth);
        }
        if (action.emitSwitch && action.targetSwitch != 0U) {
            akSw = TryInvokeAkSetSwitch(g_trampolineAkSetSwitch,
                                        wwise_music::kGroupMusicTitanSwitch,
                                        action.targetSwitch, musObj);
        }
        if (action.emitState && action.targetState != 0U) {
            akSt = TryInvokeAkSetState(g_trampolineAkSetState,
                                       wwise_music::kGroupMusicTitanStates,
                                       action.targetState);
        }
        wchar_t line[320]{};
        swprintf_s(line,
                   L"[music] BOOST OFF%s: restored %s / %s [stopCustom=%u akSw=%u akSt=%u]",
                   (action.emitSwitch || action.emitState) ? L"" : L" (no-emit)",
                   wwise_music::SwitchName(action.targetSwitch),
                   wwise_music::StateName(action.targetState),
                   action.stopCustomAudio ? 1U : 0U, akSw, akSt);
        LogLine(line);
    } else if (action.transition == MusicTransition::DeathOrReloadStop) {
        if (action.stopCustomAudio) {
            PublishCustomAudioStopIpc(350U);
        }
        if (action.emitSwitch && action.targetSwitch != 0U) {
            TuneWwiseMasterRule0(MasterRulePreset::YieldFast);
            akSw = TryInvokeAkSetSwitch(g_trampolineAkSetSwitch,
                                        wwise_music::kGroupMusicTitanSwitch,
                                        action.targetSwitch, musObj);
        } else {
            TuneWwiseMasterRule0(MasterRulePreset::Vanilla);
        }
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[music] DEATH/RELOAD STOP: stopCustom=%u switch=%s akSw=%u",
                   action.stopCustomAudio ? 1U : 0U,
                   wwise_music::SwitchName(action.targetSwitch), akSw);
        LogLine(line);
    }
}

void SyncDynamicMusic(bool wantSupercharge) noexcept {
    if (g_rocolaPreviewCustomActive.load(std::memory_order_relaxed) ||
        g_rocolaPreviewOfficialActive.load(std::memory_order_relaxed)) {
        return;
    }
    const std::uint64_t nowMs = static_cast<std::uint64_t>(GetTickCount64());
    const bool encActive = g_activeEncounterRunning.load(std::memory_order_relaxed);
    const RocolaConfig cfg = SharedRocolaConfig().Snapshot();

    g_music.SetBoostHoldMs(static_cast<std::uint64_t>(std::clamp(cfg.superchargeHoldSec, 5, 300)) * 1000ULL);
    g_music.SetShuffleEnabled(cfg.shuffleSupercharge);

    if (!cfg.musicEnabled) {
        const MusicAction stopAct = g_music.ForceStop();
        if (stopAct.transition != MusicTransition::None) {
            ApplyMusicAction(stopAct, 0U);
        }
        const MusicAction preCombatAct = g_music.PollDeferredPreCombat(nowMs, encActive);
        if (preCombatAct.transition != MusicTransition::None) {
            ApplyMusicAction(preCombatAct, 0U);
        }
        return;
    }

    const bool dlc1Owned = g_dlc1Available.load(std::memory_order_relaxed);
    std::vector<MusicPlaylistChoice> superchargePl;
    if (wantSupercharge) {
        superchargePl = SharedRocolaConfig().BuildSuperchargePlaylist(dlc1Owned, g_musicFolderPath);
    }
    std::vector<MusicPlaylistChoice> combatPl;
    if (cfg.combatOverrideEnabled) {
        combatPl = SharedRocolaConfig().BuildCombatPlaylist(dlc1Owned, g_musicFolderPath);
    }

    const MusicAction action = g_music.Sync(
        wantSupercharge, nowMs, superchargePl,
        cfg.combatOverrideEnabled && !combatPl.empty(), combatPl, encActive);
    ApplyMusicAction(action, superchargePl.size());

    if (!g_music.IsBoostActive()) {
        const MusicAction preCombatAct = g_music.PollDeferredPreCombat(nowMs, encActive);
        if (preCombatAct.transition != MusicTransition::None) {
            ApplyMusicAction(preCombatAct, 0U);
        }
    }
}

void ForceStopDynamicMusic() noexcept {
    const MusicAction action = g_music.ForceStop();
    ApplyMusicAction(action, 0U);
}

void OnDeathOrReloadDynamicMusic(const wchar_t* reason, bool restoreVanillaRuleIfIdle) noexcept {
    const MusicAction action = g_music.OnDeathOrReload();
    if (action.transition != MusicTransition::None) {
        ApplyMusicAction(action, 0U);
    } else if (restoreVanillaRuleIfIdle) {
        PublishCustomAudioStopIpc(350U);
        TuneWwiseMasterRule0(MasterRulePreset::Vanilla);
    }
    if (reason != nullptr && action.transition != MusicTransition::None) {
        wchar_t line[192]{};
        swprintf_s(line, L"[music] death/reload stop reason=%s", reason);
        LogLine(line);
    }
}

void ResetHellwalkerChargeOnDeathOrReload(const wchar_t* reason) noexcept {
    bool hadCharge = false;
    {
        std::lock_guard lock(g_scoreMutex);
        hadCharge = (g_scorePoints > 0.0 || g_superchargedLatch);
        g_scorePoints = 0.0;
        g_superchargedLatch = false;
        g_spearBurstKind = SpearAttackKind::None;
        g_spearBurstExpiresMs = 0ULL;
        g_spearBurstIncludesStabFollowups = false;
        g_spearBurstBoostedEntities.clear();
    }
    if (hadCharge && reason != nullptr) {
        wchar_t line[192]{};
        swprintf_s(line, L"[score] reset Hellwalker charge on %s", reason);
        LogLine(line);
    }
}

void SeedMusicContextFromEngine(const std::string& mapName) noexcept {
    if (g_musicGameObjectId.load(std::memory_order_relaxed) == 0ULL) {
        ResolveMusicGameObjectId();
    }
    if (g_music.CurrentSwitch() == 0U && !mapName.empty()) {
        const std::uint32_t inferred = wwise_music::InferSwitchFromMapName(mapName);
        if (inferred != 0U && g_music.SeedTrackIfUnknown(inferred)) {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[music] seeded track from mapName -> %s (0x%08X)",
                       wwise_music::SwitchName(inferred), inferred);
            LogLine(line);
        }
    }
    if (g_music.GameDesiredState() == 0U) {
        const std::uint32_t liveState = ProbeLiveWwiseMusicState();
        if (liveState != 0U && g_music.SeedStateIfUnknown(liveState)) {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[music] seeded live state from Wwise table -> %s (0x%08X) [track=%s]",
                       wwise_music::StateName(liveState), liveState,
                       wwise_music::SwitchName(g_music.CurrentSwitch()));
            LogLine(line);
        }
    }
}

void LogCustomSkinWhHealthSnapshot(const wchar_t* tag) noexcept;

bool RefreshGameModeState() noexcept {
    const int gt = ReadCurrentGameType();
    const int st = ReadCurrentSubType();
    const std::string mapName = ReadCurrentMapName();
    const bool isShell = IsShellMapName(mapName);
    const bool allowed = IsStoryModeGameType(gt) && IsPlayableStorySubType(st) && !isShell;
    g_storyModeActive.store(allowed, std::memory_order_relaxed);
    if (allowed) {
        SeedMusicContextFromEngine(mapName);
    }
    if (allowed && !mapName.empty()) {
        std::lock_guard lock(g_purgaLogMutex);
        if (mapName != g_lastObservedMapName) {
            g_lastObservedMapName = mapName;
            g_purgaObsSeen.clear();
            g_purgaTwins.Clear();
            g_worldGeneration.fetch_add(1ULL, std::memory_order_relaxed);
            g_music.SetPlayerDead(false);
        }
    }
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
                if (!mapName.empty() && mapName != g_lastObservedMapName) {
                    g_lastObservedMapName = mapName;
                    g_purgaObsSeen.clear();
                    g_purgaTwins.Clear();
                    g_worldGeneration.fetch_add(1ULL, std::memory_order_relaxed);
                    g_music.SetPlayerDead(false);
                }
            }
        } else {
            SyncSpearReticleColor(false);
            SyncShieldSawReticleColor(false);
            g_activeEncounterRunning.store(false, std::memory_order_relaxed);
            OnDeathOrReloadDynamicMusic(L"mode_leave", true);
            g_music.SetPlayerDead(false);
            g_worldGeneration.fetch_add(1ULL, std::memory_order_relaxed);
            g_purgaTwins.Clear();
            g_burn.StopAll();
            ResetHellwalkerChargeOnDeathOrReload(L"mode_leave");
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
        LogCustomSkinWhHealthSnapshot(wideMap.empty() ? L"<none>" : wideMap.c_str());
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

bool IsTwinAliveLive(void* aiEntity) noexcept {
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
    float hp = 0.0F;
    float maxHp = 0.0F;
    if (!SafeRead(static_cast<const char*>(aiEntity) + BurnEngine::kHealthFieldOffset,
                  &hp, sizeof(hp)) ||
        !SafeRead(static_cast<const char*>(aiEntity) + BurnEngine::kMaxHealthFieldOffset,
                  &maxHp, sizeof(maxHp))) {
        return false;
    }
    if (!std::isfinite(hp) || !std::isfinite(maxHp) || hp <= 0.0F || maxHp <= 0.0F) {
        return false;
    }
    bool dead = false;
    if (TryCallVtableBool(aiEntity, kAiIsDeadVtableOffset, &dead) && dead) {
        return false;
    }
    return true;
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

void FlushPendingTwinForEntityOnGameThread(void* aiEntity, const wchar_t* reason);

void HandlePurgaTwinDeathReplay(void* aiEntity) {
    if (aiEntity == nullptr || !g_purgaModeActive.load(std::memory_order_relaxed)) {
        return;
    }
    const PurgaTwinReplayActions replay = g_purgaTwins.OnAiDead(aiEntity, IsTwinAliveLive);
    for (const auto& flag : replay.replayUserFlags) {
        const bool ok = CallAeEncUserFlagSeh(g_trampolineAeEncUserFlag, aiEntity, flag.c_str());
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[purga-twin] replayed deferred userFlag '%S' on last twin 0x%p (ok=%d)",
                   flag.c_str(), aiEntity, ok ? 1 : 0);
        LogLine(line);
    }
    if (replay.replayKillAll && replay.killAll.valid) {
        const bool ok = CallAeKillAllEncSeh(g_trampolineAeKillAllEnc, aiEntity,
                                            replay.killAll.f0, replay.killAll.f1,
                                            replay.killAll.f2, replay.killAll.flags);
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[purga-twin] replayed deferred ae_killAllAIInCurrentEncounter on last twin 0x%p (ok=%d)",
                   aiEntity, ok ? 1 : 0);
        LogLine(line);
    }
    if (replay.replayEssence && replay.essence.valid) {
        const bool ok = CallPerkAddSeh(g_trampolinePerkAdd,
                                       replay.essence.perkComp,
                                       replay.essence.perkDecl,
                                       replay.essence.arg3,
                                       replay.essence.arg4,
                                       replay.essence.arg5,
                                       replay.essence.arg6);
        wchar_t line[288]{};
        swprintf_s(line,
                   L"[purga-twin] replayed deferred Demonic Essence '%S' on last twin 0x%p (ok=%d)",
                   replay.essence.perkName.c_str(), aiEntity, ok ? 1 : 0);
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

    FlushPendingTwinForEntityOnGameThread(aiEntity, L"ai_killed");
    HandlePurgaTwinDeathReplay(aiEntity);
}

// BroadcastNow(manager*, u64 systemId, u64 eventId, void* payload) — lightweight
// observer only (no kill/parry scoring on HUD events).
using HudFn = void(__fastcall*)(void*, std::uint64_t, std::uint64_t, void*);
void MaintainShellCosmeticFxOnGameThread(void* mapInstance) noexcept;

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
    if (g_lastLoggedShell.load(std::memory_order_relaxed) == 1) {
        MaintainShellCosmeticFxOnGameThread(nullptr);
    }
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
    if (moduleBase == 0 || encMgr == nullptr || ai == nullptr || empoweredType < 0) {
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

bool CallSetChampionShieldSeh(std::uintptr_t moduleBase,
                              void* encMgr,
                              bool enable,
                              void* ai) noexcept {
    if (moduleBase == 0 || encMgr == nullptr || ai == nullptr) {
        return false;
    }
    __try {
        reinterpret_cast<SetChampionShieldFn>(moduleBase + kSetChampionShieldRva)(
            encMgr, enable ? 1U : 0U, ai);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CallGlobalEncCanSpawnAiSeh(std::uintptr_t moduleBase,
                                void* globalEncMgr,
                                std::int32_t count) noexcept {
    if (moduleBase == 0 || globalEncMgr == nullptr || count <= 0) {
        return false;
    }
    __try {
        return reinterpret_cast<GlobalEncCanSpawnAiFn>(moduleBase + kGlobalEncCanSpawnAiRva)(
                   globalEncMgr, count) != 0U;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::uint32_t GetEntityHandleSeh(void* entity) noexcept {
    if (entity == nullptr) {
        return 0U;
    }
    void* const* vtbl = nullptr;
    if (!SafeRead(entity, &vtbl, sizeof(vtbl)) || vtbl == nullptr) {
        return 0U;
    }
    using GetHandleFn = const std::uint32_t*(__fastcall*)(void* ent, std::uint32_t* outBuf);
    GetHandleFn fn = nullptr;
    if (!SafeRead(reinterpret_cast<const char*>(vtbl) + 0x48U, &fn, sizeof(fn)) || fn == nullptr) {
        return 0U;
    }
    std::uint32_t tmp = 0U;
    __try {
        const std::uint32_t* res = fn(entity, &tmp);
        return (res != nullptr) ? *res : tmp;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0U;
    }
}

void* ResolveAiFromEntityIndexSeh(std::uintptr_t moduleBase, std::int32_t entityIndex) noexcept {
    if (moduleBase == 0 || entityIndex < 0 || entityIndex > 0x3FFF) {
        return nullptr;
    }
    void* mapInst = nullptr;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kMapInstancePtrRva),
                  &mapInst, sizeof(mapInst)) ||
        mapInst == nullptr) {
        return nullptr;
    }
    void* slotObj = nullptr;
    if (!SafeRead(static_cast<const char*>(mapInst) + 0x1648U +
                      static_cast<std::size_t>(entityIndex) * 8U,
                  &slotObj, sizeof(slotObj)) ||
        slotObj == nullptr) {
        return nullptr;
    }
    using ResolveSlotFn = void*(__fastcall*)(void* slotObj);
    using CastAiFn = void*(__fastcall*)(void* ent);
    __try {
        void* ent =
            reinterpret_cast<ResolveSlotFn>(moduleBase + kResolveEntitySlotToEntityRva)(slotObj);
        if (ent == nullptr) {
            return nullptr;
        }
        return reinterpret_cast<CastAiFn>(moduleBase + kCastToIdAiRva)(ent);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool CallAtomicStrSetSeh(std::uintptr_t moduleBase, void* dstAtomicStr, const char* cstr) noexcept {
    if (moduleBase == 0 || dstAtomicStr == nullptr || cstr == nullptr) {
        return false;
    }
    using AtomicSetFn = const char**(__fastcall*)(const char** outAtomic, const char* s);
    __try {
        reinterpret_cast<AtomicSetFn>(moduleBase + kAtomicStrSetRva)(
            static_cast<const char**>(dstAtomicStr), cstr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteUInt8Seh(void* addr, std::uint8_t val) noexcept {
    if (addr == nullptr) {
        return false;
    }
    __try {
        *static_cast<std::uint8_t*>(addr) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteFloatSeh(void* addr, float val) noexcept {
    if (addr == nullptr) {
        return false;
    }
    __try {
        *static_cast<float*>(addr) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsNonZeroOrigin(const float pos[3]) noexcept {
    return pos != nullptr &&
           std::isfinite(pos[0]) && std::isfinite(pos[1]) && std::isfinite(pos[2]) &&
           (pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2]) > 1e-4F;
}

bool IsLocalPlayerAliveLive() noexcept {
    void* slayer = g_cachedLocalSlayer.load(std::memory_order_relaxed);
    if (slayer == nullptr) {
        return true;
    }
    float hp = 1.0F;
    if (SafeRead(static_cast<const char*>(slayer) + BurnEngine::kHealthFieldOffset,
                 &hp, sizeof(hp)) &&
        std::isfinite(hp)) {
        return hp > 0.0F;
    }
    return true;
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

void RefreshPurgaRewardsIfStale() noexcept {
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG last = g_lastRewardsReloadMs.load(std::memory_order_relaxed);
    if (last != 0ULL && now - last < 1000ULL) {
        return;
    }
    std::lock_guard reloadLock(g_rewardsReloadMutex);
    const ULONGLONG cur = g_lastRewardsReloadMs.load(std::memory_order_relaxed);
    if (cur == 0ULL || now - cur >= 1000ULL) {
        g_purgaRewards.Load();
        g_lastRewardsReloadMs.store(now, std::memory_order_relaxed);
    }
}

void RefreshPurgaModeState(bool storyActive) {
    const int gt = g_lastLoggedGameType.load(std::memory_order_relaxed);
    // Purga & Juicio Final are strictly scoped to vanilla story campaign (GAME_TYPE_CAMPAIGN).
    const bool vanillaCampaignPlayable = storyActive && (gt == kGameTypeCampaign);
    const std::string activeSlot = ReadActiveSaveSlotName();

    if (vanillaCampaignPlayable && !activeSlot.empty()) {
        PurgaTier appliedTier = PurgaTier::None;
        if (g_purgaSlots.ConsumePendingTierIfApplicable(activeSlot, &appliedTier)) {
            const wchar_t* tierName = (appliedTier == PurgaTier::JuicioFinal)
                                          ? L"ULTRAPURGATORIO"
                                          : ((appliedTier == PurgaTier::Purga) ? L"PURGA_ON" : L"OFF");
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga] bound new campaign slot='%S' -> %s (saved to purga_slots.json)",
                       activeSlot.c_str(), tierName);
            LogLine(line);
        }
    }

    const PurgaTier slotTier = !activeSlot.empty()
                                   ? g_purgaSlots.GetSlotTier(activeSlot)
                                   : g_purgaSlots.PendingNewGameTier();
    const PurgaTier effectiveTier = vanillaCampaignPlayable ? slotTier : PurgaTier::None;
    const bool activeNow = (effectiveTier != PurgaTier::None);
    g_purgaModeActive.store(activeNow, std::memory_order_relaxed);
    g_purgaTierActive.store(static_cast<std::uint8_t>(effectiveTier), std::memory_order_relaxed);

    const int activeInt = static_cast<int>(effectiveTier);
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
        const wchar_t* stateLabel = (effectiveTier == PurgaTier::JuicioFinal)
                                        ? L"ULTRAPURGATORIO_ACTIVE"
                                        : ((effectiveTier == PurgaTier::Purga) ? L"PURGA_ACTIVE" : L"OFF");
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[purga] state=%s slot='%S' gameType=%d vanillaCampaign=%d",
                   stateLabel,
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

    if (diff == kDifficultyRocolaSentinel) {
        const std::uint64_t reqSeq = g_rocolaOpenReqSeq.fetch_add(1ULL, std::memory_order_relaxed) + 1ULL;
        {
            std::lock_guard lock(g_musicIpcMutex);
            if (g_musicIpc != nullptr) {
                g_musicIpc->rocolaOpenReqSeq = reqSeq;
            }
        }
        LogLine(L"[rocola] Extras -> Rocola activated; opening Rocola UI.");
        return 1U;
    }

    const std::string activeSlot = ReadActiveSaveSlotName();
    if (diff == kDifficultyJuicioFinalSentinel) {
        g_lastUiDiffSelectTier.store(static_cast<std::uint8_t>(PurgaTier::JuicioFinal), std::memory_order_relaxed);
        g_purgaSlots.SetPendingNewGameTier(PurgaTier::JuicioFinal);
        if (!activeSlot.empty()) {
            g_purgaSlots.SetSlotTier(activeSlot, PurgaTier::JuicioFinal);
        }
        {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga] difficulty selected: ULTRAPURGATORIO (DIFFICULTY_MAX=7 -> Ultra-Nightmare=5), slot='%S'",
                       activeSlot.empty() ? "(pending)" : activeSlot.c_str());
            LogLine(line);
        }
        // Forward to the engine as vanilla DIFFICULTY_ULTRA_NIGHTMARE (5) so permadeath
        // and save deletion work natively while staying <= 6 in RunImpl, then restore 7.
        WriteCampaignDiffFieldSeh(cmd, kDifficultyUltraNightmare);
        const std::uint8_t result = original(cmd);
        WriteCampaignDiffFieldSeh(cmd, kDifficultyJuicioFinalSentinel);
        return result;
    }

    if (diff == kDifficultyPurgaSentinel) {
        g_lastUiDiffSelectTier.store(static_cast<std::uint8_t>(PurgaTier::Purga), std::memory_order_relaxed);
        g_purgaSlots.SetPendingNewGameTier(PurgaTier::Purga);
        if (!activeSlot.empty()) {
            g_purgaSlots.SetSlotTier(activeSlot, PurgaTier::Purga);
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
        g_lastUiDiffSelectTier.store(static_cast<std::uint8_t>(PurgaTier::None), std::memory_order_relaxed);
        g_purgaSlots.SetPendingNewGameTier(PurgaTier::None);
        if (!activeSlot.empty()) {
            g_purgaSlots.SetSlotTier(activeSlot, PurgaTier::None);
        }
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[purga] standard difficulty selected (%d) -> Purga OFF for slot='%S'",
                   diff, activeSlot.empty() ? "(pending)" : activeSlot.c_str());
        LogLine(line);
    }
    return original(cmd);
}

using HasWarehouseItemFn = std::uint8_t(__fastcall*)(void* warehouse, const void* itemDecl);
using CollectibleListFn = const IdTechCollectibleList*(__fastcall*)(void* mgr,
                                                                    std::int32_t category,
                                                                    std::uint8_t acquiredOnly);
using CollectiblePopulateFn = void(__fastcall*)(void* mgr);
using ApplyCosmeticSkinDataFn = void(__fastcall*)(void* entity,
                                                  const void* skinData,
                                                  const void* gameItem,
                                                  std::uint8_t skipFX);
using FxAllocHandleFn = std::uint64_t*(__fastcall*)(void* fxMgr, std::uint64_t* outHandle);
using EquippedSerializeFn = void(__fastcall*)(void* equippedMgr, void* serializer);
using CVarSetStringFn = std::uint8_t(__fastcall*)(void* cvar, const char* value, std::uint8_t force);
using CampaignCompleteFn = void(__fastcall*)(void* widget);
using SetCosmeticSkinFxFn = void(__fastcall*)(void* entity, const void* fxDecl);
using StartCosmeticSkinFxFn = void(__fastcall*)(void* entity, std::int32_t condition);
using FxSetupFn = void(__fastcall*)(void* fxMgr, void* setupParms);
using FxParticleActionFn = void(__fastcall*)(void* action,
                                             const void* declAction,
                                             void* fxMgr,
                                             void* arg4,
                                             void* arg5);
using FxUpdateParticleFn = void(__fastcall*)(void* action,
                                             const void* declAction,
                                             void* arg3,
                                             std::int64_t curTime,
                                             float frac,
                                             void* arg6,
                                             std::int64_t deltaTime,
                                             void* arg8,
                                             std::uint8_t arg9,
                                             std::int32_t arg10,
                                             void* arg11);
using FxStartLightFn = void(__fastcall*)(void* action, const void* declAction, void* fxMgr);
using FxUpdateLightFn = void(__fastcall*)(void* action, const void* declAction, void* fxMgr, float frac);
using FxCallbackGetTimeGroupFn = std::int32_t(__fastcall*)(void* fxCallback);
using IsInPhotoModeFn = std::uint8_t(__fastcall*)(const void* mapInstance);
using ApplyEquippedSkinsFn = void(__fastcall*)(void* equippedMgr);
using ApplyEquippedCharSkinFn = void(__fastcall*)(void* entity,
                                                    std::int32_t skinType,
                                                    const void* whDecl,
                                                    std::uint8_t arg4,
                                                    void* arg5);
using WhDtorFn = void*(__fastcall*)(void* wh, std::uint32_t flags);
using CollScanFn = void(__fastcall*)(void* collMgr, const void* whDecl);
using AssignEntityPtrFn = void(__fastcall*)(void* managedPtr, void* entity);
using RenderModelSetVisScopeFn = void(__fastcall*)(void* renderModel, std::uint8_t enable, std::uint8_t scopeMask);

std::mutex g_customSkinsPreloadMutex;
std::atomic<bool> g_customSkinsPreloadedBothValid{false};
std::atomic<std::uint32_t> g_customSkinsPreloadTriedTriggers{0U};
void* g_preloadedCustomSkinDecls[2] = {nullptr, nullptr};
void* g_preloadedCustomSkinWh[2] = {nullptr, nullptr};
void* g_preloadedCustomSkinGi[2] = {nullptr, nullptr};
std::atomic<std::size_t> g_whRepairLogCount{0U};
std::atomic<std::size_t> g_whDtorLogCount{0U};
std::atomic<std::size_t> g_collRepairLogCount{0U};

struct CustomSkinDiag {
    void* decl = nullptr;
    void* obj = nullptr;
    std::int32_t cat = -1;
    void* disp = nullptr;
    void* wh = nullptr;
    std::uint64_t whResId = 0ULL;
    void* gi = nullptr;
    std::int32_t skinType = -1;
    void* cineFx = nullptr;
    std::int32_t cineFxEvents = -1;
    std::int32_t cineFxRtStages = -1;
    std::uint64_t cineFxStagePtr0 = 0ULL;
    void* shieldFx = nullptr;
    std::int32_t shieldFxEvents = -1;
    std::int32_t shieldFxRtStages = -1;
    std::uint64_t shieldFxStagePtr0 = 0ULL;
    void* fpFx = nullptr;
    void* tpFx = nullptr;
    std::uint32_t reloadMask = 0U;
    bool valid = false;
};

struct CustomSkinsPreloadBatch {
    CustomSkinDiag skins[2]{};
    void* diffStrs[4]{}; // purga, purga_modified, juicio_final (Ultrapurgatorio), juicio_final_modified
    std::int32_t prevProd = -1;
    bool toggledContainerFs = false;
    bool exceptionCaught = false;
};

// Reads idDeclParticle::rtStages.num (+0x190) and optionally rtStages[0].stagePtr
// from the first FX_PARTICLE action inside an idDeclFX (action indexing mirrors
// idDeclFX::GetAction @ 0x01BB5E10: indexList @ +0xC0, negBase @ +0x80,
// posBase @ +0xA8, stride 0x6A0, type @ +0x14 == 1, declPrt @ +0x220).
std::int32_t ReadFirstParticleRtStages(void* declFx,
                                       std::int32_t eventCount,
                                       std::uint64_t* outStagePtr0 = nullptr) noexcept {
    if (outStagePtr0 != nullptr) {
        *outStagePtr0 = 0ULL;
    }
    if (declFx == nullptr || eventCount <= 0) {
        return -1;
    }
    const char* fxBase = static_cast<const char*>(declFx);
    const std::int32_t* indexList = nullptr;
    const char* negBase = nullptr;
    const char* posBase = nullptr;
    if (!SafeRead(fxBase + 0xC0, &indexList, sizeof(indexList)) || indexList == nullptr) {
        return -1;
    }
    SafeRead(fxBase + 0x80, &negBase, sizeof(negBase));
    SafeRead(fxBase + 0xA8, &posBase, sizeof(posBase));

    const std::int32_t limit = (eventCount < 256) ? eventCount : 256;
    for (std::int32_t i = 0; i < limit; ++i) {
        std::int32_t rawIdx = 0;
        if (!SafeRead(&indexList[i], &rawIdx, sizeof(rawIdx))) {
            break;
        }
        const char* actionBase = nullptr;
        std::int64_t slotIdx = 0;
        if (rawIdx < 0) {
            actionBase = negBase;
            slotIdx = static_cast<std::int64_t>(~rawIdx);
        } else {
            actionBase = posBase;
            slotIdx = static_cast<std::int64_t>(rawIdx);
        }
        if (actionBase == nullptr || slotIdx < 0 || slotIdx >= 256) {
            continue;
        }
        const char* actionPtr = actionBase + slotIdx * 0x6A0LL;
        std::int32_t actionType = 0;
        if (!SafeRead(actionPtr + 0x14, &actionType, sizeof(actionType)) || actionType != 1) {
            continue;
        }
        void* declPrt = nullptr;
        if (SafeRead(actionPtr + 0x220, &declPrt, sizeof(declPrt)) && declPrt != nullptr) {
            std::int32_t rtStages = -1;
            if (SafeRead(static_cast<const char*>(declPrt) + 0x190, &rtStages, sizeof(rtStages))) {
                if (outStagePtr0 != nullptr && rtStages > 0 && rtStages <= 64) {
                    std::uintptr_t rtList = 0U;
                    if (SafeRead(static_cast<const char*>(declPrt) + 0x188, &rtList, sizeof(rtList)) &&
                        rtList != 0U) {
                        SafeRead(reinterpret_cast<const void*>(rtList), outStagePtr0, sizeof(*outStagePtr0));
                    }
                }
                return rtStages;
            }
            return -1;
        }
    }
    return -1;
}

// Belt-and-suspenders runtime sanitizer: walks an idDeclFX's events and replaces
// any 0xDEADBEEFDEADBEEF poison rtStages[i].stagePtr with nullptr so native
// `test rcx, rcx; je` guards in idFXManager (0x142C6FB13 / 0x142C70253) skip
// cleanly even if an idDeclParticle was parsed without the PostParse binary patch.
int SanitizeFxDeclParticleRtStages(const void* fxDecl) noexcept {
    constexpr std::uint64_t kDeadBeefPoison = 0xDEADBEEFDEADBEEFULL;
    if (fxDecl == nullptr) {
        return 0;
    }
    int sanitized = 0;
    __try {
        const auto* fxBase = static_cast<const char*>(fxDecl);
        const std::int32_t eventCount = *reinterpret_cast<const std::int32_t*>(fxBase + 0xC8);
        if (eventCount <= 0) {
            return 0;
        }
        const auto* indexList = *reinterpret_cast<const std::int32_t* const*>(fxBase + 0xC0);
        if (indexList == nullptr) {
            return 0;
        }
        const char* negBase = *reinterpret_cast<const char* const*>(fxBase + 0x80);
        const char* posBase = *reinterpret_cast<const char* const*>(fxBase + 0xA8);

        const std::int32_t limit = (eventCount < 256) ? eventCount : 256;
        for (std::int32_t i = 0; i < limit; ++i) {
            const std::int32_t rawIdx = indexList[i];
            const char* actionBase = nullptr;
            std::int64_t slotIdx = 0;
            if (rawIdx < 0) {
                actionBase = negBase;
                slotIdx = static_cast<std::int64_t>(~rawIdx);
            } else {
                actionBase = posBase;
                slotIdx = static_cast<std::int64_t>(rawIdx);
            }
            if (actionBase == nullptr || slotIdx < 0 || slotIdx >= 256) {
                continue;
            }
            const char* act = actionBase + slotIdx * 0x6A0LL;
            const std::int32_t actType = *reinterpret_cast<const std::int32_t*>(act + 0x14);
            if (actType != 1) { // FX_PARTICLE
                continue;
            }
            void* declPrt = *reinterpret_cast<void* const*>(act + 0x220);
            if (declPrt == nullptr) {
                continue;
            }
            const auto* prtBase = static_cast<const char*>(declPrt);
            const std::int32_t n = *reinterpret_cast<const std::int32_t*>(prtBase + 0x190);
            if (n <= 0 || n > 64) {
                continue;
            }
            const std::uintptr_t list = *reinterpret_cast<const std::uintptr_t*>(prtBase + 0x188);
            if (list == 0U) {
                continue;
            }
            for (std::int32_t j = 0; j < n; ++j) {
                auto* stagePtrSlot = reinterpret_cast<std::uint64_t*>(
                    list + static_cast<std::size_t>(j) * 0x20U);
                if (*stagePtrSlot == kDeadBeefPoison) {
                    *stagePtrSlot = 0ULL;
                    ++sanitized;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return sanitized;
}

void ReadCustomSkinDiagFields(void* collDecl, CustomSkinDiag* d) noexcept {
    constexpr std::int32_t kExpectedCategory = 7; // COLLECTIBLE_TYPE_SLAYER_SKIN
    if (d == nullptr) {
        return;
    }
    d->decl = collDecl;
    d->obj = nullptr;
    d->cat = -1;
    d->disp = nullptr;
    d->wh = nullptr;
    d->whResId = 0ULL;
    d->gi = nullptr;
    d->skinType = -1;
    d->cineFx = nullptr;
    d->cineFxEvents = -1;
    d->cineFxRtStages = -1;
    d->cineFxStagePtr0 = 0ULL;
    d->shieldFx = nullptr;
    d->shieldFxEvents = -1;
    d->shieldFxRtStages = -1;
    d->shieldFxStagePtr0 = 0ULL;
    d->fpFx = nullptr;
    d->tpFx = nullptr;
    d->valid = false;

    if (collDecl != nullptr) {
        SafeRead(static_cast<const char*>(collDecl) + 0x98, &d->obj, sizeof(d->obj));
    }
    if (d->obj != nullptr) {
        SafeRead(static_cast<const char*>(d->obj) + 0x40, &d->cat, sizeof(d->cat));
        SafeRead(static_cast<const char*>(d->obj) + 0x50, &d->disp, sizeof(d->disp));
        SafeRead(static_cast<const char*>(d->obj) + 0x128, &d->wh, sizeof(d->wh));
    }
    if (d->wh != nullptr) {
        SafeRead(static_cast<const char*>(d->wh) + 0x20, &d->whResId, sizeof(d->whResId));
        SafeRead(static_cast<const char*>(d->wh) + 0x100, &d->gi, sizeof(d->gi));
    }
    if (d->gi != nullptr) {
        SafeRead(static_cast<const char*>(d->gi) + 0x90, &d->skinType, sizeof(d->skinType));
        SafeRead(static_cast<const char*>(d->gi) + 0x140, &d->tpFx, sizeof(d->tpFx));
        SafeRead(static_cast<const char*>(d->gi) + 0x1B0, &d->fpFx, sizeof(d->fpFx));
        SafeRead(static_cast<const char*>(d->gi) + 0x290, &d->cineFx, sizeof(d->cineFx));
        SafeRead(static_cast<const char*>(d->gi) + 0xC60, &d->shieldFx, sizeof(d->shieldFx));
        if (d->cineFx != nullptr) {
            SafeRead(static_cast<const char*>(d->cineFx) + 0xC8, &d->cineFxEvents, sizeof(d->cineFxEvents));
            d->cineFxRtStages = ReadFirstParticleRtStages(d->cineFx, d->cineFxEvents, &d->cineFxStagePtr0);
        }
        if (d->shieldFx != nullptr) {
            SafeRead(static_cast<const char*>(d->shieldFx) + 0xC8, &d->shieldFxEvents, sizeof(d->shieldFxEvents));
            d->shieldFxRtStages = ReadFirstParticleRtStages(d->shieldFx, d->shieldFxEvents, &d->shieldFxStagePtr0);
        }
    }
    d->valid = (d->decl != nullptr && d->obj != nullptr && d->cat == kExpectedCategory &&
                d->disp != nullptr && d->wh != nullptr && d->gi != nullptr && d->skinType == 0);
}

void PreloadCustomSlayerSkinsSeh(std::uintptr_t moduleBase,
                                 CustomSkinsPreloadBatch* out) noexcept {
    if (moduleBase == 0 || out == nullptr) {
        return;
    }
    using HeapPushPopFn = void(__fastcall*)(void* heapMgr, std::int32_t heapIdx);
    using GetProdFn = std::int32_t(__fastcall*)();
    using SetProdFn = void(__fastcall*)(std::int32_t prod);
    using RmIsEnabledFn = std::uint8_t(__fastcall*)(void* rm);
    using RmToggleFn = void(__fastcall*)(void* rm);
    using GetListFn = void*(__fastcall*)();
    using FindDeclFn = void*(__fastcall*)(void* declList, const char* name, std::int32_t mode);
    using ReloadWrapperFn = void(__fastcall*)(void* decl, std::uint8_t readFromContainer);

    static constexpr const char* kWhNames[2] = {
        "character_skin/doomslayer/doomslayer_skin_hellwalker",
        "character_skin/doomslayer/doomslayer_skin_hellwalker_gold",
    };
    static constexpr const char* kCollNames[2] = {
        "3d_models/skins/slayer/slayer_skin_hellwalker",
        "3d_models/skins/slayer/slayer_skin_hellwalker_gold",
    };

    void* heapMgr = nullptr;
    void** heapVtbl = nullptr;
    bool heapPushed = false;
    bool prodChanged = false;
    std::int32_t prevProd = 0;
    void* resMgr = nullptr;
    void** resVtbl = nullptr;
    bool enabledContainerFs = false;

    __try {
        // 1) Push Heap 0 so long-lived decls/materials/textures/FX allocate on persistent heap.
        heapMgr = *reinterpret_cast<void**>(moduleBase + kHeapManagerPtrRva);
        if (heapMgr != nullptr) {
            heapVtbl = *reinterpret_cast<void***>(heapMgr);
            if (heapVtbl != nullptr && heapVtbl[0x70 / sizeof(void*)] != nullptr) {
                reinterpret_cast<HeapPushPopFn>(heapVtbl[0x70 / sizeof(void*)])(heapMgr, 0);
                heapPushed = true;
            }
        }

        // 2) Temporarily set ProductionMode = 2 so FindDecl/ReloadFromFile reads Atlan containers.
        auto getProd = reinterpret_cast<GetProdFn>(moduleBase + kGetProductionRva);
        auto setProd = reinterpret_cast<SetProdFn>(moduleBase + kSetProductionRva);
        prevProd = getProd();
        out->prevProd = prevProd;
        if (prevProd != 2) {
            setProd(2);
            prodChanged = true;
        }

        // 3) Temporarily enable ContainerFS on idResourceManager if currently disabled.
        resMgr = *reinterpret_cast<void**>(moduleBase + kResourceManagerPtrRva);
        if (resMgr != nullptr) {
            resVtbl = *reinterpret_cast<void***>(resMgr);
            if (resVtbl != nullptr &&
                resVtbl[0x60 / sizeof(void*)] != nullptr &&
                resVtbl[0x50 / sizeof(void*)] != nullptr) {
                const std::uint8_t isEnabled =
                    reinterpret_cast<RmIsEnabledFn>(resVtbl[0x60 / sizeof(void*)])(resMgr);
                if (isEnabled == 0U) {
                    reinterpret_cast<RmToggleFn>(resVtbl[0x50 / sizeof(void*)])(resMgr);
                    enabledContainerFs = true;
                    out->toggledContainerFs = true;
                }
            }
        }

        auto findDecl = reinterpret_cast<FindDeclFn>(moduleBase + kFindDeclRva);
        auto reloadDecl = reinterpret_cast<ReloadWrapperFn>(moduleBase + kDeclReloadFromFileWrapperRva);
        void* whList = reinterpret_cast<GetListFn>(moduleBase + kGetDeclWarehouseItemListRva)();
        void* collList = reinterpret_cast<GetListFn>(moduleBase + kGetDeclCollectiblesListRva)();

        // Step 1: WarehouseItem FIRST -> loads idDeclWarehouseItem (+0x20 resourceId),
        //         idDeclGameItem (+0x100), all 45 idMaterial2, 15 BC7 idImage,
        //         cosmeticSkinFX idDeclFX* (full PostParse), and referenced idDeclParticle*s.
        if (whList != nullptr) {
            for (int i = 0; i < 2; ++i) {
                void* wh = findDecl(whList, kWhNames[i], 0);
                if (wh != nullptr) {
                    void* gi = nullptr;
                    SafeRead(static_cast<const char*>(wh) + 0x100, &gi, sizeof(gi));
                    if (gi == nullptr) {
                        reloadDecl(wh, 1U);
                        out->skins[i].reloadMask |= 1U;
                    }
                }
            }
        }

        // Step 2: Collectible SECOND -> inherits slayer_skin_default (cat=7),
        //         loads localized displayName (+0x50), resolves __deferredload warehouseItem (+0x128).
        if (collList != nullptr) {
            for (int i = 0; i < 2; ++i) {
                CustomSkinDiag& d = out->skins[i];
                void* decl = findDecl(collList, kCollNames[i], 0);
                ReadCustomSkinDiagFields(decl, &d);

                // Resilience: if collectible existed as an incomplete default stub,
                // reload it inside this same Heap 0 + Prod 2 + ContainerFS scope.
                if (decl != nullptr && (d.obj == nullptr || d.disp == nullptr || d.wh == nullptr)) {
                    reloadDecl(decl, 1U);
                    d.reloadMask |= 2U;
                    ReadCustomSkinDiagFields(decl, &d);
                }
                if (d.wh != nullptr && d.gi == nullptr) {
                    reloadDecl(d.wh, 1U);
                    d.reloadMask |= 4U;
                    ReadCustomSkinDiagFields(decl, &d);
                }
            }
        }

        // Step 3: Resolve our 4 custom difficulty idDeclString* pointers inside Heap 0
        //         so UI rewriting never stalls or touches Level Heap.
        void* strList = reinterpret_cast<GetListFn>(moduleBase + kGetDeclStringListRva)();
        if (strList != nullptr) {
            static constexpr const char* kDiffStrNames[4] = {
                "ui/common/difficulty_purga",
                "ui/common/difficulty_purga_modified",
                "ui/common/difficulty_juicio_final",
                "ui/common/difficulty_juicio_final_modified",
            };
            for (int i = 0; i < 4; ++i) {
                out->diffStrs[i] = findDecl(strList, kDiffStrNames[i], 0);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out->exceptionCaught = true;
    }

    // Always unwind ContainerFS, ProductionMode, and Heap 0 in reverse order.
    __try {
        if (enabledContainerFs && resMgr != nullptr && resVtbl != nullptr &&
            resVtbl[0x58 / sizeof(void*)] != nullptr) {
            reinterpret_cast<RmToggleFn>(resVtbl[0x58 / sizeof(void*)])(resMgr);
        }
        if (prodChanged) {
            reinterpret_cast<SetProdFn>(moduleBase + kSetProductionRva)(prevProd);
        }
        if (heapPushed && heapMgr != nullptr && heapVtbl != nullptr &&
            heapVtbl[0x78 / sizeof(void*)] != nullptr) {
            reinterpret_cast<HeapPushPopFn>(heapVtbl[0x78 / sizeof(void*)])(heapMgr, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out->exceptionCaught = true;
    }
}

int PinResourcePermanentSeh(std::uintptr_t moduleBase, void* resource) noexcept {
    if (moduleBase == 0 || resource == nullptr) {
        return 0;
    }
    std::uint8_t curLifetime = 0U;
    if (!SafeRead(static_cast<const char*>(resource) + 0x3E, &curLifetime, sizeof(curLifetime))) {
        return 0;
    }
    if (curLifetime == kResourceLifetimePermanent) {
        return 0;
    }
    __try {
        using SetLifetimeFn = void(__fastcall*)(void*, std::uint8_t);
        reinterpret_cast<SetLifetimeFn>(moduleBase + kResourceSetLifetimeRva)(
            resource, kResourceLifetimePermanent);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int PinFxDeclAndParticlesPermanentSeh(std::uintptr_t moduleBase, void* fxDecl) noexcept {
    if (moduleBase == 0 || fxDecl == nullptr) {
        return 0;
    }
    int pinned = PinResourcePermanentSeh(moduleBase, fxDecl);
    __try {
        const auto* fxBase = static_cast<const char*>(fxDecl);
        const std::int32_t eventCount = *reinterpret_cast<const std::int32_t*>(fxBase + 0xC8);
        const auto* indexList = *reinterpret_cast<const std::int32_t* const*>(fxBase + 0xC0);
        if (eventCount <= 0 || indexList == nullptr) {
            return pinned;
        }
        const char* negBase = *reinterpret_cast<const char* const*>(fxBase + 0x80);
        const char* posBase = *reinterpret_cast<const char* const*>(fxBase + 0xA8);
        const std::int32_t limit = (eventCount < 256) ? eventCount : 256;
        for (std::int32_t i = 0; i < limit; ++i) {
            const std::int32_t rawIdx = indexList[i];
            const char* actionBase = (rawIdx < 0) ? negBase : posBase;
            const std::int64_t slotIdx = (rawIdx < 0)
                ? static_cast<std::int64_t>(~rawIdx)
                : static_cast<std::int64_t>(rawIdx);
            if (actionBase == nullptr || slotIdx < 0 || slotIdx >= 256) {
                continue;
            }
            const char* act = actionBase + slotIdx * 0x6A0LL;
            if (*reinterpret_cast<const std::int32_t*>(act + 0x14) == 1) {
                void* declPrt = *reinterpret_cast<void* const*>(act + 0x220);
                if (declPrt != nullptr) {
                    pinned += PinResourcePermanentSeh(moduleBase, declPrt);
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return pinned;
}

bool ContainsAsciiCaseInsensitive(const char* haystack, const char* needle) noexcept;

// Marks every loaded Hellwalker custom skin resource (idDeclCollectible, idDeclWarehouseItem,
// idDeclGameItem, idDeclString, idDeclFX, idDeclParticle, idMaterial2, idImage) with
// idResource::lifetime = 2 (PERMANENT, matching startup common.resources @ 0x140CFF940) so
// ResourcePurge(0)/ResourcePurge(1) (0x140CFEC30) NEVER destroys them on map transitions.
int PinAllHellwalkerResourcesPermanentSeh(std::uintptr_t moduleBase,
                                          const CustomSkinsPreloadBatch* batch,
                                          int* outListsScanned) noexcept {
    if (outListsScanned != nullptr) {
        *outListsScanned = 0;
    }
    if (moduleBase == 0) {
        return 0;
    }
    int pinned = 0;
    if (batch != nullptr) {
        for (int i = 0; i < 2; ++i) {
            const CustomSkinDiag& d = batch->skins[i];
            pinned += PinResourcePermanentSeh(moduleBase, d.decl);
            pinned += PinResourcePermanentSeh(moduleBase, d.disp);
            pinned += PinResourcePermanentSeh(moduleBase, d.wh);
            pinned += PinResourcePermanentSeh(moduleBase, d.gi);
            pinned += PinFxDeclAndParticlesPermanentSeh(moduleBase, d.cineFx);
            pinned += PinFxDeclAndParticlesPermanentSeh(moduleBase, d.shieldFx);
            pinned += PinFxDeclAndParticlesPermanentSeh(moduleBase, d.fpFx);
            pinned += PinFxDeclAndParticlesPermanentSeh(moduleBase, d.tpFx);
        }
    }

    void* node = nullptr;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kResourceListHeadPtrRva),
                  &node, sizeof(node)) ||
        node == nullptr) {
        return pinned;
    }

    using LockFn = void(__fastcall*)(void*);
    auto lockList = reinterpret_cast<LockFn>(moduleBase + kResListLockRva);
    auto unlockList = reinterpret_cast<LockFn>(moduleBase + kResListUnlockRva);
    int listsScanned = 0;

    for (int listStep = 0; listStep < 512 && node != nullptr; ++listStep) {
        char* resList = nullptr;
        void* nextNode = nullptr;
        if (!SafeRead(static_cast<const char*>(node) + 0x08, &resList, sizeof(resList)) ||
            !SafeRead(static_cast<const char*>(node) + 0x20, &nextNode, sizeof(nextNode))) {
            break;
        }
        if (resList != nullptr) {
            ++listsScanned;
            bool locked = false;
            __try {
                lockList(resList + 0x68);
                locked = true;
                const std::int32_t count = *reinterpret_cast<const std::int32_t*>(resList + 0x58);
                const char* entries = *reinterpret_cast<const char* const*>(resList + 0x50);
                if (entries != nullptr && count > 0 && count <= 500000) {
                    for (std::int32_t idx = 0; idx < count; ++idx) {
                        void* res = *reinterpret_cast<void* const*>(
                            entries + static_cast<std::size_t>(idx) * 0x18U + 0x10U);
                        if (res == nullptr) {
                            continue;
                        }
                        const char* namePtr = *reinterpret_cast<const char* const*>(
                            static_cast<const char*>(res) + 0x08);
                        if (namePtr == nullptr ||
                            !ContainsAsciiCaseInsensitive(namePtr, "hellwalker")) {
                            continue;
                        }
                        const std::uint8_t curLife =
                            *reinterpret_cast<const std::uint8_t*>(
                                static_cast<const char*>(res) + 0x3E);
                        if (curLife != kResourceLifetimePermanent) {
                            *reinterpret_cast<std::uint8_t*>(
                                static_cast<char*>(res) + 0x3E) = kResourceLifetimePermanent;
                            ++pinned;
                        }
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
            if (locked) {
                __try {
                    unlockList(resList + 0x68);
                } __except (EXCEPTION_EXECUTE_HANDLER) {
                }
            }
        }
        node = nextNode;
    }
    if (outListsScanned != nullptr) {
        *outListsScanned = listsScanned;
    }
    return pinned;
}

std::uint64_t HashBytesFnv1a(const void* data, std::size_t len) noexcept {
    constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
    constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::uint64_t hash = kFnvOffset;
    for (std::size_t i = 0; i < len; ++i) {
        hash ^= static_cast<std::uint64_t>(bytes[i]);
        hash *= kFnvPrime;
    }
    return hash;
}

struct PreloadStaticDeltaSnapshot {
    std::unordered_set<void*> preNonPermResources;
    std::vector<std::vector<std::uint64_t>> preMatBits;
    std::vector<std::uint64_t> preImgAFp;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> preImgB;
    std::vector<std::uint8_t> preBufActive;
    std::vector<std::uint64_t> preBufKeys;
    std::vector<std::uint8_t> preRenderImgActive;
    std::array<std::uint64_t, 0x400> preSamplerFp{};
    std::vector<std::uint64_t> preShaderBits;
};

struct PreloadDeltaPinCounts {
    int res = 0;
    int mat = 0;
    int imgA = 0;
    int imgB = 0;
    int buf = 0;
    int renderImg = 0;
    int sampler = 0;
    int shader = 0;
    std::uint32_t okMask = 0U;
};

// Leaf SEH helpers (no C++ objects with destructors in __try frames).
bool ReadResListNonPermSeh(char* resList,
                           void* lockFnPtr,
                           void* unlockFnPtr,
                           void** outBuf,
                           std::int32_t maxCap,
                           std::int32_t* outTotalCount,
                           std::int32_t* outCopied) noexcept {
    using LockFn = void(__fastcall*)(void*);
    *outTotalCount = 0;
    *outCopied = 0;
    bool locked = false;
    bool ok = false;
    __try {
        reinterpret_cast<LockFn>(lockFnPtr)(resList + 0x68);
        locked = true;
        const std::int32_t count = *reinterpret_cast<const std::int32_t*>(resList + 0x58);
        const char* entries = *reinterpret_cast<const char* const*>(resList + 0x50);
        if (entries != nullptr && count > 0 && count <= 500000) {
            *outTotalCount = count;
            if (outBuf != nullptr && maxCap >= count) {
                std::int32_t copied = 0;
                for (std::int32_t idx = 0; idx < count; ++idx) {
                    void* res = *reinterpret_cast<void* const*>(
                        entries + static_cast<std::size_t>(idx) * 0x18U + 0x10U);
                    if (res == nullptr) {
                        continue;
                    }
                    const std::uint8_t curLife =
                        *reinterpret_cast<const std::uint8_t*>(
                            static_cast<const char*>(res) + 0x3E);
                    if (curLife != kResourceLifetimePermanent) {
                        outBuf[copied++] = res;
                    }
                }
                *outCopied = copied;
                ok = true;
            }
        } else {
            ok = true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    if (locked) {
        __try {
            reinterpret_cast<LockFn>(unlockFnPtr)(resList + 0x68);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return ok;
}

void PinResourcePtrBatchSeh(void* const* ptrs, std::size_t count, int* outPinned) noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        void* res = ptrs[i];
        if (res == nullptr) {
            continue;
        }
        __try {
            auto* lifePtr = reinterpret_cast<std::uint8_t*>(static_cast<char*>(res) + 0x3E);
            if (*lifePtr != kResourceLifetimePermanent) {
                *lifePtr = kResourceLifetimePermanent;
                ++(*outPinned);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

bool CaptureMatPoolMetaSeh(std::uintptr_t moduleBase, void** outPool, std::int32_t* outNumChunks) noexcept {
    *outPool = nullptr;
    *outNumChunks = 0;
    __try {
        void* pool = *reinterpret_cast<void* const*>(moduleBase + kGpuMaterialPoolPtrRva);
        if (pool == nullptr) {
            return false;
        }
        const std::int32_t numChunks = *reinterpret_cast<const std::int32_t*>(
            static_cast<const char*>(pool) + 0x38);
        if (numChunks < 0 || numChunks > 256) {
            return false;
        }
        *outPool = pool;
        *outNumChunks = numChunks;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadMatPoolChunkWordsSeh(void* pool,
                              std::uintptr_t lockRvaAddr,
                              std::uintptr_t unlockRvaAddr,
                              std::int32_t chunkIdx,
                              std::uint64_t* outWords,
                              std::int32_t maxWords,
                              std::int32_t* outNumWords) noexcept {
    using LockFn = void(__fastcall*)(void*);
    *outNumWords = 0;
    bool locked = false;
    bool ok = false;
    __try {
        reinterpret_cast<LockFn>(lockRvaAddr)(pool);
        locked = true;
        auto* const* chunks = *reinterpret_cast<void* const* const*>(
            static_cast<const char*>(pool) + 0x48);
        if (chunks != nullptr && chunks[chunkIdx] != nullptr) {
            const auto* chunk = static_cast<const char*>(chunks[chunkIdx]);
            const std::int32_t nw = *reinterpret_cast<const std::int32_t*>(chunk + 0x2D8038);
            const auto* bits = *reinterpret_cast<const std::uint64_t* const*>(chunk + 0x2D8030);
            if (nw > 0 && nw <= 65536 && bits != nullptr) {
                *outNumWords = nw;
                if (outWords != nullptr && maxWords >= nw) {
                    std::memcpy(outWords, bits, static_cast<std::size_t>(nw) * sizeof(std::uint64_t));
                    ok = true;
                }
            } else {
                ok = true;
            }
        } else {
            ok = true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    if (locked) {
        __try {
            reinterpret_cast<LockFn>(unlockRvaAddr)(pool);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return ok;
}

bool PinMatPoolChunkDeltaSeh(void* pool,
                             std::uintptr_t lockRvaAddr,
                             std::uintptr_t unlockRvaAddr,
                             std::int32_t chunkIdx,
                             const std::uint64_t* preWords,
                             std::int32_t preWordCount,
                             int* outPinned) noexcept {
    using LockFn = void(__fastcall*)(void*);
    bool locked = false;
    bool ok = false;
    __try {
        reinterpret_cast<LockFn>(lockRvaAddr)(pool);
        locked = true;
        auto* const* chunks = *reinterpret_cast<void* const* const*>(
            static_cast<const char*>(pool) + 0x48);
        if (chunks != nullptr && chunks[chunkIdx] != nullptr) {
            auto* chunk = static_cast<char*>(chunks[chunkIdx]);
            const std::int32_t nw = *reinterpret_cast<const std::int32_t*>(chunk + 0x2D8038);
            const auto* bits = *reinterpret_cast<const std::uint64_t* const*>(chunk + 0x2D8030);
            if (nw > 0 && nw <= 65536 && bits != nullptr) {
                for (std::int32_t w = 0; w < nw; ++w) {
                    const std::uint64_t pre = (preWords != nullptr && w < preWordCount) ? preWords[w] : 0ULL;
                    std::uint64_t diff = bits[w] & ~pre;
                    while (diff != 0ULL) {
                        unsigned long bit = 0;
                        _BitScanForward64(&bit, diff);
                        const std::size_t idx = static_cast<std::size_t>(w) * 64U + bit;
                        auto* life = reinterpret_cast<std::uint8_t*>(chunk + idx * 0xE0U + 0x108U);
                        if (*life != kResourceLifetimePermanent) {
                            *life = kResourceLifetimePermanent;
                            ++(*outPinned);
                        }
                        diff &= (diff - 1ULL);
                    }
                }
            }
        }
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    if (locked) {
        __try {
            reinterpret_cast<LockFn>(unlockRvaAddr)(pool);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return ok;
}

bool ImageStreamerLockAndFlushSeh(std::uintptr_t moduleBase,
                                  void** outStreamer,
                                  bool* outTook1,
                                  bool* outTook2) noexcept {
    using TryLockFn = std::uint8_t(__fastcall*)(void*, std::uint8_t);
    using LockFn = void(__fastcall*)(void*);
    using HeapPushPopFn = void(__fastcall*)(void*, std::int32_t);
    *outStreamer = nullptr;
    *outTook1 = false;
    *outTook2 = false;
    bool heapPushed = false;
    void* heapMgr = nullptr;
    void** heapVtbl = nullptr;
    bool ok = false;
    __try {
        void* streamer = *reinterpret_cast<void* const*>(moduleBase + kGpuImageStreamerPtrRva);
        if (streamer == nullptr) {
            return false;
        }
        *outStreamer = streamer;
        auto* sBytes = static_cast<char*>(streamer);
        const std::uint8_t took1 = reinterpret_cast<TryLockFn>(moduleBase + kImageStreamerTryLockRva)(sBytes + 8, 1U);
        *outTook1 = (took1 != 0U);
        reinterpret_cast<LockFn>(moduleBase + kLockExclRva)(sBytes + 0x14B980);
        *outTook2 = true;

        heapMgr = *reinterpret_cast<void* const*>(moduleBase + kHeapManagerPtrRva);
        if (heapMgr != nullptr) {
            heapVtbl = *reinterpret_cast<void***>(heapMgr);
            if (heapVtbl != nullptr && heapVtbl[0x70 / sizeof(void*)] != nullptr) {
                reinterpret_cast<HeapPushPopFn>(heapVtbl[0x70 / sizeof(void*)])(heapMgr, 0);
                heapPushed = true;
            }
        }
        reinterpret_cast<LockFn>(moduleBase + kImageStreamerFlushRva)(streamer);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    if (heapPushed && heapMgr != nullptr && heapVtbl != nullptr && heapVtbl[0x78 / sizeof(void*)] != nullptr) {
        __try {
            reinterpret_cast<HeapPushPopFn>(heapVtbl[0x78 / sizeof(void*)])(heapMgr, 0);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return ok;
}

void ImageStreamerUnlockSeh(std::uintptr_t moduleBase, void* streamer, bool took1, bool took2) noexcept {
    using UnlockFn = void(__fastcall*)(void*);
    if (streamer == nullptr) {
        return;
    }
    auto* sBytes = static_cast<char*>(streamer);
    if (took2) {
        __try {
            reinterpret_cast<UnlockFn>(moduleBase + kUnlockExclRva)(sBytes + 0x14B980);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    if (took1) {
        __try {
            reinterpret_cast<UnlockFn>(moduleBase + kImageStreamerUnlock1Rva)(sBytes + 8);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

bool CaptureImgStreamerSeh(void* streamer,
                           std::uint64_t* outAFp,
                           std::int32_t maxA,
                           std::int32_t* outACount,
                           std::uint64_t* outBQ0,
                           std::uint64_t* outBQ1) noexcept {
    *outACount = 0;
    __try {
        auto* sBytes = static_cast<const char*>(streamer);
        const std::int32_t countA = *reinterpret_cast<const std::int32_t*>(sBytes + 0x14B918);
        const char* arrA = *reinterpret_cast<const char* const*>(sBytes + 0x14B910);
        if (arrA != nullptr && countA > 0 && countA <= 262144) {
            *outACount = countA;
            if (outAFp != nullptr && maxA >= countA) {
                for (std::int32_t i = 0; i < countA; ++i) {
                    outAFp[i] = HashBytesFnv1a(arrA + static_cast<std::size_t>(i) * 0xA8U, 0xA0U);
                }
            } else {
                return false;
            }
        }
        if (outBQ0 != nullptr && outBQ1 != nullptr) {
            const char* baseB = sBytes + 0x76B9E8;
            for (std::size_t i = 0; i < 0x8000U; ++i) {
                const char* slot = baseB + i * 0x10U;
                outBQ0[i] = *reinterpret_cast<const std::uint64_t*>(slot);
                outBQ1[i] = *reinterpret_cast<const std::uint64_t*>(slot + 8);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PinImgStreamerDeltaSeh(void* streamer,
                            const std::uint64_t* preAFp,
                            std::int32_t preACount,
                            const std::uint64_t* preBQ0,
                            const std::uint64_t* preBQ1,
                            std::size_t preBCount,
                            int* outPinnedA,
                            int* outPinnedB) noexcept {
    __try {
        auto* sBytes = static_cast<char*>(streamer);
        const std::int32_t countA = *reinterpret_cast<const std::int32_t*>(sBytes + 0x14B918);
        char* arrA = *reinterpret_cast<char* const*>(sBytes + 0x14B910);
        if (arrA != nullptr && countA > 0 && countA <= 262144) {
            for (std::int32_t i = 0; i < countA; ++i) {
                char* entry = arrA + static_cast<std::size_t>(i) * 0xA8U;
                auto* life = reinterpret_cast<std::uint8_t*>(entry + 0xA0U);
                if (*life == kResourceLifetimePermanent) {
                    continue;
                }
                const std::uint64_t fp = HashBytesFnv1a(entry, 0xA0U);
                if (i >= preACount || fp != preAFp[i]) {
                    *life = kResourceLifetimePermanent;
                    ++(*outPinnedA);
                }
            }
        }
        char* baseB = sBytes + 0x76B9E8;
        for (std::size_t i = 0; i < 0x8000U; ++i) {
            char* slot = baseB + i * 0x10U;
            auto* life = reinterpret_cast<std::uint8_t*>(slot);
            if (*life == kResourceLifetimePermanent) {
                continue;
            }
            const std::uint64_t q0 = *reinterpret_cast<const std::uint64_t*>(slot);
            const std::uint64_t q1 = *reinterpret_cast<const std::uint64_t*>(slot + 8);
            if (i >= preBCount || q0 != preBQ0[i] || q1 != preBQ1[i]) {
                *life = kResourceLifetimePermanent;
                ++(*outPinnedB);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CaptureBufferPoolSeh(std::uintptr_t moduleBase,
                          std::uint8_t* outActive,
                          std::uint64_t* outKeys,
                          std::int32_t maxCap,
                          std::int32_t* outCount) noexcept {
    *outCount = 0;
    __try {
        void* pool = *reinterpret_cast<void* const*>(moduleBase + kGpuBufferPoolPtrRva);
        if (pool == nullptr) {
            return false;
        }
        const auto* p = static_cast<const char*>(pool);
        const std::int32_t count = *reinterpret_cast<const std::int32_t*>(p + 0x40);
        const char* table = *reinterpret_cast<const char* const*>(p + 0x38);
        const auto* freeArr = *reinterpret_cast<const std::int32_t* const*>(p + 0x50);
        const std::int32_t freeCount = *reinterpret_cast<const std::int32_t*>(p + 0x58);
        if (table == nullptr || count < 0 || count > 262144 || freeCount < 0 || freeCount > 262144) {
            return false;
        }
        *outCount = count;
        if (count == 0) {
            return true;
        }
        if (outActive == nullptr || outKeys == nullptr || maxCap < count) {
            return false;
        }
        std::memset(outActive, 1, static_cast<std::size_t>(count));
        if (freeArr != nullptr) {
            for (std::int32_t f = 0; f < freeCount; ++f) {
                const std::int32_t fi = freeArr[f];
                if (fi >= 0 && fi < count) {
                    outActive[fi] = 0U;
                }
            }
        }
        for (std::int32_t i = 0; i < count; ++i) {
            outKeys[i] = *reinterpret_cast<const std::uint64_t*>(table + static_cast<std::size_t>(i) * 0x10U);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PinBufferPoolDeltaSeh(std::uintptr_t moduleBase,
                           const std::uint8_t* preActive,
                           const std::uint64_t* preKeys,
                           std::int32_t preCount,
                           std::uint8_t* scratchActive,
                           std::int32_t scratchCap,
                           int* outPinned) noexcept {
    __try {
        void* pool = *reinterpret_cast<void* const*>(moduleBase + kGpuBufferPoolPtrRva);
        if (pool == nullptr) {
            return false;
        }
        const auto* p = static_cast<const char*>(pool);
        const std::int32_t count = *reinterpret_cast<const std::int32_t*>(p + 0x40);
        char* table = *reinterpret_cast<char* const*>(p + 0x38);
        const auto* freeArr = *reinterpret_cast<const std::int32_t* const*>(p + 0x50);
        const std::int32_t freeCount = *reinterpret_cast<const std::int32_t*>(p + 0x58);
        if (table == nullptr || count < 0 || count > 262144 || freeCount < 0 || freeCount > 262144) {
            return false;
        }
        if (count == 0) {
            return true;
        }
        if (scratchActive == nullptr || scratchCap < count) {
            return false;
        }
        std::memset(scratchActive, 1, static_cast<std::size_t>(count));
        if (freeArr != nullptr) {
            for (std::int32_t f = 0; f < freeCount; ++f) {
                const std::int32_t fi = freeArr[f];
                if (fi >= 0 && fi < count) {
                    scratchActive[fi] = 0U;
                }
            }
        }
        for (std::int32_t i = 0; i < count; ++i) {
            if (scratchActive[i] == 0U) {
                continue;
            }
            char* entry = table + static_cast<std::size_t>(i) * 0x10U;
            auto* life = reinterpret_cast<std::uint8_t*>(entry + 0x08U);
            if (*life == kResourceLifetimePermanent) {
                continue;
            }
            const std::uint64_t key = *reinterpret_cast<const std::uint64_t*>(entry);
            if (i >= preCount || preActive[i] == 0U || key != preKeys[i]) {
                *life = kResourceLifetimePermanent;
                ++(*outPinned);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CaptureRenderImagePoolSeh(std::uintptr_t moduleBase,
                               std::uint8_t* outActive,
                               std::int32_t maxCap,
                               std::int32_t* outCount) noexcept {
    *outCount = 0;
    __try {
        void* wrapper = *reinterpret_cast<void* const*>(moduleBase + kGpuRenderImagePoolPtrRva);
        if (wrapper == nullptr) {
            return false;
        }
        // Double indirection verified @ 0x140A58D00: mov rcx, [rcx]; jmp 0x140A16350.
        void* mgr = *reinterpret_cast<void* const*>(wrapper);
        if (mgr == nullptr) {
            return false;
        }
        const auto* lifeArr = *reinterpret_cast<const std::int32_t* const*>(mgr);
        const char* inner = *reinterpret_cast<const char* const*>(static_cast<const char*>(mgr) + 0x18);
        if (lifeArr == nullptr || inner == nullptr) {
            return false;
        }
        const char* poolTable = inner + 0x48;
        const char* entries = *reinterpret_cast<const char* const*>(poolTable);
        const std::int32_t count = *reinterpret_cast<const std::int32_t*>(poolTable + 0x44) + 1;
        if (count <= 0) {
            return true;
        }
        if (entries == nullptr || count > 65536) {
            return false;
        }
        *outCount = count;
        if (outActive == nullptr || maxCap < count) {
            return false;
        }
        for (std::int32_t i = 0; i < count; ++i) {
            const float val = *reinterpret_cast<const float*>(entries + static_cast<std::size_t>(i) * 0x50U + 0x28U);
            outActive[i] = (val >= 0.0F && lifeArr[i] != -1) ? 1U : 0U;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PinRenderImagePoolDeltaSeh(std::uintptr_t moduleBase,
                                const std::uint8_t* preActive,
                                std::int32_t preCount,
                                int* outPinned) noexcept {
    __try {
        void* wrapper = *reinterpret_cast<void* const*>(moduleBase + kGpuRenderImagePoolPtrRva);
        if (wrapper == nullptr) {
            return false;
        }
        void* mgr = *reinterpret_cast<void* const*>(wrapper);
        if (mgr == nullptr) {
            return false;
        }
        auto* lifeArr = *reinterpret_cast<std::int32_t* const*>(mgr);
        const char* inner = *reinterpret_cast<const char* const*>(static_cast<const char*>(mgr) + 0x18);
        if (lifeArr == nullptr || inner == nullptr) {
            return false;
        }
        const char* poolTable = inner + 0x48;
        const char* entries = *reinterpret_cast<const char* const*>(poolTable);
        const std::int32_t count = *reinterpret_cast<const std::int32_t*>(poolTable + 0x44) + 1;
        if (count <= 0) {
            return true;
        }
        if (entries == nullptr || count > 65536) {
            return false;
        }
        for (std::int32_t i = 0; i < count; ++i) {
            const float val = *reinterpret_cast<const float*>(entries + static_cast<std::size_t>(i) * 0x50U + 0x28U);
            if (!(val >= 0.0F)) {
                continue;
            }
            const std::int32_t curLife = lifeArr[i];
            if (curLife == -1 || curLife == static_cast<std::int32_t>(kResourceLifetimePermanent)) {
                continue;
            }
            if (i >= preCount || preActive[i] == 0U) {
                InterlockedExchange(reinterpret_cast<volatile LONG*>(&lifeArr[i]),
                                    static_cast<LONG>(kResourceLifetimePermanent));
                ++(*outPinned);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CaptureSamplerTableSeh(std::uintptr_t moduleBase, std::uint64_t* outFp) noexcept {
    __try {
        const auto* basePtr = reinterpret_cast<const char*>(moduleBase + kGpuSamplerTableRva);
        for (std::size_t i = 0; i < 0x400U; ++i) {
            outFp[i] = HashBytesFnv1a(basePtr + i * 0x28U, 0x20U);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PinSamplerTableDeltaSeh(std::uintptr_t moduleBase,
                             const std::uint64_t* preFp,
                             int* outPinned) noexcept {
    __try {
        auto* basePtr = reinterpret_cast<char*>(moduleBase + kGpuSamplerTableRva);
        for (std::size_t i = 0; i < 0x400U; ++i) {
            char* entry = basePtr + i * 0x28U;
            auto* life = reinterpret_cast<std::uint8_t*>(entry + 0x20U);
            if (*life == kResourceLifetimePermanent) {
                continue;
            }
            if (HashBytesFnv1a(entry, 0x20U) != preFp[i]) {
                *life = kResourceLifetimePermanent;
                ++(*outPinned);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CaptureShaderStatePoolSeh(std::uintptr_t moduleBase,
                               std::uint64_t* outWords,
                               std::int32_t maxWords,
                               std::int32_t* outNumWords) noexcept {
    *outNumWords = 0;
    __try {
        const auto* basePtr = reinterpret_cast<const char*>(moduleBase + kGpuShaderStatePoolRva);
        const std::int32_t nw = *reinterpret_cast<const std::int32_t*>(basePtr + 0x2BF9D0);
        const auto* bits = *reinterpret_cast<const std::uint64_t* const*>(basePtr + 0x2BF9C8);
        if (nw <= 0) {
            return true;
        }
        if (nw > 65536 || bits == nullptr) {
            return false;
        }
        *outNumWords = nw;
        if (outWords != nullptr && maxWords >= nw) {
            std::memcpy(outWords, bits, static_cast<std::size_t>(nw) * sizeof(std::uint64_t));
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PinShaderStatePoolDeltaSeh(std::uintptr_t moduleBase,
                                const std::uint64_t* preWords,
                                std::int32_t preWordCount,
                                int* outPinned) noexcept {
    __try {
        const auto* basePtr = reinterpret_cast<const char*>(moduleBase + kGpuShaderStatePoolRva);
        const std::int32_t nw = *reinterpret_cast<const std::int32_t*>(basePtr + 0x2BF9D0);
        const auto* bits = *reinterpret_cast<const std::uint64_t* const*>(basePtr + 0x2BF9C8);
        char* arr = *reinterpret_cast<char* const*>(basePtr + 0x2BF9B0);
        if (nw <= 0) {
            return true;
        }
        if (nw > 65536 || bits == nullptr || arr == nullptr) {
            return false;
        }
        for (std::int32_t w = 0; w < nw; ++w) {
            const std::uint64_t pre = (preWords != nullptr && w < preWordCount) ? preWords[w] : 0ULL;
            std::uint64_t diff = bits[w] & ~pre;
            while (diff != 0ULL) {
                unsigned long bit = 0;
                _BitScanForward64(&bit, diff);
                const std::size_t idx = static_cast<std::size_t>(w) * 64U + bit;
                auto* life = reinterpret_cast<std::uint8_t*>(arr + idx * 0x28U + 0x24U);
                if (*life != kResourceLifetimePermanent) {
                    *life = kResourceLifetimePermanent;
                    ++(*outPinned);
                }
                diff &= (diff - 1ULL);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Captures existing non-permanent entries across all idResourceLists + 6 GPU pools
// BEFORE PreloadCustomSlayerSkinsSeh allocates on Heap 0.
void CapturePreloadStaticSnapshot(std::uintptr_t moduleBase,
                                  PreloadStaticDeltaSnapshot* snap) noexcept {
    if (moduleBase == 0 || snap == nullptr) {
        return;
    }
    // 1) idResourceLists
    void* node = nullptr;
    if (SafeRead(reinterpret_cast<const void*>(moduleBase + kResourceListHeadPtrRva),
                 &node, sizeof(node)) && node != nullptr) {
        auto* lockFn = reinterpret_cast<void*>(moduleBase + kResListLockRva);
        auto* unlockFn = reinterpret_cast<void*>(moduleBase + kResListUnlockRva);
        std::vector<void*> scratch(4096);
        for (int listStep = 0; listStep < 512 && node != nullptr; ++listStep) {
            char* resList = nullptr;
            void* nextNode = nullptr;
            if (!SafeRead(static_cast<const char*>(node) + 0x08, &resList, sizeof(resList)) ||
                !SafeRead(static_cast<const char*>(node) + 0x20, &nextNode, sizeof(nextNode))) {
                break;
            }
            if (resList != nullptr) {
                std::int32_t total = 0;
                std::int32_t copied = 0;
                bool ok = ReadResListNonPermSeh(
                    resList, lockFn, unlockFn, scratch.data(),
                    static_cast<std::int32_t>(scratch.size()), &total, &copied);
                if (!ok && total > static_cast<std::int32_t>(scratch.size()) && total <= 500000) {
                    scratch.resize(static_cast<std::size_t>(total) + 256U);
                    ok = ReadResListNonPermSeh(
                        resList, lockFn, unlockFn, scratch.data(),
                        static_cast<std::int32_t>(scratch.size()), &total, &copied);
                }
                if (ok && copied > 0) {
                    for (std::int32_t i = 0; i < copied; ++i) {
                        snap->preNonPermResources.insert(scratch[static_cast<std::size_t>(i)]);
                    }
                }
            }
            node = nextNode;
        }
    }

    // 2) g_GpuMaterialPool
    void* matPool = nullptr;
    std::int32_t numChunks = 0;
    if (CaptureMatPoolMetaSeh(moduleBase, &matPool, &numChunks)) {
        snap->preMatBits.resize(static_cast<std::size_t>(numChunks));
        for (std::int32_t c = 0; c < numChunks; ++c) {
            auto& words = snap->preMatBits[static_cast<std::size_t>(c)];
            words.resize(1024);
            std::int32_t nw = 0;
            bool ok = ReadMatPoolChunkWordsSeh(
                matPool, moduleBase + kLockExclRva, moduleBase + kUnlockExclRva,
                c, words.data(), static_cast<std::int32_t>(words.size()), &nw);
            if (!ok && nw > static_cast<std::int32_t>(words.size()) && nw <= 65536) {
                words.resize(static_cast<std::size_t>(nw));
                ok = ReadMatPoolChunkWordsSeh(
                    matPool, moduleBase + kLockExclRva, moduleBase + kUnlockExclRva,
                    c, words.data(), static_cast<std::int32_t>(words.size()), &nw);
            }
            if (ok) {
                words.resize(static_cast<std::size_t>(nw));
            } else {
                words.clear();
            }
        }
    }

    // 3) g_GpuImageStreamer (flush pending uploads first on Heap 0 under locks)
    {
        void* streamer = nullptr;
        bool took1 = false;
        bool took2 = false;
        if (ImageStreamerLockAndFlushSeh(moduleBase, &streamer, &took1, &took2) && streamer != nullptr) {
            snap->preImgAFp.resize(4096);
            std::vector<std::uint64_t> bq0(0x8000U);
            std::vector<std::uint64_t> bq1(0x8000U);
            std::int32_t countA = 0;
            bool ok = CaptureImgStreamerSeh(
                streamer, snap->preImgAFp.data(),
                static_cast<std::int32_t>(snap->preImgAFp.size()), &countA,
                bq0.data(), bq1.data());
            if (!ok && countA > static_cast<std::int32_t>(snap->preImgAFp.size()) && countA <= 262144) {
                snap->preImgAFp.resize(static_cast<std::size_t>(countA) + 256U);
                ok = CaptureImgStreamerSeh(
                    streamer, snap->preImgAFp.data(),
                    static_cast<std::int32_t>(snap->preImgAFp.size()), &countA,
                    bq0.data(), bq1.data());
            }
            if (ok) {
                snap->preImgAFp.resize(static_cast<std::size_t>(countA));
                snap->preImgB.resize(0x8000U);
                for (std::size_t i = 0; i < 0x8000U; ++i) {
                    snap->preImgB[i] = {bq0[i], bq1[i]};
                }
            } else {
                snap->preImgAFp.clear();
                snap->preImgB.clear();
            }
        }
        ImageStreamerUnlockSeh(moduleBase, streamer, took1, took2);
    }

    // 4) g_GpuBufferPool
    {
        snap->preBufActive.resize(4096);
        snap->preBufKeys.resize(4096);
        std::int32_t count = 0;
        bool ok = CaptureBufferPoolSeh(
            moduleBase, snap->preBufActive.data(), snap->preBufKeys.data(),
            static_cast<std::int32_t>(snap->preBufActive.size()), &count);
        if (!ok && count > static_cast<std::int32_t>(snap->preBufActive.size()) && count <= 262144) {
            snap->preBufActive.resize(static_cast<std::size_t>(count) + 256U);
            snap->preBufKeys.resize(static_cast<std::size_t>(count) + 256U);
            ok = CaptureBufferPoolSeh(
                moduleBase, snap->preBufActive.data(), snap->preBufKeys.data(),
                static_cast<std::int32_t>(snap->preBufActive.size()), &count);
        }
        if (ok) {
            snap->preBufActive.resize(static_cast<std::size_t>(count));
            snap->preBufKeys.resize(static_cast<std::size_t>(count));
        } else {
            snap->preBufActive.clear();
            snap->preBufKeys.clear();
        }
    }

    // 5) g_GpuRenderImagePool
    {
        snap->preRenderImgActive.resize(1024);
        std::int32_t count = 0;
        bool ok = CaptureRenderImagePoolSeh(
            moduleBase, snap->preRenderImgActive.data(),
            static_cast<std::int32_t>(snap->preRenderImgActive.size()), &count);
        if (!ok && count > static_cast<std::int32_t>(snap->preRenderImgActive.size()) && count <= 65536) {
            snap->preRenderImgActive.resize(static_cast<std::size_t>(count) + 128U);
            ok = CaptureRenderImagePoolSeh(
                moduleBase, snap->preRenderImgActive.data(),
                static_cast<std::int32_t>(snap->preRenderImgActive.size()), &count);
        }
        if (ok) {
            snap->preRenderImgActive.resize(static_cast<std::size_t>(count));
        } else {
            snap->preRenderImgActive.clear();
        }
    }

    // 6) g_GpuSamplerTable
    CaptureSamplerTableSeh(moduleBase, snap->preSamplerFp.data());

    // 7) g_GpuShaderStatePool
    {
        snap->preShaderBits.resize(1024);
        std::int32_t nw = 0;
        bool ok = CaptureShaderStatePoolSeh(
            moduleBase, snap->preShaderBits.data(),
            static_cast<std::int32_t>(snap->preShaderBits.size()), &nw);
        if (!ok && nw > static_cast<std::int32_t>(snap->preShaderBits.size()) && nw <= 65536) {
            snap->preShaderBits.resize(static_cast<std::size_t>(nw));
            ok = CaptureShaderStatePoolSeh(
                moduleBase, snap->preShaderBits.data(),
                static_cast<std::int32_t>(snap->preShaderBits.size()), &nw);
        }
        if (ok) {
            snap->preShaderBits.resize(static_cast<std::size_t>(nw));
        } else {
            snap->preShaderBits.clear();
        }
    }
}

// Marks lifetime=2 EXCLUSIVELY on entries newly created/populated during Heap-0
// PreloadCustomSlayerSkinsSeh so Level-Heap shell resources are NEVER pinned.
void PinPreloadStaticDelta(std::uintptr_t moduleBase,
                           const PreloadStaticDeltaSnapshot& snap,
                           PreloadDeltaPinCounts* outCounts) noexcept {
    if (moduleBase == 0 || outCounts == nullptr) {
        return;
    }
    *outCounts = PreloadDeltaPinCounts{};

    // Bit 0 (0x01): idResourceLists
    void* node = nullptr;
    if (SafeRead(reinterpret_cast<const void*>(moduleBase + kResourceListHeadPtrRva),
                 &node, sizeof(node)) && node != nullptr) {
        auto* lockFn = reinterpret_cast<void*>(moduleBase + kResListLockRva);
        auto* unlockFn = reinterpret_cast<void*>(moduleBase + kResListUnlockRva);
        std::vector<void*> scratch(4096);
        std::vector<void*> toPin;
        toPin.reserve(256);
        for (int listStep = 0; listStep < 512 && node != nullptr; ++listStep) {
            char* resList = nullptr;
            void* nextNode = nullptr;
            if (!SafeRead(static_cast<const char*>(node) + 0x08, &resList, sizeof(resList)) ||
                !SafeRead(static_cast<const char*>(node) + 0x20, &nextNode, sizeof(nextNode))) {
                break;
            }
            if (resList != nullptr) {
                std::int32_t total = 0;
                std::int32_t copied = 0;
                bool ok = ReadResListNonPermSeh(
                    resList, lockFn, unlockFn, scratch.data(),
                    static_cast<std::int32_t>(scratch.size()), &total, &copied);
                if (!ok && total > static_cast<std::int32_t>(scratch.size()) && total <= 500000) {
                    scratch.resize(static_cast<std::size_t>(total) + 256U);
                    ok = ReadResListNonPermSeh(
                        resList, lockFn, unlockFn, scratch.data(),
                        static_cast<std::int32_t>(scratch.size()), &total, &copied);
                }
                if (ok && copied > 0) {
                    for (std::int32_t i = 0; i < copied; ++i) {
                        void* res = scratch[static_cast<std::size_t>(i)];
                        if (snap.preNonPermResources.find(res) == snap.preNonPermResources.end()) {
                            toPin.push_back(res);
                        }
                    }
                }
            }
            node = nextNode;
        }
        if (!toPin.empty()) {
            PinResourcePtrBatchSeh(toPin.data(), toPin.size(), &outCounts->res);
        }
        outCounts->okMask |= 0x01U;
    }

    // Bit 1 (0x02): g_GpuMaterialPool
    void* matPool = nullptr;
    std::int32_t numChunks = 0;
    if (CaptureMatPoolMetaSeh(moduleBase, &matPool, &numChunks)) {
        bool allOk = true;
        for (std::int32_t c = 0; c < numChunks; ++c) {
            const std::uint64_t* prePtr = nullptr;
            std::int32_t preCnt = 0;
            if (static_cast<std::size_t>(c) < snap.preMatBits.size() &&
                !snap.preMatBits[static_cast<std::size_t>(c)].empty()) {
                prePtr = snap.preMatBits[static_cast<std::size_t>(c)].data();
                preCnt = static_cast<std::int32_t>(snap.preMatBits[static_cast<std::size_t>(c)].size());
            }
            if (!PinMatPoolChunkDeltaSeh(matPool, moduleBase + kLockExclRva,
                                         moduleBase + kUnlockExclRva,
                                         c, prePtr, preCnt, &outCounts->mat)) {
                allOk = false;
            }
        }
        if (allOk) {
            outCounts->okMask |= 0x02U;
        }
    }

    // Bit 2 (0x04): g_GpuImageStreamer (Sub-tables A & B)
    {
        void* streamer = nullptr;
        bool took1 = false;
        bool took2 = false;
        if (ImageStreamerLockAndFlushSeh(moduleBase, &streamer, &took1, &took2) && streamer != nullptr) {
            std::vector<std::uint64_t> bq0(snap.preImgB.size());
            std::vector<std::uint64_t> bq1(snap.preImgB.size());
            for (std::size_t i = 0; i < snap.preImgB.size(); ++i) {
                bq0[i] = snap.preImgB[i].first;
                bq1[i] = snap.preImgB[i].second;
            }
            if (PinImgStreamerDeltaSeh(
                    streamer,
                    snap.preImgAFp.empty() ? nullptr : snap.preImgAFp.data(),
                    static_cast<std::int32_t>(snap.preImgAFp.size()),
                    bq0.empty() ? nullptr : bq0.data(),
                    bq1.empty() ? nullptr : bq1.data(),
                    snap.preImgB.size(),
                    &outCounts->imgA, &outCounts->imgB)) {
                outCounts->okMask |= 0x04U;
            }
        }
        ImageStreamerUnlockSeh(moduleBase, streamer, took1, took2);
    }

    // Bit 3 (0x08): g_GpuBufferPool
    {
        std::vector<std::uint8_t> scratch(std::max<std::size_t>(4096U, snap.preBufActive.size() + 256U));
        bool ok = PinBufferPoolDeltaSeh(
            moduleBase,
            snap.preBufActive.empty() ? nullptr : snap.preBufActive.data(),
            snap.preBufKeys.empty() ? nullptr : snap.preBufKeys.data(),
            static_cast<std::int32_t>(snap.preBufActive.size()),
            scratch.data(), static_cast<std::int32_t>(scratch.size()),
            &outCounts->buf);
        if (!ok) {
            scratch.resize(262144U);
            ok = PinBufferPoolDeltaSeh(
                moduleBase,
                snap.preBufActive.empty() ? nullptr : snap.preBufActive.data(),
                snap.preBufKeys.empty() ? nullptr : snap.preBufKeys.data(),
                static_cast<std::int32_t>(snap.preBufActive.size()),
                scratch.data(), static_cast<std::int32_t>(scratch.size()),
                &outCounts->buf);
        }
        if (ok) {
            outCounts->okMask |= 0x08U;
        }
    }

    // Bit 4 (0x10): g_GpuRenderImagePool
    if (PinRenderImagePoolDeltaSeh(
            moduleBase,
            snap.preRenderImgActive.empty() ? nullptr : snap.preRenderImgActive.data(),
            static_cast<std::int32_t>(snap.preRenderImgActive.size()),
            &outCounts->renderImg)) {
        outCounts->okMask |= 0x10U;
    }

    // Bit 5 (0x20): g_GpuSamplerTable
    if (PinSamplerTableDeltaSeh(moduleBase, snap.preSamplerFp.data(), &outCounts->sampler)) {
        outCounts->okMask |= 0x20U;
    }

    // Bit 6 (0x40): g_GpuShaderStatePool
    if (PinShaderStatePoolDeltaSeh(
            moduleBase,
            snap.preShaderBits.empty() ? nullptr : snap.preShaderBits.data(),
            static_cast<std::int32_t>(snap.preShaderBits.size()),
            &outCounts->shader)) {
        outCounts->okMask |= 0x40U;
    }
}

void StoreDifficultyStringsFromBatch(std::uintptr_t moduleBase,
                                     const CustomSkinsPreloadBatch& batch,
                                     int* outResolvedCount,
                                     int* outPinnedCount) noexcept {
    int resolved = 0;
    int pinned = 0;
    std::atomic<const void*>* targets[4] = {
        &g_declStrPurga,
        &g_declStrPurgaModified,
        &g_declStrUltrapurgatorio,
        &g_declStrUltrapurgatorioModified,
    };
    for (int i = 0; i < 4; ++i) {
        if (batch.diffStrs[i] != nullptr) {
            targets[i]->store(batch.diffStrs[i], std::memory_order_release);
            pinned += PinResourcePermanentSeh(moduleBase, batch.diffStrs[i]);
            ++resolved;
        } else if (targets[i]->load(std::memory_order_acquire) != nullptr) {
            ++resolved;
        }
    }
    if (outResolvedCount != nullptr) {
        *outResolvedCount = resolved;
    }
    if (outPinnedCount != nullptr) {
        *outPinnedCount = pinned;
    }
}

void EnsureCustomSlayerSkinsPreloaded(const char* triggerTag, std::uint32_t triggerBit) noexcept {
    if (g_customSkinsPreloadedBothValid.load(std::memory_order_acquire)) {
        return;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return;
    }

    std::lock_guard lock(g_customSkinsPreloadMutex);
    if (g_customSkinsPreloadedBothValid.load(std::memory_order_relaxed)) {
        return;
    }
    if (triggerBit != 0U &&
        (g_customSkinsPreloadTriedTriggers.fetch_or(triggerBit, std::memory_order_relaxed) & triggerBit) != 0U) {
        return;
    }

    PreloadStaticDeltaSnapshot snap{};
    CapturePreloadStaticSnapshot(moduleBase, &snap);

    CustomSkinsPreloadBatch batch{};
    PreloadCustomSlayerSkinsSeh(moduleBase, &batch);

    PreloadDeltaPinCounts deltaCounts{};
    const bool anyLoaded = batch.skins[0].valid || batch.skins[1].valid ||
                           batch.diffStrs[0] != nullptr || batch.diffStrs[1] != nullptr ||
                           batch.diffStrs[2] != nullptr || batch.diffStrs[3] != nullptr;
    if (anyLoaded) {
        PinPreloadStaticDelta(moduleBase, snap, &deltaCounts);
    }

    int diffResolved = 0;
    int diffPinned = 0;
    StoreDifficultyStringsFromBatch(moduleBase, batch, &diffResolved, &diffPinned);

    static constexpr const char* kCollNames[2] = {
        "3d_models/skins/slayer/slayer_skin_hellwalker",
        "3d_models/skins/slayer/slayer_skin_hellwalker_gold",
    };
    static std::atomic<std::uint32_t> s_loggedValidMask{0U};

    for (int i = 0; i < 2; ++i) {
        CustomSkinDiag& d = batch.skins[i];
        int sanitizedCount = 0;
        if (d.cineFx != nullptr) {
            sanitizedCount += SanitizeFxDeclParticleRtStages(d.cineFx);
        }
        if (d.shieldFx != nullptr) {
            sanitizedCount += SanitizeFxDeclParticleRtStages(d.shieldFx);
        }
        if (d.fpFx != nullptr) {
            sanitizedCount += SanitizeFxDeclParticleRtStages(d.fpFx);
        }
        if (d.tpFx != nullptr) {
            sanitizedCount += SanitizeFxDeclParticleRtStages(d.tpFx);
        }
        if (sanitizedCount > 0) {
            if (d.cineFx != nullptr) {
                d.cineFxRtStages = ReadFirstParticleRtStages(d.cineFx, d.cineFxEvents, &d.cineFxStagePtr0);
            }
            if (d.shieldFx != nullptr) {
                d.shieldFxRtStages = ReadFirstParticleRtStages(d.shieldFx, d.shieldFxEvents, &d.shieldFxStagePtr0);
            }
        }
        if (d.valid) {
            g_preloadedCustomSkinDecls[i] = d.decl;
            g_preloadedCustomSkinWh[i] = d.wh;
            g_preloadedCustomSkinGi[i] = d.gi;
        }
        const std::uint32_t bit = (i == 0) ? 1U : 2U;
        const bool shouldLog = !d.valid ||
            ((s_loggedValidMask.fetch_or(bit, std::memory_order_relaxed) & bit) == 0U);
        if (shouldLog) {
            wchar_t line1[384]{};
            swprintf_s(line1,
                       L"[purga-skins] preload '%S' (%S p=%d fs=%d exc=%d rel=%u): "
                       L"valid=%d decl=0x%llX obj=0x%llX cat=%d disp=0x%llX wh=0x%llX(res=0x%llX) gi=0x%llX skinType=%d",
                       kCollNames[i],
                       triggerTag != nullptr ? triggerTag : "unknown",
                       batch.prevProd,
                       batch.toggledContainerFs ? 1 : 0,
                       batch.exceptionCaught ? 1 : 0,
                       d.reloadMask,
                       d.valid ? 1 : 0,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(d.decl)),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(d.obj)),
                       d.cat,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(d.disp)),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(d.wh)),
                       static_cast<unsigned long long>(d.whResId),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(d.gi)),
                       d.skinType);
            LogLine(line1);

            wchar_t line2[320]{};
            swprintf_s(line2,
                       L"[purga-skins] fx '%S': cineFx=0x%llX(ev=%d,rt=%d,sp0=0x%llX) shieldFx=0x%llX(ev=%d,rt=%d,sp0=0x%llX) fpFx=0x%llX tpFx=0x%llX san=%d",
                       kCollNames[i],
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(d.cineFx)),
                       d.cineFxEvents,
                       d.cineFxRtStages,
                       static_cast<unsigned long long>(d.cineFxStagePtr0),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(d.shieldFx)),
                       d.shieldFxEvents,
                       d.shieldFxRtStages,
                       static_cast<unsigned long long>(d.shieldFxStagePtr0),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(d.fpFx)),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(d.tpFx)),
                       sanitizedCount);
            LogLine(line2);
        }
    }

    if (batch.skins[0].valid && batch.skins[1].valid) {
        int listsScanned = 0;
        const int extraPinned = PinAllHellwalkerResourcesPermanentSeh(moduleBase, &batch, &listsScanned);
        wchar_t pinLine[320]{};
        swprintf_s(pinLine,
                   L"[purga-skins] delta-pin(Heap0) ok=0x%02X res=%d mat=%d imgA=%d imgB=%d buf=%d rimg=%d samp=%d shd=%d extra=%d diffStrs=%d/4 (lists=%d, trigger=%S)",
                   deltaCounts.okMask,
                   deltaCounts.res,
                   deltaCounts.mat,
                   deltaCounts.imgA,
                   deltaCounts.imgB,
                   deltaCounts.buf,
                   deltaCounts.renderImg,
                   deltaCounts.sampler,
                   deltaCounts.shader,
                   extraPinned + diffPinned,
                   diffResolved,
                   listsScanned,
                   triggerTag != nullptr ? triggerTag : "unknown");
        LogLine(pinLine);
        g_customSkinsPreloadedBothValid.store(true, std::memory_order_release);
    }
}

void __fastcall SlotDetour_CollectibleManagerPopulate(void* mgr) {
    auto original = reinterpret_cast<CollectiblePopulateFn>(g_trampolineCollPopulate);
    EnsureCustomSlayerSkinsPreloaded("populate", 1U);
    original(mgr);
}

bool IsPtrInExeImage(std::uintptr_t addr, std::uintptr_t moduleBase) noexcept {
    return moduleBase != 0 && addr >= moduleBase && addr < (moduleBase + kExeImageSizeApprox);
}

bool IsValidCanonicalHeapPtr(std::uintptr_t addr) noexcept {
    return addr >= 0x10000ULL && addr < 0x00007FFFFFFFFFFFULL;
}

bool IsValidGameItemPtr(const void* gi, std::uintptr_t moduleBase) noexcept {
    if (gi == nullptr) {
        return true;
    }
    const auto addr = reinterpret_cast<std::uintptr_t>(gi);
    if (!IsValidCanonicalHeapPtr(addr)) {
        return false;
    }
    std::uintptr_t giVtbl = 0;
    return SafeRead(gi, &giVtbl, sizeof(giVtbl)) && IsPtrInExeImage(giVtbl, moduleBase);
}

bool IsValidWarehouseItemDecl(const void* wh, std::uintptr_t moduleBase, int matchedCustomIdx) noexcept {
    if (wh == nullptr) {
        return true;
    }
    const auto addr = reinterpret_cast<std::uintptr_t>(wh);
    if (!IsValidCanonicalHeapPtr(addr)) {
        return false;
    }
    std::uintptr_t whVtbl = 0;
    void* gi = nullptr;
    if (!SafeRead(wh, &whVtbl, sizeof(whVtbl)) || !IsPtrInExeImage(whVtbl, moduleBase)) {
        return false;
    }
    if (!SafeRead(static_cast<const char*>(wh) + 0x100, &gi, sizeof(gi))) {
        return false;
    }
    if (!IsValidGameItemPtr(gi, moduleBase)) {
        return false;
    }
    if (matchedCustomIdx >= 0 && matchedCustomIdx < 2) {
        if (whVtbl != moduleBase + kDeclWarehouseItemVtableRva) {
            return false;
        }
        if (gi == nullptr) {
            return false;
        }
        void* expectedGi = nullptr;
        {
            std::lock_guard lock(g_customSkinsPreloadMutex);
            expectedGi = g_preloadedCustomSkinGi[matchedCustomIdx];
        }
        if (expectedGi != nullptr && gi != expectedGi) {
            return false;
        }
    }
    return true;
}

int MatchTrackedCustomSkinWh(const void* wh) noexcept {
    if (wh == nullptr) {
        return -1;
    }
    std::lock_guard lock(g_customSkinsPreloadMutex);
    for (int i = 0; i < 2; ++i) {
        if (g_preloadedCustomSkinWh[i] != nullptr && g_preloadedCustomSkinWh[i] == wh) {
            return i;
        }
    }
    return -1;
}

void ResolveFreshCustomSkinWhCoreSeh(std::uintptr_t moduleBase,
                                     int skinIdx,
                                     void** outWh,
                                     void** outGi) noexcept {
    if (outWh != nullptr) {
        *outWh = nullptr;
    }
    if (outGi != nullptr) {
        *outGi = nullptr;
    }
    if (moduleBase == 0 || skinIdx < 0 || skinIdx >= 2 || outWh == nullptr || outGi == nullptr) {
        return;
    }
    using HeapPushPopFn = void(__fastcall*)(void* heapMgr, std::int32_t heapIdx);
    using GetProdFn = std::int32_t(__fastcall*)();
    using SetProdFn = void(__fastcall*)(std::int32_t prod);
    using RmIsEnabledFn = std::uint8_t(__fastcall*)(void* rm);
    using RmToggleFn = void(__fastcall*)(void* rm);
    using GetListFn = void*(__fastcall*)();
    using FindDeclFn = void*(__fastcall*)(void* declList, const char* name, std::int32_t mode);
    using ReloadWrapperFn = void(__fastcall*)(void* decl, std::uint8_t readFromContainer);

    static constexpr const char* kWhNames[2] = {
        "character_skin/doomslayer/doomslayer_skin_hellwalker",
        "character_skin/doomslayer/doomslayer_skin_hellwalker_gold",
    };

    void* result = nullptr;
    void* resolvedGi = nullptr;
    void* heapMgr = nullptr;
    void** heapVtbl = nullptr;
    bool heapPushed = false;
    bool prodChanged = false;
    std::int32_t prevProd = 0;
    void* resMgr = nullptr;
    void** resVtbl = nullptr;
    bool enabledContainerFs = false;

    __try {
        heapMgr = *reinterpret_cast<void**>(moduleBase + kHeapManagerPtrRva);
        if (heapMgr != nullptr) {
            heapVtbl = *reinterpret_cast<void***>(heapMgr);
            if (heapVtbl != nullptr && heapVtbl[0x70 / sizeof(void*)] != nullptr) {
                reinterpret_cast<HeapPushPopFn>(heapVtbl[0x70 / sizeof(void*)])(heapMgr, 0);
                heapPushed = true;
            }
        }
        auto getProd = reinterpret_cast<GetProdFn>(moduleBase + kGetProductionRva);
        auto setProd = reinterpret_cast<SetProdFn>(moduleBase + kSetProductionRva);
        prevProd = getProd();
        if (prevProd != 2) {
            setProd(2);
            prodChanged = true;
        }
        resMgr = *reinterpret_cast<void**>(moduleBase + kResourceManagerPtrRva);
        if (resMgr != nullptr) {
            resVtbl = *reinterpret_cast<void***>(resMgr);
            if (resVtbl != nullptr &&
                resVtbl[0x60 / sizeof(void*)] != nullptr &&
                resVtbl[0x50 / sizeof(void*)] != nullptr &&
                reinterpret_cast<RmIsEnabledFn>(resVtbl[0x60 / sizeof(void*)])(resMgr) == 0U) {
                reinterpret_cast<RmToggleFn>(resVtbl[0x50 / sizeof(void*)])(resMgr);
                enabledContainerFs = true;
            }
        }
        void* whList = reinterpret_cast<GetListFn>(moduleBase + kGetDeclWarehouseItemListRva)();
        if (whList != nullptr) {
            void* wh = reinterpret_cast<FindDeclFn>(moduleBase + kFindDeclRva)(whList, kWhNames[skinIdx], 0);
            if (wh != nullptr) {
                std::uintptr_t preVtbl = 0;
                const bool whVtblOk = SafeRead(wh, &preVtbl, sizeof(preVtbl)) &&
                                      preVtbl == moduleBase + kDeclWarehouseItemVtableRva;
                if (whVtblOk) {
                    void* preGi = nullptr;
                    if (!SafeRead(static_cast<const char*>(wh) + 0x100, &preGi, sizeof(preGi)) ||
                        preGi == nullptr || !IsValidGameItemPtr(preGi, moduleBase)) {
                        reinterpret_cast<ReloadWrapperFn>(moduleBase + kDeclReloadFromFileWrapperRva)(wh, 1U);
                    }
                }
                std::uintptr_t vtbl = 0;
                void* gi = nullptr;
                if (SafeRead(wh, &vtbl, sizeof(vtbl)) &&
                    vtbl == moduleBase + kDeclWarehouseItemVtableRva &&
                    SafeRead(static_cast<const char*>(wh) + 0x100, &gi, sizeof(gi)) &&
                    gi != nullptr && IsValidGameItemPtr(gi, moduleBase)) {
                    result = wh;
                    resolvedGi = gi;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        result = nullptr;
        resolvedGi = nullptr;
    }
    __try {
        if (enabledContainerFs && resMgr != nullptr && resVtbl != nullptr &&
            resVtbl[0x58 / sizeof(void*)] != nullptr) {
            reinterpret_cast<RmToggleFn>(resVtbl[0x58 / sizeof(void*)])(resMgr);
        }
        if (prodChanged) {
            reinterpret_cast<SetProdFn>(moduleBase + kSetProductionRva)(prevProd);
        }
        if (heapPushed && heapMgr != nullptr && heapVtbl != nullptr &&
            heapVtbl[0x78 / sizeof(void*)] != nullptr) {
            reinterpret_cast<HeapPushPopFn>(heapVtbl[0x78 / sizeof(void*)])(heapMgr, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    *outWh = result;
    *outGi = resolvedGi;
}

void* ResolveFreshCustomSkinWhSeh(std::uintptr_t moduleBase, int skinIdx) noexcept {
    void* result = nullptr;
    void* resolvedGi = nullptr;
    ResolveFreshCustomSkinWhCoreSeh(moduleBase, skinIdx, &result, &resolvedGi);
    if (result != nullptr && resolvedGi != nullptr) {
        PinAllHellwalkerResourcesPermanentSeh(moduleBase, nullptr, nullptr);
        std::lock_guard lock(g_customSkinsPreloadMutex);
        g_preloadedCustomSkinWh[skinIdx] = result;
        g_preloadedCustomSkinGi[skinIdx] = resolvedGi;
    }
    return result;
}

void FormatRawAscii8(const void* addr, wchar_t out[9]) noexcept {
    unsigned char buf[8]{};
    if (addr == nullptr || !SafeRead(addr, buf, sizeof(buf))) {
        wcscpy_s(out, 9, L"<unrd>");
        return;
    }
    for (int i = 0; i < 8; ++i) {
        out[i] = (buf[i] >= 32 && buf[i] < 127) ? static_cast<wchar_t>(buf[i]) : L'.';
    }
    out[8] = L'\0';
}

bool WritePtrSeh(void** slot, void* value) noexcept {
    __try {
        *slot = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void LogCustomSkinWhHealthSnapshot(const wchar_t* tag) noexcept {
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    if (moduleBase == 0) {
        return;
    }
    void* wh[2]{};
    void* expGi[2]{};
    {
        std::lock_guard lock(g_customSkinsPreloadMutex);
        wh[0] = g_preloadedCustomSkinWh[0];
        wh[1] = g_preloadedCustomSkinWh[1];
        expGi[0] = g_preloadedCustomSkinGi[0];
        expGi[1] = g_preloadedCustomSkinGi[1];
    }
    if (wh[0] == nullptr && wh[1] == nullptr) {
        return;
    }
    for (int i = 0; i < 2; ++i) {
        if (wh[i] == nullptr) {
            continue;
        }
        std::uintptr_t vtbl = 0;
        std::uintptr_t giVal = 0;
        const bool vtOk = SafeRead(wh[i], &vtbl, sizeof(vtbl));
        const bool giOk = SafeRead(static_cast<const char*>(wh[i]) + 0x100, &giVal, sizeof(giVal));
        const bool valid = IsValidWarehouseItemDecl(wh[i], moduleBase, i);
        if (!valid || g_whRepairLogCount.load(std::memory_order_relaxed) < 8U) {
            wchar_t asc[9]{};
            FormatRawAscii8(static_cast<const char*>(wh[i]) + 0x100, asc);
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga-skins] wh-check(%ls)[%d] valid=%d wh=0x%llX vt=0x%llX(%d) gi=0x%llX(%d,exp=0x%llX) asc='%ls'",
                       tag != nullptr ? tag : L"?",
                       i,
                       valid ? 1 : 0,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(wh[i])),
                       static_cast<unsigned long long>(vtbl),
                       vtOk ? 1 : 0,
                       static_cast<unsigned long long>(giVal),
                       giOk ? 1 : 0,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(expGi[i])),
                       asc);
            LogLine(line);
        }
    }
}

void RepairEquippedSetWhSlots(void* setPtr, std::uintptr_t moduleBase, const wchar_t* tag) noexcept {
    static constexpr std::size_t kWhOffsets[6] = {0x08U, 0x10U, 0x18U, 0x28U, 0x30U, 0x50U};
    if (setPtr == nullptr || moduleBase == 0) {
        return;
    }
    for (const std::size_t off : kWhOffsets) {
        auto* slot = reinterpret_cast<void**>(static_cast<char*>(setPtr) + off);
        void* wh = nullptr;
        if (!SafeRead(slot, &wh, sizeof(wh)) || wh == nullptr) {
            continue;
        }
        const int customIdx = MatchTrackedCustomSkinWh(wh);
        if (IsValidWarehouseItemDecl(wh, moduleBase, customIdx)) {
            continue;
        }
        std::uintptr_t vtbl = 0;
        std::uintptr_t giVal = 0;
        SafeRead(wh, &vtbl, sizeof(vtbl));
        SafeRead(static_cast<const char*>(wh) + 0x100, &giVal, sizeof(giVal));
        void* replacement = (customIdx >= 0) ? ResolveFreshCustomSkinWhSeh(moduleBase, customIdx) : nullptr;
        WritePtrSeh(slot, replacement);
        if (g_whRepairLogCount.fetch_add(1U, std::memory_order_relaxed) < 8U) {
            wchar_t asc[9]{};
            FormatRawAscii8(static_cast<const char*>(wh) + 0x100, asc);
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga-skins] wh-repair(%ls)+0x%zX idx=%d old=0x%llX vt=0x%llX gi=0x%llX('%ls') -> new=0x%llX",
                       tag != nullptr ? tag : L"?",
                       off,
                       customIdx,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(wh)),
                       static_cast<unsigned long long>(vtbl),
                       static_cast<unsigned long long>(giVal),
                       asc,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(replacement)));
            LogLine(line);
        }
    }
}

void __fastcall SlotDetour_ApplyEquippedSkins(void* equippedMgr) {
    auto original = reinterpret_cast<ApplyEquippedSkinsFn>(g_trampolineApplyEquippedSkins);
    if (equippedMgr != nullptr) {
        std::uintptr_t moduleBase = g_cachedModuleBase;
        if (moduleBase == 0) {
            moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        }
        if (moduleBase != 0) {
            RepairEquippedSetWhSlots(static_cast<char*>(equippedMgr) + 0x18, moduleBase, L"inline");
            void* entries = nullptr;
            std::int32_t count = 0;
            if (SafeRead(equippedMgr, &entries, sizeof(entries)) &&
                SafeRead(static_cast<const char*>(equippedMgr) + 0x08, &count, sizeof(count)) &&
                entries != nullptr && count > 0 && count <= 64) {
                for (std::int32_t i = 0; i < count; ++i) {
                    RepairEquippedSetWhSlots(static_cast<char*>(entries) + static_cast<std::size_t>(i) * 0x60U,
                                             moduleBase, L"list");
                }
            }
        }
    }
    if (original != nullptr) {
        original(equippedMgr);
    }
}

void __fastcall SlotDetour_ApplyEquippedCharacterSkin(void* entity,
                                                      std::int32_t skinType,
                                                      const void* whDecl,
                                                      std::uint8_t arg4,
                                                      void* arg5) {
    auto original = reinterpret_cast<ApplyEquippedCharSkinFn>(g_trampolineApplyEquippedCharSkin);
    if (original == nullptr) {
        return;
    }
    if (whDecl != nullptr) {
        std::uintptr_t moduleBase = g_cachedModuleBase;
        if (moduleBase == 0) {
            moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        }
        if (moduleBase != 0) {
            const int customIdx = MatchTrackedCustomSkinWh(whDecl);
            if (!IsValidWarehouseItemDecl(whDecl, moduleBase, customIdx)) {
                std::uintptr_t vtbl = 0;
                std::uintptr_t giVal = 0;
                SafeRead(whDecl, &vtbl, sizeof(vtbl));
                SafeRead(static_cast<const char*>(whDecl) + 0x100, &giVal, sizeof(giVal));
                const void* replacement = (customIdx >= 0) ? ResolveFreshCustomSkinWhSeh(moduleBase, customIdx) : nullptr;
                if (g_whRepairLogCount.fetch_add(1U, std::memory_order_relaxed) < 8U) {
                    wchar_t asc[9]{};
                    FormatRawAscii8(static_cast<const char*>(whDecl) + 0x100, asc);
                    wchar_t line[256]{};
                    swprintf_s(line,
                               L"[purga-skins] apply-char-guard idx=%d type=%d old=0x%llX vt=0x%llX gi=0x%llX('%ls') -> new=0x%llX",
                               customIdx,
                               skinType,
                               static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(whDecl)),
                               static_cast<unsigned long long>(vtbl),
                               static_cast<unsigned long long>(giVal),
                               asc,
                               static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(replacement)));
                    LogLine(line);
                }
                if (replacement == nullptr) {
                    return;
                }
                original(entity, skinType, replacement, arg4, arg5);
                return;
            }
        }
    }
    original(entity, skinType, whDecl, arg4, arg5);
}

int MatchTrackedCustomSkinDecl(const void* decl) noexcept {
    if (decl == nullptr) {
        return -1;
    }
    std::lock_guard lock(g_customSkinsPreloadMutex);
    for (int i = 0; i < 2; ++i) {
        if (g_preloadedCustomSkinDecls[i] != nullptr && g_preloadedCustomSkinDecls[i] == decl) {
            return i;
        }
    }
    return -1;
}

bool IsValidCollectibleDecl(const void* decl,
                            std::uintptr_t moduleBase,
                            int matchedCustomIdx) noexcept {
    if (decl == nullptr) {
        return false;
    }
    const auto addr = reinterpret_cast<std::uintptr_t>(decl);
    if (!IsValidCanonicalHeapPtr(addr)) {
        return false;
    }
    std::uintptr_t vtbl = 0;
    void* obj = nullptr;
    if (!SafeRead(decl, &vtbl, sizeof(vtbl)) || !IsPtrInExeImage(vtbl, moduleBase)) {
        return false;
    }
    if (!SafeRead(static_cast<const char*>(decl) + 0x98, &obj, sizeof(obj))) {
        return false;
    }
    if (obj == nullptr) {
        return matchedCustomIdx < 0;
    }
    if (!IsValidCanonicalHeapPtr(reinterpret_cast<std::uintptr_t>(obj))) {
        return false;
    }
    std::uintptr_t objVtbl = 0;
    if (!SafeRead(obj, &objVtbl, sizeof(objVtbl)) || !IsPtrInExeImage(objVtbl, moduleBase)) {
        return false;
    }
    if (matchedCustomIdx >= 0 && matchedCustomIdx < 2) {
        std::int32_t cat = -1;
        void* wh = nullptr;
        if (!SafeRead(static_cast<const char*>(obj) + 0x40, &cat, sizeof(cat)) || cat != 7 ||
            !SafeRead(static_cast<const char*>(obj) + 0x128, &wh, sizeof(wh)) || wh == nullptr ||
            !IsValidWarehouseItemDecl(wh, moduleBase, -1)) {
            return false;
        }
    }
    return true;
}

void ResolveFreshCustomSkinCollCoreSeh(std::uintptr_t moduleBase,
                                       int skinIdx,
                                       void** outDecl,
                                       void** outWh,
                                       void** outGi) noexcept {
    *outDecl = nullptr;
    *outWh = nullptr;
    *outGi = nullptr;
    if (moduleBase == 0 || skinIdx < 0 || skinIdx >= 2) {
        return;
    }
    using HeapPushPopFn = void(__fastcall*)(void* heapMgr, std::int32_t heapIdx);
    using GetProdFn = std::int32_t(__fastcall*)();
    using SetProdFn = void(__fastcall*)(std::int32_t prod);
    using RmIsEnabledFn = std::uint8_t(__fastcall*)(void* rm);
    using RmToggleFn = void(__fastcall*)(void* rm);
    using GetListFn = void*(__fastcall*)();
    using FindDeclFn = void*(__fastcall*)(void* declList, const char* name, std::int32_t mode);
    using ReloadWrapperFn = void(__fastcall*)(void* decl, std::uint8_t readFromContainer);

    static constexpr const char* kWhNames[2] = {
        "character_skin/doomslayer/doomslayer_skin_hellwalker",
        "character_skin/doomslayer/doomslayer_skin_hellwalker_gold",
    };
    static constexpr const char* kCollNames[2] = {
        "3d_models/skins/slayer/slayer_skin_hellwalker",
        "3d_models/skins/slayer/slayer_skin_hellwalker_gold",
    };

    void* resultDecl = nullptr;
    void* resultWh = nullptr;
    void* resultGi = nullptr;
    void* heapMgr = nullptr;
    void** heapVtbl = nullptr;
    bool heapPushed = false;
    bool prodChanged = false;
    std::int32_t prevProd = 0;
    void* resMgr = nullptr;
    void** resVtbl = nullptr;
    bool enabledContainerFs = false;

    __try {
        heapMgr = *reinterpret_cast<void**>(moduleBase + kHeapManagerPtrRva);
        if (heapMgr != nullptr) {
            heapVtbl = *reinterpret_cast<void***>(heapMgr);
            if (heapVtbl != nullptr && heapVtbl[0x70 / sizeof(void*)] != nullptr) {
                reinterpret_cast<HeapPushPopFn>(heapVtbl[0x70 / sizeof(void*)])(heapMgr, 0);
                heapPushed = true;
            }
        }
        auto getProd = reinterpret_cast<GetProdFn>(moduleBase + kGetProductionRva);
        auto setProd = reinterpret_cast<SetProdFn>(moduleBase + kSetProductionRva);
        prevProd = getProd();
        if (prevProd != 2) {
            setProd(2);
            prodChanged = true;
        }
        resMgr = *reinterpret_cast<void**>(moduleBase + kResourceManagerPtrRva);
        if (resMgr != nullptr) {
            resVtbl = *reinterpret_cast<void***>(resMgr);
            if (resVtbl != nullptr &&
                resVtbl[0x60 / sizeof(void*)] != nullptr &&
                resVtbl[0x50 / sizeof(void*)] != nullptr &&
                reinterpret_cast<RmIsEnabledFn>(resVtbl[0x60 / sizeof(void*)])(resMgr) == 0U) {
                reinterpret_cast<RmToggleFn>(resVtbl[0x50 / sizeof(void*)])(resMgr);
                enabledContainerFs = true;
            }
        }
        auto findDecl = reinterpret_cast<FindDeclFn>(moduleBase + kFindDeclRva);
        auto reloadDecl = reinterpret_cast<ReloadWrapperFn>(moduleBase + kDeclReloadFromFileWrapperRva);
        void* whList = reinterpret_cast<GetListFn>(moduleBase + kGetDeclWarehouseItemListRva)();
        void* collList = reinterpret_cast<GetListFn>(moduleBase + kGetDeclCollectiblesListRva)();
        void* wh = (whList != nullptr) ? findDecl(whList, kWhNames[skinIdx], 0) : nullptr;
        if (wh != nullptr) {
            std::uintptr_t whVtbl = 0;
            void* gi = nullptr;
            if (SafeRead(wh, &whVtbl, sizeof(whVtbl)) &&
                whVtbl == moduleBase + kDeclWarehouseItemVtableRva) {
                if (!SafeRead(static_cast<const char*>(wh) + 0x100, &gi, sizeof(gi)) ||
                    gi == nullptr || !IsValidGameItemPtr(gi, moduleBase)) {
                    reloadDecl(wh, 1U);
                }
            }
        }
        void* decl = (collList != nullptr) ? findDecl(collList, kCollNames[skinIdx], 0) : nullptr;
        if (decl != nullptr) {
            void* obj = nullptr;
            SafeRead(static_cast<const char*>(decl) + 0x98, &obj, sizeof(obj));
            if (obj == nullptr) {
                reloadDecl(decl, 1U);
                SafeRead(static_cast<const char*>(decl) + 0x98, &obj, sizeof(obj));
            }
            if (obj != nullptr && IsValidCanonicalHeapPtr(reinterpret_cast<std::uintptr_t>(obj))) {
                std::uintptr_t objVtbl = 0;
                std::int32_t cat = -1;
                void* objWh = nullptr;
                void* gi = nullptr;
                std::uintptr_t whVtbl = 0;
                if (SafeRead(obj, &objVtbl, sizeof(objVtbl)) && IsPtrInExeImage(objVtbl, moduleBase) &&
                    SafeRead(static_cast<const char*>(obj) + 0x40, &cat, sizeof(cat)) && cat == 7 &&
                    SafeRead(static_cast<const char*>(obj) + 0x128, &objWh, sizeof(objWh)) && objWh != nullptr &&
                    SafeRead(objWh, &whVtbl, sizeof(whVtbl)) &&
                    whVtbl == moduleBase + kDeclWarehouseItemVtableRva &&
                    SafeRead(static_cast<const char*>(objWh) + 0x100, &gi, sizeof(gi)) &&
                    gi != nullptr && IsValidGameItemPtr(gi, moduleBase)) {
                    resultDecl = decl;
                    resultWh = objWh;
                    resultGi = gi;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        resultDecl = nullptr;
        resultWh = nullptr;
        resultGi = nullptr;
    }
    __try {
        if (enabledContainerFs && resMgr != nullptr && resVtbl != nullptr &&
            resVtbl[0x58 / sizeof(void*)] != nullptr) {
            reinterpret_cast<RmToggleFn>(resVtbl[0x58 / sizeof(void*)])(resMgr);
        }
        if (prodChanged) {
            reinterpret_cast<SetProdFn>(moduleBase + kSetProductionRva)(prevProd);
        }
        if (heapPushed && heapMgr != nullptr && heapVtbl != nullptr &&
            heapVtbl[0x78 / sizeof(void*)] != nullptr) {
            reinterpret_cast<HeapPushPopFn>(heapVtbl[0x78 / sizeof(void*)])(heapMgr, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    *outDecl = resultDecl;
    *outWh = resultWh;
    *outGi = resultGi;
}

void* ResolveFreshCustomSkinCollSeh(std::uintptr_t moduleBase, int skinIdx) noexcept {
    void* resultDecl = nullptr;
    void* resultWh = nullptr;
    void* resultGi = nullptr;
    ResolveFreshCustomSkinCollCoreSeh(moduleBase, skinIdx, &resultDecl, &resultWh, &resultGi);
    if (resultDecl != nullptr && resultWh != nullptr && resultGi != nullptr) {
        PinAllHellwalkerResourcesPermanentSeh(moduleBase, nullptr, nullptr);
        std::lock_guard lock(g_customSkinsPreloadMutex);
        g_preloadedCustomSkinDecls[skinIdx] = resultDecl;
        g_preloadedCustomSkinWh[skinIdx] = resultWh;
        g_preloadedCustomSkinGi[skinIdx] = resultGi;
    }
    return resultDecl;
}

bool WriteI32Seh(std::int32_t* slot, std::int32_t value) noexcept {
    __try {
        *slot = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void RepairCollectibleMgrSlots(void* collMgr, std::uintptr_t moduleBase) noexcept {
    if (collMgr == nullptr || moduleBase == 0) {
        return;
    }
    void** entries = nullptr;
    std::int32_t count = 0;
    if (!SafeRead(collMgr, &entries, sizeof(entries)) ||
        !SafeRead(static_cast<const char*>(collMgr) + 0x08, &count, sizeof(count)) ||
        entries == nullptr || count <= 0 || count > 512) {
        return;
    }
    for (std::int32_t i = 0; i < count; ) {
        void* decl = nullptr;
        if (!SafeRead(&entries[i], &decl, sizeof(decl)) || decl == nullptr) {
            ++i;
            continue;
        }
        const int matchedIdx = MatchTrackedCustomSkinDecl(decl);
        if (IsValidCollectibleDecl(decl, moduleBase, matchedIdx)) {
            ++i;
            continue;
        }
        void* replacement = (matchedIdx >= 0) ? ResolveFreshCustomSkinCollSeh(moduleBase, matchedIdx) : nullptr;
        if (replacement != nullptr) {
            WritePtrSeh(&entries[i], replacement);
            if (g_collRepairLogCount.fetch_add(1U, std::memory_order_relaxed) < 12U) {
                wchar_t line[256]{};
                swprintf_s(line,
                           L"[purga-skins] coll-repair slot=%d idx=%d old=0x%llX -> new=0x%llX",
                           i,
                           matchedIdx,
                           static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(decl)),
                           static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(replacement)));
                LogLine(line);
            }
            ++i;
        } else {
            // Shift left to avoid leaving a freed/corrupted pointer for 0x1419250F7 to dereference.
            for (std::int32_t j = i; j + 1 < count; ++j) {
                void* next = nullptr;
                SafeRead(&entries[j + 1], &next, sizeof(next));
                WritePtrSeh(&entries[j], next);
            }
            WritePtrSeh(&entries[count - 1], nullptr);
            --count;
            WriteI32Seh(reinterpret_cast<std::int32_t*>(static_cast<char*>(collMgr) + 0x08), count);
            if (g_collRepairLogCount.fetch_add(1U, std::memory_order_relaxed) < 12U) {
                wchar_t line[256]{};
                swprintf_s(line,
                           L"[purga-skins] coll-drop slot=%d idx=%d dead=0x%llX newCount=%d",
                           i,
                           matchedIdx,
                           static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(decl)),
                           count);
                LogLine(line);
            }
        }
    }
}

void* __fastcall SlotDetour_WhDtor(void* wh, std::uint32_t flags) {
    auto original = reinterpret_cast<WhDtorFn>(g_trampolineWhDtor);
    if (wh != nullptr) {
        const int matchedIdx = MatchTrackedCustomSkinWh(wh);
        std::wstring declName;
        bool isHellwalker = (matchedIdx >= 0);
        if (!isHellwalker && g_whDtorLogCount.load(std::memory_order_relaxed) < 16U) {
            declName = TryReadDeclName(wh);
            if (declName.find(L"hellwalker") != std::wstring::npos) {
                isHellwalker = true;
            }
        }
        if (isHellwalker && g_whDtorLogCount.fetch_add(1U, std::memory_order_relaxed) < 16U) {
            if (declName.empty()) {
                declName = TryReadDeclName(wh);
            }
            std::uintptr_t moduleBase = g_cachedModuleBase;
            if (moduleBase == 0) {
                moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
            }
            const auto retAddr = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
            const auto callerRva = (moduleBase != 0 && retAddr >= moduleBase) ? (retAddr - moduleBase) : retAddr;
            wchar_t line[288]{};
            swprintf_s(line,
                       L"[purga-skins] wh-dtor idx=%d wh=0x%llX callerRva=0x%llX flags=%u name='%ls'",
                       matchedIdx,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(wh)),
                       static_cast<unsigned long long>(callerRva),
                       flags,
                       declName.empty() ? L"<none>" : declName.c_str());
            LogLine(line);
        }
    }
    return original != nullptr ? original(wh, flags) : nullptr;
}

void __fastcall SlotDetour_CollScan(void* collMgr, const void* whDecl) {
    auto original = reinterpret_cast<CollScanFn>(g_trampolineCollScan);
    if (original == nullptr || whDecl == nullptr) {
        return;
    }
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    if (moduleBase != 0) {
        RepairCollectibleMgrSlots(collMgr, moduleBase);
        const int matchedWh = MatchTrackedCustomSkinWh(whDecl);
        if (!IsValidWarehouseItemDecl(whDecl, moduleBase, matchedWh)) {
            const void* replacement = (matchedWh >= 0) ? ResolveFreshCustomSkinWhSeh(moduleBase, matchedWh) : nullptr;
            if (g_collRepairLogCount.fetch_add(1U, std::memory_order_relaxed) < 12U) {
                wchar_t line[256]{};
                swprintf_s(line,
                           L"[purga-skins] coll-scan-wh-guard idx=%d old=0x%llX -> new=0x%llX",
                           matchedWh,
                           static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(whDecl)),
                           static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(replacement)));
                LogLine(line);
            }
            if (replacement == nullptr) {
                return;
            }
            original(collMgr, replacement);
            return;
        }
    }
    original(collMgr, whDecl);
}

struct CosmeticFxTelemetryState {
    static constexpr std::size_t kMaxGlobalLines = 16U;
    static constexpr std::size_t kMaxDistinct = 6U;
    std::mutex mutex;
    std::size_t totalLines = 0U;
    void* applyEntities[kMaxDistinct]{};
    std::size_t applyCount = 0U;
    void* setupEntities[kMaxDistinct]{};
    std::size_t setupCount = 0U;
    void* startParticleRms[kMaxDistinct]{};
    std::size_t startParticleCount = 0U;
    void* startLightRms[kMaxDistinct]{};
    std::size_t startLightCount = 0U;
    void* updateParticleRms[kMaxDistinct]{};
    std::size_t updateParticleCount = 0U;
};

CosmeticFxTelemetryState g_cosmeticFxDiag;
std::atomic<std::size_t> g_cosmeticFxDiagLines{0U};
std::atomic<std::int32_t> g_lastFxOrigTimeGroup{-1};
std::atomic<std::int32_t> g_lastFxRetTimeGroup{-1};
std::atomic<std::uint8_t> g_lastFxGtPaused{0U};

bool ClaimCosmeticFxDiagSlot(void** table, std::size_t* count, void* key) noexcept {
    if (key == nullptr ||
        g_cosmeticFxDiagLines.load(std::memory_order_relaxed) >= CosmeticFxTelemetryState::kMaxGlobalLines) {
        return false;
    }
    std::lock_guard lock(g_cosmeticFxDiag.mutex);
    if (g_cosmeticFxDiag.totalLines >= CosmeticFxTelemetryState::kMaxGlobalLines) {
        return false;
    }
    for (std::size_t i = 0; i < *count; ++i) {
        if (table[i] == key) {
            return false;
        }
    }
    if (*count >= CosmeticFxTelemetryState::kMaxDistinct) {
        return false;
    }
    table[(*count)++] = key;
    ++g_cosmeticFxDiag.totalLines;
    g_cosmeticFxDiagLines.store(g_cosmeticFxDiag.totalLines, std::memory_order_relaxed);
    return true;
}

std::wstring ShortenFxNameForLog(const std::wstring& fullName) {
    if (fullName.empty()) {
        return L"<null>";
    }
    const std::size_t slash = fullName.find_last_of(L"/\\");
    std::wstring shortName = (slash != std::wstring::npos && slash + 1U < fullName.size())
        ? fullName.substr(slash + 1U)
        : fullName;
    if (shortName.size() > 36U) {
        shortName.resize(36U);
    }
    return shortName;
}

void* ResolveEntityMapInstance(const void* entity) noexcept {
    if (entity != nullptr) {
        const void* holder = nullptr;
        void* mapInst = nullptr;
        if (SafeRead(static_cast<const char*>(entity) + 0xA8, &holder, sizeof(holder)) &&
            holder != nullptr &&
            SafeRead(holder, &mapInst, sizeof(mapInst)) &&
            mapInst != nullptr) {
            return mapInst;
        }
    }
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    if (moduleBase == 0) {
        return nullptr;
    }
    void* mapInst = nullptr;
    if (SafeRead(reinterpret_cast<const void*>(moduleBase + kMapInstancePtrRva),
                 &mapInst, sizeof(mapInst))) {
        return mapInst;
    }
    return nullptr;
}

std::uint8_t ReadMapPhotoModeByte(const void* mapInstance) noexcept {
    if (mapInstance == nullptr) {
        return 0xFFU;
    }
    std::uint8_t val = 0xFFU;
    SafeRead(static_cast<const char*>(mapInstance) + kMapPhotoModeOffset, &val, sizeof(val));
    return val;
}

std::uint8_t __fastcall SlotDetour_IsInPhotoMode(const void* mapInstance) {
    const std::uintptr_t retAddr = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    const std::uintptr_t callerRva = (moduleBase != 0 && retAddr >= moduleBase)
        ? (retAddr - moduleBase)
        : 0U;
    // Unblock ONLY the 3 old idFXManager callers while paused/stopped; all other 18
    // engine callers of IsInPhotoMode (0x00E0C0E0) observe real photoModeActive.
    if (callerRva == kPhotoModeCallerUpdateFxRva ||
        callerRva == kPhotoModeCallerStartFxRva ||
        callerRva == kPhotoModeCallerStopFxRva) {
        return 1U;
    }
    auto original = reinterpret_cast<IsInPhotoModeFn>(g_trampolineIsInPhotoMode);
    return (original != nullptr) ? original(mapInstance) : 0U;
}

bool CallStartCosmeticSkinFxSeh(std::uintptr_t moduleBase, void* entity) noexcept {
    if (moduleBase == 0 || entity == nullptr) {
        return false;
    }
    __try {
        auto startFx = reinterpret_cast<StartCosmeticSkinFxFn>(moduleBase + kStartCosmeticSkinFxRva);
        startFx(entity, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void TrackShellCosmeticHandle(void* entity, std::uint64_t handle, const void* fxDecl) noexcept;
void UntrackShellCosmeticHandle(std::uint64_t handle) noexcept;

// Exact native teardown sequence from SetCosmeticSkinFX (0x1413748D4..0x141374927)
// with immediate=1 (+0x20) and stopAll=1 (+0x21) so StopCosmeticSkinFX (0x14137AEB0)
// cannot leave a stale handle in [fxComp + 0xE68] that idAnimatedEntity::Show (0x141379E90)
// would later resurrect onto a vanilla or DLC skin.
bool StopAndFreeCosmeticSkinFxSeh(std::uintptr_t moduleBase,
                                  void* entity,
                                  std::int64_t* outFreedHandle) noexcept {
    if (outFreedHandle != nullptr) {
        *outFreedHandle = -1LL;
    }
    if (moduleBase == 0 || entity == nullptr) {
        return false;
    }
    void* fxComp = nullptr;
    std::int64_t handle = -1LL;
    void* mapHolder = nullptr;
    void* mapInst = nullptr;
    if (!SafeRead(static_cast<const char*>(entity) + 0x570, &fxComp, sizeof(fxComp)) ||
        fxComp == nullptr ||
        !SafeRead(static_cast<const char*>(fxComp) + 0xE68, &handle, sizeof(handle)) ||
        handle == -1LL || handle == 0LL ||
        !SafeRead(static_cast<const char*>(entity) + 0xA8, &mapHolder, sizeof(mapHolder)) ||
        mapHolder == nullptr ||
        !SafeRead(mapHolder, &mapInst, sizeof(mapInst)) ||
        mapInst == nullptr) {
        return false;
    }
    __try {
        using GetFxMgrFn = void*(__fastcall*)(void*);
        using StopParmsCtorFn = void*(__fastcall*)(void*);
        using StopFxFn = void(__fastcall*)(void*, const void*);
        using FreeFxFn = void(__fastcall*)(void*, std::uint64_t);
        void* fxMgr = reinterpret_cast<GetFxMgrFn>(moduleBase + kMapGetFxManagerRva)(mapInst);
        if (fxMgr == nullptr) {
            return false;
        }
        alignas(8) std::uint8_t stopParms[0x28]{};
        reinterpret_cast<StopParmsCtorFn>(moduleBase + kFxStopParmsCtorRva)(stopParms);
        *reinterpret_cast<std::uint64_t*>(stopParms + 0x00) = static_cast<std::uint64_t>(handle);
        stopParms[0x20] = 1U; // immediate: skip fadeout and remove particle immediately
        stopParms[0x21] = 1U; // stopAll: stop all events on this handle unconditionally
        reinterpret_cast<StopFxFn>(moduleBase + kFxManagerStopFxRva)(fxMgr, stopParms);
        reinterpret_cast<FreeFxFn>(moduleBase + kFxManagerFreeFxRva)(
            fxMgr, static_cast<std::uint64_t>(handle));
        *reinterpret_cast<std::int64_t*>(static_cast<char*>(fxComp) + 0xE68) = -1LL;
        if (outFreedHandle != nullptr) {
            *outFreedHandle = handle;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ContainsAsciiCaseInsensitive(const char* haystack, const char* needle) noexcept {
    if (haystack == nullptr || needle == nullptr || *needle == '\0') {
        return false;
    }
    const std::size_t nLen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        std::size_t i = 0;
        while (i < nLen && p[i] != '\0') {
            const unsigned char a = static_cast<unsigned char>(p[i]);
            const unsigned char b = static_cast<unsigned char>(needle[i]);
            const char la = (a >= 'A' && a <= 'Z') ? static_cast<char>(a + ('a' - 'A')) : static_cast<char>(a);
            const char lb = (b >= 'A' && b <= 'Z') ? static_cast<char>(b + ('a' - 'A')) : static_cast<char>(b);
            if (la != lb) {
                break;
            }
            ++i;
        }
        if (i == nLen) {
            return true;
        }
    }
    return false;
}

// In game/shell/shell, MenuPodium_ApplySkins (0x14135C166) applies the equipped Campaign
// skin (skinType=0) to hidden DLC Revelations podium entities (notably global_shield_reforged1
// stowed behind the DLC Slayer's back at Y=+3755.05) whenever the current menuMode != 6..8.
// Restrict Hellwalker Campaign-only FX in the shell strictly to Campaign podium & preview
// entities, never Horde (Modo Masacre) or DLC Revelations podiums.
bool IsNonCampaignShellPodiumEntity(void* entity,
                                    std::uintptr_t callerRva,
                                    char* outNameBuf,
                                    std::size_t outNameBufSize) noexcept {
    char localName[128]{};
    char* const buf = (outNameBuf != nullptr && outNameBufSize > 0U) ? outNameBuf : localName;
    const std::size_t bufSz = (outNameBuf != nullptr && outNameBufSize > 0U) ? outNameBufSize : sizeof(localName);
    buf[0] = '\0';
    if (entity == nullptr) {
        return false;
    }
    CallEntityGetNameSeh(entity, buf, bufSz);
    if (g_lastLoggedShell.load(std::memory_order_relaxed) != 1 &&
        !IsShellMapName(ReadCurrentMapName())) {
        return false;
    }
    if (callerRva == 0x135C16CU || callerRva == 0x135C068U) {
        std::uint8_t hordePodiumFlag = 0U;
        if (SafeRead(static_cast<const char*>(entity) + 0xA27, &hordePodiumFlag, sizeof(hordePodiumFlag)) &&
            hordePodiumFlag == 1U) {
            return true;
        }
    }
    if (buf[0] != '\0') {
        if (ContainsAsciiCaseInsensitive(buf, "reforged") ||
            ContainsAsciiCaseInsensitive(buf, "horde") ||
            ContainsAsciiCaseInsensitive(buf, "praetor19") ||
            ContainsAsciiCaseInsensitive(buf, "barbarian19") ||
            ContainsAsciiCaseInsensitive(buf, "_dlc") ||
            ContainsAsciiCaseInsensitive(buf, "dlc_")) {
            return true;
        }
    }
    return false;
}

void __fastcall SlotDetour_ApplyCosmeticSkinData(void* entity,
                                                 const void* skinData,
                                                 const void* gameItem,
                                                 std::uint8_t skipFX) {
    auto original = reinterpret_cast<ApplyCosmeticSkinDataFn>(g_trampolineApplyCosmeticSkin);
    const std::uint8_t origSkipFx = skipFX;
    const std::uintptr_t retAddr = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    const std::uintptr_t callerRva = (moduleBase != 0 && retAddr >= moduleBase)
        ? (retAddr - moduleBase)
        : 0U;
    const bool isShield = (gameItem != nullptr &&
        skinData == static_cast<const void*>(static_cast<const char*>(gameItem) + 0xC00));

    void* cosmeticSkinFx = nullptr;
    std::wstring fxFullName;
    if (skinData != nullptr &&
        SafeRead(static_cast<const char*>(skinData) + 0x60, &cosmeticSkinFx, sizeof(cosmeticSkinFx)) &&
        cosmeticSkinFx != nullptr) {
        const int sanitized = SanitizeFxDeclParticleRtStages(cosmeticSkinFx);
        if (sanitized > 0) {
            static std::atomic<unsigned> s_loggedSanitize{0U};
            if (s_loggedSanitize.fetch_add(1U, std::memory_order_relaxed) < 8U) {
                wchar_t line[192]{};
                swprintf_s(line,
                           L"[purga-skins] sanitized %d poisoned rtStages in ApplyCosmeticSkinData fx=0x%llX",
                           sanitized,
                           static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(cosmeticSkinFx)));
                LogLine(line);
            }
        }
        fxFullName = TryReadDeclName(cosmeticSkinFx);
    }

    char entNameBuf[128]{};
    const bool nonCampaignShellPodium =
        IsNonCampaignShellPodiumEntity(entity, callerRva, entNameBuf, sizeof(entNameBuf));
    const bool isHellwalkerFx =
        (cosmeticSkinFx != nullptr && fxFullName.find(L"hellwalker") != std::wstring::npos);

    std::int64_t prevHandle = -1LL;
    if (entity != nullptr) {
        void* fxCompPre = nullptr;
        if (SafeRead(static_cast<const char*>(entity) + 0x570, &fxCompPre, sizeof(fxCompPre)) &&
            fxCompPre != nullptr) {
            SafeRead(static_cast<const char*>(fxCompPre) + 0xE68, &prevHandle, sizeof(prevHandle));
        }
    }

    if (isHellwalkerFx && nonCampaignShellPodium) {
        // Never allow Campaign-only Hellwalker FX to attach to DLC Revelations or Modo Masacre
        // shell podium entities (e.g. global_shield_reforged1 stowed behind the DLC Slayer).
        skipFX = 1U;
        original(entity, skinData, gameItem, skipFX);
        std::int64_t freedHandle = -1LL;
        if (StopAndFreeCosmeticSkinFxSeh(moduleBase, entity, &freedHandle)) {
            UntrackShellCosmeticHandle(static_cast<std::uint64_t>(freedHandle));
        }
        static std::atomic<unsigned> s_blockedPodiumLogs{0U};
        if (s_blockedPodiumLogs.fetch_add(1U, std::memory_order_relaxed) < 16U) {
            wchar_t line[288]{};
            swprintf_s(line,
                       L"[purga-skins] blocked non-campaign podium FX ent=0x%llX name='%S' slot=%ls freedH=0x%llX caller=0x%llX",
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(entity)),
                       entNameBuf[0] != '\0' ? entNameBuf : "<unnamed>",
                       isShield ? L"shield" : L"slayer",
                       static_cast<unsigned long long>(freedHandle),
                       static_cast<unsigned long long>(callerRva));
            LogLine(line);
        }
        return;
    }

    // MenuPodium_ApplySkins (0x14135C062 for Slayer +0x4D0, 0x14135C166 for Shield +0xC00)
    // passes skipFX = 1. Clear skipFX ONLY for MenuPodium_ApplySkins callers — NEVER for
    // idPlayer thirdPersonSkinData (caller 0x1B04F1A), which intentionally passes
    // skipFX = IsFirstPerson() == 1 so 3P body flames never spawn inside the 1P visor.
    const bool isMenuPodiumCaller = (callerRva == 0x135C16CU || callerRva == 0x135C068U);
    const bool inShell =
        (g_lastLoggedShell.load(std::memory_order_relaxed) == 1) ||
        IsShellMapName(ReadCurrentMapName());
    bool wantFullTeardown = false;
    if (skipFX != 0U && isHellwalkerFx && isMenuPodiumCaller) {
        skipFX = 0U;
        static std::atomic<unsigned> s_loggedEnableCount{0U};
        if (s_loggedEnableCount.fetch_add(1U, std::memory_order_relaxed) < 8U) {
            wchar_t line[288]{};
            swprintf_s(line,
                       L"[purga-skins] enabled %ls cosmeticSkinFX on entity=0x%llX name='%S' fx=0x%llX('%ls')",
                       isShield ? L"shield" : L"slayer",
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(entity)),
                       entNameBuf[0] != '\0' ? entNameBuf : "<unnamed>",
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(cosmeticSkinFx)),
                       fxFullName.empty() ? L"<null>" : fxFullName.c_str());
            LogLine(line);
        }
    } else if (cosmeticSkinFx == nullptr && entity != nullptr && prevHandle != -1LL) {
        // Swapping off a Hellwalker skin onto a vanilla/non-FX skin: native StopCosmeticSkinFX
        // (0x0137AEB0) neither frees the handle nor clears [fxComp + 0xE68] = -1, causing later
        // idAnimatedEntity::Show() calls to resurrect Hellwalker flames. Skip native partial
        // stop and run the complete StopFX(immediate, stopAll) + FreeFX + clear -1 teardown below.
        UntrackShellCosmeticHandle(static_cast<std::uint64_t>(prevHandle));
        skipFX = 1U;
        wantFullTeardown = true;
    }

    original(entity, skinData, gameItem, skipFX);

    if (wantFullTeardown) {
        std::int64_t freedHandle = -1LL;
        const bool freed = StopAndFreeCosmeticSkinFxSeh(moduleBase, entity, &freedHandle);
        static std::atomic<unsigned> s_loggedFxStopCount{0U};
        if (s_loggedFxStopCount.fetch_add(1U, std::memory_order_relaxed) < 24U) {
            wchar_t line[288]{};
            swprintf_s(line,
                       L"[purga-skins] freed %ls cosmeticSkinFX ent=0x%llX name='%S' h=0x%llX ok=%d caller=0x%llX",
                       isShield ? L"shield" : L"slayer",
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(entity)),
                       entNameBuf[0] != '\0' ? entNameBuf : "<unnamed>",
                       static_cast<unsigned long long>(freed ? freedHandle : prevHandle),
                       freed ? 1 : 0,
                       static_cast<unsigned long long>(callerRva));
            LogLine(line);
        }
        return;
    }

    if (entity != nullptr && cosmeticSkinFx != nullptr) {
        std::uint8_t flags138 = 0U;
        const bool hidden =
            SafeRead(static_cast<const char*>(entity) + 0x138, &flags138, sizeof(flags138)) &&
            ((flags138 & 1U) != 0U);
        void* fxComp = nullptr;
        std::int64_t fxHandle = -1LL;
        if (SafeRead(static_cast<const char*>(entity) + 0x570, &fxComp, sizeof(fxComp)) &&
            fxComp != nullptr) {
            SafeRead(static_cast<const char*>(fxComp) + 0xE68, &fxHandle, sizeof(fxHandle));
        }
        bool forcedStart = false;
        if (inShell && skipFX == 0U && hidden && moduleBase != 0 && fxHandle != -1LL) {
            // In shell menus, native ApplyCosmeticSkinData (0x14136C9F7) skips StartCosmeticSkinFX
            // when (entity+0x138)&1 != 0 even though SetCosmeticSkinFX set up the handle.
            // Never force-start hidden in-game entities (e.g. 1P body 0x1B04EA9 or cutscenes).
            forcedStart = CallStartCosmeticSkinFxSeh(moduleBase, entity);
        }
        if (fxHandle != -1LL) {
            TrackShellCosmeticHandle(entity, static_cast<std::uint64_t>(fxHandle), cosmeticSkinFx);
        }
        const bool isPreviewCaller = (callerRva == 0x15F3F33U) ||
            (entNameBuf[0] == '\0' && callerRva == 0x15F4968U);
        static std::atomic<unsigned> s_podiumApplyLogs{0U};
        static std::atomic<unsigned> s_previewApplyLogs{0U};
        const bool shouldLog = isPreviewCaller
            ? (s_previewApplyLogs.fetch_add(1U, std::memory_order_relaxed) < 8U)
            : (s_podiumApplyLogs.fetch_add(1U, std::memory_order_relaxed) < 32U);
        if (shouldLog) {
            const std::wstring shortFx = ShortenFxNameForLog(fxFullName);
            wchar_t line[320]{};
            swprintf_s(line,
                       L"[purga-skins] skin-apply ent=0x%llX name='%S' slot=%ls skip=%u->%u hid=%d h=0x%llX fx='%ls' forced=%d caller=0x%llX",
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(entity)),
                       entNameBuf[0] != '\0' ? entNameBuf : "<unnamed>",
                       isShield ? L"shield" : L"slayer",
                       static_cast<unsigned>(origSkipFx),
                       static_cast<unsigned>(skipFX),
                       hidden ? 1 : 0,
                       static_cast<unsigned long long>(fxHandle),
                       shortFx.c_str(),
                       forcedStart ? 1 : 0,
                       static_cast<unsigned long long>(callerRva));
            LogLine(line);
        }
    }
}

struct OldFxCvarSetResult {
    bool verifiedName = false;
    bool setStringOk = false;
    bool directFallbackUsed = false;
    bool exceptionCaught = false;
    std::int32_t intValueAfter = -1;
};

void SetEnableOldFxManagerCvarSeh(std::uintptr_t moduleBase,
                                  bool enable,
                                  OldFxCvarSetResult* out) noexcept {
    if (moduleBase == 0 || out == nullptr) {
        return;
    }
    const std::int32_t targetInt = enable ? 1 : 0;
    const float targetFloat = enable ? 1.0F : 0.0F;
    auto* cvarAddr = reinterpret_cast<void*>(moduleBase + kCvarEnableOldFxManagerRva);

    void* cvarData = nullptr;
    if (!SafeRead(cvarAddr, &cvarData, sizeof(cvarData)) || cvarData == nullptr) {
        return;
    }

    const char* namePtr = nullptr;
    char nameBuf[32]{};
    if (SafeRead(static_cast<const char*>(cvarData) + 0x28, &namePtr, sizeof(namePtr)) &&
        namePtr != nullptr &&
        SafeRead(namePtr, nameBuf, sizeof(nameBuf) - 1U)) {
        nameBuf[sizeof(nameBuf) - 1U] = '\0';
        out->verifiedName = (std::strcmp(nameBuf, "g_enableOldFxManager") == 0);
    }
    if (!out->verifiedName) {
        return;
    }

    __try {
        auto setString = reinterpret_cast<CVarSetStringFn>(moduleBase + kCVarSetStringRva);
        setString(cvarAddr, enable ? "1" : "0", 1U);
        out->setStringOk = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out->exceptionCaught = true;
    }

    void* dataAfter = nullptr;
    std::int32_t curInt = -1;
    if (SafeRead(cvarAddr, &dataAfter, sizeof(dataAfter)) && dataAfter != nullptr) {
        SafeRead(static_cast<const char*>(dataAfter) + 0x08, &curInt, sizeof(curInt));
    }
    if (curInt != targetInt && dataAfter != nullptr) {
        __try {
            *reinterpret_cast<std::int32_t*>(static_cast<char*>(dataAfter) + 0x08) = targetInt;
            *reinterpret_cast<float*>(static_cast<char*>(dataAfter) + 0x0C) = targetFloat;
            out->directFallbackUsed = true;
            curInt = *reinterpret_cast<std::int32_t*>(static_cast<char*>(dataAfter) + 0x08);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            out->exceptionCaught = true;
        }
    }
    out->intValueAfter = curInt;
}

std::uint64_t* __fastcall SlotDetour_FxAllocHandle(void* fxMgr, std::uint64_t* outHandle) {
    const std::uintptr_t retAddr = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    const std::uintptr_t callerRva = (moduleBase != 0 && retAddr >= moduleBase)
        ? (retAddr - moduleBase)
        : 0U;

    std::uint32_t allowedBit = 0U;
    const wchar_t* callerTag = nullptr;
    if (callerRva == kCosmeticAllocCallerSetSkinFxRva) {
        allowedBit = 1U;
        callerTag = L"SetCosmeticSkinFX";
    } else if (callerRva == kCosmeticAllocCallerHandsInitRva) {
        allowedBit = 2U;
        callerTag = L"Hands::InitCosmeticFX";
    } else if (callerRva == kCosmeticAllocCallerFxCompInitRva) {
        allowedBit = 4U;
        callerTag = L"FxComp::CosmeticInit";
    }

    if (allowedBit == 0U) {
        if (outHandle != nullptr) {
            *outHandle = 0xFFFFFFFFFFFFFFFFULL;
        }
        return outHandle;
    }

    auto original = reinterpret_cast<FxAllocHandleFn>(g_trampolineFxAllocHandle);
    if (original == nullptr) {
        if (outHandle != nullptr) {
            *outHandle = 0xFFFFFFFFFFFFFFFFULL;
        }
        return outHandle;
    }

    std::uint64_t* result = original(fxMgr, outHandle);
    std::uint64_t handleVal = 0xFFFFFFFFFFFFFFFFULL;
    if (result != nullptr) {
        SafeRead(result, &handleVal, sizeof(handleVal));
    }

    static std::atomic<std::uint32_t> s_loggedGrantedMask{0U};
    static std::atomic<std::uint32_t> s_loggedFailedMask{0U};
    if (handleVal != 0xFFFFFFFFFFFFFFFFULL) {
        if ((s_loggedGrantedMask.fetch_or(allowedBit, std::memory_order_relaxed) & allowedBit) == 0U) {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga-skins] AllocHandle granted for cosmetic callerRva=0x%llX (%ls) handle=0x%llX",
                       static_cast<unsigned long long>(callerRva),
                       callerTag,
                       static_cast<unsigned long long>(handleVal));
            LogLine(line);
        }
    } else if ((s_loggedFailedMask.fetch_or(allowedBit, std::memory_order_relaxed) & allowedBit) == 0U) {
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[purga-skins] AllocHandle returned -1 for cosmetic callerRva=0x%llX (%ls)",
                   static_cast<unsigned long long>(callerRva),
                   callerTag);
        LogLine(line);
    }
    return result;
}

thread_local void* tl_cosmeticFxEntity = nullptr;

struct CosmeticFxEntityScope {
    void* prev;
    explicit CosmeticFxEntityScope(void* entity) noexcept : prev(tl_cosmeticFxEntity) {
        tl_cosmeticFxEntity = entity;
    }
    ~CosmeticFxEntityScope() noexcept {
        tl_cosmeticFxEntity = prev;
    }
};

bool BindCosmeticFxCallbackSeh(std::uintptr_t moduleBase,
                               void* managedEntityPtr,
                               void* entity,
                               void* setupParms,
                               void* fxCallback) noexcept {
    if (moduleBase == 0 || managedEntityPtr == nullptr || entity == nullptr ||
        setupParms == nullptr || fxCallback == nullptr) {
        return false;
    }
    __try {
        auto assignEntityPtr = reinterpret_cast<AssignEntityPtrFn>(moduleBase + kAssignEntityPtrRva);
        assignEntityPtr(managedEntityPtr, entity);
        *reinterpret_cast<void**>(static_cast<char*>(setupParms) + 0x08) = fxCallback;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct FxActionGroupInfo {
    void* parentRm = nullptr;
    std::uint8_t actionGroupHidden = 0xFFU;
    float origin[3]{0.0F, 0.0F, 0.0F};
};

bool ResolveFxActionGroupInfo(const void* action, FxActionGroupInfo* out) noexcept {
    if (action == nullptr || out == nullptr) {
        return false;
    }
    *out = FxActionGroupInfo{};
    SafeRead(static_cast<const char*>(action) + 0x98, out->origin, sizeof(out->origin));

    const char* fxMgrImpl = nullptr;
    std::uint64_t groupHandle = 0xFFFFFFFFFFFFFFFFULL;
    if (!SafeRead(static_cast<const char*>(action) + 0x180, &fxMgrImpl, sizeof(fxMgrImpl)) ||
        fxMgrImpl == nullptr ||
        !SafeRead(static_cast<const char*>(action) + 0x178, &groupHandle, sizeof(groupHandle)) ||
        groupHandle == 0ULL ||
        groupHandle == 0xFFFFFFFFFFFFFFFFULL) {
        return false;
    }
    const std::uint64_t dec = groupHandle - 1ULL;
    const std::uint16_t idx = static_cast<std::uint16_t>(dec & 0xFFFFULL);
    const std::uint64_t expectedGen = dec & 0xFFFFFFFFFFFF0000ULL;
    std::uint64_t actualGen = 0ULL;
    if (!SafeRead(fxMgrImpl + 0x16C240U + static_cast<std::size_t>(idx) * 8U,
                  &actualGen, sizeof(actualGen)) ||
        actualGen != expectedGen) {
        return false;
    }
    const char* const actionGroup = fxMgrImpl + static_cast<std::size_t>(idx) * 0x168U;
    SafeRead(actionGroup + 0x20, &out->parentRm, sizeof(out->parentRm));
    SafeRead(actionGroup + 0x155, &out->actionGroupHidden, sizeof(out->actionGroupHidden));
    return out->parentRm != nullptr;
}

struct RenderModelVisState {
    std::uint8_t scopeByte = 0U;
    std::uint8_t stateByte = 0U;
    std::uint8_t flagsC4 = 0U;
};

bool TryReadRenderModelVisState(const void* rm, RenderModelVisState* out) noexcept {
    if (rm == nullptr || out == nullptr) {
        return false;
    }
    *out = RenderModelVisState{};
    const std::uint8_t* world = nullptr;
    const std::uint8_t* node = nullptr;
    std::uint32_t slotPacked = 0U;
    if (!SafeRead(static_cast<const char*>(rm) + 0x150, &world, sizeof(world)) ||
        world == nullptr ||
        !SafeRead(static_cast<const char*>(rm) + 0xB8, &node, sizeof(node)) ||
        node == nullptr ||
        !SafeRead(node + 0x30, &slotPacked, sizeof(slotPacked))) {
        return false;
    }
    const std::uint32_t slot = slotPacked >> 8U;
    if (!SafeRead(world + 0x12FE28U + static_cast<std::size_t>(slot),
                  &out->scopeByte, sizeof(out->scopeByte))) {
        return false;
    }
    SafeRead(world + 0x08U + static_cast<std::size_t>(slot),
             &out->stateByte, sizeof(out->stateByte));
    SafeRead(static_cast<const char*>(rm) + 0xC4U,
             &out->flagsC4, sizeof(out->flagsC4));
    return true;
}

void* ResolveRenderModelHandle(std::uintptr_t moduleBase, std::uint64_t handle) noexcept {
    if (moduleBase == 0 || handle == 0ULL || handle == 0xFFFFFFFFFFFFFFFFULL) {
        return nullptr;
    }
    const std::uint32_t low32 = static_cast<std::uint32_t>(handle & 0xFFFFFFFFULL);
    const std::uint32_t high32 = static_cast<std::uint32_t>(handle >> 32U);
    const std::uint32_t pageIdx = low32 >> 12U;
    const std::uint32_t slotInPage = low32 & 0xFFFU;
    if (pageIdx >= 4096U) {
        return nullptr;
    }
    const char* pageBase = nullptr;
    if (!SafeRead(reinterpret_cast<const void*>(moduleBase + kRenderModelHandleTableRva +
                                                static_cast<std::size_t>(pageIdx) * 8U),
                  &pageBase, sizeof(pageBase)) ||
        pageBase == nullptr) {
        return nullptr;
    }
    const char* const entryAddr = pageBase + static_cast<std::size_t>(slotInPage) * 16U;
    std::uint32_t entryGen = 0U;
    void* rm = nullptr;
    if (!SafeRead(entryAddr, &entryGen, sizeof(entryGen)) ||
        entryGen != high32 ||
        !SafeRead(entryAddr + 8, &rm, sizeof(rm))) {
        return nullptr;
    }
    return rm;
}

bool SetRenderModelVisibilityScopeSeh(std::uintptr_t moduleBase,
                                      void* renderModel,
                                      std::uint8_t enable,
                                      std::uint8_t scopeMask) noexcept {
    if (moduleBase == 0 || renderModel == nullptr) {
        return false;
    }
    __try {
        auto setVisScope = reinterpret_cast<RenderModelSetVisScopeFn>(moduleBase + kRenderModelSetVisScopeRva);
        setVisScope(renderModel, enable, scopeMask);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ShowRenderModelSeh(std::uintptr_t moduleBase, void* renderModel) noexcept {
    if (moduleBase == 0 || renderModel == nullptr) {
        return false;
    }
    __try {
        using ShowHideFn = void(__fastcall*)(void*);
        reinterpret_cast<ShowHideFn>(moduleBase + kRenderModelShowRva)(renderModel);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool HideRenderModelSeh(std::uintptr_t moduleBase, void* renderModel) noexcept {
    if (moduleBase == 0 || renderModel == nullptr) {
        return false;
    }
    __try {
        using ShowHideFn = void(__fastcall*)(void*);
        reinterpret_cast<ShowHideFn>(moduleBase + kRenderModelHideRva)(renderModel);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* GetEntityRenderModelSeh(void* entity) noexcept {
    if (entity == nullptr) {
        return nullptr;
    }
    __try {
        auto** vtbl = *reinterpret_cast<void***>(entity);
        if (vtbl == nullptr || vtbl[0x148 / sizeof(void*)] == nullptr) {
            return nullptr;
        }
        void* outRm = nullptr;
        using GetRmFn = void**(__fastcall*)(void*, void**);
        void** ret = reinterpret_cast<GetRmFn>(vtbl[0x148 / sizeof(void*)])(entity, &outRm);
        return (ret != nullptr) ? *ret : outRm;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool CallSetCosmeticSkinFxRawSeh(void* entity, const void* fxDecl) noexcept {
    auto original = reinterpret_cast<SetCosmeticSkinFxFn>(g_trampolineSetCosmeticFx);
    if (original == nullptr || entity == nullptr || fxDecl == nullptr) {
        return false;
    }
    __try {
        original(entity, fxDecl);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteRenderLightMenuFlagSeh(void* renderLight, std::uint8_t newFlags7D) noexcept {
    if (renderLight == nullptr) {
        return false;
    }
    __try {
        *reinterpret_cast<std::uint8_t*>(static_cast<char*>(renderLight) + 0x7D) = newFlags7D;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct TrackedShellCosmeticHandle {
    std::uint64_t handle = 0ULL;
    const void* expectedFxDecl = nullptr;
    std::uint64_t lastReviveMs = 0ULL;
};

std::mutex g_trackedShellCosmeticMutex;
constexpr std::size_t kMaxTrackedShellCosmeticHandles = 16U;
TrackedShellCosmeticHandle g_trackedShellCosmeticHandles[kMaxTrackedShellCosmeticHandles]{};
std::size_t g_trackedShellCosmeticCount = 0U;
std::atomic<std::size_t> g_trackedShellCosmeticCountAtomic{0U};
void* g_trackedShellCosmeticMapInst = nullptr;

void TrackShellCosmeticHandle(void* entity, std::uint64_t handle, const void* fxDecl) noexcept {
    if (handle == 0ULL || handle == 0xFFFFFFFFFFFFFFFFULL || fxDecl == nullptr) {
        return;
    }
    if (g_lastLoggedShell.load(std::memory_order_relaxed) != 1) {
        return;
    }
    void* const mapInst = ResolveEntityMapInstance(entity);
    std::lock_guard lock(g_trackedShellCosmeticMutex);
    if (mapInst != nullptr && mapInst != g_trackedShellCosmeticMapInst) {
        g_trackedShellCosmeticCount = 0U;
        g_trackedShellCosmeticMapInst = mapInst;
    }
    for (std::size_t i = 0; i < g_trackedShellCosmeticCount; ++i) {
        if (g_trackedShellCosmeticHandles[i].handle == handle) {
            g_trackedShellCosmeticHandles[i].expectedFxDecl = fxDecl;
            return;
        }
    }
    if (g_trackedShellCosmeticCount < kMaxTrackedShellCosmeticHandles) {
        g_trackedShellCosmeticHandles[g_trackedShellCosmeticCount++] =
            TrackedShellCosmeticHandle{handle, fxDecl, 0ULL};
    } else {
        // Evict oldest slot (FIFO) to stay bounded.
        for (std::size_t i = 1U; i < kMaxTrackedShellCosmeticHandles; ++i) {
            g_trackedShellCosmeticHandles[i - 1U] = g_trackedShellCosmeticHandles[i];
        }
        g_trackedShellCosmeticHandles[kMaxTrackedShellCosmeticHandles - 1U] =
            TrackedShellCosmeticHandle{handle, fxDecl, 0ULL};
    }
    g_trackedShellCosmeticCountAtomic.store(g_trackedShellCosmeticCount, std::memory_order_relaxed);
}

void UntrackShellCosmeticHandle(std::uint64_t handle) noexcept {
    if (handle == 0ULL || handle == 0xFFFFFFFFFFFFFFFFULL) {
        return;
    }
    std::lock_guard lock(g_trackedShellCosmeticMutex);
    for (std::size_t i = 0; i < g_trackedShellCosmeticCount; ++i) {
        if (g_trackedShellCosmeticHandles[i].handle == handle) {
            g_trackedShellCosmeticHandles[i] = g_trackedShellCosmeticHandles[--g_trackedShellCosmeticCount];
            g_trackedShellCosmeticCountAtomic.store(g_trackedShellCosmeticCount, std::memory_order_relaxed);
            return;
        }
    }
}

void MaintainShellCosmeticFxOnGameThread(void* mapInstance) noexcept {
    if (g_lastLoggedShell.load(std::memory_order_relaxed) != 1 ||
        g_trackedShellCosmeticCountAtomic.load(std::memory_order_relaxed) == 0U) {
        return;
    }
    static std::atomic<std::uint64_t> s_lastScanMs{0ULL};
    const std::uint64_t nowMs = GetTickCount64();
    const std::uint64_t prevMs = s_lastScanMs.load(std::memory_order_relaxed);
    if (nowMs >= prevMs && (nowMs - prevMs) < 200ULL) {
        return;
    }
    static std::atomic<bool> s_inWatchdog{false};
    if (s_inWatchdog.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    s_lastScanMs.store(nowMs, std::memory_order_relaxed);

    struct Guard {
        std::atomic<bool>& flag;
        ~Guard() { flag.store(false, std::memory_order_release); }
    } guard{s_inWatchdog};

    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    if (moduleBase == 0) {
        return;
    }
    void* const mapInst = (mapInstance != nullptr) ? mapInstance : ResolveEntityMapInstance(nullptr);
    if (mapInst == nullptr) {
        return;
    }
    const char* fxMgrImpl = nullptr;
    if (!SafeRead(static_cast<const char*>(mapInst) + kMapFxMgrOffset, &fxMgrImpl, sizeof(fxMgrImpl)) ||
        fxMgrImpl == nullptr) {
        return;
    }

    TrackedShellCosmeticHandle snapshot[kMaxTrackedShellCosmeticHandles]{};
    std::size_t count = 0U;
    {
        std::lock_guard lock(g_trackedShellCosmeticMutex);
        if (g_trackedShellCosmeticMapInst != nullptr && g_trackedShellCosmeticMapInst != mapInst) {
            g_trackedShellCosmeticCount = 0U;
            g_trackedShellCosmeticMapInst = mapInst;
            g_trackedShellCosmeticCountAtomic.store(0U, std::memory_order_relaxed);
            return;
        }
        count = g_trackedShellCosmeticCount;
        for (std::size_t i = 0; i < count; ++i) {
            snapshot[i] = g_trackedShellCosmeticHandles[i];
        }
    }

    for (std::size_t i = 0; i < count; ++i) {
        const std::uint64_t handle = snapshot[i].handle;
        if (handle == 0ULL || handle == 0xFFFFFFFFFFFFFFFFULL) {
            UntrackShellCosmeticHandle(handle);
            continue;
        }
        const std::uint64_t dec = handle - 1ULL;
        const std::uint16_t idx = static_cast<std::uint16_t>(dec & 0xFFFFULL);
        const std::uint64_t expectedGen = dec & 0xFFFFFFFFFFFF0000ULL;
        std::uint64_t actualGen = 0ULL;
        if (idx >= 4096U ||
            !SafeRead(fxMgrImpl + 0x16C240U + static_cast<std::size_t>(idx) * 8U,
                      &actualGen, sizeof(actualGen)) ||
            actualGen != expectedGen) {
            UntrackShellCosmeticHandle(handle);
            continue;
        }
        const char* const actionGroup = fxMgrImpl + static_cast<std::size_t>(idx) * 0x168U;
        std::uint8_t pendingFree = 1U;
        std::uint8_t isSetup = 0U;
        void* fxCallback = nullptr;
        if (!SafeRead(actionGroup + 0x08U, &pendingFree, sizeof(pendingFree)) || pendingFree != 0U) {
            UntrackShellCosmeticHandle(handle);
            continue;
        }
        if (!SafeRead(actionGroup + 0x19U, &isSetup, sizeof(isSetup)) || isSetup == 0U) {
            continue; // Still queued in SetupFX ring buffer.
        }
        if (!SafeRead(actionGroup + 0x10U, &fxCallback, sizeof(fxCallback)) || fxCallback == nullptr) {
            UntrackShellCosmeticHandle(handle);
            continue;
        }
        std::uintptr_t cbVtbl = 0;
        std::uint32_t spawnId = 0x1FFFFFEU;
        void* entity = nullptr;
        if (!SafeRead(fxCallback, &cbVtbl, sizeof(cbVtbl)) ||
            cbVtbl != moduleBase + kEntityFxCallbackVtableRva ||
            !SafeRead(static_cast<const char*>(fxCallback) + 0x08U, &spawnId, sizeof(spawnId)) ||
            (spawnId & 0x0FFFFFFFU) == 0x01FFFFFEU ||
            !SafeRead(static_cast<const char*>(fxCallback) + 0x10U, &entity, sizeof(entity)) ||
            entity == nullptr) {
            UntrackShellCosmeticHandle(handle);
            continue;
        }
        std::uintptr_t entVtbl = 0;
        void* fxComp = nullptr;
        std::int64_t entHandle = -1LL;
        if (!SafeRead(entity, &entVtbl, sizeof(entVtbl)) ||
            !IsPtrInExeImage(entVtbl, moduleBase) ||
            !SafeRead(static_cast<const char*>(entity) + 0x570U, &fxComp, sizeof(fxComp)) ||
            fxComp == nullptr ||
            !SafeRead(static_cast<const char*>(fxComp) + 0xE68U, &entHandle, sizeof(entHandle)) ||
            static_cast<std::uint64_t>(entHandle) != handle) {
            UntrackShellCosmeticHandle(handle);
            continue;
        }
        const void* curSkinData = nullptr;
        const void* curSkinFx = nullptr;
        if (IsNonCampaignShellPodiumEntity(entity, 0U, nullptr, 0U) ||
            !SafeRead(static_cast<const char*>(fxComp) + 0xB8U, &curSkinData, sizeof(curSkinData)) ||
            curSkinData == nullptr ||
            !SafeRead(static_cast<const char*>(curSkinData) + 0x60U, &curSkinFx, sizeof(curSkinFx)) ||
            curSkinFx == nullptr) {
            // Entity is a non-Campaign shell podium or is currently wearing a vanilla skin:
            // tear down any lingering handle and never revive.
            std::int64_t freedH = -1LL;
            StopAndFreeCosmeticSkinFxSeh(moduleBase, entity, &freedH);
            UntrackShellCosmeticHandle(handle);
            continue;
        }

        void* agParentRm = nullptr;
        const void* agFxDecl = nullptr;
        std::int32_t actionCount = 0;
        std::uint8_t agHidden = 0U;
        SafeRead(actionGroup + 0x20U, &agParentRm, sizeof(agParentRm));
        SafeRead(actionGroup + 0x38U, &agFxDecl, sizeof(agFxDecl));
        SafeRead(actionGroup + 0xA8U, &actionCount, sizeof(actionCount));
        SafeRead(actionGroup + 0x155U, &agHidden, sizeof(agHidden));

        void* const entCurrentRm = GetEntityRenderModelSeh(entity);
        void* const checkRm = (entCurrentRm != nullptr) ? entCurrentRm : agParentRm;
        if (checkRm == nullptr) {
            continue;
        }
        RenderModelVisState vis{};
        if (!TryReadRenderModelVisState(checkRm, &vis)) {
            continue;
        }
        const bool isVisible =
            (agHidden == 0U) &&
            ((vis.flagsC4 & 0x03U) == 0U) &&
            ((vis.scopeByte & 0x04U) != 0U);
        if (!isVisible) {
            continue;
        }

        const bool staleRm = (entCurrentRm != nullptr && agParentRm != entCurrentRm);
        const bool wrongDecl = (agFxDecl != curSkinFx);
        const bool noActions = (actionCount <= 0);
        if (!staleRm && !wrongDecl && !noActions) {
            continue;
        }
        if (nowMs >= snapshot[i].lastReviveMs && (nowMs - snapshot[i].lastReviveMs) < 600ULL) {
            continue;
        }

        bool needReset = (staleRm || wrongDecl);
        std::uint64_t activeHandle = handle;
        if (needReset) {
            CosmeticFxEntityScope scope(entity);
            if (CallSetCosmeticSkinFxRawSeh(entity, curSkinFx)) {
                std::int64_t newH = -1LL;
                if (SafeRead(static_cast<const char*>(fxComp) + 0xE68U, &newH, sizeof(newH)) &&
                    newH != -1LL) {
                    activeHandle = static_cast<std::uint64_t>(newH);
                    UntrackShellCosmeticHandle(handle);
                    TrackShellCosmeticHandle(entity, activeHandle, curSkinFx);
                }
            }
        }
        {
            std::lock_guard lock(g_trackedShellCosmeticMutex);
            for (std::size_t j = 0; j < g_trackedShellCosmeticCount; ++j) {
                if (g_trackedShellCosmeticHandles[j].handle == activeHandle) {
                    g_trackedShellCosmeticHandles[j].lastReviveMs = nowMs;
                    break;
                }
            }
        }
        const bool started = CallStartCosmeticSkinFxSeh(moduleBase, entity);
        static std::atomic<unsigned> s_reviveLogs{0U};
        if (s_reviveLogs.fetch_add(1U, std::memory_order_relaxed) < 24U) {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga-skins] revive ent=0x%llX h=0x%llX->0x%llX pRM=0x%llX curRM=0x%llX cnt=%d reset=%d ok=%d sc=0x%02X c4=0x%02X",
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(entity)),
                       static_cast<unsigned long long>(handle),
                       static_cast<unsigned long long>(activeHandle),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(agParentRm)),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(entCurrentRm)),
                       actionCount,
                       needReset ? 1 : 0,
                       started ? 1 : 0,
                       static_cast<unsigned>(vis.scopeByte),
                       static_cast<unsigned>(vis.flagsC4));
            LogLine(line);
        }
    }
}

void LogVisTransitionIfChanged(void* parentRm,
                               const RenderModelVisState& vis,
                               std::uint8_t actionGroupHidden,
                               bool parentHidden,
                               bool particleHidden,
                               std::uint8_t particleScope) noexcept {
    static std::mutex s_visMutex;
    static constexpr std::size_t kMaxTracked = 12U;
    static void* s_keys[kMaxTracked]{};
    static std::uint32_t s_lastPacked[kMaxTracked]{};
    static std::size_t s_count = 0U;
    static std::atomic<unsigned> s_logs{0U};
    if (parentRm == nullptr || s_logs.load(std::memory_order_relaxed) >= 32U) {
        return;
    }
    // Intentionally exclude vis.stateByte (st=0 <-> st=2 dirty toggles) so hidden
    // podium entities never spam the visibility transition log.
    const std::uint32_t packed =
        static_cast<std::uint32_t>(vis.scopeByte) |
        (static_cast<std::uint32_t>(vis.flagsC4 & 0x03U) << 8U) |
        (static_cast<std::uint32_t>(actionGroupHidden) << 16U) |
        (static_cast<std::uint32_t>(parentHidden ? 1U : 0U) << 24U);
    bool changed = false;
    {
        std::lock_guard lock(s_visMutex);
        for (std::size_t i = 0; i < s_count; ++i) {
            if (s_keys[i] == parentRm) {
                if (s_lastPacked[i] != packed) {
                    s_lastPacked[i] = packed;
                    changed = true;
                }
                goto maybe_log;
            }
        }
        if (s_count < kMaxTracked) {
            s_keys[s_count] = parentRm;
            s_lastPacked[s_count] = packed;
            ++s_count;
            changed = true;
        }
    }
maybe_log:
    if (changed && s_logs.fetch_add(1U, std::memory_order_relaxed) < 32U) {
        wchar_t line[224]{};
        swprintf_s(line,
                   L"[purga-skins] vis-sync pRM=0x%llX sc=0x%02X c4=0x%02X ag=%u -> pHid=%u prtHid=%u prtSc=0x%02X",
                   static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(parentRm)),
                   static_cast<unsigned>(vis.scopeByte),
                   static_cast<unsigned>(vis.flagsC4),
                   static_cast<unsigned>(actionGroupHidden),
                   parentHidden ? 1U : 0U,
                   particleHidden ? 1U : 0U,
                   static_cast<unsigned>(particleScope));
        LogLine(line);
    }
}

void SyncFxParticleMenuScope(void* action, bool fromUpdate, std::int64_t deltaTime = 0LL) {
    if (action == nullptr) {
        return;
    }
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    if (moduleBase == 0) {
        return;
    }
    FxActionGroupInfo info{};
    if (!ResolveFxActionGroupInfo(action, &info) || info.parentRm == nullptr) {
        return;
    }
    RenderModelVisState parentVis{};
    const bool scopeOk = TryReadRenderModelVisState(info.parentRm, &parentVis);
    const std::uint8_t scopeByte = parentVis.scopeByte;

    std::uint64_t particleHandle = 0ULL;
    void* particleRm = nullptr;
    if (SafeRead(static_cast<const char*>(action) + 0x130, &particleHandle, sizeof(particleHandle))) {
        particleRm = ResolveRenderModelHandle(moduleBase, particleHandle);
    }

    if (scopeOk && particleRm != nullptr) {
        // Verified in Update 5 disassembly:
        //   - Show (0x008A0A20): clears flagsC4 bit 0x01, sets scopeByte |= 0x04,
        //     updates world[slot+0x14FE28], sets world[slot+8]=2 and world+0x10008 dirty bit.
        //   - HideRenderModel (0x008A36C0): sets flagsC4 |= 0x01, clears scopeByte &= ~0x04,
        //     clears world[slot+0x14FE28]&=~5, sets world[slot+8]=2 and world+0x10008 dirty bit.
        //   - UpdateParticle itself uses 0x008A36C0 / 0x008A0A20 at 0x142C76602 / 0x142C76609.
        // Require both main-view bit 0x01 and visible bit 0x04 so 1P-culled 3P shadow bodies
        // (sc=0x24, bit 0x01 == 0) never render particles into the first-person visor.
        const bool parentHidden =
            (info.actionGroupHidden != 0U) ||
            ((parentVis.flagsC4 & 0x03U) != 0U) ||
            ((parentVis.scopeByte & 0x05U) != 0x05U);
        RenderModelVisState particleVis{};
        const bool particleVisOk = TryReadRenderModelVisState(particleRm, &particleVis);
        const bool particleHidden = particleVisOk
            ? (((particleVis.flagsC4 & 0x03U) != 0U) || ((particleVis.scopeByte & 0x04U) == 0U))
            : false;
        const std::uint8_t curScope = particleVisOk ? particleVis.scopeByte : 0U;
        if (parentHidden) {
            if (!fromUpdate || !particleHidden) {
                HideRenderModelSeh(moduleBase, particleRm);
            }
            if (!fromUpdate || (particleVisOk && (curScope & kRmvsMenuBit) != 0U)) {
                SetRenderModelVisibilityScopeSeh(moduleBase, particleRm, 0U, kRmvsMenuBit);
            }
        } else {
            if (!fromUpdate || particleHidden) {
                ShowRenderModelSeh(moduleBase, particleRm);
            }
            const std::uint8_t wantMenu = static_cast<std::uint8_t>(parentVis.scopeByte & kRmvsMenuBit);
            const std::uint8_t hasMenu = static_cast<std::uint8_t>(curScope & kRmvsMenuBit);
            if (!fromUpdate || (particleVisOk && hasMenu != wantMenu)) {
                SetRenderModelVisibilityScopeSeh(moduleBase, particleRm, wantMenu != 0U ? 1U : 0U, kRmvsMenuBit);
            }
        }
        LogVisTransitionIfChanged(info.parentRm, parentVis, info.actionGroupHidden,
                                  parentHidden, particleHidden, curScope);
    }

    if (fromUpdate) {
        if (ClaimCosmeticFxDiagSlot(g_cosmeticFxDiag.updateParticleRms,
                                    &g_cosmeticFxDiag.updateParticleCount,
                                    info.parentRm)) {
            wchar_t line[224]{};
            swprintf_s(line,
                       L"[purga-skins] updP pRM=0x%llX pos=(%.1f,%.1f,%.1f) prtRM=0x%llX sc=0x%02X agHid=%u dt=%lld tg=%d->%d gtP=%u",
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(info.parentRm)),
                       static_cast<double>(info.origin[0]),
                       static_cast<double>(info.origin[1]),
                       static_cast<double>(info.origin[2]),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(particleRm)),
                       static_cast<unsigned>(scopeByte),
                       static_cast<unsigned>(info.actionGroupHidden),
                       static_cast<long long>(deltaTime),
                       g_lastFxOrigTimeGroup.load(std::memory_order_relaxed),
                       g_lastFxRetTimeGroup.load(std::memory_order_relaxed),
                       static_cast<unsigned>(g_lastFxGtPaused.load(std::memory_order_relaxed)));
            LogLine(line);
        }
    } else if (ClaimCosmeticFxDiagSlot(g_cosmeticFxDiag.startParticleRms,
                                       &g_cosmeticFxDiag.startParticleCount,
                                       info.parentRm)) {
        wchar_t line[224]{};
        swprintf_s(line,
                   L"[purga-skins] startP pRM=0x%llX pos=(%.1f,%.1f,%.1f) prtRM=0x%llX sc=0x%02X agHid=%u",
                   static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(info.parentRm)),
                   static_cast<double>(info.origin[0]),
                   static_cast<double>(info.origin[1]),
                   static_cast<double>(info.origin[2]),
                   static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(particleRm)),
                   static_cast<unsigned>(scopeByte),
                   static_cast<unsigned>(info.actionGroupHidden));
        LogLine(line);
    }
}

void SyncFxLightMenuFlag(void* action, bool fromUpdate) {
    if (action == nullptr) {
        return;
    }
    FxActionGroupInfo info{};
    if (!ResolveFxActionGroupInfo(action, &info) || info.parentRm == nullptr) {
        return;
    }
    RenderModelVisState parentVis{};
    const bool scopeOk = TryReadRenderModelVisState(info.parentRm, &parentVis);
    const bool parentHidden =
        (info.actionGroupHidden != 0U) ||
        ((parentVis.flagsC4 & 0x03U) != 0U) ||
        ((parentVis.scopeByte & 0x05U) != 0x05U);
    const bool parentHasMenu = !parentHidden && ((parentVis.scopeByte & kRmvsMenuBit) != 0U);
    const std::uint8_t scopeByte = parentVis.scopeByte;

    void* renderLight = nullptr;
    SafeRead(static_cast<const char*>(action) + 0x118, &renderLight, sizeof(renderLight));

    if (scopeOk && renderLight != nullptr) {
        std::uint8_t flags7D = 0U;
        if (SafeRead(static_cast<const char*>(renderLight) + 0x7D, &flags7D, sizeof(flags7D))) {
            const std::uint8_t newFlags7D = parentHasMenu
                ? static_cast<std::uint8_t>(flags7D | kRmvsMenuBit)
                : static_cast<std::uint8_t>(flags7D & static_cast<std::uint8_t>(~kRmvsMenuBit));
            if (newFlags7D != flags7D) {
                WriteRenderLightMenuFlagSeh(renderLight, newFlags7D);
            }
        }
    }

    if (!fromUpdate &&
        ClaimCosmeticFxDiagSlot(g_cosmeticFxDiag.startLightRms,
                                &g_cosmeticFxDiag.startLightCount,
                                info.parentRm)) {
        wchar_t line[224]{};
        swprintf_s(line,
                   L"[purga-skins] startL pRM=0x%llX pos=(%.1f,%.1f,%.1f) rl=0x%llX sc=0x%02X agHid=%u",
                   static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(info.parentRm)),
                   static_cast<double>(info.origin[0]),
                   static_cast<double>(info.origin[1]),
                   static_cast<double>(info.origin[2]),
                   static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(renderLight)),
                   static_cast<unsigned>(scopeByte),
                   static_cast<unsigned>(info.actionGroupHidden));
        LogLine(line);
    }
}

void __fastcall SlotDetour_SetCosmeticSkinFX(void* entity, const void* fxDecl) {
    auto original = reinterpret_cast<SetCosmeticSkinFxFn>(g_trampolineSetCosmeticFx);
    if (original == nullptr) {
        return;
    }
    CosmeticFxEntityScope scope(entity);
    original(entity, fxDecl);
}

void __fastcall SlotDetour_FxSetup(void* fxMgr, void* setupParms) {
    auto original = reinterpret_cast<FxSetupFn>(g_trampolineFxSetup);
    void* const entity = tl_cosmeticFxEntity;
    if (entity != nullptr && setupParms != nullptr) {
        std::uintptr_t moduleBase = g_cachedModuleBase;
        if (moduleBase == 0) {
            moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        }
        void* curCb = nullptr;
        void* fxComp = nullptr;
        void* parentRm = nullptr;
        void* animator = nullptr;
        SafeRead(static_cast<const char*>(setupParms) + 0x10, &parentRm, sizeof(parentRm));
        SafeRead(static_cast<const char*>(setupParms) + 0x18, &animator, sizeof(animator));
        bool cbOk = false;
        if (moduleBase != 0 &&
            SafeRead(static_cast<const char*>(setupParms) + 0x08, &curCb, sizeof(curCb)) &&
            SafeRead(static_cast<const char*>(entity) + 0x50, &fxComp, sizeof(fxComp)) &&
            fxComp != nullptr) {
            if (curCb != nullptr) {
                cbOk = true;
            } else {
                void* const cb = static_cast<char*>(fxComp) + 0x18;
                void* const managedEntityPtr = static_cast<char*>(fxComp) + 0x20;
                std::uintptr_t cbVtable = 0;
                if (SafeRead(cb, &cbVtable, sizeof(cbVtable)) &&
                    cbVtable == moduleBase + kEntityFxCallbackVtableRva &&
                    BindCosmeticFxCallbackSeh(moduleBase, managedEntityPtr, entity, setupParms, cb)) {
                    cbOk = true;
                }
            }
        }
        if (ClaimCosmeticFxDiagSlot(g_cosmeticFxDiag.setupEntities, &g_cosmeticFxDiag.setupCount, entity)) {
            wchar_t line[224]{};
            swprintf_s(line,
                       L"[purga-skins] setup ent=0x%llX fxC=0x%llX cbOk=%d pRM=0x%llX anim=0x%llX",
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(entity)),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(fxComp)),
                       cbOk ? 1 : 0,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(parentRm)),
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(animator)));
            LogLine(line);
        }
    }
    if (original != nullptr) {
        original(fxMgr, setupParms);
    }
}

std::int32_t __fastcall SlotDetour_FxCallbackGetTimeGroup(void* fxCallback) {
    auto original = reinterpret_cast<FxCallbackGetTimeGroupFn>(g_trampolineFxCbGetTimeGroup);
    const std::int32_t origTg = (original != nullptr) ? original(fxCallback) : 1;

    // Scope strictly to the 4 old idFXManager callers of idFXCallback::GetTimeGroup (vt[+0x28]).
    // Non-cosmetic entities and all other callers observe the untouched entity time group.
    const std::uintptr_t retAddr = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    const std::uintptr_t callerRva = (moduleBase != 0 && retAddr >= moduleBase)
        ? (retAddr - moduleBase)
        : 0U;
    if (callerRva != kFxCbCallerUpdateGroup1Rva &&
        callerRva != kFxCbCallerUpdateGroup2Rva &&
        callerRva != kFxCbCallerActionTimeRva &&
        callerRva != kFxCbCallerUpdateLoopRva) {
        return origTg;
    }

    std::int32_t retTg = origTg;
    std::uint8_t gtPaused = 0U;
    void* const mapInst = ResolveEntityMapInstance(nullptr);
    const char* const gtMgr = (mapInst != nullptr)
        ? (static_cast<const char*>(mapInst) + kMapGameTimeMgrOffset)
        : nullptr;
    if (gtMgr != nullptr) {
        SafeRead(gtMgr + kGameTimePausedOffset, &gtPaused, sizeof(gtPaused));
    }

    if (origTg == kGameTimePaused) {
        // GAMETIME_PAUSED (4) never advances curTime in GameTimeMgr::AdvanceTime (0x140DF56E0)
        // and GetDelta(4) returns 0 when [gameTimeMgr + 0x1FD] != 0.
        retTg = kGameTimePhotoMode;
    } else if (origTg != kGameTimePhotoMode && gtMgr != nullptr) {
        // GameTimeMgr::AdvanceTime (0x140DF56E0) unconditionally advances GAMETIME_PHOTOMODE (2)
        // monotonically every frame in shell/menus, Photo Mode, and Campaign at 1.0x scale.
        // Consistently returning group 2 whenever t2Cur >= tgCur && t2Delta > 0 avoids any
        // backward clock jump on unpause (t2Cur - tgCur is monotonically non-decreasing).
        const char* groupsArr = nullptr;
        std::int64_t t2Delta = 0;
        std::int64_t t2Cur = 0;
        std::int64_t tgCur = 0;
        if (origTg >= 0 && origTg <= 4 &&
            SafeRead(gtMgr + 0x10, &groupsArr, sizeof(groupsArr)) &&
            groupsArr != nullptr &&
            SafeRead(groupsArr + static_cast<std::size_t>(kGameTimePhotoMode) * kGameTimeGroupStride + 0x08U,
                     &t2Delta, sizeof(t2Delta)) &&
            SafeRead(groupsArr + static_cast<std::size_t>(kGameTimePhotoMode) * kGameTimeGroupStride + 0x18U,
                     &t2Cur, sizeof(t2Cur)) &&
            SafeRead(groupsArr + static_cast<std::size_t>(origTg) * kGameTimeGroupStride + 0x18U,
                     &tgCur, sizeof(tgCur)) &&
            t2Delta > 0 &&
            t2Cur >= tgCur) {
            retTg = kGameTimePhotoMode;
        }
    }

    g_lastFxOrigTimeGroup.store(origTg, std::memory_order_relaxed);
    g_lastFxRetTimeGroup.store(retTg, std::memory_order_relaxed);
    g_lastFxGtPaused.store(gtPaused, std::memory_order_relaxed);
    return retTg;
}

void __fastcall SlotDetour_FxStartParticle(void* action,
                                           const void* declAction,
                                           void* fxMgr,
                                           void* arg4,
                                           void* arg5) {
    auto original = reinterpret_cast<FxParticleActionFn>(g_trampolineFxStartParticle);
    if (original != nullptr) {
        original(action, declAction, fxMgr, arg4, arg5);
    }
    SyncFxParticleMenuScope(action, false, 0LL);
}

void __fastcall SlotDetour_FxUpdateParticle(void* action,
                                            const void* declAction,
                                            void* arg3,
                                            std::int64_t curTime,
                                            float frac,
                                            void* arg6,
                                            std::int64_t deltaTime,
                                            void* arg8,
                                            std::uint8_t arg9,
                                            std::int32_t arg10,
                                            void* arg11) {
    auto original = reinterpret_cast<FxUpdateParticleFn>(g_trampolineFxUpdateParticle);
    if (original != nullptr) {
        original(action, declAction, arg3, curTime, frac, arg6, deltaTime, arg8, arg9, arg10, arg11);
    }
    SyncFxParticleMenuScope(action, true, deltaTime);
    if (g_lastLoggedShell.load(std::memory_order_relaxed) == 1) {
        MaintainShellCosmeticFxOnGameThread(nullptr);
    }
}

void __fastcall SlotDetour_FxStartLight(void* action, const void* declAction, void* fxMgr) {
    auto original = reinterpret_cast<FxStartLightFn>(g_trampolineFxStartLight);
    if (original != nullptr) {
        original(action, declAction, fxMgr);
    }
    SyncFxLightMenuFlag(action, false);
}

void __fastcall SlotDetour_FxUpdateLight(void* action,
                                         const void* declAction,
                                         void* fxMgr,
                                         float frac) {
    auto original = reinterpret_cast<FxUpdateLightFn>(g_trampolineFxUpdateLight);
    if (original != nullptr) {
        original(action, declAction, fxMgr, frac);
    }
    SyncFxLightMenuFlag(action, true);
}

void __fastcall SlotDetour_EquippedSerialize(void* equippedMgr, void* serializer) {
    auto original = reinterpret_cast<EquippedSerializeFn>(g_trampolineEquippedSerialize);
    if (serializer != nullptr) {
        std::uint8_t isWriting = 1U;
        if (SafeRead(static_cast<const char*>(serializer) + 0xC04, &isWriting, sizeof(isWriting)) &&
            isWriting == 0U) {
            EnsureCustomSlayerSkinsPreloaded("equipped_serialize", 4U);
        }
    }
    if (original != nullptr) {
        original(equippedMgr, serializer);
    }
}

std::uint8_t __fastcall SlotDetour_HasWarehouseItem(void* warehouse, const void* itemDecl) {
    auto original = reinterpret_cast<HasWarehouseItemFn>(g_trampolineHasWarehouseItem);
    if (itemDecl != nullptr) {
        static std::atomic<std::uint32_t> s_grantedMask{0U};
        const std::wstring name = TryReadDeclName(itemDecl);
        if (name == L"character_skin/doomslayer/doomslayer_skin_hellwalker") {
            RefreshPurgaRewardsIfStale();
            if (g_purgaRewards.IsHellwalkerUnlocked()) {
                if ((s_grantedMask.fetch_or(1U, std::memory_order_relaxed) & 1U) == 0U) {
                    LogLine(L"[purga-skins] HasWarehouseItem granted for character_skin/doomslayer/doomslayer_skin_hellwalker");
                }
                return 1U;
            }
        } else if (name == L"character_skin/doomslayer/doomslayer_skin_hellwalker_gold") {
            RefreshPurgaRewardsIfStale();
            if (g_purgaRewards.IsHellwalkerGoldUnlocked()) {
                if ((s_grantedMask.fetch_or(2U, std::memory_order_relaxed) & 2U) == 0U) {
                    LogLine(L"[purga-skins] HasWarehouseItem granted for character_skin/doomslayer/doomslayer_skin_hellwalker_gold");
                }
                return 1U;
            }
        }
    }
    return original(warehouse, itemDecl);
}

const IdTechCollectibleList* MergeCustomSlayerSkins(CollectibleListFn original,
                                                    void* mgr,
                                                    std::int32_t category,
                                                    std::uint8_t acquiredOnly,
                                                    bool isProfile) noexcept {
    const IdTechCollectibleList* orig = original(mgr, category, acquiredOnly);
    // COLLECTIBLE_TYPE_SLAYER_SKIN = 7 (category 1 is COLLECTIBLE_TYPE_TOY);
    // acquiredOnly != 0 asks for unlocked skins.
    constexpr std::int32_t kCollectibleTypeSlayerSkin = 7;
    if (original == nullptr || mgr == nullptr || category != kCollectibleTypeSlayerSkin ||
        acquiredOnly == 0 || orig == nullptr) {
        return orig;
    }

    RefreshPurgaRewardsIfStale();
    const bool wantBase = g_purgaRewards.IsHellwalkerUnlocked();
    const bool wantGold = g_purgaRewards.IsHellwalkerGoldUnlocked();
    if (!wantBase && !wantGold) {
        return orig;
    }

    const IdTechCollectibleList* allList = original(mgr, kCollectibleTypeSlayerSkin, 0);
    if (allList == nullptr) {
        return orig;
    }

    void* allPtrRaw = nullptr;
    std::int32_t allNum = 0;
    if (!SafeRead(&allList->ptr, &allPtrRaw, sizeof(allPtrRaw)) ||
        !SafeRead(&allList->num, &allNum, sizeof(allNum)) ||
        allPtrRaw == nullptr || allNum <= 0 || allNum > 512) {
        return orig;
    }

    void* hellwalkerPtr = nullptr;
    void* hellwalkerGoldPtr = nullptr;
    auto** allItems = static_cast<void**>(allPtrRaw);
    for (std::int32_t i = 0; i < allNum; ++i) {
        void* decl = nullptr;
        if (!SafeRead(&allItems[i], &decl, sizeof(decl)) || decl == nullptr) {
            continue;
        }
        const std::wstring name = TryReadDeclName(decl);
        if (wantBase && hellwalkerPtr == nullptr &&
            name == L"3d_models/skins/slayer/slayer_skin_hellwalker") {
            hellwalkerPtr = decl;
        } else if (wantGold && hellwalkerGoldPtr == nullptr &&
                   name == L"3d_models/skins/slayer/slayer_skin_hellwalker_gold") {
            hellwalkerGoldPtr = decl;
        }
    }

    // Fallback in case SurvivalShield.dll was injected after idCollectibleManager::Populate
    // already ran during the anti-tamper startup window.
    if ((wantBase && hellwalkerPtr == nullptr) || (wantGold && hellwalkerGoldPtr == nullptr)) {
        EnsureCustomSlayerSkinsPreloaded("list_fallback", 2U);
        std::lock_guard lock(g_customSkinsPreloadMutex);
        if (wantBase && hellwalkerPtr == nullptr) {
            hellwalkerPtr = g_preloadedCustomSkinDecls[0];
        }
        if (wantGold && hellwalkerGoldPtr == nullptr) {
            hellwalkerGoldPtr = g_preloadedCustomSkinDecls[1];
        }
    }

    void* origPtrRaw = nullptr;
    std::int32_t origNum = 0;
    SafeRead(&orig->ptr, &origPtrRaw, sizeof(origPtrRaw));
    SafeRead(&orig->num, &origNum, sizeof(origNum));
    if (origNum < 0 || origNum > 512) {
        origNum = 0;
    }

    const bool foundBase = (hellwalkerPtr != nullptr);
    const bool foundGold = (hellwalkerGoldPtr != nullptr);
    {
        static std::atomic<std::uint32_t> s_lastDiagKey[2]{0U, 0U};
        static std::atomic<bool> s_loggedSampleDecls{false};
        const std::uint32_t diagKey =
            (static_cast<std::uint32_t>(isProfile ? 1U : 0U)) |
            (static_cast<std::uint32_t>(wantBase ? 1U : 0U) << 1U) |
            (static_cast<std::uint32_t>(wantGold ? 1U : 0U) << 2U) |
            (static_cast<std::uint32_t>(foundBase ? 1U : 0U) << 3U) |
            (static_cast<std::uint32_t>(foundGold ? 1U : 0U) << 4U) |
            ((static_cast<std::uint32_t>(allNum) & 0xFFU) << 8U) |
            ((static_cast<std::uint32_t>(origNum) & 0xFFU) << 16U) |
            (1U << 31U);
        const int idxDiag = isProfile ? 1 : 0;
        if (s_lastDiagKey[idxDiag].exchange(diagKey, std::memory_order_relaxed) != diagKey) {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga-skins] list(%s) allNum=%d origNum=%d want=(%d,%d) found=(%d,%d)",
                       isProfile ? L"profile" : L"ingame",
                       allNum, origNum,
                       wantBase ? 1 : 0, wantGold ? 1 : 0,
                       foundBase ? 1 : 0, foundGold ? 1 : 0);
            LogLine(line);
        }
        if ((wantBase || wantGold) && !foundBase && !foundGold &&
            !s_loggedSampleDecls.exchange(true, std::memory_order_relaxed)) {
            const std::int32_t sampleLimit = (allNum < 5) ? allNum : 5;
            for (std::int32_t i = 0; i < sampleLimit; ++i) {
                void* decl = nullptr;
                if (SafeRead(&allItems[i], &decl, sizeof(decl)) && decl != nullptr) {
                    const std::wstring sampleName = TryReadDeclName(decl);
                    wchar_t line[256]{};
                    swprintf_s(line, L"[purga-skins] sample[%d]='%ls'",
                               i, sampleName.empty() ? L"<empty>" : sampleName.c_str());
                    LogLine(line);
                }
            }
        }
    }

    if (hellwalkerPtr == nullptr && hellwalkerGoldPtr == nullptr) {
        return orig;
    }

    std::lock_guard lock(g_customCollListMutex);
    static std::vector<void*> s_vecs[2];
    static IdTechCollectibleList s_lists[2];
    const int idx = isProfile ? 1 : 0;
    std::vector<void*>& buf = s_vecs[idx];
    if (buf.capacity() < 256U) {
        buf.reserve(256U);
    }
    buf.clear();

    if (origPtrRaw != nullptr && origNum > 0) {
        auto** origItems = static_cast<void**>(origPtrRaw);
        for (std::int32_t i = 0; i < origNum; ++i) {
            void* entry = nullptr;
            if (SafeRead(&origItems[i], &entry, sizeof(entry)) && entry != nullptr) {
                buf.push_back(entry);
            }
        }
    }

    auto appendUnique = [&](void* p) {
        if (p == nullptr) {
            return;
        }
        if (std::find(buf.begin(), buf.end(), p) == buf.end() && buf.size() < 256U) {
            buf.push_back(p);
        }
    };
    appendUnique(hellwalkerPtr);
    appendUnique(hellwalkerGoldPtr);

    s_lists[idx].ptr = buf.data();
    s_lists[idx].num = static_cast<std::int32_t>(buf.size());
    s_lists[idx].size = static_cast<std::int32_t>(buf.capacity());
    s_lists[idx].flags = 0x50000U;
    s_lists[idx].pad = 0U;

    {
        static std::atomic<std::int32_t> s_lastFinalCount[2]{-1, -1};
        const std::int32_t finalNum = s_lists[idx].num;
        if (s_lastFinalCount[idx].exchange(finalNum, std::memory_order_relaxed) != finalNum) {
            wchar_t line[192]{};
            swprintf_s(line, L"[purga-skins] merged(%s) finalNum=%d (origNum=%d)",
                       isProfile ? L"profile" : L"ingame", finalNum, origNum);
            LogLine(line);
        }
    }
    return &s_lists[idx];
}

const IdTechCollectibleList* __fastcall SlotDetour_CollectibleListInGame(void* mgr,
                                                                         std::int32_t category,
                                                                         std::uint8_t acquiredOnly) {
    auto original = reinterpret_cast<CollectibleListFn>(g_trampolineCollListInGame);
    return MergeCustomSlayerSkins(original, mgr, category, acquiredOnly, false);
}

const IdTechCollectibleList* __fastcall SlotDetour_CollectibleListProfile(void* mgr,
                                                                          std::int32_t category,
                                                                          std::uint8_t acquiredOnly) {
    auto original = reinterpret_cast<CollectibleListFn>(g_trampolineCollListProfile);
    return MergeCustomSlayerSkins(original, mgr, category, acquiredOnly, true);
}

void ResolveDifficultyStringsCoreSeh(std::uintptr_t moduleBase, void* outDecls[4]) noexcept {
    using HeapPushPopFn = void(__fastcall*)(void* heapMgr, std::int32_t heapIdx);
    using GetProdFn = std::int32_t(__fastcall*)();
    using SetProdFn = void(__fastcall*)(std::int32_t prod);
    using RmIsEnabledFn = std::uint8_t(__fastcall*)(void* rm);
    using RmToggleFn = void(__fastcall*)(void* rm);
    using GetListFn = void*(__fastcall*)();
    using FindDeclFn = void*(__fastcall*)(void* declList, const char* name, std::int32_t mode);

    static constexpr const char* kDiffStrNames[4] = {
        "ui/common/difficulty_purga",
        "ui/common/difficulty_purga_modified",
        "ui/common/difficulty_juicio_final",
        "ui/common/difficulty_juicio_final_modified",
    };

    void* heapMgr = nullptr;
    void** heapVtbl = nullptr;
    bool heapPushed = false;
    bool prodChanged = false;
    std::int32_t prevProd = 0;
    void* resMgr = nullptr;
    void** resVtbl = nullptr;
    bool enabledContainerFs = false;

    __try {
        heapMgr = *reinterpret_cast<void**>(moduleBase + kHeapManagerPtrRva);
        if (heapMgr != nullptr) {
            heapVtbl = *reinterpret_cast<void***>(heapMgr);
            if (heapVtbl != nullptr && heapVtbl[0x70 / sizeof(void*)] != nullptr) {
                reinterpret_cast<HeapPushPopFn>(heapVtbl[0x70 / sizeof(void*)])(heapMgr, 0);
                heapPushed = true;
            }
        }
        auto getProd = reinterpret_cast<GetProdFn>(moduleBase + kGetProductionRva);
        auto setProd = reinterpret_cast<SetProdFn>(moduleBase + kSetProductionRva);
        prevProd = getProd();
        if (prevProd != 2) {
            setProd(2);
            prodChanged = true;
        }
        resMgr = *reinterpret_cast<void**>(moduleBase + kResourceManagerPtrRva);
        if (resMgr != nullptr) {
            resVtbl = *reinterpret_cast<void***>(resMgr);
            if (resVtbl != nullptr &&
                resVtbl[0x60 / sizeof(void*)] != nullptr &&
                resVtbl[0x50 / sizeof(void*)] != nullptr &&
                reinterpret_cast<RmIsEnabledFn>(resVtbl[0x60 / sizeof(void*)])(resMgr) == 0U) {
                reinterpret_cast<RmToggleFn>(resVtbl[0x50 / sizeof(void*)])(resMgr);
                enabledContainerFs = true;
            }
        }
        void* strList = reinterpret_cast<GetListFn>(moduleBase + kGetDeclStringListRva)();
        auto findDecl = reinterpret_cast<FindDeclFn>(moduleBase + kFindDeclRva);
        if (strList != nullptr) {
            for (int i = 0; i < 4; ++i) {
                if (outDecls[i] == nullptr) {
                    outDecls[i] = findDecl(strList, kDiffStrNames[i], 0);
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    __try {
        if (enabledContainerFs && resMgr != nullptr && resVtbl != nullptr &&
            resVtbl[0x58 / sizeof(void*)] != nullptr) {
            reinterpret_cast<RmToggleFn>(resVtbl[0x58 / sizeof(void*)])(resMgr);
        }
        if (prodChanged) {
            reinterpret_cast<SetProdFn>(moduleBase + kSetProductionRva)(prevProd);
        }
        if (heapPushed && heapMgr != nullptr && heapVtbl != nullptr &&
            heapVtbl[0x78 / sizeof(void*)] != nullptr) {
            reinterpret_cast<HeapPushPopFn>(heapVtbl[0x78 / sizeof(void*)])(heapMgr, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void EnsureDifficultyStringDeclsLoaded(std::uintptr_t moduleBase) noexcept {
    if (moduleBase == 0) {
        return;
    }
    if (g_declStrPurga.load(std::memory_order_acquire) != nullptr &&
        g_declStrPurgaModified.load(std::memory_order_acquire) != nullptr &&
        g_declStrUltrapurgatorio.load(std::memory_order_acquire) != nullptr &&
        g_declStrUltrapurgatorioModified.load(std::memory_order_acquire) != nullptr) {
        return;
    }
    static std::mutex s_diffStrMutex;
    std::lock_guard lock(s_diffStrMutex);
    void* decls[4] = {
        const_cast<void*>(g_declStrPurga.load(std::memory_order_relaxed)),
        const_cast<void*>(g_declStrPurgaModified.load(std::memory_order_relaxed)),
        const_cast<void*>(g_declStrUltrapurgatorio.load(std::memory_order_relaxed)),
        const_cast<void*>(g_declStrUltrapurgatorioModified.load(std::memory_order_relaxed)),
    };
    if (decls[0] != nullptr && decls[1] != nullptr && decls[2] != nullptr && decls[3] != nullptr) {
        return;
    }
    ResolveDifficultyStringsCoreSeh(moduleBase, decls);
    std::atomic<const void*>* targets[4] = {
        &g_declStrPurga,
        &g_declStrPurgaModified,
        &g_declStrUltrapurgatorio,
        &g_declStrUltrapurgatorioModified,
    };
    for (int i = 0; i < 4; ++i) {
        if (decls[i] != nullptr) {
            PinResourcePermanentSeh(moduleBase, decls[i]);
            targets[i]->store(decls[i], std::memory_order_release);
        }
    }
}

void* ReadUiWidgetModelPtr(void* widget) noexcept {
    if (widget == nullptr) {
        return nullptr;
    }
    // Verified in SaveSlot::GetModel (0x141E1D4C6), Text::GetModel (0x141D5BF06),
    // and Screen_Difficulty_Select::GetModel (0x141F654D6):
    //   [widget + 0x70] is the shared control block directly; [ctrl + 0x04] is refCount
    //   and [ctrl + 0x08] is the idUIWidgetModel* instance.
    void* refBlock = nullptr;
    if (!SafeRead(static_cast<const char*>(widget) + 0x70U, &refBlock, sizeof(refBlock)) || refBlock == nullptr) {
        return nullptr;
    }
    std::int32_t refCount = 0;
    if (!SafeRead(static_cast<const char*>(refBlock) + 0x04U, &refCount, sizeof(refCount)) || refCount <= 0) {
        return nullptr;
    }
    void* model = nullptr;
    if (!SafeRead(static_cast<const char*>(refBlock) + 0x08U, &model, sizeof(model))) {
        return nullptr;
    }
    return model;
}

bool TryRewriteDifficultyLabelPropSeh(std::uintptr_t moduleBase,
                                      void* prop,
                                      PurgaTier tier,
                                      const char* ctxTag = nullptr) noexcept {
    if (moduleBase == 0 || prop == nullptr || tier == PurgaTier::None) {
        return false;
    }
    EnsureDifficultyStringDeclsLoaded(moduleBase);

    void* valPtr = nullptr;
    void* curDecl = nullptr;
    const char* curNamePtr = nullptr;
    if (!SafeRead(static_cast<const char*>(prop) + 0x30U, &valPtr, sizeof(valPtr)) || valPtr == nullptr ||
        !SafeRead(valPtr, &curDecl, sizeof(curDecl)) || curDecl == nullptr ||
        !SafeRead(static_cast<const char*>(curDecl) + 0x08U, &curNamePtr, sizeof(curNamePtr)) ||
        curNamePtr == nullptr) {
        return false;
    }
    char curName[160]{};
    if (!SafeRead(curNamePtr, curName, sizeof(curName) - 1U)) {
        std::size_t n = 0;
        while (n + 1U < sizeof(curName)) {
            char ch = '\0';
            if (!SafeRead(curNamePtr + n, &ch, 1U)) {
                break;
            }
            curName[n++] = ch;
            if (ch == '\0') {
                break;
            }
        }
    }
    curName[sizeof(curName) - 1U] = '\0';

    const void* replacement = nullptr;
    if (tier == PurgaTier::Purga) {
        if (ContainsAsciiCaseInsensitive(curName, "difficulty_nightmare_modified")) {
            replacement = g_declStrPurgaModified.load(std::memory_order_acquire);
        } else if (ContainsAsciiCaseInsensitive(curName, "difficulty_nightmare") &&
                   !ContainsAsciiCaseInsensitive(curName, "ultra_nightmare")) {
            replacement = g_declStrPurga.load(std::memory_order_acquire);
        }
    } else if (tier == PurgaTier::JuicioFinal) {
        if (ContainsAsciiCaseInsensitive(curName, "difficulty_ultra_nightmare_modified")) {
            replacement = g_declStrUltrapurgatorioModified.load(std::memory_order_acquire);
        } else if (ContainsAsciiCaseInsensitive(curName, "difficulty_ultra_nightmare")) {
            replacement = g_declStrUltrapurgatorio.load(std::memory_order_acquire);
        }
    }

    if (replacement == nullptr || replacement == curDecl) {
        return false;
    }
    bool setOk = false;
    __try {
        using SetUiDeclStrFn = void(__fastcall*)(void* propPtr, const void* declStr);
        reinterpret_cast<SetUiDeclStrFn>(moduleBase + kUiModelSetStringDeclRva)(prop, replacement);
        setOk = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        setOk = false;
    }
    if (setOk) {
        static std::atomic<std::size_t> s_uiRewriteLogs{0U};
        if (s_uiRewriteLogs.fetch_add(1U, std::memory_order_relaxed) < 12U) {
            wchar_t line[256]{};
            swprintf_s(line, L"[purga-ui] rewrite(%S) tier=%d '%S' -> 0x%llX",
                       ctxTag != nullptr ? ctxTag : "ui",
                       static_cast<int>(tier),
                       curName,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(replacement)));
            LogLine(line);
        }
    }
    return setOk;
}

using SaveSlotUpdateFn = void(__fastcall*)(void* widget);
using DiffSelectOnUpdatedFn = void(__fastcall*)(void* eventData, void* widget);

void __fastcall SlotDetour_ButtonCampaignSaveSlotUpdate(void* widget) {
    auto original = reinterpret_cast<SaveSlotUpdateFn>(g_trampolineSaveSlotUpd);
    if (original != nullptr) {
        original(widget);
    }
    if (widget == nullptr) {
        return;
    }
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    if (moduleBase == 0) {
        return;
    }
    void* saveSlotModel = ReadUiWidgetModelPtr(widget);
    if (saveSlotModel == nullptr) {
        return;
    }
    void* slotInfoHolder = nullptr;
    void* slotInfo = nullptr;
    if (!SafeRead(static_cast<const char*>(saveSlotModel) + 0x710U, &slotInfoHolder, sizeof(slotInfoHolder)) ||
        slotInfoHolder == nullptr ||
        !SafeRead(slotInfoHolder, &slotInfo, sizeof(slotInfo)) ||
        slotInfo == nullptr) {
        return;
    }
    std::int32_t slotIdx = -1;
    if (!SafeRead(static_cast<const char*>(slotInfo) + 0x40U, &slotIdx, sizeof(slotIdx)) ||
        slotIdx < 0 || slotIdx > 32) {
        return;
    }
    char key[32]{};
    sprintf_s(key, "AUTOSAVE%d", slotIdx);
    PurgaTier tier = g_purgaSlots.GetSlotTier(key);
    if (tier == PurgaTier::None) {
        sprintf_s(key, "GAME-AUTOSAVE%d", slotIdx);
        tier = g_purgaSlots.GetSlotTier(key);
    }
    if (tier == PurgaTier::None) {
        return;
    }
    static constexpr std::size_t kChildOffsets[2] = {0x270U, 0x278U};
    for (const std::size_t childOff : kChildOffsets) {
        void* holder = nullptr;
        void* childWidget = nullptr;
        if (!SafeRead(static_cast<const char*>(widget) + childOff, &holder, sizeof(holder)) ||
            holder == nullptr ||
            !SafeRead(static_cast<const char*>(holder) + 0x08U, &childWidget, sizeof(childWidget)) ||
            childWidget == nullptr) {
            continue;
        }
        void* textModel = ReadUiWidgetModelPtr(childWidget);
        if (textModel != nullptr) {
            TryRewriteDifficultyLabelPropSeh(moduleBase, static_cast<char*>(textModel) + 0x1D8U, tier, key);
        }
    }
}

void __fastcall SlotDetour_DiffSelectOnUpdated(void* eventData, void* widget) {
    auto original = reinterpret_cast<DiffSelectOnUpdatedFn>(g_trampolineDiffSelectUpd);
    if (original != nullptr) {
        original(eventData, widget);
    }
    if (widget == nullptr) {
        return;
    }
    std::uintptr_t moduleBase = g_cachedModuleBase;
    if (moduleBase == 0) {
        moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    }
    if (moduleBase == 0) {
        return;
    }
    void* widgetDecl = nullptr;
    const char* declNamePtr = nullptr;
    if (SafeRead(static_cast<const char*>(widget) + 0x20U, &widgetDecl, sizeof(widgetDecl)) &&
        widgetDecl != nullptr &&
        SafeRead(static_cast<const char*>(widgetDecl) + 0x08U, &declNamePtr, sizeof(declNamePtr)) &&
        declNamePtr != nullptr) {
        char declName[160]{};
        std::size_t n = 0;
        while (n + 1U < sizeof(declName)) {
            char ch = '\0';
            if (!SafeRead(declNamePtr + n, &ch, 1U)) {
                break;
            }
            declName[n++] = ch;
            if (ch == '\0') {
                break;
            }
        }
        declName[sizeof(declName) - 1U] = '\0';
        if (ContainsAsciiCaseInsensitive(declName, "dlc") ||
            ContainsAsciiCaseInsensitive(declName, "horde") ||
            ContainsAsciiCaseInsensitive(declName, "ripatorium")) {
            return;
        }
    }
    const PurgaTier tier = static_cast<PurgaTier>(g_lastUiDiffSelectTier.load(std::memory_order_relaxed));
    if (tier == PurgaTier::None) {
        return;
    }
    void* model = ReadUiWidgetModelPtr(widget);
    if (model != nullptr) {
        TryRewriteDifficultyLabelPropSeh(moduleBase, static_cast<char*>(model) + 0x1A0U, tier, "diffSelect");
    }
}

void __fastcall SlotDetour_CampaignComplete(void* widget) {
    auto original = reinterpret_cast<CampaignCompleteFn>(g_trampolineCampaignComplete);
    original(widget);

    const std::string activeSlot = ReadActiveSaveSlotName();
    PurgaTier tier = !activeSlot.empty() ? g_purgaSlots.GetSlotTier(activeSlot) : PurgaTier::None;
    if (tier == PurgaTier::None) {
        tier = static_cast<PurgaTier>(g_purgaTierActive.load(std::memory_order_relaxed));
    }

    if (tier != PurgaTier::None && widget != nullptr) {
        std::uintptr_t moduleBase = g_cachedModuleBase;
        if (moduleBase == 0) {
            moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        }
        void* holder = nullptr;
        void* childWidget = nullptr;
        if (moduleBase != 0 &&
            SafeRead(static_cast<const char*>(widget) + 0x258U, &holder, sizeof(holder)) &&
            holder != nullptr &&
            SafeRead(static_cast<const char*>(holder) + 0x08U, &childWidget, sizeof(childWidget)) &&
            childWidget != nullptr) {
            void* textModel = ReadUiWidgetModelPtr(childWidget);
            if (textModel != nullptr) {
                TryRewriteDifficultyLabelPropSeh(moduleBase, static_cast<char*>(textModel) + 0x1D8U, tier);
            }
        }
    }

    std::string mapName = ReadCurrentMapName();
    if (mapName.empty() || IsShellMapName(mapName)) {
        std::lock_guard lock(g_purgaLogMutex);
        if (!g_lastObservedMapName.empty()) {
            mapName = g_lastObservedMapName;
        }
    }

    const bool newlyUnlocked = g_purgaRewards.OnBaseCampaignCompleted(tier, mapName);
    wchar_t line[320]{};
    swprintf_s(line,
               L"[purga] CampaignComplete triggered slot='%S' tier=%d map='%S' -> newlyUnlocked=%d (hellwalker=%d, gold=%d)",
               activeSlot.empty() ? "(none)" : activeSlot.c_str(),
               static_cast<int>(tier),
               mapName.empty() ? "(unknown)" : mapName.c_str(),
               newlyUnlocked ? 1 : 0,
               g_purgaRewards.IsHellwalkerUnlocked() ? 1 : 0,
               g_purgaRewards.IsHellwalkerGoldUnlocked() ? 1 : 0);
    LogLine(line);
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

    if (twinToEmpower != nullptr && empoweredType >= 0 && g_purgaModeActive.load(std::memory_order_relaxed)) {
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

// --- Delayed Purga Twin Spawner (Zero Overlap / Zero Physics Launch) ---
struct EngineManagedPtr {
    std::uint32_t spawnId = kInvalidSpawnId;
    std::uint32_t pad = 0U;
    void* ptr = nullptr;
    void* prev = nullptr;
    void* next = nullptr;
};
static_assert(sizeof(EngineManagedPtr) == 0x20U, "EngineManagedPtr size mismatch");

struct PendingPurgaTwinSpawn {
    bool isEncounterSpawn = false;
    std::uint64_t worldGen = 0ULL;
    std::uint64_t queuedAtMs = 0ULL;
    EngineManagedPtr origAi{};
    EngineManagedPtr targetSpawner{};
    EngineManagedPtr encMgr{};
    EngineManagedPtr extraParam{};      // idTargetSpawnGroup* (enc spawn)
    EngineManagedPtr overrideSpawner{}; // idTarget_Spawn* (direct spawn)
    void* rawSpawnNotify = nullptr;     // non-managed interface ptr (direct spawn r8)
    std::int32_t spawnIndex = 0;
    std::uint8_t directFlag = 0U;
    std::uint64_t arg6 = 0ULL;
    std::uint64_t arg7 = 0ULL;
    bool isEmpowered = false;
    std::int32_t empoweredType = -1;
    bool isMoraleChampion = false;
    bool hasOrigPos = false;
    float origPos[3]{};
    float initialHp = -1.0F;
    bool spawnDataInitialized = false;
    alignas(16) std::uint8_t spawnDataBuf[kSpawnDataSize]{};
    char origDef[256]{};
    char origInst[256]{};
};

constexpr std::size_t kMaxPendingPurgaTwins = 32U;
std::mutex g_pendingTwinMutex;
std::vector<std::unique_ptr<PendingPurgaTwinSpawn>> g_pendingTwinSpawns;
std::atomic<std::size_t> g_pendingTwinCount{0U};

void UnlinkEngineManagedPtrSeh(std::uintptr_t moduleBase, EngineManagedPtr* mp) noexcept {
    if (mp == nullptr) {
        return;
    }
    using UnlinkFn = void(__fastcall*)(void* entity, void* managedPtr);
    __try {
        if (moduleBase != 0 && mp->ptr != nullptr &&
            (mp->spawnId & 0x0FFFFFFFU) != kInvalidSpawnId) {
            reinterpret_cast<UnlinkFn>(moduleBase + kManagedClassPtrUnlinkRva)(mp->ptr, mp);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    mp->spawnId = kInvalidSpawnId;
    mp->ptr = nullptr;
    mp->prev = nullptr;
    mp->next = nullptr;
}

bool CloneEncounterSpawnDataSeh(std::uintptr_t moduleBase,
                                void* dstBuf,
                                const void* srcPtr) noexcept {
    if (moduleBase == 0 || dstBuf == nullptr || srcPtr == nullptr) {
        return false;
    }
    using SpawnDataCtorFn = void*(__fastcall*)(void* self);
    using IdStrAssignFn = void(__fastcall*)(void* dst, const void* src);
    using IdListAssignFn = void(__fastcall*)(void* dst, const void* src);
    auto* dst = static_cast<std::uint8_t*>(dstBuf);
    const auto* src = static_cast<const std::uint8_t*>(srcPtr);
    __try {
        reinterpret_cast<SpawnDataCtorFn>(moduleBase + kSpawnDataCtorRva)(dst);

        std::memcpy(dst + 0x00, src + 0x00, 0x10U);
        std::memcpy(dst + 0x78, src + 0x78, 0x48U);
        std::memcpy(dst + 0xE0, src + 0xE0, 0x30U);
        std::memcpy(dst + 0x140, src + 0x140, 0x10U);

        const std::uint32_t sid10 = *reinterpret_cast<const std::uint32_t*>(src + 0x10);
        void* ent10 = *reinterpret_cast<void* const*>(src + 0x18);
        if (ent10 != nullptr && (sid10 & 0x0FFFFFFFU) != kInvalidSpawnId) {
            reinterpret_cast<ManagedPtrAssignFn>(moduleBase + kManagedClassPtrAssignRva)(
                dst + 0x10, ent10);
        }

        reinterpret_cast<IdStrAssignFn>(moduleBase + kIdStrAssignRva)(dst + 0x30, src + 0x30);
        reinterpret_cast<IdListAssignFn>(moduleBase + kIdListAssignRva)(dst + 0x60, src + 0x60);

        const std::uint32_t sidC0 = *reinterpret_cast<const std::uint32_t*>(src + 0xC0);
        void* entC0 = *reinterpret_cast<void* const*>(src + 0xC8);
        if (entC0 != nullptr && (sidC0 & 0x0FFFFFFFU) != kInvalidSpawnId) {
            reinterpret_cast<ManagedPtrAssignFn>(moduleBase + kManagedClassPtrAssignRva)(
                dst + 0xC0, entC0);
        }

        reinterpret_cast<IdStrAssignFn>(moduleBase + kIdStrAssignRva)(dst + 0x110, src + 0x110);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void DestroyEncounterSpawnDataSeh(std::uintptr_t moduleBase, void* dstBuf) noexcept {
    if (moduleBase == 0 || dstBuf == nullptr) {
        return;
    }
    using SpawnDataDtorFn = void(__fastcall*)(void* self);
    __try {
        reinterpret_cast<SpawnDataDtorFn>(moduleBase + kSpawnDataDtorRva)(dstBuf);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool GetEntityOriginSeh(std::uintptr_t moduleBase, void* entity, float outPos[3]) noexcept {
    if (moduleBase == 0 || entity == nullptr || outPos == nullptr) {
        return false;
    }
    outPos[0] = 0.0F;
    outPos[1] = 0.0F;
    outPos[2] = 0.0F;
    using PhysicsGetOriginFn = float*(__fastcall*)(void* physObj, float* outVec3, std::int32_t id);
    __try {
        void* stateBlock = *reinterpret_cast<void* const*>(static_cast<const char*>(entity) + 0x40);
        if (stateBlock == nullptr) {
            return false;
        }
        void* physObj = *reinterpret_cast<void* const*>(static_cast<const char*>(stateBlock) + 0x10);
        if (physObj == nullptr) {
            return false;
        }
        float tmp[4]{};
        float* res = reinterpret_cast<PhysicsGetOriginFn>(moduleBase + kPhysicsGetOriginRva)(
            physObj, tmp, 0);
        if (res == nullptr) {
            return false;
        }
        if (!std::isfinite(res[0]) || !std::isfinite(res[1]) || !std::isfinite(res[2])) {
            return false;
        }
        outPos[0] = res[0];
        outPos[1] = res[1];
        outPos[2] = res[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* PickAlternateSpawnerInGroupSeh(std::uintptr_t moduleBase,
                                     void* spawnGroup,
                                     void* primarySpawner,
                                     const float avoidPos[3],
                                     float minDistMeters) noexcept {
    if (moduleBase == 0 || spawnGroup == nullptr || primarySpawner == nullptr ||
        avoidPos == nullptr) {
        return nullptr;
    }
    std::uintptr_t primaryVtbl = 0;
    if (!SafeRead(primarySpawner, &primaryVtbl, sizeof(primaryVtbl)) ||
        !IsExeCodeAddress(moduleBase, primaryVtbl)) {
        return nullptr;
    }
    void* listBase = nullptr;
    std::int32_t listNum = 0;
    if (!SafeRead(static_cast<const char*>(spawnGroup) + kSpawnGroupSpawnersListOffset,
                  &listBase, sizeof(listBase)) ||
        !SafeRead(static_cast<const char*>(spawnGroup) + kSpawnGroupSpawnersNumOffset,
                  &listNum, sizeof(listNum)) ||
        listBase == nullptr || listNum <= 1) {
        return nullptr;
    }
    if (listNum > 64) {
        listNum = 64;
    }
    const float minDistSq = minDistMeters * minDistMeters;
    void* bestCand = nullptr;
    float bestDistSq = 1e30F;
    for (std::int32_t i = 0; i < listNum; ++i) {
        const auto* entry =
            static_cast<const char*>(listBase) + static_cast<std::size_t>(i) * kSpawnGroupEntryStride;
        std::uint32_t sid = kInvalidSpawnId;
        void* cand = nullptr;
        if (!SafeRead(entry, &sid, sizeof(sid)) ||
            !SafeRead(entry + 0x08, &cand, sizeof(cand))) {
            continue;
        }
        if (cand == nullptr || cand == primarySpawner || (sid & 0x0FFFFFFFU) == kInvalidSpawnId) {
            continue;
        }
        std::uintptr_t candVtbl = 0;
        if (!SafeRead(cand, &candVtbl, sizeof(candVtbl)) || candVtbl != primaryVtbl) {
            continue;
        }
        float pos[3]{};
        if (!GetEntityOriginSeh(moduleBase, cand, pos)) {
            continue;
        }
        const float dx = pos[0] - avoidPos[0];
        const float dy = pos[1] - avoidPos[1];
        const float d2 = dx * dx + dy * dy;
        if (d2 >= minDistSq && d2 < bestDistSq) {
            bestDistSq = d2;
            bestCand = cand;
        }
    }
    return bestCand;
}

void DestroyPendingTwinSpawnOnGameThread(std::uintptr_t moduleBase,
                                         PendingPurgaTwinSpawn& item) noexcept {
    UnlinkEngineManagedPtrSeh(moduleBase, &item.origAi);
    UnlinkEngineManagedPtrSeh(moduleBase, &item.targetSpawner);
    UnlinkEngineManagedPtrSeh(moduleBase, &item.encMgr);
    UnlinkEngineManagedPtrSeh(moduleBase, &item.extraParam);
    UnlinkEngineManagedPtrSeh(moduleBase, &item.overrideSpawner);
    if (item.spawnDataInitialized) {
        DestroyEncounterSpawnDataSeh(moduleBase, item.spawnDataBuf);
        item.spawnDataInitialized = false;
    }
}

void* ExecutePendingPurgaTwinSpawn(std::uintptr_t moduleBase,
                                   PendingPurgaTwinSpawn& item,
                                   bool preferAlternate,
                                   const float* curOrigPos,
                                   float movedMeters,
                                   const wchar_t* triggerReason) {
    void* primarySpawner = item.targetSpawner.ptr;
    if (primarySpawner == nullptr) {
        return nullptr;
    }
    if (item.isEncounterSpawn && (item.encMgr.ptr == nullptr || !item.spawnDataInitialized)) {
        return nullptr;
    }

    void* chosenSpawner = primarySpawner;
    bool usedAlternate = false;
    if (preferAlternate && item.isEncounterSpawn && item.extraParam.ptr != nullptr &&
        curOrigPos != nullptr) {
        void* alt = PickAlternateSpawnerInGroupSeh(
            moduleBase, item.extraParam.ptr, primarySpawner, curOrigPos, 2.5F);
        if (alt != nullptr) {
            chosenSpawner = alt;
            usedAlternate = true;
        }
    }

    tl_inPurgaTwinSpawn = true;
    const bool prevInEnc = tl_inEncounterSpawnAi;
    if (item.isEncounterSpawn) {
        tl_inEncounterSpawnAi = true;
    }

    std::int32_t savedMaxCount = 0;
    std::int32_t savedBoundsTest = 0;
    std::int32_t savedSpawnCount = 0;
    const bool swappedMax = SwapTargetSpawnerInt32Seh(
        chosenSpawner, kTargetSpawnMaxCountOffset, 0, &savedMaxCount);
    const bool swappedBounds = SwapTargetSpawnerInt32Seh(
        chosenSpawner, kTargetSpawnBoundsTestOffset, 0, &savedBoundsTest);
    const bool hasSavedSpawnCount = SafeRead(
        static_cast<const char*>(chosenSpawner) + kTargetSpawnCountOffset,
        &savedSpawnCount, sizeof(savedSpawnCount));

    void* twinAi = nullptr;
    if (item.isEncounterSpawn) {
        twinAi = CallSpawnAiInternalSeh(
            g_trampolineSpawnAi, item.encMgr.ptr, item.spawnDataBuf,
            chosenSpawner, item.extraParam.ptr, 0ULL, item.arg6, item.arg7);
    } else {
        twinAi = CallTargetSpawnEntitySeh(
            g_trampolineTargetSpawn, chosenSpawner, item.spawnIndex,
            item.rawSpawnNotify, item.overrideSpawner.ptr, item.directFlag);
    }

    if (swappedBounds) {
        RestoreTargetSpawnerInt32Seh(chosenSpawner, kTargetSpawnBoundsTestOffset, savedBoundsTest);
    }
    if (swappedMax) {
        RestoreTargetSpawnerInt32Seh(chosenSpawner, kTargetSpawnMaxCountOffset, savedMaxCount);
    }
    if (hasSavedSpawnCount) {
        RestoreTargetSpawnerInt32Seh(chosenSpawner, kTargetSpawnCountOffset, savedSpawnCount);
    }
    if (!usedAlternate && item.origAi.ptr != nullptr) {
        CallManagedPtrAssignSeh(moduleBase,
                                static_cast<char*>(chosenSpawner) + kTargetSpawnLastEntityOffset,
                                item.origAi.ptr);
    }

    tl_inEncounterSpawnAi = prevInEnc;
    tl_inPurgaTwinSpawn = false;

    const std::uint64_t nowMs = GetTickCount64();
    const std::uint64_t elapsedMs = (nowMs >= item.queuedAtMs) ? (nowMs - item.queuedAtMs) : 0ULL;

    if (twinAi != nullptr) {
        if (item.origAi.ptr != nullptr) {
            const std::uint32_t origHandle = GetEntityHandleSeh(item.origAi.ptr);
            const std::uint32_t twinHandle = GetEntityHandleSeh(twinAi);
            g_purgaTwins.RegisterPair(item.origAi.ptr, twinAi, item.origDef,
                                      item.isEncounterSpawn ? item.encMgr.ptr : nullptr,
                                      item.isMoraleChampion, origHandle, twinHandle);
        }
        if (item.isEmpowered && item.empoweredType >= 0 && item.encMgr.ptr != nullptr) {
            const bool empOk = CallApplyEmpoweredUpgradeSeh(
                moduleBase, item.encMgr.ptr, twinAi, item.empoweredType);
            wchar_t empLine[192]{};
            swprintf_s(empLine,
                       L"[purga] ApplyEmpoweredUpgrade(type=%d) on delayed twin=0x%llX -> %s",
                       item.empoweredType,
                       static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(twinAi)),
                       empOk ? L"OK" : L"FAILED");
            LogLine(empLine);
        }
        if (item.isMoraleChampion && item.encMgr.ptr != nullptr) {
            std::uint8_t shieldBroken = 0U;
            if (SafeRead(static_cast<const char*>(item.encMgr.ptr) + kEncMoraleShieldBrokenOffset,
                         &shieldBroken, sizeof(shieldBroken))) {
                const bool wantShieldOn = (shieldBroken == 0U);
                const bool synced =
                    CallSetChampionShieldSeh(moduleBase, item.encMgr.ptr, wantShieldOn, twinAi);
                wchar_t shLine[224]{};
                swprintf_s(shLine,
                           L"[purga-morale] synced leader_armor %s on delayed twin=0x%p (shieldBroken=%u, ok=%d)",
                           wantShieldOn ? L"ON" : L"OFF",
                           twinAi,
                           static_cast<unsigned>(shieldBroken),
                           synced ? 1 : 0);
                LogLine(shLine);
            }
        }
        char twinInst[256]{};
        CallEntityGetNameSeh(twinAi, twinInst, sizeof(twinInst));
        const unsigned count = g_purgaTwinsSpawned.fetch_add(1, std::memory_order_relaxed) + 1U;
        wchar_t line[448]{};
        swprintf_s(line,
                   L"[purga] twin #%u spawned (%s, delay=%llums, moved=%.1fm, alt=%d, why=%s)! "
                   L"def='%S' orig='%S' twin='%S' empowered=%d",
                   count,
                   item.isEncounterSpawn ? L"enc" : L"direct",
                   static_cast<unsigned long long>(elapsedMs),
                   static_cast<double>(movedMeters),
                   usedAlternate ? 1 : 0,
                   triggerReason != nullptr ? triggerReason : L"ready",
                   item.origDef[0] ? item.origDef : "(none)",
                   item.origInst[0] ? item.origInst : "(unnamed)",
                   twinInst[0] ? twinInst : "(unnamed)",
                   item.isEmpowered ? 1 : 0);
        LogLine(line);
    } else {
        wchar_t line[352]{};
        swprintf_s(line,
                   L"[purga] delayed twin spawn returned null (%s, delay=%llums, why=%s) for def='%S' orig='%S'",
                   item.isEncounterSpawn ? L"enc" : L"direct",
                   static_cast<unsigned long long>(elapsedMs),
                   triggerReason != nullptr ? triggerReason : L"ready",
                   item.origDef[0] ? item.origDef : "(none)",
                   item.origInst[0] ? item.origInst : "(unnamed)");
        LogLine(line);
    }
    return twinAi;
}

void FlushPendingTwinForEntityOnGameThread(void* aiEntity, const wchar_t* reason) {
    if (aiEntity == nullptr || g_pendingTwinCount.load(std::memory_order_relaxed) == 0U) {
        return;
    }
    std::unique_ptr<PendingPurgaTwinSpawn> matched;
    {
        std::lock_guard lock(g_pendingTwinMutex);
        for (auto it = g_pendingTwinSpawns.begin(); it != g_pendingTwinSpawns.end(); ++it) {
            if (*it != nullptr && (*it)->origAi.ptr == aiEntity) {
                matched = std::move(*it);
                g_pendingTwinSpawns.erase(it);
                g_pendingTwinCount.store(g_pendingTwinSpawns.size(), std::memory_order_relaxed);
                break;
            }
        }
    }
    if (matched == nullptr) {
        return;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const std::uint64_t curGen = g_worldGeneration.load(std::memory_order_relaxed);
    if (matched->worldGen == curGen &&
        g_storyModeActive.load(std::memory_order_relaxed) &&
        g_purgaModeActive.load(std::memory_order_relaxed)) {
        float curPos[3]{};
        const bool hasCurPos = GetEntityOriginSeh(moduleBase, aiEntity, curPos);
        float movedMeters = 0.0F;
        if (hasCurPos && matched->hasOrigPos) {
            const float dx = curPos[0] - matched->origPos[0];
            const float dy = curPos[1] - matched->origPos[1];
            movedMeters = std::sqrt(dx * dx + dy * dy);
        }
        ExecutePendingPurgaTwinSpawn(
            moduleBase, *matched, true, hasCurPos ? curPos : nullptr, movedMeters,
            reason != nullptr ? reason : L"early_flush");
    }
    DestroyPendingTwinSpawnOnGameThread(moduleBase, *matched);
}

void PumpPendingPurgaTwinSpawnsOnGameThread() {
    if (g_pendingTwinCount.load(std::memory_order_relaxed) == 0U || tl_inPurgaTwinSpawn) {
        return;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const std::uint64_t curGen = g_worldGeneration.load(std::memory_order_relaxed);
    const std::uint64_t nowMs = GetTickCount64();
    const bool allowActive =
        g_storyModeActive.load(std::memory_order_relaxed) &&
        g_purgaModeActive.load(std::memory_order_relaxed);

    struct ReadySpawn {
        std::unique_ptr<PendingPurgaTwinSpawn> item;
        bool shouldSpawn = false;
        bool preferAlternate = false;
        bool hasCurPos = false;
        float curPos[3]{};
        float movedMeters = 0.0F;
        const wchar_t* reason = L"drop";
    };
    std::vector<ReadySpawn> ready;

    {
        std::lock_guard lock(g_pendingTwinMutex);
        auto it = g_pendingTwinSpawns.begin();
        while (it != g_pendingTwinSpawns.end()) {
            PendingPurgaTwinSpawn* p = it->get();
            if (p == nullptr) {
                it = g_pendingTwinSpawns.erase(it);
                continue;
            }
            if (!allowActive || p->worldGen != curGen ||
                p->targetSpawner.ptr == nullptr ||
                (p->isEncounterSpawn && p->encMgr.ptr == nullptr)) {
                ready.push_back(ReadySpawn{std::move(*it), false, false, false, {}, 0.0F, L"stale"});
                it = g_pendingTwinSpawns.erase(it);
                continue;
            }

            const std::uint64_t elapsedMs =
                (nowMs >= p->queuedAtMs) ? (nowMs - p->queuedAtMs) : 0ULL;
            void* origPtr = p->origAi.ptr;
            const bool origAlive = (origPtr != nullptr) && IsTwinAliveLive(origPtr);

            if (p->isEncounterSpawn && p->encMgr.ptr != nullptr) {
                std::int32_t encState = 0;
                if (SafeRead(static_cast<const char*>(p->encMgr.ptr) + kEncStateOffset,
                             &encState, sizeof(encState))) {
                    if (encState <= 0 || encState == 4 || encState == 7) {
                        ready.push_back(ReadySpawn{std::move(*it), false, false, false, {}, 0.0F, L"enc_ended"});
                        it = g_pendingTwinSpawns.erase(it);
                        continue;
                    }
                    if (encState == 6) {
                        // Encounter paused (e.g. player stepped outside open-field trigger).
                        if (!origAlive) {
                            ready.push_back(ReadySpawn{std::move(*it), false, false, false, {}, 0.0F, L"enc_paused_removed"});
                            it = g_pendingTwinSpawns.erase(it);
                            continue;
                        }
                        ++it;
                        continue;
                    }
                }
            }

            float curPos[3]{};
            const bool hasCurPos = (origPtr != nullptr) &&
                                   GetEntityOriginSeh(moduleBase, origPtr, curPos) &&
                                   IsNonZeroOrigin(curPos);
            if (hasCurPos && !p->hasOrigPos) {
                p->origPos[0] = curPos[0];
                p->origPos[1] = curPos[1];
                p->origPos[2] = curPos[2];
                p->hasOrigPos = true;
            }

            float movedXY = 0.0F;
            if (hasCurPos && p->hasOrigPos) {
                const float dx = curPos[0] - p->origPos[0];
                const float dy = curPos[1] - p->origPos[1];
                movedXY = std::sqrt(dx * dx + dy * dy);
            } else if (!p->hasOrigPos && elapsedMs >= kPurgaTwinMinDelayMs) {
                movedXY = kPurgaTwinClearanceMeters;
            }

            bool tookDamage = false;
            if (origAlive && origPtr != nullptr) {
                float curHp = -1.0F;
                float maxHp = -1.0F;
                if (SafeRead(static_cast<const char*>(origPtr) + BurnEngine::kHealthFieldOffset,
                             &curHp, sizeof(curHp)) &&
                    SafeRead(static_cast<const char*>(origPtr) + BurnEngine::kMaxHealthFieldOffset,
                             &maxHp, sizeof(maxHp)) &&
                    std::isfinite(curHp) && std::isfinite(maxHp) && maxHp > 0.0F) {
                    if (p->initialHp <= 0.0F) {
                        p->initialHp = maxHp;
                    }
                    tookDamage = (curHp < p->initialHp - 1.0F);
                }
            }

            PurgaDelayedSpawnState st{};
            st.elapsedMs = elapsedMs;
            st.movedDistXY = movedXY;
            st.origAlive = origAlive;
            st.origTookDamage = tookDamage;
            const PurgaDelayedSpawnAction dec = EvaluatePurgaDelayedSpawn(st);

            if (dec == PurgaDelayedSpawnAction::Wait) {
                ++it;
                continue;
            }
            if (dec == PurgaDelayedSpawnAction::DropExpired) {
                ready.push_back(ReadySpawn{std::move(*it), false, false, false, {}, movedXY, L"expired"});
                it = g_pendingTwinSpawns.erase(it);
                continue;
            }
            const bool preferAlt = (dec == PurgaDelayedSpawnAction::SpawnPreferAlternate);
            const wchar_t* why = !origAlive
                                     ? L"orig_dead"
                                     : (preferAlt ? L"combat_pinned" : L"cleared_spawner");
            ReadySpawn rs{};
            rs.item = std::move(*it);
            rs.shouldSpawn = true;
            rs.preferAlternate = preferAlt;
            rs.hasCurPos = hasCurPos;
            if (hasCurPos) {
                rs.curPos[0] = curPos[0];
                rs.curPos[1] = curPos[1];
                rs.curPos[2] = curPos[2];
            }
            rs.movedMeters = movedXY;
            rs.reason = why;
            ready.push_back(std::move(rs));
            it = g_pendingTwinSpawns.erase(it);
        }
        g_pendingTwinCount.store(g_pendingTwinSpawns.size(), std::memory_order_relaxed);
    }

    for (auto& rs : ready) {
        if (rs.item == nullptr) {
            continue;
        }
        if (rs.shouldSpawn) {
            ExecutePendingPurgaTwinSpawn(
                moduleBase, *rs.item, rs.preferAlternate,
                rs.hasCurPos ? rs.curPos : nullptr, rs.movedMeters, rs.reason);
        }
        DestroyPendingTwinSpawnOnGameThread(moduleBase, *rs.item);
    }
}

// --- Purga Mode v4 Extra Wave ("Una Tanda Mas") Runtime ---
struct RecordedWaveTemplate {
    std::uint64_t aiTypeMask = 0ULL;
    std::string groupLabel;
    bool isHeavy = false;
    EngineManagedPtr targetSpawner{};
    EngineManagedPtr extraParam{};
    std::uint64_t arg6 = 0ULL;
    std::uint64_t arg7 = 0ULL;
    bool spawnDataInitialized = false;
    alignas(16) std::uint8_t spawnDataBuf[kSpawnDataSize]{};
    char defName[128]{};
};

struct SpawnedAiMeta {
    void* aiPtr = nullptr;
    std::uint64_t aiTypeMask = 0ULL;
    std::string groupLabel;
};

constexpr std::size_t kPurgaExtraWaveMaxSpawnMetaPerEnc = 96U;

struct EncounterWaveRecord {
    std::uint64_t worldGen = 0ULL;
    EngineManagedPtr encMgr{};
    bool extraWaveInjected = false;
    std::vector<std::unique_ptr<RecordedWaveTemplate>> templates;
    std::vector<SpawnedAiMeta> spawnedMeta;
};

struct PendingExtraWaveSpawn {
    std::uint64_t worldGen = 0ULL;
    std::uint64_t readyAtMs = 0ULL;
    std::uint64_t queuedAtMs = 0ULL;
    EngineManagedPtr encMgr{};
    EngineManagedPtr targetSpawner{};
    EngineManagedPtr extraParam{};
    std::uint64_t arg6 = 0ULL;
    std::uint64_t arg7 = 0ULL;
    bool spawnDataInitialized = false;
    alignas(16) std::uint8_t spawnDataBuf[kSpawnDataSize]{};
    char defName[128]{};
};

constexpr std::size_t kMaxTrackedWaveEncounters = 64U;
constexpr std::size_t kMaxPendingExtraWaveSpawns = 64U;
std::mutex g_purgaWaveMutex;
std::vector<std::unique_ptr<EncounterWaveRecord>> g_encounterWaveRecords;
std::vector<std::unique_ptr<PendingExtraWaveSpawn>> g_pendingExtraWaveSpawns;
std::atomic<std::size_t> g_pendingExtraWaveCount{0U};
std::atomic<unsigned> g_purgaExtraWavesTriggered{0U};
std::atomic<unsigned> g_purgaExtraWaveDemonsSpawned{0U};

void DestroyRecordedWaveTemplateOnGameThread(std::uintptr_t moduleBase,
                                             RecordedWaveTemplate& t) noexcept {
    UnlinkEngineManagedPtrSeh(moduleBase, &t.targetSpawner);
    UnlinkEngineManagedPtrSeh(moduleBase, &t.extraParam);
    if (t.spawnDataInitialized) {
        DestroyEncounterSpawnDataSeh(moduleBase, t.spawnDataBuf);
        t.spawnDataInitialized = false;
    }
}

void DestroyEncounterWaveRecordOnGameThread(std::uintptr_t moduleBase,
                                            EncounterWaveRecord& rec) noexcept {
    UnlinkEngineManagedPtrSeh(moduleBase, &rec.encMgr);
    for (auto& tmpl : rec.templates) {
        if (tmpl != nullptr) {
            DestroyRecordedWaveTemplateOnGameThread(moduleBase, *tmpl);
        }
    }
    rec.templates.clear();
}

void DestroyPendingExtraWaveSpawnOnGameThread(std::uintptr_t moduleBase,
                                              PendingExtraWaveSpawn& item) noexcept {
    UnlinkEngineManagedPtrSeh(moduleBase, &item.encMgr);
    UnlinkEngineManagedPtrSeh(moduleBase, &item.targetSpawner);
    UnlinkEngineManagedPtrSeh(moduleBase, &item.extraParam);
    if (item.spawnDataInitialized) {
        DestroyEncounterSpawnDataSeh(moduleBase, item.spawnDataBuf);
        item.spawnDataInitialized = false;
    }
}

bool ReadIdStrDataCStrSeh(const void* idStrAddr, char* outBuf, std::size_t outCap) noexcept {
    if (idStrAddr == nullptr || outBuf == nullptr || outCap < 2U) {
        return false;
    }
    outBuf[0] = '\0';
    const char* ptr = nullptr;
    if (!SafeRead(idStrAddr, &ptr, sizeof(ptr)) || ptr == nullptr) {
        return false;
    }
    __try {
        std::size_t i = 0;
        while (i + 1U < outCap && ptr[i] != '\0') {
            const auto ch = static_cast<unsigned char>(ptr[i]);
            if (ch < 0x20U || ch > 0x7EU) {
                outBuf[0] = '\0';
                return false;
            }
            outBuf[i] = ptr[i];
            ++i;
        }
        outBuf[i] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outBuf[0] = '\0';
        return false;
    }
}

bool IsEntityInWaitListSeh(void* waitObj, void* aiEntity) noexcept {
    if (waitObj == nullptr || aiEntity == nullptr) {
        return false;
    }
    void* listBase = nullptr;
    std::int32_t listNum = 0;
    if (!SafeRead(static_cast<const char*>(waitObj) + kWaitAiRemListPtrOffset,
                  &listBase, sizeof(listBase)) ||
        !SafeRead(static_cast<const char*>(waitObj) + kWaitAiRemListNumOffset,
                  &listNum, sizeof(listNum)) ||
        listBase == nullptr || listNum <= 0) {
        return false;
    }
    if (listNum > 128) {
        listNum = 128;
    }
    for (std::int32_t i = 0; i < listNum; ++i) {
        void* entryAi = nullptr;
        const auto* entry =
            static_cast<const char*>(listBase) + static_cast<std::size_t>(i) * kSpawnDataSize;
        if (SafeRead(entry + 0x18U, &entryAi, sizeof(entryAi)) && entryAi == aiEntity) {
            return true;
        }
    }
    return false;
}

void* SpawnExtraWaveDemonOnGameThread(std::uintptr_t moduleBase,
                                      void* encMgr,
                                      void* spawnDataBuf,
                                      void* targetSpawner,
                                      void* extraParam,
                                      std::uint64_t arg6,
                                      std::uint64_t arg7) noexcept {
    if (encMgr == nullptr || spawnDataBuf == nullptr || targetSpawner == nullptr) {
        return nullptr;
    }
    // Guarantee an extra-wave demon can NEVER flag itself as a Morale Champion.
    static_cast<std::uint8_t*>(spawnDataBuf)[kSpawnDataIsMoraleChampionOffset] = 0U;

    const bool prevExtra = tl_inPurgaExtraWaveSpawn;
    const bool prevTwin = tl_inPurgaTwinSpawn;
    const bool prevInEnc = tl_inEncounterSpawnAi;
    tl_inPurgaExtraWaveSpawn = true;
    tl_inPurgaTwinSpawn = true;
    tl_inEncounterSpawnAi = true;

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

    void* spawned = CallSpawnAiInternalSeh(
        g_trampolineSpawnAi, encMgr, spawnDataBuf, targetSpawner, extraParam, 0ULL, arg6, arg7);

    if (swappedBounds) {
        RestoreTargetSpawnerInt32Seh(targetSpawner, kTargetSpawnBoundsTestOffset, savedBoundsTest);
    }
    if (swappedMax) {
        RestoreTargetSpawnerInt32Seh(targetSpawner, kTargetSpawnMaxCountOffset, savedMaxCount);
    }
    if (hasSavedSpawnCount) {
        RestoreTargetSpawnerInt32Seh(targetSpawner, kTargetSpawnCountOffset, savedSpawnCount);
    }

    tl_inEncounterSpawnAi = prevInEnc;
    tl_inPurgaTwinSpawn = prevTwin;
    tl_inPurgaExtraWaveSpawn = prevExtra;
    (void)moduleBase;
    return spawned;
}

void RecordPurgaExtraWaveTemplateOnGameThread(std::uintptr_t moduleBase,
                                              void* encMgr,
                                              const void* spawnData,
                                              void* targetSpawner,
                                              void* extraParam,
                                              std::uint64_t arg6,
                                              std::uint64_t arg7,
                                              const char* defName) {
    if (moduleBase == 0 || encMgr == nullptr || spawnData == nullptr ||
        targetSpawner == nullptr || defName == nullptr || defName[0] == '\0') {
        return;
    }
    const std::uint64_t curGen = g_worldGeneration.load(std::memory_order_relaxed);
    std::uint64_t aiTypeMask = 0ULL;
    SafeRead(static_cast<const char*>(spawnData) + kSpawnDataAiTypeOffset,
             &aiTypeMask, sizeof(aiTypeMask));
    char labelBuf[128]{};
    ReadIdStrDataCStrSeh(static_cast<const char*>(spawnData) + kSpawnDataGroupLabelPtrOffset,
                         labelBuf, sizeof(labelBuf));

    // Quick lock check before doing engine clones: skip if encounter already
    // injected its extra tanda or already hit the per-encounter template cap.
    {
        std::lock_guard lock(g_purgaWaveMutex);
        for (const auto& rec : g_encounterWaveRecords) {
            if (rec != nullptr && rec->worldGen == curGen && rec->encMgr.ptr == encMgr) {
                if (rec->extraWaveInjected ||
                    rec->templates.size() >= kPurgaExtraWaveMaxRecordedPerEnc) {
                    return;
                }
                break;
            }
        }
    }

    auto tmpl = std::make_unique<RecordedWaveTemplate>();
    tmpl->aiTypeMask = aiTypeMask;
    tmpl->groupLabel = labelBuf;
    tmpl->isHeavy = IsPurgaExtraWaveHeavyDemon(defName);
    tmpl->arg6 = arg6;
    tmpl->arg7 = arg7;
    strncpy_s(tmpl->defName, sizeof(tmpl->defName), defName, _TRUNCATE);

    const bool cloned = CloneEncounterSpawnDataSeh(moduleBase, tmpl->spawnDataBuf, spawnData);
    tmpl->spawnDataInitialized = cloned;
    if (cloned) {
        tmpl->spawnDataBuf[kSpawnDataIsMoraleChampionOffset] = 0U;
    }
    const bool linkedSpw = CallManagedPtrAssignSeh(moduleBase, &tmpl->targetSpawner, targetSpawner);
    if (extraParam != nullptr) {
        CallManagedPtrAssignSeh(moduleBase, &tmpl->extraParam, extraParam);
    }
    if (!cloned || !linkedSpw) {
        DestroyRecordedWaveTemplateOnGameThread(moduleBase, *tmpl);
        return;
    }

    std::vector<std::unique_ptr<EncounterWaveRecord>> evicted;
    {
        std::lock_guard lock(g_purgaWaveMutex);
        EncounterWaveRecord* targetRec = nullptr;
        for (auto& rec : g_encounterWaveRecords) {
            if (rec != nullptr && rec->worldGen == curGen && rec->encMgr.ptr == encMgr) {
                targetRec = rec.get();
                break;
            }
        }
        if (targetRec == nullptr) {
            while (g_encounterWaveRecords.size() >= kMaxTrackedWaveEncounters) {
                evicted.push_back(std::move(g_encounterWaveRecords.front()));
                g_encounterWaveRecords.erase(g_encounterWaveRecords.begin());
            }
            auto newRec = std::make_unique<EncounterWaveRecord>();
            newRec->worldGen = curGen;
            if (!CallManagedPtrAssignSeh(moduleBase, &newRec->encMgr, encMgr)) {
                DestroyEncounterWaveRecordOnGameThread(moduleBase, *newRec);
                DestroyRecordedWaveTemplateOnGameThread(moduleBase, *tmpl);
                return;
            }
            targetRec = newRec.get();
            g_encounterWaveRecords.push_back(std::move(newRec));
        }
        if (targetRec->extraWaveInjected ||
            targetRec->templates.size() >= kPurgaExtraWaveMaxRecordedPerEnc) {
            DestroyRecordedWaveTemplateOnGameThread(moduleBase, *tmpl);
        } else {
            targetRec->templates.push_back(std::move(tmpl));
        }
    }

    for (auto& rec : evicted) {
        if (rec != nullptr) {
            DestroyEncounterWaveRecordOnGameThread(moduleBase, *rec);
        }
    }
}

bool IsEncounterRunningLive(void* encMgr) noexcept {
    if (encMgr == nullptr) {
        return false;
    }
    std::int32_t encState = 0;
    if (!SafeRead(static_cast<const char*>(encMgr) + kEncStateOffset, &encState, sizeof(encState))) {
        return false;
    }
    return encState > 0 && encState != 4 && encState != 6 && encState != 7;
}

void RecordPurgaEncounterSpawnMetaOnGameThread(std::uintptr_t moduleBase,
                                               void* encMgr,
                                               void* spawnedAi,
                                               const void* spawnData) {
    if (moduleBase == 0 || encMgr == nullptr || spawnedAi == nullptr || spawnData == nullptr) {
        return;
    }
    const std::uint64_t curGen = g_worldGeneration.load(std::memory_order_relaxed);
    std::uint64_t aiTypeMask = 0ULL;
    SafeRead(static_cast<const char*>(spawnData) + kSpawnDataAiTypeOffset,
             &aiTypeMask, sizeof(aiTypeMask));
    char labelBuf[128]{};
    ReadIdStrDataCStrSeh(static_cast<const char*>(spawnData) + kSpawnDataGroupLabelPtrOffset,
                         labelBuf, sizeof(labelBuf));

    std::vector<std::unique_ptr<EncounterWaveRecord>> evicted;
    {
        std::lock_guard lock(g_purgaWaveMutex);
        EncounterWaveRecord* targetRec = nullptr;
        for (auto& rec : g_encounterWaveRecords) {
            if (rec != nullptr && rec->worldGen == curGen && rec->encMgr.ptr == encMgr) {
                targetRec = rec.get();
                break;
            }
        }
        if (targetRec == nullptr) {
            while (g_encounterWaveRecords.size() >= kMaxTrackedWaveEncounters) {
                evicted.push_back(std::move(g_encounterWaveRecords.front()));
                g_encounterWaveRecords.erase(g_encounterWaveRecords.begin());
            }
            auto newRec = std::make_unique<EncounterWaveRecord>();
            newRec->worldGen = curGen;
            if (!CallManagedPtrAssignSeh(moduleBase, &newRec->encMgr, encMgr)) {
                DestroyEncounterWaveRecordOnGameThread(moduleBase, *newRec);
                return;
            }
            targetRec = newRec.get();
            g_encounterWaveRecords.push_back(std::move(newRec));
        }
        if (!targetRec->extraWaveInjected &&
            targetRec->spawnedMeta.size() < kPurgaExtraWaveMaxSpawnMetaPerEnc) {
            SpawnedAiMeta sm{};
            sm.aiPtr = spawnedAi;
            sm.aiTypeMask = aiTypeMask;
            sm.groupLabel = labelBuf;
            targetRec->spawnedMeta.push_back(std::move(sm));
        }
    }
    for (auto& rec : evicted) {
        if (rec != nullptr) {
            DestroyEncounterWaveRecordOnGameThread(moduleBase, *rec);
        }
    }
}

void TryTriggerPurgaExtraWaveOnKillOnGameThread(std::uintptr_t moduleBase,
                                                void* encMgr,
                                                void* killedAi) {
    if (moduleBase == 0 || encMgr == nullptr || killedAi == nullptr) {
        return;
    }
    void* globalEncMgr = g_lastGlobalEncMgr.load(std::memory_order_relaxed);
    if (globalEncMgr == nullptr || !IsLocalPlayerAliveLive() || !IsEncounterRunningLive(encMgr)) {
        return;
    }
    // Never inject an extra tanda if a Morale Captain is already dead/ending,
    // or if this kill IS the Morale Champion or a tracked Purga twin itself
    // (fixes waitAIRemaining(ANY, 0, "") triggering an extra fodder tanda on boss death).
    std::uint8_t captainDead = 0U;
    if (SafeRead(static_cast<const char*>(encMgr) + kEncMoraleCaptainDeadOffset,
                 &captainDead, sizeof(captainDead)) &&
        captainDead != 0U) {
        return;
    }
    void* moraleChampA = nullptr;
    void* moraleChampB = nullptr;
    SafeRead(static_cast<const char*>(encMgr) + kEncMoraleChampionRawPtrOffset,
             &moraleChampA, sizeof(moraleChampA));
    SafeRead(static_cast<const char*>(encMgr) + kEncMoraleSpawnDataOffset + 0x18U,
             &moraleChampB, sizeof(moraleChampB));
    if (killedAi == moraleChampA || killedAi == moraleChampB ||
        g_purgaTwins.IsTrackedTwin(killedAi)) {
        return;
    }

    const std::uint64_t curGen = g_worldGeneration.load(std::memory_order_relaxed);

    // Snapshot lightweight metadata of recorded templates + killed AI metadata.
    std::vector<PurgaWaveTemplateMeta> meta;
    bool killedHasMeta = false;
    std::uint64_t killedTypeMask = 0ULL;
    std::string killedGroupLabel;
    {
        std::lock_guard lock(g_purgaWaveMutex);
        for (const auto& rec : g_encounterWaveRecords) {
            if (rec != nullptr && rec->worldGen == curGen && rec->encMgr.ptr == encMgr) {
                if (rec->extraWaveInjected || rec->templates.empty()) {
                    return;
                }
                meta.reserve(rec->templates.size());
                for (const auto& t : rec->templates) {
                    if (t != nullptr && t->spawnDataInitialized && t->targetSpawner.ptr != nullptr) {
                        PurgaWaveTemplateMeta m{};
                        m.aiTypeMask = t->aiTypeMask;
                        m.groupLabel = t->groupLabel;
                        m.targetSpawner = t->targetSpawner.ptr;
                        m.isHeavy = t->isHeavy;
                        meta.push_back(std::move(m));
                    } else {
                        meta.push_back(PurgaWaveTemplateMeta{});
                    }
                }
                for (auto it = rec->spawnedMeta.rbegin(); it != rec->spawnedMeta.rend(); ++it) {
                    if (it->aiPtr == killedAi) {
                        killedHasMeta = true;
                        killedTypeMask = it->aiTypeMask;
                        killedGroupLabel = it->groupLabel;
                        break;
                    }
                }
                break;
            }
        }
    }
    if (meta.empty()) {
        return;
    }

    // Inspect active wait objects on encMgr (+0xA60, count +0xA68), recursing
    // through WaitMultipleConditions (0x0361B318, children at +0xB0/+0xB8) to
    // inspect both WaitAIRemaining (0x0361B750) and WaitKillCount (0x0361B5E8).
    void* waitListBase = nullptr;
    std::int32_t waitListNum = 0;
    if (!SafeRead(static_cast<const char*>(encMgr) + kEncWaitListPtrOffset,
                  &waitListBase, sizeof(waitListBase)) ||
        !SafeRead(static_cast<const char*>(encMgr) + kEncWaitListNumOffset,
                  &waitListNum, sizeof(waitListNum)) ||
        waitListBase == nullptr || waitListNum <= 0) {
        return;
    }
    if (waitListNum > 32) {
        waitListNum = 32;
    }

    const std::uintptr_t waitAiRemVtbl = moduleBase + kWaitAIRemainingVtableRva;
    const std::uintptr_t waitMultiVtbl = moduleBase + kWaitMultipleConditionsVtableRva;
    const std::uintptr_t waitKillCountVtbl = moduleBase + kWaitKillCountVtableRva;
    PurgaExtraWavePlan chosenPlan{};
    char chosenLabel[128]{};
    std::int32_t chosenCurCount = 0;
    std::int32_t chosenTargetCount = 0;
    const wchar_t* chosenKind = L"waitAiRem";

    auto inspectWaitObj = [&](auto&& self, void* waitObj, int depth, bool fromMulti) -> bool {
        if (waitObj == nullptr || depth > 4) {
            return false;
        }
        std::uintptr_t vtbl = 0;
        if (!SafeRead(waitObj, &vtbl, sizeof(vtbl))) {
            return false;
        }
        if (vtbl == waitMultiVtbl) {
            void* childListBase = nullptr;
            std::int32_t childListNum = 0;
            if (!SafeRead(static_cast<const char*>(waitObj) + kWaitMultiChildrenPtrOffset,
                          &childListBase, sizeof(childListBase)) ||
                !SafeRead(static_cast<const char*>(waitObj) + kWaitMultiChildrenNumOffset,
                          &childListNum, sizeof(childListNum)) ||
                childListBase == nullptr || childListNum <= 0) {
                return false;
            }
            if (childListNum > 16) {
                childListNum = 16;
            }
            for (std::int32_t ci = 0; ci < childListNum; ++ci) {
                void* childObj = nullptr;
                if (SafeRead(static_cast<const char*>(childListBase) +
                                 static_cast<std::size_t>(ci) * 8U,
                             &childObj, sizeof(childObj)) &&
                    childObj != nullptr) {
                    if (self(self, childObj, depth + 1, true)) {
                        return true;
                    }
                }
            }
            return false;
        }
        if (vtbl == waitAiRemVtbl) {
            std::int32_t curCount = 0;
            std::int32_t targetRem = 0;
            if (!SafeRead(static_cast<const char*>(waitObj) + kWaitAiRemListNumOffset,
                          &curCount, sizeof(curCount)) ||
                !SafeRead(static_cast<const char*>(waitObj) + kWaitAiRemTargetCountOffset,
                          &targetRem, sizeof(targetRem))) {
                return false;
            }
            const bool inList = IsEntityInWaitListSeh(waitObj, killedAi);
            if (!ShouldTriggerPurgaExtraWaveOnKill(false, inList, curCount, targetRem)) {
                return false;
            }
            std::uint64_t waitMask = 0ULL;
            SafeRead(static_cast<const char*>(waitObj) + kWaitAiRemSpawnMaskOffset,
                     &waitMask, sizeof(waitMask));
            char labelBuf[128]{};
            ReadIdStrDataCStrSeh(static_cast<const char*>(waitObj) + kWaitAiRemGroupLabelPtrOffset,
                                 labelBuf, sizeof(labelBuf));

            PurgaExtraWavePlan plan = PlanPurgaExtraWave(meta, waitMask, labelBuf);
            if (!plan.Empty()) {
                chosenPlan = std::move(plan);
                strncpy_s(chosenLabel, sizeof(chosenLabel), labelBuf, _TRUNCATE);
                chosenCurCount = curCount;
                chosenTargetCount = targetRem;
                chosenKind = fromMulti ? L"multi/waitAiRem" : L"waitAiRem";
                return true;
            }
            return false;
        }
        if (vtbl == waitKillCountVtbl) {
            if (!killedHasMeta) {
                return false;
            }
            std::int32_t curKills = 0;
            std::int32_t targetKills = 0;
            if (!SafeRead(static_cast<const char*>(waitObj) + kWaitKillCountCurOffset,
                          &curKills, sizeof(curKills)) ||
                !SafeRead(static_cast<const char*>(waitObj) + kWaitKillCountTargetOffset,
                          &targetKills, sizeof(targetKills))) {
                return false;
            }
            std::uint64_t waitMask = 0ULL;
            SafeRead(static_cast<const char*>(waitObj) + kWaitKillCountSpawnMaskOffset,
                     &waitMask, sizeof(waitMask));
            char labelBuf[128]{};
            ReadIdStrDataCStrSeh(
                static_cast<const char*>(waitObj) + kWaitKillCountGroupLabelPtrOffset,
                labelBuf, sizeof(labelBuf));
            const bool matchesKill =
                MatchesPurgaWaitFilter(waitMask, labelBuf, killedTypeMask, killedGroupLabel);
            if (!ShouldTriggerPurgaExtraWaveOnKillCount(false, matchesKill, curKills, targetKills)) {
                return false;
            }
            PurgaExtraWavePlan plan = PlanPurgaExtraWave(meta, waitMask, labelBuf);
            if (!plan.Empty()) {
                chosenPlan = std::move(plan);
                strncpy_s(chosenLabel, sizeof(chosenLabel), labelBuf, _TRUNCATE);
                chosenCurCount = curKills;
                chosenTargetCount = targetKills;
                chosenKind = fromMulti ? L"multi/waitKillCount" : L"waitKillCount";
                return true;
            }
            return false;
        }
        return false;
    };

    for (std::int32_t i = 0; i < waitListNum; ++i) {
        void* waitObj = nullptr;
        if (!SafeRead(static_cast<const char*>(waitListBase) + static_cast<std::size_t>(i) * 8U,
                      &waitObj, sizeof(waitObj)) ||
            waitObj == nullptr) {
            continue;
        }
        if (inspectWaitObj(inspectWaitObj, waitObj, 0, false)) {
            break;
        }
    }

    if (chosenPlan.Empty()) {
        return;
    }

    // Respect the engine's own global active-AI / entity pool cap BEFORE committing.
    if (!CallGlobalEncCanSpawnAiSeh(moduleBase, globalEncMgr, 1)) {
        return;
    }

    // Extract clones of the chosen templates and mark encounter as injected.
    std::vector<std::unique_ptr<PendingExtraWaveSpawn>> immediateItems;
    std::vector<std::unique_ptr<PendingExtraWaveSpawn>> staggeredItems;
    const std::uint64_t nowMs = GetTickCount64();

    auto buildPending = [&](const RecordedWaveTemplate& src,
                            std::uint64_t readyMs) -> std::unique_ptr<PendingExtraWaveSpawn> {
        if (!src.spawnDataInitialized || src.targetSpawner.ptr == nullptr) {
            return nullptr;
        }
        auto item = std::make_unique<PendingExtraWaveSpawn>();
        item->worldGen = curGen;
        item->queuedAtMs = nowMs;
        item->readyAtMs = readyMs;
        item->arg6 = src.arg6;
        item->arg7 = src.arg7;
        strncpy_s(item->defName, sizeof(item->defName), src.defName, _TRUNCATE);
        const bool okClone = CloneEncounterSpawnDataSeh(moduleBase, item->spawnDataBuf, src.spawnDataBuf);
        item->spawnDataInitialized = okClone;
        if (okClone) {
            item->spawnDataBuf[kSpawnDataIsMoraleChampionOffset] = 0U;
        }
        const bool okEnc = CallManagedPtrAssignSeh(moduleBase, &item->encMgr, encMgr);
        const bool okSpw = CallManagedPtrAssignSeh(moduleBase, &item->targetSpawner, src.targetSpawner.ptr);
        if (src.extraParam.ptr != nullptr) {
            CallManagedPtrAssignSeh(moduleBase, &item->extraParam, src.extraParam.ptr);
        }
        if (!okClone || !okEnc || !okSpw) {
            DestroyPendingExtraWaveSpawnOnGameThread(moduleBase, *item);
            return nullptr;
        }
        return item;
    };

    {
        std::lock_guard lock(g_purgaWaveMutex);
        EncounterWaveRecord* recPtr = nullptr;
        for (auto& rec : g_encounterWaveRecords) {
            if (rec != nullptr && rec->worldGen == curGen && rec->encMgr.ptr == encMgr) {
                recPtr = rec.get();
                break;
            }
        }
        if (recPtr == nullptr || recPtr->extraWaveInjected) {
            return;
        }
        recPtr->extraWaveInjected = true;
        for (const std::size_t idx : chosenPlan.immediateIndices) {
            if (idx < recPtr->templates.size() && recPtr->templates[idx] != nullptr) {
                if (auto p = buildPending(*recPtr->templates[idx], nowMs)) {
                    immediateItems.push_back(std::move(p));
                }
            }
        }
        std::uint64_t step = 1ULL;
        for (const std::size_t idx : chosenPlan.staggeredIndices) {
            if (idx < recPtr->templates.size() && recPtr->templates[idx] != nullptr) {
                if (auto p = buildPending(*recPtr->templates[idx],
                                          nowMs + step * kPurgaExtraWaveStaggerMs)) {
                    staggeredItems.push_back(std::move(p));
                    ++step;
                }
            }
        }
    }

    unsigned spawnedNow = 0U;
    for (auto& item : immediateItems) {
        if (item == nullptr) {
            continue;
        }
        if (CallGlobalEncCanSpawnAiSeh(moduleBase, globalEncMgr, 1)) {
            void* ai = SpawnExtraWaveDemonOnGameThread(
                moduleBase, item->encMgr.ptr, item->spawnDataBuf,
                item->targetSpawner.ptr, item->extraParam.ptr, item->arg6, item->arg7);
            if (ai != nullptr) {
                ++spawnedNow;
                g_purgaExtraWaveDemonsSpawned.fetch_add(1U, std::memory_order_relaxed);
            }
        }
        DestroyPendingExtraWaveSpawnOnGameThread(moduleBase, *item);
    }

    const unsigned staggeredCount = static_cast<unsigned>(staggeredItems.size());
    std::vector<std::unique_ptr<PendingExtraWaveSpawn>> evictedPending;
    if (!staggeredItems.empty()) {
        std::lock_guard lock(g_purgaWaveMutex);
        for (auto& item : staggeredItems) {
            if (g_pendingExtraWaveSpawns.size() >= kMaxPendingExtraWaveSpawns) {
                evictedPending.push_back(std::move(g_pendingExtraWaveSpawns.front()));
                g_pendingExtraWaveSpawns.erase(g_pendingExtraWaveSpawns.begin());
            }
            g_pendingExtraWaveSpawns.push_back(std::move(item));
        }
        g_pendingExtraWaveCount.store(g_pendingExtraWaveSpawns.size(), std::memory_order_relaxed);
    }
    for (auto& ev : evictedPending) {
        if (ev != nullptr) {
            DestroyPendingExtraWaveSpawnOnGameThread(moduleBase, *ev);
        }
    }

    const unsigned waveNum =
        g_purgaExtraWavesTriggered.fetch_add(1U, std::memory_order_relaxed) + 1U;
    char encNameBuf[160]{};
    CallEntityGetNameSeh(encMgr, encNameBuf, sizeof(encNameBuf));
    wchar_t line[448]{};
    swprintf_s(line,
               L"[purga-wave] extra tanda #%u triggered (%s)! enc='%S' (0x%p) waitLabel='%S' cur=%d->tgt=%d immediate=%u staggered=%u",
               waveNum, chosenKind,
               encNameBuf[0] ? encNameBuf : "(unnamed)",
               encMgr,
               chosenLabel[0] ? chosenLabel : "(any)",
               chosenCurCount, chosenTargetCount, spawnedNow, staggeredCount);
    LogLine(line);
}

void PumpPendingPurgaExtraWaveSpawnsOnGameThread(void* globalEncMgr) {
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const std::uint64_t curGen = g_worldGeneration.load(std::memory_order_relaxed);
    const std::uint64_t nowMs = GetTickCount64();
    const bool allowActive =
        g_storyModeActive.load(std::memory_order_relaxed) &&
        g_purgaModeActive.load(std::memory_order_relaxed);

    // Prune stale encounter wave records on world transitions / dead encMgrs.
    std::vector<std::unique_ptr<EncounterWaveRecord>> staleRecs;
    {
        std::lock_guard lock(g_purgaWaveMutex);
        auto it = g_encounterWaveRecords.begin();
        while (it != g_encounterWaveRecords.end()) {
            EncounterWaveRecord* r = it->get();
            if (r == nullptr || !allowActive || r->worldGen != curGen || r->encMgr.ptr == nullptr) {
                staleRecs.push_back(std::move(*it));
                it = g_encounterWaveRecords.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& r : staleRecs) {
        if (r != nullptr) {
            DestroyEncounterWaveRecordOnGameThread(moduleBase, *r);
        }
    }

    if (g_pendingExtraWaveCount.load(std::memory_order_relaxed) == 0U ||
        tl_inPurgaExtraWaveSpawn || tl_inPurgaTwinSpawn) {
        return;
    }

    std::vector<std::unique_ptr<PendingExtraWaveSpawn>> toDrop;
    std::unique_ptr<PendingExtraWaveSpawn> toSpawnNow;
    {
        std::lock_guard lock(g_purgaWaveMutex);
        auto it = g_pendingExtraWaveSpawns.begin();
        while (it != g_pendingExtraWaveSpawns.end()) {
            PendingExtraWaveSpawn* p = it->get();
            if (p == nullptr) {
                it = g_pendingExtraWaveSpawns.erase(it);
                continue;
            }
            const bool expired =
                (nowMs >= p->queuedAtMs && (nowMs - p->queuedAtMs) >= kPurgaExtraWaveMaxRetryMs);
            std::uint8_t captainDead = 0U;
            const bool encStopped =
                (p->encMgr.ptr == nullptr) || !IsEncounterRunningLive(p->encMgr.ptr) ||
                (SafeRead(static_cast<const char*>(p->encMgr.ptr) + kEncMoraleCaptainDeadOffset,
                          &captainDead, sizeof(captainDead)) &&
                 captainDead != 0U);
            if (!allowActive || p->worldGen != curGen || encStopped ||
                p->targetSpawner.ptr == nullptr ||
                !p->spawnDataInitialized || expired) {
                toDrop.push_back(std::move(*it));
                it = g_pendingExtraWaveSpawns.erase(it);
                continue;
            }
            if (toSpawnNow == nullptr && nowMs >= p->readyAtMs && globalEncMgr != nullptr &&
                IsLocalPlayerAliveLive() &&
                CallGlobalEncCanSpawnAiSeh(moduleBase, globalEncMgr, 1)) {
                // Spawn at most ONE staggered demon per tick for smooth pacing.
                toSpawnNow = std::move(*it);
                it = g_pendingExtraWaveSpawns.erase(it);
                continue;
            }
            ++it;
        }
        g_pendingExtraWaveCount.store(g_pendingExtraWaveSpawns.size(), std::memory_order_relaxed);
    }

    for (auto& d : toDrop) {
        if (d != nullptr) {
            DestroyPendingExtraWaveSpawnOnGameThread(moduleBase, *d);
        }
    }
    if (toSpawnNow != nullptr) {
        void* ai = SpawnExtraWaveDemonOnGameThread(
            moduleBase, toSpawnNow->encMgr.ptr, toSpawnNow->spawnDataBuf,
            toSpawnNow->targetSpawner.ptr, toSpawnNow->extraParam.ptr,
            toSpawnNow->arg6, toSpawnNow->arg7);
        if (ai != nullptr) {
            g_purgaExtraWaveDemonsSpawned.fetch_add(1U, std::memory_order_relaxed);
        }
        DestroyPendingExtraWaveSpawnOnGameThread(moduleBase, *toSpawnNow);
    }
}

// Read-only diagnostic logger for idGlobalEncounterManager::UpdateAudio state
// transitions (logs ONLY on actual state changes, capped per world generation,
// zero writes/hooks to Wwise or game audio).
struct GlobalAudioDiagSnapshot {
    std::uint8_t inCombatAudio = 0U;
    std::uint8_t inFallbackAudio = 0U;
    void* combatEnc = nullptr;
    void* fallbackEnc = nullptr;
    void* soundEventDecl = nullptr;
    void* combatStateDecl = nullptr;
    void* musicStateDecl = nullptr;
};

bool ReadGlobalAudioSnapshotSeh(void* globalEncMgr, GlobalAudioDiagSnapshot* out) noexcept {
    if (globalEncMgr == nullptr || out == nullptr) {
        return false;
    }
    const auto* base = static_cast<const char*>(globalEncMgr);
    __try {
        out->inCombatAudio = *reinterpret_cast<const std::uint8_t*>(base + kGlobalEncInCombatAudioOffset);
        out->inFallbackAudio = *reinterpret_cast<const std::uint8_t*>(base + kGlobalEncInFallbackAudioOffset);
        out->combatEnc = *reinterpret_cast<void* const*>(base + kGlobalEncCombatEncRawPtrOffset);
        out->fallbackEnc = *reinterpret_cast<void* const*>(base + kGlobalEncFallbackEncRawPtrOffset);
        out->soundEventDecl = *reinterpret_cast<void* const*>(base + kGlobalEncSoundEventDeclOffset);
        out->combatStateDecl = *reinterpret_cast<void* const*>(base + kGlobalEncCombatStateDeclOffset);
        out->musicStateDecl = *reinterpret_cast<void* const*>(base + kGlobalEncMusicStateDeclOffset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void LogGlobalAudioDiagOnChange(void* globalEncMgr) {
    if (globalEncMgr == nullptr || !g_storyModeActive.load(std::memory_order_relaxed)) {
        g_activeEncounterRunning.store(false, std::memory_order_relaxed);
        return;
    }
    GlobalAudioDiagSnapshot cur{};
    if (!ReadGlobalAudioSnapshotSeh(globalEncMgr, &cur)) {
        return;
    }
    std::int32_t cSt = -1;
    std::int32_t fSt = -1;
    if (cur.combatEnc != nullptr) {
        SafeRead(static_cast<const char*>(cur.combatEnc) + kEncStateOffset, &cSt, sizeof(cSt));
    }
    if (cur.fallbackEnc != nullptr) {
        SafeRead(static_cast<const char*>(cur.fallbackEnc) + kEncStateOffset, &fSt, sizeof(fSt));
    }
    const bool encLive = (cur.inCombatAudio != 0U || cur.inFallbackAudio != 0U) ||
                         (cSt == 1 || fSt == 1);
    g_activeEncounterRunning.store(encLive, std::memory_order_relaxed);

    if (!g_purgaModeActive.load(std::memory_order_relaxed)) {
        return;
    }
    static std::uint64_t s_lastWorldGen = 0ULL;
    static bool s_hasPrev = false;
    static GlobalAudioDiagSnapshot s_prev{};
    static unsigned s_loggedInGen = 0U;

    const std::uint64_t curGen = g_worldGeneration.load(std::memory_order_relaxed);
    if (curGen != s_lastWorldGen) {
        s_lastWorldGen = curGen;
        s_hasPrev = false;
        s_loggedInGen = 0U;
    }
    if (s_hasPrev &&
        cur.inCombatAudio == s_prev.inCombatAudio &&
        cur.inFallbackAudio == s_prev.inFallbackAudio &&
        cur.combatEnc == s_prev.combatEnc &&
        cur.fallbackEnc == s_prev.fallbackEnc &&
        cur.musicStateDecl == s_prev.musicStateDecl &&
        cur.combatStateDecl == s_prev.combatStateDecl) {
        return;
    }
    s_prev = cur;
    s_hasPrev = true;
    if (s_loggedInGen >= 120U) {
        return;
    }
    ++s_loggedInGen;

    char combatEncName[128]{};
    std::int32_t combatEncState = cSt;
    std::int32_t combatEncInt = -1;
    if (cur.combatEnc != nullptr) {
        CallEntityGetNameSeh(cur.combatEnc, combatEncName, sizeof(combatEncName));
        SafeRead(static_cast<const char*>(cur.combatEnc) + kEncCombatIntensityOffset,
                 &combatEncInt, sizeof(combatEncInt));
    }
    char fallbackEncName[128]{};
    std::int32_t fallbackEncState = fSt;
    std::int32_t fallbackEncInt = -1;
    if (cur.fallbackEnc != nullptr) {
        CallEntityGetNameSeh(cur.fallbackEnc, fallbackEncName, sizeof(fallbackEncName));
        SafeRead(static_cast<const char*>(cur.fallbackEnc) + kEncFallbackIntensityOffset,
                 &fallbackEncInt, sizeof(fallbackEncInt));
    }
    const std::wstring musicName = TryReadDeclName(cur.musicStateDecl);
    const std::wstring combatStName = TryReadDeclName(cur.combatStateDecl);

    wchar_t line[512]{};
    swprintf_s(line,
               L"[audio-diag] inCombat=%u inFallback=%u combatEnc='%S'(st=%d,ci=%d) fallbackEnc='%S'(st=%d,fi=%d) music='%ls' combatSt='%ls'",
               static_cast<unsigned>(cur.inCombatAudio),
               static_cast<unsigned>(cur.inFallbackAudio),
               combatEncName[0] ? combatEncName : "(none)",
               combatEncState, combatEncInt,
               fallbackEncName[0] ? fallbackEncName : "(none)",
               fallbackEncState, fallbackEncInt,
               musicName.empty() ? L"(none)" : musicName.c_str(),
               combatStName.empty() ? L"(none)" : combatStName.c_str());
    LogLine(line);
}

void EnqueuePendingPurgaTwinSpawnOnGameThread(std::uintptr_t moduleBase,
                                              std::unique_ptr<PendingPurgaTwinSpawn> item) {
    if (item == nullptr) {
        return;
    }
    std::unique_ptr<PendingPurgaTwinSpawn> evicted;
    {
        std::lock_guard lock(g_pendingTwinMutex);
        if (g_pendingTwinSpawns.size() >= kMaxPendingPurgaTwins) {
            evicted = std::move(g_pendingTwinSpawns.front());
            g_pendingTwinSpawns.erase(g_pendingTwinSpawns.begin());
        }
        g_pendingTwinSpawns.push_back(std::move(item));
        g_pendingTwinCount.store(g_pendingTwinSpawns.size(), std::memory_order_relaxed);
    }
    if (evicted != nullptr) {
        DestroyPendingTwinSpawnOnGameThread(moduleBase, *evicted);
    }
}

void ScanLateInjectMoraleTwinCatchupOnGameThread(void* globalEncMgr, void* mapInstance) {
    if (!g_storyModeActive.load(std::memory_order_relaxed) ||
        !g_purgaModeActive.load(std::memory_order_relaxed) ||
        tl_inPurgaTwinSpawn || tl_inPurgaExtraWaveSpawn ||
        !IsLocalPlayerAliveLive()) {
        return;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (moduleBase == 0) {
        return;
    }
    const std::uint64_t curGen = g_worldGeneration.load(std::memory_order_relaxed);

    static std::uint64_t s_lastGen = 0ULL;
    static std::unordered_set<void*> s_seenLateMoraleEncs;
    if (curGen != s_lastGen) {
        s_lastGen = curGen;
        s_seenLateMoraleEncs.clear();
    }

    if (mapInstance == nullptr) {
        SafeRead(reinterpret_cast<const void*>(moduleBase + kMapInstancePtrRva),
                 &mapInstance, sizeof(mapInstance));
    }

    std::vector<void*> candidates;
    candidates.reserve(20);
    auto addCandidate = [&](void* enc) {
        if (enc != nullptr &&
            std::find(candidates.begin(), candidates.end(), enc) == candidates.end()) {
            candidates.push_back(enc);
        }
    };
    if (globalEncMgr != nullptr) {
        void* cEnc = nullptr;
        void* fEnc = nullptr;
        SafeRead(static_cast<const char*>(globalEncMgr) + kGlobalEncCombatEncRawPtrOffset,
                 &cEnc, sizeof(cEnc));
        SafeRead(static_cast<const char*>(globalEncMgr) + kGlobalEncFallbackEncRawPtrOffset,
                 &fEnc, sizeof(fEnc));
        addCandidate(cEnc);
        addCandidate(fEnc);
    }
    if (mapInstance != nullptr) {
        void* listPtr = nullptr;
        std::int32_t listNum = 0;
        if (SafeRead(static_cast<const char*>(mapInstance) + kMapEncManagersPtrOffset,
                     &listPtr, sizeof(listPtr)) &&
            SafeRead(static_cast<const char*>(mapInstance) + kMapEncManagersNumOffset,
                     &listNum, sizeof(listNum)) &&
            listPtr != nullptr && listNum > 0) {
            if (listNum > 64) {
                listNum = 64;
            }
            for (std::int32_t i = 0; i < listNum; ++i) {
                void* enc = nullptr;
                if (SafeRead(static_cast<const char*>(listPtr) +
                                 static_cast<std::size_t>(i) * 0x20U + 0x08U,
                             &enc, sizeof(enc))) {
                    addCandidate(enc);
                }
            }
        }
    }

    for (void* encMgr : candidates) {
        if (s_seenLateMoraleEncs.contains(encMgr) || !IsEncounterRunningLive(encMgr)) {
            continue;
        }
        std::uint8_t captainDead = 0U;
        if (SafeRead(static_cast<const char*>(encMgr) + kEncMoraleCaptainDeadOffset,
                     &captainDead, sizeof(captainDead)) &&
            captainDead != 0U) {
            continue;
        }
        void* champAi = nullptr;
        SafeRead(static_cast<const char*>(encMgr) + kEncMoraleChampionRawPtrOffset,
                 &champAi, sizeof(champAi));
        if (champAi == nullptr) {
            SafeRead(static_cast<const char*>(encMgr) + kEncMoraleSpawnDataOffset + 0x18U,
                     &champAi, sizeof(champAi));
        }
        if (champAi == nullptr || !IsTwinAliveLive(champAi)) {
            continue;
        }

        s_seenLateMoraleEncs.insert(encMgr);

        if (!g_purgaTwins.GetTwinsForEncounter(encMgr, nullptr).empty() ||
            g_purgaTwins.IsTrackedTwin(champAi)) {
            continue;
        }
        {
            std::lock_guard lock(g_pendingTwinMutex);
            bool alreadyPending = false;
            for (const auto& p : g_pendingTwinSpawns) {
                if (p != nullptr && p->origAi.ptr == champAi) {
                    alreadyPending = true;
                    break;
                }
            }
            if (alreadyPending) {
                continue;
            }
        }

        char origDef[256]{};
        char origInst[256]{};
        if (!ShouldClonePurgaEntity(champAi, false, false, L"late-morale",
                                    origDef, sizeof(origDef), origInst, sizeof(origInst))) {
            continue;
        }

        const char* spawnDataPtr = static_cast<const char*>(encMgr) + kEncMoraleSpawnDataOffset;
        void* spawner = nullptr;
        SafeRead(spawnDataPtr + 0xC8U, &spawner, sizeof(spawner));
        if (spawner == nullptr) {
            continue;
        }

        auto pending = std::make_unique<PendingPurgaTwinSpawn>();
        pending->isEncounterSpawn = true;
        pending->worldGen = curGen;
        pending->queuedAtMs = GetTickCount64();
        pending->isEmpowered = false;
        pending->empoweredType = -1;
        pending->isMoraleChampion = true;
        strncpy_s(pending->origDef, sizeof(pending->origDef), origDef, _TRUNCATE);
        strncpy_s(pending->origInst, sizeof(pending->origInst), origInst, _TRUNCATE);
        pending->hasOrigPos =
            (GetEntityOriginSeh(moduleBase, spawner, pending->origPos) &&
             IsNonZeroOrigin(pending->origPos)) ||
            (GetEntityOriginSeh(moduleBase, champAi, pending->origPos) &&
             IsNonZeroOrigin(pending->origPos));
        float maxHp = -1.0F;
        if (SafeRead(static_cast<const char*>(champAi) + BurnEngine::kMaxHealthFieldOffset,
                     &maxHp, sizeof(maxHp)) &&
            std::isfinite(maxHp) && maxHp > 0.0F) {
            pending->initialHp = maxHp;
        }

        const bool cloned = CloneEncounterSpawnDataSeh(moduleBase, pending->spawnDataBuf, spawnDataPtr);
        pending->spawnDataInitialized = cloned;
        if (cloned) {
            pending->spawnDataBuf[kSpawnDataIsMoraleChampionOffset] = 1U;
        }
        const bool linkedOrig = CallManagedPtrAssignSeh(moduleBase, &pending->origAi, champAi);
        const bool linkedSpw = CallManagedPtrAssignSeh(moduleBase, &pending->targetSpawner, spawner);
        const bool linkedEnc = CallManagedPtrAssignSeh(moduleBase, &pending->encMgr, encMgr);
        if (cloned && linkedOrig && linkedSpw && linkedEnc) {
            wchar_t line[384]{};
            swprintf_s(line,
                       L"[purga] late-inject/checkpoint catch-up queued delayed twin: def='%S' orig='%S' enc=0x%p",
                       origDef[0] ? origDef : "(none)",
                       origInst[0] ? origInst : "(unnamed)",
                       encMgr);
            LogLine(line);
            EnqueuePendingPurgaTwinSpawnOnGameThread(moduleBase, std::move(pending));
        } else {
            DestroyPendingTwinSpawnOnGameThread(moduleBase, *pending);
        }
    }
}

void __fastcall SlotDetour_GlobalEncUpdate(void* globalEncMgr, void* mapInstance) {
    if (globalEncMgr != nullptr) {
        g_lastGlobalEncMgr.store(globalEncMgr, std::memory_order_relaxed);
    }
    reinterpret_cast<GlobalEncUpdateFn>(g_trampolineGlobalEncUpdate)(globalEncMgr, mapInstance);
    MaintainShellCosmeticFxOnGameThread(mapInstance);
    LogGlobalAudioDiagOnChange(globalEncMgr);
    ScanLateInjectMoraleTwinCatchupOnGameThread(globalEncMgr, mapInstance);
    PumpPendingPurgaTwinSpawnsOnGameThread();
    PumpPendingPurgaExtraWaveSpawnsOnGameThread(globalEncMgr);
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
    if (originalAi == nullptr || tl_inPurgaTwinSpawn || tl_inPurgaExtraWaveSpawn) {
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

    const bool isEmpowered = (tl_empoweredSpawnDepth > 0 && tl_empoweredType >= 0);
    const std::int32_t capturedEmpType = isEmpowered ? tl_empoweredType : -1;
    std::uint8_t moraleChampByte = 0U;
    SafeRead(static_cast<const char*>(spawnData) + kSpawnDataIsMoraleChampionOffset,
             &moraleChampByte, sizeof(moraleChampByte));
    const bool isMoraleChampion = (moraleChampByte != 0U) || (isEmpowered && capturedEmpType == 0);

    char origDef[256]{};
    char origInst[256]{};
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (!ShouldClonePurgaEntity(originalAi, isEmpowered, false, L"enc",
                                origDef, sizeof(origDef), origInst, sizeof(origInst))) {
        // Record spawn metadata for all encounter spawns (enables WaitKillCount
        // matching even for excluded types like Hell Tanks) and clone eligible
        // regular combat demons as Purga v4 Extra Wave ("una tanda mas") templates.
        if (encMgr != nullptr) {
            RecordPurgaEncounterSpawnMetaOnGameThread(moduleBase, encMgr, originalAi, spawnData);
            if (IsEligibleForPurgaExtraWave(origDef[0] ? origDef : origInst,
                                            isEmpowered, isMoraleChampion)) {
                RecordPurgaExtraWaveTemplateOnGameThread(
                    moduleBase, encMgr, spawnData, targetSpawner, extraParam, arg6, arg7,
                    origDef[0] ? origDef : origInst);
            }
        }
        tl_inEncounterSpawnAi = prevInEnc;
        return originalAi;
    }

    auto pending = std::make_unique<PendingPurgaTwinSpawn>();
    pending->isEncounterSpawn = true;
    pending->worldGen = g_worldGeneration.load(std::memory_order_relaxed);
    pending->queuedAtMs = GetTickCount64();
    pending->arg6 = arg6;
    pending->arg7 = arg7;
    pending->isEmpowered = isEmpowered;
    pending->empoweredType = capturedEmpType;
    pending->isMoraleChampion = isMoraleChampion;
    strncpy_s(pending->origDef, sizeof(pending->origDef), origDef, _TRUNCATE);
    strncpy_s(pending->origInst, sizeof(pending->origInst), origInst, _TRUNCATE);

    // Capture reference position from targetSpawner (always valid at frame 0,
    // avoiding uninitialized (0,0,0) physics origin on freshly spawned AI).
    pending->hasOrigPos =
        (GetEntityOriginSeh(moduleBase, targetSpawner, pending->origPos) &&
         IsNonZeroOrigin(pending->origPos)) ||
        (GetEntityOriginSeh(moduleBase, originalAi, pending->origPos) &&
         IsNonZeroOrigin(pending->origPos));
    float maxHp = -1.0F;
    if (SafeRead(static_cast<const char*>(originalAi) + BurnEngine::kMaxHealthFieldOffset,
                 &maxHp, sizeof(maxHp)) &&
        std::isfinite(maxHp) && maxHp > 0.0F) {
        pending->initialHp = maxHp;
    }

    const bool cloned = CloneEncounterSpawnDataSeh(moduleBase, pending->spawnDataBuf, spawnData);
    pending->spawnDataInitialized = cloned;
    const bool linkedOrig = CallManagedPtrAssignSeh(moduleBase, &pending->origAi, originalAi);
    const bool linkedSpw = CallManagedPtrAssignSeh(moduleBase, &pending->targetSpawner, targetSpawner);
    const bool linkedEnc = CallManagedPtrAssignSeh(moduleBase, &pending->encMgr, encMgr);
    if (extraParam != nullptr) {
        CallManagedPtrAssignSeh(moduleBase, &pending->extraParam, extraParam);
    }

    tl_inEncounterSpawnAi = prevInEnc;

    if (cloned && linkedOrig && linkedSpw && linkedEnc) {
        wchar_t line[384]{};
        swprintf_s(line,
                   L"[purga] queued delayed twin (enc, >=%llums & >=%.1fm): def='%S' orig='%S' empowered=%d",
                   static_cast<unsigned long long>(kPurgaTwinMinDelayMs),
                   static_cast<double>(kPurgaTwinClearanceMeters),
                   origDef[0] ? origDef : "(none)",
                   origInst[0] ? origInst : "(unnamed)",
                   isEmpowered ? 1 : 0);
        LogLine(line);
        EnqueuePendingPurgaTwinSpawnOnGameThread(moduleBase, std::move(pending));
    } else {
        DestroyPendingTwinSpawnOnGameThread(moduleBase, *pending);
        wchar_t line[320]{};
        swprintf_s(line,
                   L"[purga] delayed twin enqueue failed (enc, cloned=%d) for def='%S' orig='%S'",
                   cloned ? 1 : 0,
                   origDef[0] ? origDef : "(none)",
                   origInst[0] ? origInst : "(unnamed)");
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
        tl_inPurgaTwinSpawn || tl_inPurgaExtraWaveSpawn || tl_inEncounterSpawnAi) {
        return originalAi;
    }
    if (!g_purgaModeActive.load(std::memory_order_relaxed) &&
        g_purgaSlots.HasPendingNewGamePurga()) {
        RefreshPurgaModeState(RefreshGameModeState());
    }
    if (!g_purgaModeActive.load(std::memory_order_relaxed)) {
        return originalAi;
    }

    const bool isEmpowered = (tl_empoweredSpawnDepth > 0 && tl_empoweredType >= 0);
    const std::int32_t capturedEmpType = isEmpowered ? tl_empoweredType : -1;
    char origDef[256]{};
    char origInst[256]{};
    if (!ShouldClonePurgaEntity(originalAi, isEmpowered, true, L"direct",
                                origDef, sizeof(origDef), origInst, sizeof(origInst))) {
        return originalAi;
    }

    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    auto pending = std::make_unique<PendingPurgaTwinSpawn>();
    pending->isEncounterSpawn = false;
    pending->worldGen = g_worldGeneration.load(std::memory_order_relaxed);
    pending->queuedAtMs = GetTickCount64();
    pending->rawSpawnNotify = spawnGroup;
    pending->spawnIndex = spawnIndex;
    pending->directFlag = flag;
    pending->isEmpowered = isEmpowered;
    pending->empoweredType = capturedEmpType;
    strncpy_s(pending->origDef, sizeof(pending->origDef), origDef, _TRUNCATE);
    strncpy_s(pending->origInst, sizeof(pending->origInst), origInst, _TRUNCATE);

    pending->hasOrigPos =
        (GetEntityOriginSeh(moduleBase, targetSpawner, pending->origPos) &&
         IsNonZeroOrigin(pending->origPos)) ||
        (GetEntityOriginSeh(moduleBase, originalAi, pending->origPos) &&
         IsNonZeroOrigin(pending->origPos));
    float maxHp = -1.0F;
    if (SafeRead(static_cast<const char*>(originalAi) + BurnEngine::kMaxHealthFieldOffset,
                 &maxHp, sizeof(maxHp)) &&
        std::isfinite(maxHp) && maxHp > 0.0F) {
        pending->initialHp = maxHp;
    }

    const bool linkedOrig = CallManagedPtrAssignSeh(moduleBase, &pending->origAi, originalAi);
    const bool linkedSpw = CallManagedPtrAssignSeh(moduleBase, &pending->targetSpawner, targetSpawner);
    if (overrideSpawner != nullptr) {
        CallManagedPtrAssignSeh(moduleBase, &pending->overrideSpawner, overrideSpawner);
    }

    if (linkedOrig && linkedSpw) {
        wchar_t line[384]{};
        swprintf_s(line,
                   L"[purga] queued delayed twin (direct, >=%llums & >=%.1fm): def='%S' orig='%S'",
                   static_cast<unsigned long long>(kPurgaTwinMinDelayMs),
                   static_cast<double>(kPurgaTwinClearanceMeters),
                   origDef[0] ? origDef : "(none)",
                   origInst[0] ? origInst : "(unnamed)");
        LogLine(line);
        EnqueuePendingPurgaTwinSpawnOnGameThread(moduleBase, std::move(pending));
    } else {
        DestroyPendingTwinSpawnOnGameThread(moduleBase, *pending);
        wchar_t line[320]{};
        swprintf_s(line,
                   L"[purga] delayed twin enqueue failed (direct) for def='%S' orig='%S'",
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

bool SafeCopyAsciiCStringSeh(const char* src, char* dst, std::size_t dstCap) noexcept {
    if (src == nullptr || dst == nullptr || dstCap < 2U) {
        return false;
    }
    dst[0] = '\0';
    __try {
        std::size_t i = 0;
        while (i + 1U < dstCap && src[i] != '\0') {
            const auto ch = static_cast<unsigned char>(src[i]);
            if (ch < 0x20U || ch > 0x7EU) {
                dst[0] = '\0';
                return false;
            }
            dst[i] = src[i];
            ++i;
        }
        dst[i] = '\0';
        return i > 0U;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dst[0] = '\0';
        return false;
    }
}

void* __fastcall SlotDetour_AeKillAllInEncounter(void* aiEntity,
                                                 void* retOut,
                                                 void* animEvent,
                                                 float f0,
                                                 float f1,
                                                 float f2,
                                                 std::int32_t flags) {
    auto original = reinterpret_cast<AeKillAllEncFn>(g_trampolineAeKillAllEnc);
    if (g_storyModeActive.load(std::memory_order_relaxed) &&
        g_purgaModeActive.load(std::memory_order_relaxed) &&
        aiEntity != nullptr) {
        FlushPendingTwinForEntityOnGameThread(aiEntity, L"ae_kill_all");
        void* sibling = nullptr;
        const PurgaTwinDecision dec = g_purgaTwins.OnKillAllInEncounter(
            aiEntity, f0, f1, f2, flags, GetTickCount64(), IsTwinAliveLive, &sibling);
        if (dec == PurgaTwinDecision::Suppress) {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga-twin] suppressed ae_killAllAIInCurrentEncounter on 1st twin 0x%p (surviving twin 0x%p)",
                       aiEntity, sibling);
            LogLine(line);
            return retOut;
        }
        if (sibling != nullptr) {
            wchar_t line[256]{};
            swprintf_s(line,
                       L"[purga-twin] allowing ae_killAllAIInCurrentEncounter on last twin 0x%p (sibling 0x%p dead)",
                       aiEntity, sibling);
            LogLine(line);
        }
    }
    return original(aiEntity, retOut, animEvent, f0, f1, f2, flags);
}

void* __fastcall SlotDetour_AeEncUserFlag(void* aiEntity,
                                          void* retOut,
                                          void* animEvent,
                                          const char* flagName) {
    auto original = reinterpret_cast<AeEncUserFlagFn>(g_trampolineAeEncUserFlag);
    if (g_storyModeActive.load(std::memory_order_relaxed) &&
        g_purgaModeActive.load(std::memory_order_relaxed) &&
        aiEntity != nullptr && flagName != nullptr) {
        FlushPendingTwinForEntityOnGameThread(aiEntity, L"ae_user_flag");
        char flagBuf[128]{};
        if (SafeCopyAsciiCStringSeh(flagName, flagBuf, sizeof(flagBuf))) {
            void* sibling = nullptr;
            const PurgaTwinDecision dec = g_purgaTwins.OnRaiseUserFlag(
                aiEntity, flagBuf, GetTickCount64(), IsTwinAliveLive, &sibling);
            if (dec == PurgaTwinDecision::Suppress) {
                wchar_t line[256]{};
                swprintf_s(line,
                           L"[purga-twin] deferred ae_encounter_RaiseUserFlag '%S' on 1st twin 0x%p (surviving twin 0x%p)",
                           flagBuf, aiEntity, sibling);
                LogLine(line);
                return retOut;
            }
        }
    }
    return original(aiEntity, retOut, animEvent, flagName);
}

void __fastcall SlotDetour_PerkAdd(void* perkComp,
                                   void* perkDecl,
                                   std::uint8_t arg3,
                                   std::uint8_t arg4,
                                   std::uint8_t arg5,
                                   std::uint8_t arg6) {
    auto original = reinterpret_cast<PerkAddFn>(g_trampolinePerkAdd);
    if (g_storyModeActive.load(std::memory_order_relaxed) &&
        g_purgaModeActive.load(std::memory_order_relaxed) &&
        perkComp != nullptr && perkDecl != nullptr) {
        const std::wstring declNameW = TryReadDeclName(perkDecl);
        if (IsDemonicEssencePerkName(declNameW)) {
            std::string declNameA;
            declNameA.reserve(declNameW.size());
            for (const wchar_t wc : declNameW) {
                if (wc >= 0x20 && wc <= 0x7E) {
                    declNameA.push_back(static_cast<char>(wc));
                }
            }
            void* waitingSibling = nullptr;
            const PurgaTwinDecision dec = g_purgaTwins.OnAddEssencePerk(
                perkComp, perkDecl, arg3, arg4, arg5, arg6,
                declNameA, GetTickCount64(), IsTwinAliveLive, &waitingSibling);
            if (dec == PurgaTwinDecision::Suppress) {
                wchar_t line[288]{};
                swprintf_s(line,
                           L"[purga-twin] deferred/deduped Demonic Essence '%s' (waiting sibling=0x%p)",
                           declNameW.c_str(), waitingSibling);
                LogLine(line);
                return;
            }
            wchar_t line[288]{};
            swprintf_s(line,
                       L"[purga-twin] granting Demonic Essence '%s' (single reward)",
                       declNameW.c_str());
            LogLine(line);
        }
    }
    original(perkComp, perkDecl, arg3, arg4, arg5, arg6);
}

void __fastcall SlotDetour_HandleAnimLogicEvent(void* logicSystem,
                                                void* entity,
                                                void* logicEventProps) {
    auto original = reinterpret_cast<AnimLogicEventFn>(g_trampolineAnimLogicEvent);
    if (g_storyModeActive.load(std::memory_order_relaxed) &&
        g_purgaModeActive.load(std::memory_order_relaxed) &&
        entity != nullptr && logicEventProps != nullptr) {
        void* declPtr = nullptr;
        std::uint32_t eventId = 0U;
        if (SafeRead(logicEventProps, &declPtr, sizeof(declPtr)) &&
            SafeRead(static_cast<const char*>(logicEventProps) + 0x08, &eventId, sizeof(eventId)) &&
            eventId == kLeaderGiveEssenceEventId) {
            char declNameA[256]{};
            if (declPtr != nullptr) {
                const char* rawName = nullptr;
                if (SafeRead(static_cast<const char*>(declPtr) + 0x08, &rawName, sizeof(rawName)) &&
                    rawName != nullptr) {
                    SafeCopyAsciiCStringSeh(rawName, declNameA, sizeof(declNameA));
                }
            }
            if (IsLeaderGiveEssenceEvent(eventId, declNameA)) {
                FlushPendingTwinForEntityOnGameThread(entity, L"giveEssence");
                void* sibling = nullptr;
                const PurgaTwinDecision dec = g_purgaTwins.OnLeaderGiveEssence(
                    logicSystem, entity, declPtr, eventId, GetTickCount64(),
                    IsTwinAliveLive, &sibling);
                if (dec == PurgaTwinDecision::Suppress) {
                    wchar_t line[320]{};
                    swprintf_s(line,
                               L"[purga-twin] suppressed giveEssence (0x%08X, decl='%S') on 1st twin 0x%p (surviving twin 0x%p)",
                               eventId, declNameA[0] ? declNameA : "ai/leader_events",
                               entity, sibling);
                    LogLine(line);
                    return;
                }
                if (sibling != nullptr) {
                    wchar_t line[320]{};
                    swprintf_s(line,
                               L"[purga-twin] allowing giveEssence (0x%08X, decl='%S') on last twin 0x%p (sibling 0x%p dead)",
                               eventId, declNameA[0] ? declNameA : "ai/leader_events",
                               entity, sibling);
                    LogLine(line);
                }
            }
        }
    }
    original(logicSystem, entity, logicEventProps);
}

void __fastcall SlotDetour_BreakMoraleShield(void* encMgr) {
    reinterpret_cast<BreakMoraleShieldFn>(g_trampolineBreakMoraleShield)(encMgr);
    if (encMgr == nullptr ||
        !g_storyModeActive.load(std::memory_order_relaxed) ||
        !g_purgaModeActive.load(std::memory_order_relaxed)) {
        return;
    }
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    void* primaryChamp = nullptr;
    SafeRead(static_cast<const char*>(encMgr) + kEncMoraleChampionRawPtrOffset,
             &primaryChamp, sizeof(primaryChamp));
    const std::vector<void*> twins = g_purgaTwins.GetTwinsForEncounter(encMgr, IsTwinAliveLive);
    for (void* twin : twins) {
        if (twin == nullptr || twin == primaryChamp) {
            continue;
        }
        const bool ok = CallSetChampionShieldSeh(moduleBase, encMgr, false, twin);
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[purga-morale] synced BreakMoraleShield (leader_armor OFF) to twin=0x%p (enc=0x%p, ok=%d)",
                   twin, encMgr, ok ? 1 : 0);
        LogLine(line);
    }
}

void __fastcall SlotDetour_Notice_AIKill(void* encMgr,
                                       void* a2,
                                       std::uint64_t a3,
                                       std::uint64_t a4,
                                       std::int32_t entityIndex,
                                       std::uint64_t a6,
                                       std::uint64_t a7,
                                       std::uint64_t a8) {
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const bool purgaActive =
        g_storyModeActive.load(std::memory_order_relaxed) &&
        g_purgaModeActive.load(std::memory_order_relaxed);
    void* killedAi = nullptr;
    float oldMorale = 0.0F;
    if (purgaActive && encMgr != nullptr) {
        killedAi = ResolveAiFromEntityIndexSeh(moduleBase, entityIndex);
        SafeRead(static_cast<const char*>(encMgr) + kEncCurrentMoraleOffset,
                 &oldMorale, sizeof(oldMorale));
        if (killedAi != nullptr) {
            FlushPendingTwinForEntityOnGameThread(killedAi, L"notice_ai_kill");
            if (!tl_inPurgaTwinSpawn && !tl_inPurgaExtraWaveSpawn) {
                TryTriggerPurgaExtraWaveOnKillOnGameThread(moduleBase, encMgr, killedAi);
            }
        }
    }

    reinterpret_cast<NoticeAiKillFn>(g_trampolineNoticeAiKill)(
        encMgr, a2, a3, a4, entityIndex, a6, a7, a8);

    if (!purgaActive || encMgr == nullptr) {
        return;
    }

    std::uint8_t captainDeadAfter = 0U;
    SafeRead(static_cast<const char*>(encMgr) + kEncMoraleCaptainDeadOffset,
             &captainDeadAfter, sizeof(captainDeadAfter));

    const PurgaMoraleKillResult mres =
        g_purgaTwins.OnEncounterAIKill(encMgr, killedAi, IsTwinAliveLive, captainDeadAfter != 0U);
    if (mres.action == PurgaMoraleKillAction::SuppressCaptainDeathAndPromote &&
        mres.survivingTwin != nullptr) {
        WriteUInt8Seh(static_cast<char*>(encMgr) + kEncMoraleCaptainDeadOffset, 0U);
        float curMorale = 0.0F;
        if (SafeRead(static_cast<const char*>(encMgr) + kEncCurrentMoraleOffset,
                     &curMorale, sizeof(curMorale)) &&
            curMorale <= 0.0F && oldMorale > 0.0F) {
            const float keepMorale = (oldMorale * 0.5F > 1.0F) ? (oldMorale * 0.5F) : 1.0F;
            WriteFloatSeh(static_cast<char*>(encMgr) + kEncCurrentMoraleOffset, keepMorale);
        }
        CallManagedPtrAssignSeh(moduleBase,
                                static_cast<char*>(encMgr) + kEncMoraleChampionPtrOffset,
                                mres.survivingTwin);
        std::uint8_t shieldBroken = 0U;
        if (SafeRead(static_cast<const char*>(encMgr) + kEncMoraleShieldBrokenOffset,
                     &shieldBroken, sizeof(shieldBroken)) &&
            shieldBroken != 0U) {
            CallSetChampionShieldSeh(moduleBase, encMgr, false, mres.survivingTwin);
        }
        wchar_t line[288]{};
        swprintf_s(line,
                   L"[purga-morale] kept encounter 0x%p alive on 1st twin 0x%p death -> promoted surviving twin 0x%p",
                   encMgr, killedAi, mres.survivingTwin);
        LogLine(line);
    } else if (mres.action == PurgaMoraleKillAction::AllowFinalCaptainDeath) {
        WriteUInt8Seh(static_cast<char*>(encMgr) + kEncMoraleCaptainDeadOffset, 1U);
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[purga-morale] last Morale Champion twin 0x%p dead (enc=0x%p) -> allowing clean encounter completion",
                   killedAi, encMgr);
        LogLine(line);
    }
}

bool SafeCStrContainsGiveEssenceSeh(const char* s) noexcept {
    if (s == nullptr) {
        return false;
    }
    __try {
        return std::strstr(s, "giveEssence") != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void FlushPendingTwinForHandleOnGameThread(std::uint32_t entityHandle, const wchar_t* reason) {
    constexpr std::uint32_t kSpawnIdMask = 0x0FFFFFFFU;
    const std::uint32_t norm = entityHandle & kSpawnIdMask;
    if (norm == 0U || norm == kInvalidSpawnId ||
        g_pendingTwinCount.load(std::memory_order_relaxed) == 0U) {
        return;
    }
    void* matchedOrigAi = nullptr;
    {
        std::lock_guard lock(g_pendingTwinMutex);
        for (const auto& p : g_pendingTwinSpawns) {
            if (p != nullptr && p->origAi.ptr != nullptr &&
                (p->origAi.spawnId & kSpawnIdMask) == norm) {
                matchedOrigAi = p->origAi.ptr;
                break;
            }
        }
    }
    if (matchedOrigAi != nullptr) {
        FlushPendingTwinForEntityOnGameThread(matchedOrigAi, reason);
    }
}

void __fastcall SlotDetour_LogicDispatch(void* logicSystem, void* msg) {
    auto original = reinterpret_cast<LogicDispatchFn>(g_trampolineLogicDispatch);
    if (msg != nullptr &&
        g_storyModeActive.load(std::memory_order_relaxed) &&
        g_purgaModeActive.load(std::memory_order_relaxed)) {
        const char* evName = nullptr;
        if (SafeRead(static_cast<const char*>(msg) + 0x28U, &evName, sizeof(evName)) &&
            SafeCStrContainsGiveEssenceSeh(evName)) {
            std::uint32_t senderHandle = 0U;
            SafeRead(static_cast<const char*>(msg) + 0x30U, &senderHandle, sizeof(senderHandle));
            FlushPendingTwinForHandleOnGameThread(senderHandle, L"logic_giveEssence");
            void* sibling = nullptr;
            const PurgaTwinDecision dec = g_purgaTwins.OnLeaderGiveEssenceByHandle(
                senderHandle, GetTickCount64(), IsTwinAliveLive, &sibling);
            char evBuf[128]{};
            SafeCopyAsciiCStringSeh(evName, evBuf, sizeof(evBuf));
            if (dec == PurgaTwinDecision::Suppress) {
                const auto moduleBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
                CallAtomicStrSetSeh(moduleBase, static_cast<char*>(msg) + 0x28U, "");
                wchar_t line[320]{};
                swprintf_s(line,
                           L"[purga-twin] suppressed LogicDispatch '%S' (sender=0x%08X, surviving twin=0x%p)",
                           evBuf[0] ? evBuf : "giveEssence", senderHandle, sibling);
                LogLine(line);
            } else if (sibling != nullptr) {
                wchar_t line[320]{};
                swprintf_s(line,
                           L"[purga-twin] allowing LogicDispatch '%S' (sender=0x%08X, last twin -> single reward)",
                           evBuf[0] ? evBuf : "giveEssence", senderHandle);
                LogLine(line);
            }
        }
    }
    original(logicSystem, msg);
}

std::uint32_t __fastcall SlotDetour_AkSetState(std::uint32_t stateGroup,
                                               std::uint32_t state) {
    auto original = reinterpret_cast<AkSetStateFn>(g_trampolineAkSetState);
    if (stateGroup == wwise_music::kGroupPlayerDeath) {
        if (state == wwise_music::kStatePlayerDeathDead) {
            g_music.SetPlayerDead(true);
            ResetHellwalkerChargeOnDeathOrReload(L"player_death/death");
            OnDeathOrReloadDynamicMusic(L"player_death/death", false);
        } else if (state == wwise_music::kStatePlayerDeathAlive) {
            g_music.SetPlayerDead(false);
        }
        return original(stateGroup, state);
    }
    if (stateGroup == wwise_music::kGroupLevelTransition) {
        if (state == wwise_music::kStateLevelLoading) {
            ResetHellwalkerChargeOnDeathOrReload(L"level_transition/loading");
            OnDeathOrReloadDynamicMusic(L"level_transition/loading", true);
            g_worldGeneration.fetch_add(1ULL, std::memory_order_relaxed);
            g_purgaTwins.Clear();
        } else if (state == wwise_music::kStateLevelLoaded) {
            g_music.SetPlayerDead(false);
        }
        return original(stateGroup, state);
    }
    if (stateGroup != wwise_music::kGroupMusicTitanStates) {
        return original(stateGroup, state);
    }

    const std::uint64_t nowMs = static_cast<std::uint64_t>(GetTickCount64());
    const bool encActive = g_activeEncounterRunning.load(std::memory_order_relaxed);
    const MusicAction action = g_music.OnGameSetState(state, nowMs, encActive);

    const bool previewBusy =
        g_rocolaPreviewCustomActive.load(std::memory_order_relaxed) ||
        g_rocolaPreviewOfficialActive.load(std::memory_order_relaxed);
    if (previewBusy && action.transition != MusicTransition::YieldToProtected) {
        return 1U;
    }

    if (action.transition == MusicTransition::SuppressedPreCombatFlicker) {
        static std::atomic<unsigned> s_flickerLogs{0};
        if (s_flickerLogs.fetch_add(1U, std::memory_order_relaxed) < 32U) {
            wchar_t line[224]{};
            swprintf_s(line,
                       L"[music] anti-flicker: held %s across transient pre_combat (encActive=%d)",
                       wwise_music::StateName(action.targetState), encActive ? 1 : 0);
            LogLine(line);
        }
        return 1U;
    }
    if (action.transition == MusicTransition::SuppressedRedundantCombatState ||
        action.transition == MusicTransition::SuppressedGameState) {
        return 1U;
    }
    if (action.transition == MusicTransition::YieldToProtected) {
        if (action.stopCustomAudio) {
            PublishCustomAudioStopIpc(350U);
        }
        std::uint32_t akSw = 1U;
        if (action.emitSwitch && action.targetSwitch != 0U) {
            TuneWwiseMasterRule0(MasterRulePreset::YieldFast);
            akSw = TryInvokeAkSetSwitch(g_trampolineAkSetSwitch,
                                        wwise_music::kGroupMusicTitanSwitch,
                                        action.targetSwitch,
                                        ResolveMusicGameObjectId());
        }
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[music] yield boost -> protected state %s (0x%08X) [stopCustom=%u akSw=%u]",
                   wwise_music::StateName(state), state,
                   action.stopCustomAudio ? 1U : 0U, akSw);
        LogLine(line);
    } else if (state != action.previousState) {
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[music] game state -> %s (0x%08X) [track=%s]",
                   wwise_music::StateName(state), state,
                   wwise_music::SwitchName(action.activeTrack));
        LogLine(line);
    }
    return original(stateGroup, state);
}

std::uint32_t __fastcall SlotDetour_AkSetSwitch(std::uint32_t switchGroup,
                                                std::uint32_t switchState,
                                                std::uint64_t gameObjectId) {
    auto original = reinterpret_cast<AkSetSwitchFn>(g_trampolineAkSetSwitch);
    if (switchGroup != wwise_music::kGroupMusicTitanSwitch) {
        return original(switchGroup, switchState, gameObjectId);
    }
    if (gameObjectId != 0ULL) {
        g_musicGameObjectId.store(gameObjectId, std::memory_order_relaxed);
    }
    const MusicAction action = g_music.OnGameSetSwitch(switchState);
    if (action.stopCustomAudio) {
        PublishCustomAudioStopIpc(400U);
    }
    if (g_rocolaPreviewOfficialActive.load(std::memory_order_relaxed)) {
        return 1U;
    }
    if (action.transition == MusicTransition::SuppressedGameSwitch) {
        return 1U;
    }
    if (action.transition == MusicTransition::TrackChanged) {
        TuneWwiseMasterRule0(MasterRulePreset::Vanilla);
        wchar_t line[256]{};
        swprintf_s(line,
                   L"[music] track switch -> %s (0x%08X) obj=0x%llX",
                   wwise_music::SwitchName(switchState), switchState,
                   static_cast<unsigned long long>(gameObjectId));
        LogLine(line);
    }
    return original(switchGroup, switchState, gameObjectId);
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
constexpr std::size_t kReassertSlotCount = 54;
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

    {
        std::lock_guard lock(g_musicIpcMutex);
        g_musicIpcMapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                               0, sizeof(MusicIpcState), kMusicIpcName);
        if (g_musicIpcMapping != nullptr) {
            auto* mv = static_cast<MusicIpcState*>(
                MapViewOfFile(g_musicIpcMapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(MusicIpcState)));
            if (mv != nullptr) {
                if (mv->magic != kMusicIpcMagic || mv->version != kMusicIpcVersion) {
                    std::memset(mv, 0, sizeof(MusicIpcState));
                    mv->magic = kMusicIpcMagic;
                    mv->version = kMusicIpcVersion;
                }
                g_musicIpc = mv;
            }
        }
    }

    std::uint64_t lastConfigReloadSeq = 0ULL;
    std::uint64_t lastPreviewOfficialSeq = 0ULL;
    bool wasPreviewCustom = false;
    bool wasPreviewOfficial = false;
    std::uint32_t prePreviewSwitch = 0U;
    std::uint32_t prePreviewState = 0U;

    bool burnAnnounced = false;
    for (;;) {
        Sleep(150);
        ReassertSlots();
        ReassertUiSlots();
        const bool storyActive = RefreshGameModeState();
        RefreshDlc1OwnershipState(g_lastLoggedGameType.load(std::memory_order_relaxed));
        RefreshPurgaModeState(storyActive);

        // Sync Music IPC + Rocola live preview + config hot-reload
        {
            std::uint64_t reloadSeqNow = 0ULL;
            bool loaderFresh = false;
            bool reqPrevCustom = false;
            bool reqPrevOfficial = false;
            std::uint64_t prevOffSeqNow = 0ULL;
            std::uint32_t prevOffSw = 0U;
            std::uint32_t prevOffSt = 0U;
            const std::uint64_t nowMs = GetTickCount64();
            {
                std::lock_guard lock(g_musicIpcMutex);
                if (g_musicIpc != nullptr) {
                    g_musicIpc->dllHeartbeatMs = nowMs;
                    g_musicIpc->rocolaOpenReqSeq = g_rocolaOpenReqSeq.load(std::memory_order_relaxed);
                    g_musicIpc->dlc1Owned = g_dlc1Available.load(std::memory_order_relaxed) ? 1U : 0U;
                    g_musicIpc->inStoryGameplay = storyActive ? 1U : 0U;
                    loaderFresh = (g_musicIpc->loaderHeartbeatMs > 0ULL &&
                                   nowMs >= g_musicIpc->loaderHeartbeatMs &&
                                   (nowMs - g_musicIpc->loaderHeartbeatMs) < 3000ULL);
                    if (loaderFresh) {
                        reloadSeqNow = g_musicIpc->configReloadSeq;
                        reqPrevCustom = (g_musicIpc->previewCustomActive != 0U);
                        reqPrevOfficial = (g_musicIpc->previewOfficialActive != 0U);
                        prevOffSeqNow = g_musicIpc->previewOfficialSeq;
                        prevOffSw = g_musicIpc->previewOfficialSwitchId;
                        prevOffSt = g_musicIpc->previewOfficialStateId;
                    }
                }
            }

            if (reloadSeqNow != 0ULL && reloadSeqNow != lastConfigReloadSeq) {
                lastConfigReloadSeq = reloadSeqNow;
                SharedRocolaConfig().Load();
                SharedRocolaConfig().ScanMusicFolder(g_musicFolderPath);
                LogLine(L"[rocola] hot-reloaded music_rocola.json");
            }

            const std::uint64_t musObj = ResolveMusicGameObjectId();
            if (reqPrevCustom && !wasPreviewCustom) {
                wasPreviewCustom = true;
                g_rocolaPreviewCustomActive.store(true, std::memory_order_relaxed);
                prePreviewSwitch = g_music.CurrentSwitch();
                prePreviewState = g_music.GameDesiredState();
                if (prePreviewState == 0U) {
                    prePreviewState = ProbeLiveWwiseMusicState();
                }
                ForceStopDynamicMusic();
                TryInvokeAkSetState(g_trampolineAkSetState,
                                    wwise_music::kGroupMusicTitanStates,
                                    wwise_music::kStateSilent);
            } else if (!reqPrevCustom && wasPreviewCustom) {
                wasPreviewCustom = false;
                g_rocolaPreviewCustomActive.store(false, std::memory_order_relaxed);
                if (!reqPrevOfficial) {
                    const std::uint32_t restSt =
                        (prePreviewState != 0U) ? prePreviewState : g_music.GameDesiredState();
                    if (restSt != 0U) {
                        TryInvokeAkSetState(g_trampolineAkSetState,
                                            wwise_music::kGroupMusicTitanStates,
                                            restSt);
                    }
                }
            }

            if (reqPrevOfficial && (!wasPreviewOfficial || prevOffSeqNow != lastPreviewOfficialSeq)) {
                if (!wasPreviewOfficial && !wasPreviewCustom) {
                    prePreviewSwitch = g_music.CurrentSwitch();
                    prePreviewState = g_music.GameDesiredState();
                    if (prePreviewState == 0U) {
                        prePreviewState = ProbeLiveWwiseMusicState();
                    }
                }
                wasPreviewOfficial = true;
                lastPreviewOfficialSeq = prevOffSeqNow;
                g_rocolaPreviewOfficialActive.store(true, std::memory_order_relaxed);
                ForceStopDynamicMusic();
                TuneWwiseMasterRule0(MasterRulePreset::BoostOnImmediate);
                if (prevOffSt != 0U) {
                    TryInvokeAkSetState(g_trampolineAkSetState,
                                        wwise_music::kGroupMusicTitanStates,
                                        prevOffSt);
                }
                if (prevOffSw != 0U && musObj != 0ULL) {
                    TryInvokeAkSetSwitch(g_trampolineAkSetSwitch,
                                         wwise_music::kGroupMusicTitanSwitch,
                                         prevOffSw, musObj);
                }
            } else if (!reqPrevOfficial && wasPreviewOfficial) {
                wasPreviewOfficial = false;
                g_rocolaPreviewOfficialActive.store(false, std::memory_order_relaxed);
                TuneWwiseMasterRule0(MasterRulePreset::BoostOffSmooth);
                const std::uint32_t restSw =
                    (prePreviewSwitch != 0U) ? prePreviewSwitch : g_music.CurrentSwitch();
                const std::uint32_t restSt =
                    (prePreviewState != 0U) ? prePreviewState : g_music.GameDesiredState();
                if (restSw != 0U && musObj != 0ULL) {
                    TryInvokeAkSetSwitch(g_trampolineAkSetSwitch,
                                         wwise_music::kGroupMusicTitanSwitch,
                                         restSw, musObj);
                }
                if (restSt != 0U) {
                    TryInvokeAkSetState(g_trampolineAkSetState,
                                        wwise_music::kGroupMusicTitanStates,
                                        restSt);
                }
            }
        }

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
        if (storyActive) {
            SyncDynamicMusic(modActive && isSupercharged);
        } else {
            ForceStopDynamicMusic();
        }
        if (shared == nullptr) {
            continue;
        }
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
    g_cachedModuleBase = moduleBase;
    g_gameplayInstalledMs = GetTickCount64();
    InitializeDiskDlcDetection();
    g_purgaSlots.SetPath(DefaultPurgaSlotsPath());
    g_purgaSlots.Load();
    g_purgaRewards.SetPath(DefaultPurgaRewardsPath());
    g_purgaRewards.Load();
    g_lastRewardsReloadMs.store(GetTickCount64(), std::memory_order_relaxed);
    {
        std::filesystem::path dllDir;
        HMODULE selfMod = nullptr;
        if (GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&InstallGameplayBridge), &selfMod) != FALSE &&
            selfMod != nullptr) {
            wchar_t dllPath[MAX_PATH]{};
            const DWORD len = GetModuleFileNameW(selfMod, dllPath, MAX_PATH);
            if (len > 0 && len < MAX_PATH) {
                dllDir = std::filesystem::path(dllPath).parent_path();
            }
        }
        g_musicFolderPath = ResolveMusicFolderPath(dllDir);
        SharedRocolaConfig().SetPath(DefaultRocolaConfigPath());
        SharedRocolaConfig().Load();
        SharedRocolaConfig().ScanMusicFolder(g_musicFolderPath);
    }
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

    const std::uintptr_t slotAeKillAllEnc = moduleBase + kSlotAeKillAllEncRva;
    std::uintptr_t curAeKillAllEnc = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotAeKillAllEnc), &curAeKillAllEnc, sizeof(curAeKillAllEnc)) ||
        (curAeKillAllEnc != 0 &&
         curAeKillAllEnc != reinterpret_cast<std::uintptr_t>(&SlotDetour_AeKillAllInEncounter))) {
        LogLine(L"[gameplay] ae_kill_all_enc slot unreadable; refusing.");
        return false;
    }
    g_trampolineAeKillAllEnc = moduleBase + kTrampAeKillAllEncRva;

    const std::uintptr_t slotAeEncUserFlag = moduleBase + kSlotAeEncUserFlagRva;
    std::uintptr_t curAeEncUserFlag = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotAeEncUserFlag), &curAeEncUserFlag, sizeof(curAeEncUserFlag)) ||
        (curAeEncUserFlag != 0 &&
         curAeEncUserFlag != reinterpret_cast<std::uintptr_t>(&SlotDetour_AeEncUserFlag))) {
        LogLine(L"[gameplay] ae_enc_user_flag slot unreadable; refusing.");
        return false;
    }
    g_trampolineAeEncUserFlag = moduleBase + kTrampAeEncUserFlagRva;

    const std::uintptr_t slotPerkAdd = moduleBase + kSlotPerkAddRva;
    std::uintptr_t curPerkAdd = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotPerkAdd), &curPerkAdd, sizeof(curPerkAdd)) ||
        (curPerkAdd != 0 &&
         curPerkAdd != reinterpret_cast<std::uintptr_t>(&SlotDetour_PerkAdd))) {
        LogLine(L"[gameplay] perk_add slot unreadable; refusing.");
        return false;
    }
    g_trampolinePerkAdd = moduleBase + kTrampPerkAddRva;

    const std::uintptr_t slotAnimLogicEvent = moduleBase + kSlotAnimLogicEventRva;
    std::uintptr_t curAnimLogicEvent = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotAnimLogicEvent), &curAnimLogicEvent, sizeof(curAnimLogicEvent)) ||
        (curAnimLogicEvent != 0 &&
         curAnimLogicEvent != reinterpret_cast<std::uintptr_t>(&SlotDetour_HandleAnimLogicEvent))) {
        LogLine(L"[gameplay] anim_logic_event slot unreadable; refusing.");
        return false;
    }
    g_trampolineAnimLogicEvent = moduleBase + kTrampAnimLogicEventRva;

    const std::uintptr_t slotGlobalEncUpdate = moduleBase + kSlotGlobalEncUpdateRva;
    std::uintptr_t curGlobalEncUpdate = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotGlobalEncUpdate), &curGlobalEncUpdate, sizeof(curGlobalEncUpdate)) ||
        (curGlobalEncUpdate != 0 &&
         curGlobalEncUpdate != reinterpret_cast<std::uintptr_t>(&SlotDetour_GlobalEncUpdate))) {
        LogLine(L"[gameplay] global_enc_update slot unreadable; refusing.");
        return false;
    }
    g_trampolineGlobalEncUpdate = moduleBase + kTrampGlobalEncUpdateRva;

    const std::uintptr_t slotBreakMoraleShield = moduleBase + kSlotBreakMoraleShieldRva;
    std::uintptr_t curBreakMoraleShield = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotBreakMoraleShield), &curBreakMoraleShield,
                  sizeof(curBreakMoraleShield)) ||
        (curBreakMoraleShield != 0 &&
         curBreakMoraleShield != reinterpret_cast<std::uintptr_t>(&SlotDetour_BreakMoraleShield))) {
        LogLine(L"[gameplay] break_morale_shield slot unreadable; refusing.");
        return false;
    }
    g_trampolineBreakMoraleShield = moduleBase + kTrampBreakMoraleShieldRva;

    const std::uintptr_t slotNoticeAiKill = moduleBase + kSlotNoticeAiKillRva;
    std::uintptr_t curNoticeAiKill = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotNoticeAiKill), &curNoticeAiKill,
                  sizeof(curNoticeAiKill)) ||
        (curNoticeAiKill != 0 &&
         curNoticeAiKill != reinterpret_cast<std::uintptr_t>(&SlotDetour_Notice_AIKill))) {
        LogLine(L"[gameplay] notice_ai_kill slot unreadable; refusing.");
        return false;
    }
    g_trampolineNoticeAiKill = moduleBase + kTrampNoticeAiKillRva;

    const std::uintptr_t slotLogicDispatch = moduleBase + kSlotLogicDispatchRva;
    std::uintptr_t curLogicDispatch = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotLogicDispatch), &curLogicDispatch,
                  sizeof(curLogicDispatch)) ||
        (curLogicDispatch != 0 &&
         curLogicDispatch != reinterpret_cast<std::uintptr_t>(&SlotDetour_LogicDispatch))) {
        LogLine(L"[gameplay] logic_dispatch slot unreadable; refusing.");
        return false;
    }
    g_trampolineLogicDispatch = moduleBase + kTrampLogicDispatchRva;

    const std::uintptr_t slotAkSetState = moduleBase + kSlotAkSetStateRva;
    std::uintptr_t curAkSetState = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotAkSetState), &curAkSetState,
                  sizeof(curAkSetState)) ||
        (curAkSetState != 0 &&
         curAkSetState != reinterpret_cast<std::uintptr_t>(&SlotDetour_AkSetState))) {
        LogLine(L"[gameplay] ak_set_state slot unreadable; refusing.");
        return false;
    }
    g_trampolineAkSetState = moduleBase + kTrampAkSetStateRva;

    const std::uintptr_t slotAkSetSwitch = moduleBase + kSlotAkSetSwitchRva;
    std::uintptr_t curAkSetSwitch = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotAkSetSwitch), &curAkSetSwitch,
                  sizeof(curAkSetSwitch)) ||
        (curAkSetSwitch != 0 &&
         curAkSetSwitch != reinterpret_cast<std::uintptr_t>(&SlotDetour_AkSetSwitch))) {
        LogLine(L"[gameplay] ak_set_switch slot unreadable; refusing.");
        return false;
    }
    g_trampolineAkSetSwitch = moduleBase + kTrampAkSetSwitchRva;

    const std::uintptr_t slotHasWarehouseItem = moduleBase + kSlotHasWarehouseItemRva;
    std::uintptr_t curHasWarehouseItem = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotHasWarehouseItem), &curHasWarehouseItem,
                  sizeof(curHasWarehouseItem)) ||
        (curHasWarehouseItem != 0 &&
         curHasWarehouseItem != reinterpret_cast<std::uintptr_t>(&SlotDetour_HasWarehouseItem))) {
        LogLine(L"[gameplay] has_warehouse_item slot unreadable; refusing.");
        return false;
    }
    g_trampolineHasWarehouseItem = moduleBase + kTrampHasWarehouseItemRva;

    const std::uintptr_t slotCollListInGame = moduleBase + kSlotCollListInGameRva;
    std::uintptr_t curCollListInGame = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotCollListInGame), &curCollListInGame,
                  sizeof(curCollListInGame)) ||
        (curCollListInGame != 0 &&
         curCollListInGame != reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleListInGame))) {
        LogLine(L"[gameplay] coll_list_ingame slot unreadable; refusing.");
        return false;
    }
    g_trampolineCollListInGame = moduleBase + kTrampCollListInGameRva;

    const std::uintptr_t slotCollListProfile = moduleBase + kSlotCollListProfileRva;
    std::uintptr_t curCollListProfile = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotCollListProfile), &curCollListProfile,
                  sizeof(curCollListProfile)) ||
        (curCollListProfile != 0 &&
         curCollListProfile != reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleListProfile))) {
        LogLine(L"[gameplay] coll_list_profile slot unreadable; refusing.");
        return false;
    }
    g_trampolineCollListProfile = moduleBase + kTrampCollListProfileRva;

    const std::uintptr_t slotCampaignComplete = moduleBase + kSlotCampaignCompleteRva;
    std::uintptr_t curCampaignComplete = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotCampaignComplete), &curCampaignComplete,
                  sizeof(curCampaignComplete)) ||
        (curCampaignComplete != 0 &&
         curCampaignComplete != reinterpret_cast<std::uintptr_t>(&SlotDetour_CampaignComplete))) {
        LogLine(L"[gameplay] campaign_complete slot unreadable; refusing.");
        return false;
    }
    g_trampolineCampaignComplete = moduleBase + kTrampCampaignCompleteRva;

    const std::uintptr_t slotCollPopulate = moduleBase + kSlotCollPopulateRva;
    std::uintptr_t curCollPopulate = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotCollPopulate), &curCollPopulate,
                  sizeof(curCollPopulate)) ||
        (curCollPopulate != 0 &&
         curCollPopulate != reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleManagerPopulate))) {
        LogLine(L"[gameplay] coll_populate slot unreadable; refusing.");
        return false;
    }
    g_trampolineCollPopulate = moduleBase + kTrampCollPopulateRva;

    const std::uintptr_t slotApplyCosmeticSkin = moduleBase + kSlotApplyCosmeticSkinRva;
    std::uintptr_t curApplyCosmeticSkin = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotApplyCosmeticSkin), &curApplyCosmeticSkin,
                  sizeof(curApplyCosmeticSkin)) ||
        (curApplyCosmeticSkin != 0 &&
         curApplyCosmeticSkin != reinterpret_cast<std::uintptr_t>(&SlotDetour_ApplyCosmeticSkinData))) {
        LogLine(L"[gameplay] apply_cosmetic_skin slot unreadable; refusing.");
        return false;
    }
    g_trampolineApplyCosmeticSkin = moduleBase + kTrampApplyCosmeticSkinRva;

    const std::uintptr_t slotFxAllocHandle = moduleBase + kSlotFxAllocHandleRva;
    std::uintptr_t curFxAllocHandle = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotFxAllocHandle), &curFxAllocHandle,
                  sizeof(curFxAllocHandle)) ||
        (curFxAllocHandle != 0 &&
         curFxAllocHandle != reinterpret_cast<std::uintptr_t>(&SlotDetour_FxAllocHandle))) {
        LogLine(L"[gameplay] fx_alloc_handle slot unreadable; refusing.");
        return false;
    }
    g_trampolineFxAllocHandle = moduleBase + kTrampFxAllocHandleRva;

    const std::uintptr_t slotEquippedSerialize = moduleBase + kSlotEquippedSerializeRva;
    std::uintptr_t curEquippedSerialize = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotEquippedSerialize), &curEquippedSerialize,
                  sizeof(curEquippedSerialize)) ||
        (curEquippedSerialize != 0 &&
         curEquippedSerialize != reinterpret_cast<std::uintptr_t>(&SlotDetour_EquippedSerialize))) {
        LogLine(L"[gameplay] equipped_serialize slot unreadable; refusing.");
        return false;
    }
    g_trampolineEquippedSerialize = moduleBase + kTrampEquippedSerializeRva;

    const std::uintptr_t slotSetCosmeticFx = moduleBase + kSlotSetCosmeticFxRva;
    std::uintptr_t curSetCosmeticFx = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotSetCosmeticFx), &curSetCosmeticFx,
                  sizeof(curSetCosmeticFx)) ||
        (curSetCosmeticFx != 0 &&
         curSetCosmeticFx != reinterpret_cast<std::uintptr_t>(&SlotDetour_SetCosmeticSkinFX))) {
        LogLine(L"[gameplay] set_cosmetic_fx slot unreadable; refusing.");
        return false;
    }
    g_trampolineSetCosmeticFx = moduleBase + kTrampSetCosmeticFxRva;

    const std::uintptr_t slotFxSetup = moduleBase + kSlotFxSetupRva;
    std::uintptr_t curFxSetup = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotFxSetup), &curFxSetup,
                  sizeof(curFxSetup)) ||
        (curFxSetup != 0 &&
         curFxSetup != reinterpret_cast<std::uintptr_t>(&SlotDetour_FxSetup))) {
        LogLine(L"[gameplay] fx_setup slot unreadable; refusing.");
        return false;
    }
    g_trampolineFxSetup = moduleBase + kTrampFxSetupRva;

    const std::uintptr_t slotFxStartParticle = moduleBase + kSlotFxStartParticleRva;
    std::uintptr_t curFxStartParticle = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotFxStartParticle), &curFxStartParticle,
                  sizeof(curFxStartParticle)) ||
        (curFxStartParticle != 0 &&
         curFxStartParticle != reinterpret_cast<std::uintptr_t>(&SlotDetour_FxStartParticle))) {
        LogLine(L"[gameplay] fx_start_particle slot unreadable; refusing.");
        return false;
    }
    g_trampolineFxStartParticle = moduleBase + kTrampFxStartParticleRva;

    const std::uintptr_t slotFxUpdateParticle = moduleBase + kSlotFxUpdateParticleRva;
    std::uintptr_t curFxUpdateParticle = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotFxUpdateParticle), &curFxUpdateParticle,
                  sizeof(curFxUpdateParticle)) ||
        (curFxUpdateParticle != 0 &&
         curFxUpdateParticle != reinterpret_cast<std::uintptr_t>(&SlotDetour_FxUpdateParticle))) {
        LogLine(L"[gameplay] fx_update_particle slot unreadable; refusing.");
        return false;
    }
    g_trampolineFxUpdateParticle = moduleBase + kTrampFxUpdateParticleRva;

    const std::uintptr_t slotFxStartLight = moduleBase + kSlotFxStartLightRva;
    std::uintptr_t curFxStartLight = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotFxStartLight), &curFxStartLight,
                  sizeof(curFxStartLight)) ||
        (curFxStartLight != 0 &&
         curFxStartLight != reinterpret_cast<std::uintptr_t>(&SlotDetour_FxStartLight))) {
        LogLine(L"[gameplay] fx_start_light slot unreadable; refusing.");
        return false;
    }
    g_trampolineFxStartLight = moduleBase + kTrampFxStartLightRva;

    const std::uintptr_t slotFxUpdateLight = moduleBase + kSlotFxUpdateLightRva;
    std::uintptr_t curFxUpdateLight = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotFxUpdateLight), &curFxUpdateLight,
                  sizeof(curFxUpdateLight)) ||
        (curFxUpdateLight != 0 &&
         curFxUpdateLight != reinterpret_cast<std::uintptr_t>(&SlotDetour_FxUpdateLight))) {
        LogLine(L"[gameplay] fx_update_light slot unreadable; refusing.");
        return false;
    }
    g_trampolineFxUpdateLight = moduleBase + kTrampFxUpdateLightRva;

    const std::uintptr_t slotFxCbGetTimeGroup = moduleBase + kSlotFxCbGetTimeGroupRva;
    std::uintptr_t curFxCbGetTimeGroup = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotFxCbGetTimeGroup), &curFxCbGetTimeGroup,
                  sizeof(curFxCbGetTimeGroup)) ||
        (curFxCbGetTimeGroup != 0 &&
         curFxCbGetTimeGroup != reinterpret_cast<std::uintptr_t>(&SlotDetour_FxCallbackGetTimeGroup))) {
        LogLine(L"[gameplay] fx_cb_get_time_group slot unreadable; refusing.");
        return false;
    }
    g_trampolineFxCbGetTimeGroup = moduleBase + kTrampFxCbGetTimeGroupRva;

    const std::uintptr_t slotIsInPhotoMode = moduleBase + kSlotIsInPhotoModeRva;
    std::uintptr_t curIsInPhotoMode = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotIsInPhotoMode), &curIsInPhotoMode,
                  sizeof(curIsInPhotoMode)) ||
        (curIsInPhotoMode != 0 &&
         curIsInPhotoMode != reinterpret_cast<std::uintptr_t>(&SlotDetour_IsInPhotoMode))) {
        LogLine(L"[gameplay] is_in_photo_mode slot unreadable; refusing.");
        return false;
    }
    g_trampolineIsInPhotoMode = moduleBase + kTrampIsInPhotoModeRva;

    const std::uintptr_t slotApplyEquippedSkins = moduleBase + kSlotApplyEquippedSkinsRva;
    std::uintptr_t curApplyEquippedSkins = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotApplyEquippedSkins), &curApplyEquippedSkins,
                  sizeof(curApplyEquippedSkins)) ||
        (curApplyEquippedSkins != 0 &&
         curApplyEquippedSkins != reinterpret_cast<std::uintptr_t>(&SlotDetour_ApplyEquippedSkins))) {
        LogLine(L"[gameplay] apply_equipped_skins slot unreadable; refusing.");
        return false;
    }
    g_trampolineApplyEquippedSkins = moduleBase + kTrampApplyEquippedSkinsRva;

    const std::uintptr_t slotApplyEquippedCharSkin = moduleBase + kSlotApplyEquippedCharSkinRva;
    std::uintptr_t curApplyEquippedCharSkin = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotApplyEquippedCharSkin), &curApplyEquippedCharSkin,
                  sizeof(curApplyEquippedCharSkin)) ||
        (curApplyEquippedCharSkin != 0 &&
         curApplyEquippedCharSkin != reinterpret_cast<std::uintptr_t>(&SlotDetour_ApplyEquippedCharacterSkin))) {
        LogLine(L"[gameplay] apply_equipped_char_skin slot unreadable; refusing.");
        return false;
    }
    g_trampolineApplyEquippedCharSkin = moduleBase + kTrampApplyEquippedCharSkinRva;

    const std::uintptr_t slotWhDtor = moduleBase + kSlotWhDtorRva;
    std::uintptr_t curWhDtor = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotWhDtor), &curWhDtor,
                  sizeof(curWhDtor)) ||
        (curWhDtor != 0 &&
         curWhDtor != reinterpret_cast<std::uintptr_t>(&SlotDetour_WhDtor))) {
        LogLine(L"[gameplay] wh_dtor slot unreadable; refusing.");
        return false;
    }
    g_trampolineWhDtor = moduleBase + kTrampWhDtorRva;

    const std::uintptr_t slotCollScan = moduleBase + kSlotCollScanRva;
    std::uintptr_t curCollScan = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotCollScan), &curCollScan,
                  sizeof(curCollScan)) ||
        (curCollScan != 0 &&
         curCollScan != reinterpret_cast<std::uintptr_t>(&SlotDetour_CollScan))) {
        LogLine(L"[gameplay] coll_scan slot unreadable; refusing.");
        return false;
    }
    g_trampolineCollScan = moduleBase + kTrampCollScanRva;

    const std::uintptr_t slotSaveSlotUpd = moduleBase + kSlotSaveSlotUpdRva;
    std::uintptr_t curSaveSlotUpd = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotSaveSlotUpd), &curSaveSlotUpd,
                  sizeof(curSaveSlotUpd)) ||
        (curSaveSlotUpd != 0 &&
         curSaveSlotUpd != reinterpret_cast<std::uintptr_t>(&SlotDetour_ButtonCampaignSaveSlotUpdate))) {
        LogLine(L"[gameplay] save_slot_upd slot unreadable; refusing.");
        return false;
    }
    g_trampolineSaveSlotUpd = moduleBase + kTrampSaveSlotUpdRva;

    const std::uintptr_t slotDiffSelectUpd = moduleBase + kSlotDiffSelectUpdRva;
    std::uintptr_t curDiffSelectUpd = 0;
    if (!SafeRead(reinterpret_cast<void*>(slotDiffSelectUpd), &curDiffSelectUpd,
                  sizeof(curDiffSelectUpd)) ||
        (curDiffSelectUpd != 0 &&
         curDiffSelectUpd != reinterpret_cast<std::uintptr_t>(&SlotDetour_DiffSelectOnUpdated))) {
        LogLine(L"[gameplay] diff_select_upd slot unreadable; refusing.");
        return false;
    }
    g_trampolineDiffSelectUpd = moduleBase + kTrampDiffSelectUpdRva;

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
        !WriteSlot(slotBossBarDeact, reinterpret_cast<std::uintptr_t>(&SlotDetour_BossBarDeactivate)) ||
        !WriteSlot(slotAeKillAllEnc, reinterpret_cast<std::uintptr_t>(&SlotDetour_AeKillAllInEncounter)) ||
        !WriteSlot(slotAeEncUserFlag, reinterpret_cast<std::uintptr_t>(&SlotDetour_AeEncUserFlag)) ||
        !WriteSlot(slotPerkAdd, reinterpret_cast<std::uintptr_t>(&SlotDetour_PerkAdd)) ||
        !WriteSlot(slotAnimLogicEvent, reinterpret_cast<std::uintptr_t>(&SlotDetour_HandleAnimLogicEvent)) ||
        !WriteSlot(slotGlobalEncUpdate, reinterpret_cast<std::uintptr_t>(&SlotDetour_GlobalEncUpdate)) ||
        !WriteSlot(slotBreakMoraleShield, reinterpret_cast<std::uintptr_t>(&SlotDetour_BreakMoraleShield)) ||
        !WriteSlot(slotNoticeAiKill, reinterpret_cast<std::uintptr_t>(&SlotDetour_Notice_AIKill)) ||
        !WriteSlot(slotLogicDispatch, reinterpret_cast<std::uintptr_t>(&SlotDetour_LogicDispatch)) ||
        !WriteSlot(slotAkSetState, reinterpret_cast<std::uintptr_t>(&SlotDetour_AkSetState)) ||
        !WriteSlot(slotAkSetSwitch, reinterpret_cast<std::uintptr_t>(&SlotDetour_AkSetSwitch)) ||
        !WriteSlot(slotHasWarehouseItem, reinterpret_cast<std::uintptr_t>(&SlotDetour_HasWarehouseItem)) ||
        !WriteSlot(slotCollListInGame, reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleListInGame)) ||
        !WriteSlot(slotCollListProfile, reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleListProfile)) ||
        !WriteSlot(slotCampaignComplete, reinterpret_cast<std::uintptr_t>(&SlotDetour_CampaignComplete)) ||
        !WriteSlot(slotCollPopulate, reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleManagerPopulate)) ||
        !WriteSlot(slotApplyCosmeticSkin, reinterpret_cast<std::uintptr_t>(&SlotDetour_ApplyCosmeticSkinData)) ||
        !WriteSlot(slotFxAllocHandle, reinterpret_cast<std::uintptr_t>(&SlotDetour_FxAllocHandle)) ||
        !WriteSlot(slotEquippedSerialize, reinterpret_cast<std::uintptr_t>(&SlotDetour_EquippedSerialize)) ||
        !WriteSlot(slotSetCosmeticFx, reinterpret_cast<std::uintptr_t>(&SlotDetour_SetCosmeticSkinFX)) ||
        !WriteSlot(slotFxSetup, reinterpret_cast<std::uintptr_t>(&SlotDetour_FxSetup)) ||
        !WriteSlot(slotFxStartParticle, reinterpret_cast<std::uintptr_t>(&SlotDetour_FxStartParticle)) ||
        !WriteSlot(slotFxUpdateParticle, reinterpret_cast<std::uintptr_t>(&SlotDetour_FxUpdateParticle)) ||
        !WriteSlot(slotFxStartLight, reinterpret_cast<std::uintptr_t>(&SlotDetour_FxStartLight)) ||
        !WriteSlot(slotFxUpdateLight, reinterpret_cast<std::uintptr_t>(&SlotDetour_FxUpdateLight)) ||
        !WriteSlot(slotFxCbGetTimeGroup, reinterpret_cast<std::uintptr_t>(&SlotDetour_FxCallbackGetTimeGroup)) ||
        !WriteSlot(slotIsInPhotoMode, reinterpret_cast<std::uintptr_t>(&SlotDetour_IsInPhotoMode)) ||
        !WriteSlot(slotApplyEquippedSkins, reinterpret_cast<std::uintptr_t>(&SlotDetour_ApplyEquippedSkins)) ||
        !WriteSlot(slotApplyEquippedCharSkin, reinterpret_cast<std::uintptr_t>(&SlotDetour_ApplyEquippedCharacterSkin)) ||
        !WriteSlot(slotWhDtor, reinterpret_cast<std::uintptr_t>(&SlotDetour_WhDtor)) ||
        !WriteSlot(slotCollScan, reinterpret_cast<std::uintptr_t>(&SlotDetour_CollScan)) ||
        !WriteSlot(slotSaveSlotUpd, reinterpret_cast<std::uintptr_t>(&SlotDetour_ButtonCampaignSaveSlotUpdate)) ||
        !WriteSlot(slotDiffSelectUpd, reinterpret_cast<std::uintptr_t>(&SlotDetour_DiffSelectOnUpdated))) {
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
    g_slotAddrs[22] = slotAeKillAllEnc;
    g_slotValues[22] = reinterpret_cast<std::uintptr_t>(&SlotDetour_AeKillAllInEncounter);
    g_slotAddrs[23] = slotAeEncUserFlag;
    g_slotValues[23] = reinterpret_cast<std::uintptr_t>(&SlotDetour_AeEncUserFlag);
    g_slotAddrs[24] = slotPerkAdd;
    g_slotValues[24] = reinterpret_cast<std::uintptr_t>(&SlotDetour_PerkAdd);
    g_slotAddrs[25] = slotAnimLogicEvent;
    g_slotValues[25] = reinterpret_cast<std::uintptr_t>(&SlotDetour_HandleAnimLogicEvent);
    g_slotAddrs[26] = slotGlobalEncUpdate;
    g_slotValues[26] = reinterpret_cast<std::uintptr_t>(&SlotDetour_GlobalEncUpdate);
    g_slotAddrs[27] = slotBreakMoraleShield;
    g_slotValues[27] = reinterpret_cast<std::uintptr_t>(&SlotDetour_BreakMoraleShield);
    g_slotAddrs[28] = slotNoticeAiKill;
    g_slotValues[28] = reinterpret_cast<std::uintptr_t>(&SlotDetour_Notice_AIKill);
    g_slotAddrs[29] = slotLogicDispatch;
    g_slotValues[29] = reinterpret_cast<std::uintptr_t>(&SlotDetour_LogicDispatch);
    g_slotAddrs[30] = slotAkSetState;
    g_slotValues[30] = reinterpret_cast<std::uintptr_t>(&SlotDetour_AkSetState);
    g_slotAddrs[31] = slotAkSetSwitch;
    g_slotValues[31] = reinterpret_cast<std::uintptr_t>(&SlotDetour_AkSetSwitch);
    g_slotAddrs[32] = slotHasWarehouseItem;
    g_slotValues[32] = reinterpret_cast<std::uintptr_t>(&SlotDetour_HasWarehouseItem);
    g_slotAddrs[33] = slotCollListInGame;
    g_slotValues[33] = reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleListInGame);
    g_slotAddrs[34] = slotCollListProfile;
    g_slotValues[34] = reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleListProfile);
    g_slotAddrs[35] = slotCampaignComplete;
    g_slotValues[35] = reinterpret_cast<std::uintptr_t>(&SlotDetour_CampaignComplete);
    g_slotAddrs[36] = slotCollPopulate;
    g_slotValues[36] = reinterpret_cast<std::uintptr_t>(&SlotDetour_CollectibleManagerPopulate);
    g_slotAddrs[37] = slotApplyCosmeticSkin;
    g_slotValues[37] = reinterpret_cast<std::uintptr_t>(&SlotDetour_ApplyCosmeticSkinData);
    g_slotAddrs[38] = slotFxAllocHandle;
    g_slotValues[38] = reinterpret_cast<std::uintptr_t>(&SlotDetour_FxAllocHandle);
    g_slotAddrs[39] = slotEquippedSerialize;
    g_slotValues[39] = reinterpret_cast<std::uintptr_t>(&SlotDetour_EquippedSerialize);
    g_slotAddrs[40] = slotSetCosmeticFx;
    g_slotValues[40] = reinterpret_cast<std::uintptr_t>(&SlotDetour_SetCosmeticSkinFX);
    g_slotAddrs[41] = slotFxSetup;
    g_slotValues[41] = reinterpret_cast<std::uintptr_t>(&SlotDetour_FxSetup);
    g_slotAddrs[42] = slotFxStartParticle;
    g_slotValues[42] = reinterpret_cast<std::uintptr_t>(&SlotDetour_FxStartParticle);
    g_slotAddrs[43] = slotFxUpdateParticle;
    g_slotValues[43] = reinterpret_cast<std::uintptr_t>(&SlotDetour_FxUpdateParticle);
    g_slotAddrs[44] = slotFxStartLight;
    g_slotValues[44] = reinterpret_cast<std::uintptr_t>(&SlotDetour_FxStartLight);
    g_slotAddrs[45] = slotFxUpdateLight;
    g_slotValues[45] = reinterpret_cast<std::uintptr_t>(&SlotDetour_FxUpdateLight);
    g_slotAddrs[46] = slotFxCbGetTimeGroup;
    g_slotValues[46] = reinterpret_cast<std::uintptr_t>(&SlotDetour_FxCallbackGetTimeGroup);
    g_slotAddrs[47] = slotIsInPhotoMode;
    g_slotValues[47] = reinterpret_cast<std::uintptr_t>(&SlotDetour_IsInPhotoMode);
    g_slotAddrs[48] = slotApplyEquippedSkins;
    g_slotValues[48] = reinterpret_cast<std::uintptr_t>(&SlotDetour_ApplyEquippedSkins);
    g_slotAddrs[49] = slotApplyEquippedCharSkin;
    g_slotValues[49] = reinterpret_cast<std::uintptr_t>(&SlotDetour_ApplyEquippedCharacterSkin);
    g_slotAddrs[50] = slotWhDtor;
    g_slotValues[50] = reinterpret_cast<std::uintptr_t>(&SlotDetour_WhDtor);
    g_slotAddrs[51] = slotCollScan;
    g_slotValues[51] = reinterpret_cast<std::uintptr_t>(&SlotDetour_CollScan);
    g_slotAddrs[52] = slotSaveSlotUpd;
    g_slotValues[52] = reinterpret_cast<std::uintptr_t>(&SlotDetour_ButtonCampaignSaveSlotUpdate);
    g_slotAddrs[53] = slotDiffSelectUpd;
    g_slotValues[53] = reinterpret_cast<std::uintptr_t>(&SlotDetour_DiffSelectOnUpdated);

    // CRITICAL ORDERING: Reassert and verify that SlotDetour_FxAllocHandle is active
    // BEFORE enabling g_enableOldFxManager so ZERO legacy non-cosmetic callers can ever
    // allocate an idFXManager handle.
    ReassertSlots();
    std::uintptr_t verifiedFxSlot = 0;
    if (SafeRead(reinterpret_cast<void*>(slotFxAllocHandle), &verifiedFxSlot, sizeof(verifiedFxSlot)) &&
        verifiedFxSlot == reinterpret_cast<std::uintptr_t>(&SlotDetour_FxAllocHandle)) {
        OldFxCvarSetResult fxCvar{};
        SetEnableOldFxManagerCvarSeh(moduleBase, true, &fxCvar);
        wchar_t fxLine[224]{};
        swprintf_s(fxLine,
                   L"[purga-skins] g_enableOldFxManager -> %d (cosmetic-gated, nameOk=%d setStr=%d fb=%d exc=%d)",
                   fxCvar.intValueAfter,
                   fxCvar.verifiedName ? 1 : 0,
                   fxCvar.setStringOk ? 1 : 0,
                   fxCvar.directFallbackUsed ? 1 : 0,
                   fxCvar.exceptionCaught ? 1 : 0);
        LogLine(fxLine);
    } else {
        LogLine(L"[purga-skins] fx_alloc_handle slot verification failed; keeping g_enableOldFxManager=0.");
    }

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

    wchar_t line[288]{};
    swprintf_s(line,
               L"[gameplay] active (AddScore + DeferredDamage + ShieldParry + AIKilled + HUD + Damage + SpearMeter + PurgaMode + JuicioFinal + PurgaRewards + TargetSpawn + BlueFire + MultiBossHUD + PurgaTwinLeaders + MoraleSync + ExtraWaves + RocolaMusic), stage %d.",
               g_gameplayStage.load());
    LogLine(line);

    StartRuntimePublisher();
    return true;
}

} // namespace survival_shield
