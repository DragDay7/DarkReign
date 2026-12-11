#pragma once

#include "core/dk_structs.h"

namespace dk {

void Units_ClaimTile(UNIT* unit);
void Units_UnClaimTile(UNIT* unit);
void Units_DisplayHide(UNIT* unit);
void Units_DisplayShow(UNIT* unit);
void Units_FreeUnitType(UNIT_TYPE* type);
void Units_FlushAvailList();
void Units_Init();
void Units_Close();
void Units_InitType(UNIT_TYPE* type);
UNIT_TYPE* Units_NewType();
UNIT_TYPE* Units_FindType(const char* name);
UNIT* Units_New(UNIT_TYPE* type, int team, int id);
void Units_NewInit(UNIT* unit, UNIT_TYPE* type, int team, int id);
void Units_NewKeepPtr(UNIT* unit, UNIT_TYPE* type, int team, int id);
void Units_NewAtKeepPtr(UNIT* unit, UNIT_TYPE* type, int team, int id, int x, int y);
UNIT* Units_NewAt(UNIT_TYPE* type, int team, int id, int x, int y);
int Units_CanCreateNewAt(const UNIT_TYPE* type, int x, int y);
void Units_ActuallyDelete(UNIT* unit, int recycle);
void Units_Delete(UNIT* unit);
void Units_DeleteKeepPtr(UNIT* unit);
void Units_ResetIdleDelay(UNIT* unit);
UNIT_TYPE* Units_SymToTypePtr(const char* name);
UNIT_TYPE* Units_GetTypePtr(int index);
int Units_UnitTypeCount();
void Units_UpdateShadow(UNIT* unit);
void Units_GetShadowFrameAndOrientation(const UNIT* unit, const SPRITE* sprite,
    int* frame, int* orientation);
void Units_SetUnitPosition(UNIT* unit, int x, int y);
void Units_UpdateDisplay(UNIT* unit);
void Units_AddToMap(UNIT* unit);
void Units_RemoveFromMap(UNIT* unit);
void Units_SetUnitToTeam(UNIT* unit, int team);
int Units_IsValidType(const UNIT_TYPE* type);
void Units_PostScenarioLoadProcessing();
void Save_GetUnits();

} // namespace dk
