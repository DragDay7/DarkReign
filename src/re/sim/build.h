#pragma once

#include "core/dk_structs.h"

namespace dk {

void Build_Init();
void Build_Close();
void Build_FreeType(BUILDING_TYPE* type);
void Build_InitType(BUILDING_TYPE* type);
BUILDING_TYPE* Build_NewType();
BUILDING_TYPE* Build_FindType(const char* name);
BUILDING* Build_Alloc();
void Build_Free(BUILDING* building);
void Build_DeAllocUnused();
void Build_DeAlloc();
void Build_DeAllocTypes();
int Build_Available(const BUILDING* building);
int Build_PlayAnimation(BUILDING* building, int action, int mode);
void Build_UpdateActionIndicator(BUILDING* building);
int Build_HealthLevel(const BUILDING* building);
void Build_SetFrame(BUILDING* building);
int Build_GetFrame(const BUILDING* building);
void Build_UpdateAnimation(BUILDING* building);
void Build_ChangeOrder(BUILDING* building, int category);
void Build_ToggleRepairing(BUILDING* building);
void Build_SetupTimer(BUILDING* building, int time);
void Build_SellResources(BUILDING* building);
int Build_SellOneResource(BUILDING* building, int resource);
void Build_CreateResources(BUILDING* building);
void Build_ChangeResourceSupply(int team, int resource, int delta);
void Build_ChangeResourceUsage(int team, int resource, int delta);
void Build_ChangeStoredResource(BUILDING* building, int resource, int delta, int track);
void Build_AdjustResourceDatabase(BUILDING* building, int direction);
void Build_SetRenderType(BUILDING* building, int render_type, int team);
BUILDING_TYPE* Build_SymbolToType(const char* name);
void Build_SetHitpoints(BUILDING* building, int hp);
void Build_CompleteConstruction(BUILDING* building);
BUILDING* Build_NewAt(BUILDING_TYPE* type, int team, int x, int y);
void Build_NewPtr(BUILDING* building, BUILDING_TYPE* type, int team, int id, int x, int y, int completed);
BUILDING* Build_NewAtCompleted(BUILDING_TYPE* type, int team, int id, int x, int y);
void Build_NewAtCompletedKeepPtr(BUILDING* building, BUILDING_TYPE* type, int team, int id, int x, int y);
int Build_ConstructUnit(BUILDING* building, UNIT_TYPE* type);
void Build_FlagEfficiencyReCalc(int team);
BUILDING* Build_IsBuildingAtXY(int x, int y);
BUILDING* Build_TileIsBuilding(int x, int y);
BUILDING* Build_IsSolidBuildingAtXY(int x, int y);
int Build_IsBuildingTooClose(int team, const BUILDING_TYPE* type, int x, int y, int unused);
void Build_SetBuildingPtr(BUILDING* building, void* result);
int Build_CanUnitBuildHere(UNIT* unit, const BUILDING_TYPE* type, int x, int y, std::uint8_t* status);
int Build_OnScreen(const BUILDING* building);
void Build_MaybeUnFog(BUILDING* building);
void Build_MaybeUnFogAll();
void Build_CheckUnitQueues(BUILDING* building);
void Build_ProcessHealingEtc(BUILDING* building);
void Build_DoRepairs(BUILDING* building);
int Build_IsBuildingPackable(const BUILDING* building);
void Build_DoPackBuilding(BUILDING* building);
BUILDING* Build_DoUnpackBuilding(UNIT* unit, int x, int y);
int Build_ProcessPackingUp(BUILDING* building);
int Build_ProcessConstruction(BUILDING* building);
int Build_ProcessUnitConstruction(BUILDING* building);
void Build_Business();
BUILDING* Build_FindNearestOneOfType(const BUILDING_TYPE* type, int team, int x, int y);
BUILDING* Build_FindNearestSuitableOneOfType(const BUILDING_TYPE* type, int team,
    std::uint8_t neutral, int resource, int x, int y);
void Build_DoDamaged(BUILDING* building, int hp);
void Build_Delete(BUILDING* building);
void Build_DeleteKeepPtr(BUILDING* building);
void Build_ActuallyDelete(BUILDING* building, int reclaim);
BUILDING* Build_GetFreeMaker(int team, std::uint16_t type);
void Build_ResetPrimaries(int team, int type);
int Build_TotalResourceCollected(int team, int resource);
int Build_HoldAvailable(BUILDING* building, UNIT* unit);
int Build_HoldHowMany(BUILDING* building);
void Build_HoldAddUnit(BUILDING* building, UNIT* unit);
int Build_HoldEjectUnit(BUILDING* building, int id);
void Build_SpyDeleteAll(BUILDING* building);
void Build_SpyEjectAll(BUILDING* building);
int Build_HoldEjectAll(BUILDING* building);
void Build_HoldDeleteAll(BUILDING* building);
int Build_HoldEjectAllCritical(BUILDING* building);
int Build_HoldEjectLast(BUILDING* building);
int Build_HoldTeleportUnit(BUILDING* building, int id, int x, int y);
int Build_HoldTeleportAll(BUILDING* building, int x, int y);
void Build_SellBuilding(BUILDING* building);
void Build_CancelBuilding(BUILDING* building);
void Build_UpgradeBuilding(BUILDING* building);
BUILDING* Build_BuildingWithBayAt(int x, int y);
int Build_EfficiencyPercentage(BUILDING* building);
int Build_EfficiencyAdjust(BUILDING* building, int value);
void Build_FindClosestTileOnBuilding(const BUILDING* building, int x, int y, int* out_x, int* out_y, int solid);
void Build_GetCentrePosition(const BUILDING* building, int* x, int* y);
int Build_CanUpgrade(const BUILDING* building);
int Build_HavePrereqsForUpgrade(const BUILDING* building);
MINI_BUILDING* Build_AddMiniBuilding(BUILDING* building);
void Build_UpdateMiniBuilding(MINI_BUILDING* node);
void Build_IterateDisplayableMiniBuildings(void (* visit)(MINI_BUILDING*));
void Build_DestroyMiniBuilding(MINI_BUILDING* node);
void Build_ScanFogForTeam(int team);
BUILDING* Build_ID2Pointer(int id);
int Build_TogglePowerUse(BUILDING* building);
int Build_IsInBuildingArea(const BUILDING_TYPE* type, int left, int top, int x, int y);
int Build_CalcAttackPos(BUILDING* building, UNIT* unit, int* x, int* y);
int Build_CalcBuildingPos(const BUILDING_TYPE* type, int left, int top, const UNIT* unit,
    int from_x, int from_y, int outside, int visible_team, int* out_x, int* out_y);
BUILDING* Build_FindRepairBuilding(int team, std::uint8_t air, int x, int y);
BUILDING* Build_FindRearmBuilding(int team, std::uint8_t air, int x, int y);
void Save_GetBuildings();
int Build_CountBuildingsAvail(int team);
int Build_CountUnitsAvail(int team);
int Build_CountUpgradesAvail(int team);
void Build_PauseConstruction(BUILDING* building);
void Build_UnpauseConstruction(BUILDING* building);
std::uint8_t Build_IsPaused(const BUILDING* building);
void Build_CancelConstruction(BUILDING* building);
void Build_BuildTimesProcess();
int Build_UnitBuildTimeGet(const UNIT_TYPE* type, int* elapsed, int* total);
void Build_UnitQueueGetLocation(BUILDING* building, int slot, int* x, int* y);
void Build_UnitQueueValidateRemoveUnit(BUILDING* building, UNIT* removed);
void Build_UnitQueueAddUnit(BUILDING* building, UNIT* unit);
void Build_UnitQueueRemoveUnit(BUILDING* building, UNIT* unit);
void Build_UnitQueueBuildingRemoved(BUILDING* building);
void Build_UnitQueueCleanUp(BUILDING* building);
UNIT* Build_UnitQueueGetClosestUnit(int x, int y, BUILDING* building);
void Build_InitTaskTable();
void Build_UpdateRenderInfo(BUILDING* building);
void Build_UpdateRelationRelatedInformationForTeam(int team);
void Build_UpdateAllRenderInfo(BUILDING* building);
void Build_PowerDown(BUILDING* building);
void Build_PowerUp(BUILDING* building);
void Build_PowerDownActives(BUILDING* building);
int Build_CountActives(const BUILDING_TYPE* type);
int Build_CanBuildHere(const BUILDING_TYPE* type, int x, int y, std::uint8_t* status, BUILDING* existing);

} // namespace dk

// Build_SetBuildingPtr (004C5960) returns in three bytes; leave its entry native.
// The 004C9120 and 004CDD10 matches start in switch data; hook the actual prologues.
