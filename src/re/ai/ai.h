#pragma once

#ifdef _WIN32
struct _iobuf;
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

struct AIP;
struct AI_TEAM;
struct BUILDING;
struct STRATEGY_MAP;
struct SPECIAL_FORCES;
struct UNIT;
struct UNIT_TYPE;

int AI_MakeFilename(char* output, const char* name);
STRATEGY_MAP* AI_GetMap();
void AI_PartIntoTeam(UNIT* unit);
void AI_BuildingIntoTeam(BUILDING* building);
void AI_InitTeam(int index, int computer);
void AI_Init();
void AI_WarmBoot(int index);
void AI_Close();
void AI_VerifyUnitList(AI_TEAM* team);
void AI_Process();
int AI_EnableTeam(int team);
int AI_DisableTeam(int team);
int AI_IsAITeam(int team);
int AI_IsEnabled(int team);
void AI_UnitAdd(UNIT* unit, BUILDING* building);
void AI_UnitAppeared(UNIT* unit);
void AI_UnitRemove(UNIT* unit);
void AI_UnitConstructing(UNIT* unit);
void AI_UnitNotConstructing(UNIT* unit);
void AI_BuildingCommenced(BUILDING* building, UNIT* builder);
void AI_BuildingCompleted(BUILDING* building);
void AI_BuildingUpgradeCompleted(BUILDING* building);
void AI_BuildingRemove(BUILDING* building);
void AI_BuildingRemoveUnderConstruction(BUILDING* building);
void AI_BuildingRemoveUnderUpgrade(BUILDING* building);
void AI_BuildingStalled(UNIT* builder);
void AI_SpentCreditSpend(int team, int account, int amount);
void AI_SpentCreditRemove(int team, BUILDING* building, int amount);
void AI_SpentCreditRefund(int team, BUILDING* building, UNIT* builder);
void AI_UnspentCreditAdd(int team, int amount);
void AI_UnspentCreditRemove(int team, int amount);
int AI_UnspentCredits(int team);
void AI_SpecialForcesInit();
void AI_SpecialForcesClose();
SPECIAL_FORCES* AI_SpecialForcesNew(int team, int id);
void AI_SpecialForcesDelete(SPECIAL_FORCES* force);
void AI_SpecialForcesAdd(SPECIAL_FORCES* force, int id);
void AI_SpecialForcesAddPtr(SPECIAL_FORCES* force, UNIT* unit);
void AI_SpecialForcesSubtract(int id);
void AI_SpecialForcesSubtractPtr(UNIT* unit);
SPECIAL_FORCES* AI_IsSpecialForcePtr(UNIT* unit);
SPECIAL_FORCES* AI_IsSpecialForce(int id);
void AI_UnitRemoveFromSpecialForces(UNIT* unit);
void AI_SpecialForcesGroupsIterateBegin(int team);
SPECIAL_FORCES* AI_SpecialForcesGroupsIterateNext();
void AI_SpecialForcesUnitsIterateBegin(SPECIAL_FORCES* group);
UNIT* AI_SpecialForcesUnitsIterateNext();
int AI_SpecialForcesId(SPECIAL_FORCES* group);
SPECIAL_FORCES* AI_IdToSpecialForces(int id);
void AI_SpecialForcesTrigger(SPECIAL_FORCES* group, int left, int top, int right, int bottom);
void AI_SpecialForcesRelease(SPECIAL_FORCES* group);
void AI_SpecialForcesGive(SPECIAL_FORCES* group, int team);
void AI_AIPInit();
AIP* AI_AIPLoad(int team, const char* name);
void AI_AIPSwitch(int team, AIP* aip);
void AI_AIPClose();
void AI_FSMInit();
void AI_FSMNew();
void AI_FSMClose();
void AI_FSMAdd(int team, int option, const char* name);
const char* AI_FSMGetName(int team, int option);
void AI_FSMVariationSet(int team, int option);
int AI_FSMVariationGet(int team);
const char* AI_FSMGetSetVariationName(int team);
void AI_LogState();
void AI_SpecialForcesHave(SPECIAL_FORCES* group, UNIT_TYPE* type, int count);
void AI_SpecialForcesWrite(_iobuf* file);
void AI_ScriptedValueDump(int team);
void AI_RegionTweak(int team, int value, int first, int second, int left, int top, int right, int bottom);
int AI_StrengthGreater(int team, int percentage);
int AI_StrengthWeaker(int team, int percentage);
struct SORTLIST;
struct C_LIST_CELL;
void AI_SaveSortlistTeamMapgrid(SORTLIST* list);
void AI_SaveSortlistSquadMatching(SORTLIST* list);
void AI_SaveIntegerMatrix(int** matrix, int columns, int rows);
void AI_SaveTeamMapgrid(void*** grid);
void AI_SaveTargets(AI_TEAM* team);
void AI_SaveAIBuild(AI_TEAM* team);
void AI_SaveGridcellSquads(void*** grid);
void AI_SaveSquadList(C_LIST_CELL* head, int save_squads);
void AI_SaveStrategyMapTeam(AI_TEAM* team);
void AI_SaveStrategyMap();
void AI_SaveAccount(void* account);
void AI_SaveConstructionProgram(void* program);
void AI_SaveAIPs();
void AI_SaveSpecialForces();
void AI_SaveLocal();
void Save_GetAI();
void AI_LogIntegerMatrix(int** matrix, int columns, int rows);

} // namespace dk
