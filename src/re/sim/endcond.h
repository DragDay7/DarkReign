#pragma once

#include "core/dk_structs.h"

namespace dk {

int Endcond_DeadItemCheckSingleUnit(int id, int unused);
int Endcond_DeadItemCheckSingleBuilding(int id, int unused);
int Endcond_DeadItemCheckCriteria(END_CRITERIA* criteria, int unused);
int Endcond_DeadItemCheckCondition(END_CONDITION* condition, int unused);
void Endcond_DeadItemAdd(int id, int count);
void Endcond_Init();
void Endcond_Shutdown();
void Endcond_InitCondTree(END_TREE* tree);
void Endcond_FreeCriteria(END_CRITERIA* criteria);
void Endcond_FreeCond(END_CONDITION* condition);
void Endcond_FreeCondState(END_STATE* state);
void Endcond_CloseCondTree(END_TREE* tree);
void Endcond_Free();
int Endcond_ProducerBuilding(const BUILDING* building);
END_CRITERIA* Endcond_CreateCritIncomplete();
int Endcond_CheckEnemyInRegion(int team, const END_CRITERIA* criteria);
int Endcond_CheckTeamInRegion(int team, const END_CRITERIA* criteria);
int Endcond_CheckInRegion(int team, const END_CRITERIA* criteria);
int Endcond_CheckHoldRegion(int team, END_CRITERIA* criteria);
int Endcond_CheckHarassRegion(int team, END_CRITERIA* criteria);
int Endcond_CheckBuildBuilding(int team, END_CRITERIA* criteria);
int Endcond_CheckBeginBuildBuilding(int team, END_CRITERIA* criteria);
int Endcond_CheckBuildUnit(int team, END_CRITERIA* criteria);
int Endcond_CheckMoveUnitsToRegion(int team, END_CRITERIA* criteria);
int Endcond_CheckDestroyBuilding(int team, END_CRITERIA* criteria);
int Endcond_CheckTeamDestroyBuilding(int team, END_CRITERIA* criteria);
int Endcond_CheckHaveCredits(int team, const END_CRITERIA* criteria);
int Endcond_CheckFlag(int team, const END_CRITERIA* criteria);
int Endcond_CheckDestroyUnit(int team, END_CRITERIA* criteria);
int Endcond_CheckTeamDestroyUnit(int team, END_CRITERIA* criteria);
int Endcond_CheckCaptureUnit(int team, END_CRITERIA* criteria);
int Endcond_CheckCollectMineral(int team, const END_CRITERIA* criteria);
int Endcond_CheckCollectResource(int team, const END_CRITERIA* criteria);
int Endcond_CheckCollectWater(int team, const END_CRITERIA* criteria);
int Endcond_CheckKillTeamUnits(int team, const END_CRITERIA* criteria);
int Endcond_CheckDestroyTeamBuildings(int team, const END_CRITERIA* criteria);
int Endcond_CheckTimer(int team, const END_CRITERIA* criteria);
int Endcond_CheckTimerGame(int team, const END_CRITERIA* criteria);
int Endcond_CheckStealPlan(int team, END_CRITERIA* criteria);
int Endcond_CheckKillEnemyUnits(int team, const END_CRITERIA* criteria);
int Endcond_CheckLessUnitsThanEnemy(int team, const END_CRITERIA* criteria);
int Endcond_CheckMoreUnitsThanEnemy(int team, const END_CRITERIA* criteria);
int Endcond_CheckDestroyEnemyBuildings(int team, const END_CRITERIA* criteria);
int Endcond_CheckKillAll(int team);
int Endcond_CheckKillAllAndAllies(int team);
int Endcond_CheckDefaultWinCond(int team);
int Endcond_CheckCriteria(int team, END_CRITERIA* criteria, int tree_kind);
int Endcond_CriteriaResetTimerTime(END_CRITERIA* criteria, int unused);
int Endcond_ConditionResetTimerTime(END_CONDITION* condition, int unused);
void Endcond_EnterState(END_STATE* state, int team, int tree_kind);
int Endcond_ProcessCondTree(END_TREE* tree, int team, int tree_kind);
int Endcond_CheckEndCond(int* team);
void Endcond_GrabCurrentState();
void Endcond_InitStates();
void Endcond_LoadAIPs();
int Endcond_LoadAIPForState(END_STATE* state, int argument);
int Endcond_TimeRemaining(int team);
const char* Endcond_GetDescription(int team, int kind);
char* Endcond_GetName(int team);
void Endcond_SetName(int team, const char* name);
const char* Endcond_LoadDescription(int team, int kind, int* borrowed);

// The matches at 0x47D2B0, 0x47D630 and 0x47F760 begin in preceding switch data.

} // namespace dk
