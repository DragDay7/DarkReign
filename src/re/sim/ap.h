#pragma once

#include "core/dk_structs.h"

namespace dk {

int AP_IsEnabled();
void AP_Init();
void AP_Close();
void AP_AddBuilding(BUILDING* building);
void AP_RemoveBuilding(BUILDING* building);
BUILDING* AP_FindReplacementPrimary(BUILDING* building);
void AP_SetReplacementPrimary(BUILDING* building, BUILDING* replacement);
void AP_SetPrimaryBuilding(BUILDING* building, int priority, int replace);
void AP_CheckUnitQueues(BUILDING* building);
void AP_BeginConstructUnit(BUILDING* building, UNIT_TYPE* type);
void AP_EndConstructUnit(BUILDING* building, UNIT_TYPE* type);
void AP_QueueStatus(BUILDING* building, int type, int* count, int* paused);
void AP_PauseConstructQueue(BUILDING* building, int type);
void AP_UnpauseConstructQueue(BUILDING* building, int type);
int AP_IsConstructQueuePaused(BUILDING* building, int type);
int AP_IsAnyConstructQueuePaused(int type);
int AP_GetConstructionProgress(BUILDING* building, int type);
int AP_EfficiencyPercentage(BUILDING* building);
BUILDING* AP_PrimaryMakerOfThisUnitType(int team, int type);
int AP_AddBuildingToList(GLL** list, BUILDING* building);
GLL* AP_GetSpecificMakeList(int team, int type);
void AP_DumpDebugInfo();

} // namespace dk
