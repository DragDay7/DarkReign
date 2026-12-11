#pragma once

#include "core/dk_structs.h"

namespace dk {

struct AiReservedArea {
    std::int16_t x, y, width, height;
};

struct AiReservedAreas {
    AiReservedArea entries[32];
};

struct AiReservationFlags {
    std::uint8_t entries[32];
};

struct AiResourceProducer {
    std::int32_t first, second, building_id;
    struct TeamState {
        std::int32_t assigned, controlled, score;
    } teams[9];
};

void AIBuild_ConstructionBegin(int team, int id);
void AIBuild_ConstructionEnd(int team, int id);
void AIBuild_ConstructionNew(int team);
void AIBuild_ConstructionDelete(int team);
void AIBuild_ConstructionDump(AI_TEAM* team);
bool AIBuild_AreFacilitiesUnderConstruction(int team);
void AIBuild_UnassignedCCDump(AI_TEAM* team);
UNIT* AIBuild_UnassignedCCGet(AI_TEAM* team);
void AIBuild_UnassignedCCAdd(AI_TEAM* team, UNIT* unit);
void AIBuild_UnassignedCCRemove(AI_TEAM* team, UNIT* unit);
void AIBuild_UnassignedTransportDump(AI_TEAM* team);
UNIT* AIBuild_UnassignedTransportGet(AI_TEAM* team);
void AIBuild_UnassignedTransportAdd(AI_TEAM* team, UNIT* unit);
void AIBuild_UnassignedTransportRemove(AI_TEAM* team, UNIT* unit);
void AIBuild_AssignedTransportDump(AI_TEAM* team);
void AIBuild_AssignedTransportAdd(AI_TEAM* team, UNIT* unit);
void AIBuild_AssignedTransportRemove(AI_TEAM* team, UNIT* unit);
void AIBuild_AssignedTransportUnassignBuilding(int building_id);
void AIBuild_ResourceConsumerAdd(AI_TEAM* team, BUILDING* building);
void AIBuild_ResourceConsumerRemove(AI_TEAM* team, int building_id);
int AIBuild_ResourceProducersControlled(int team, int resource);
void AIBuild_ResourceProducerRemove(int building_id);
void AIBuild_ReservedAreaNew(int team);
int AIBuild_ReservedAreaAdd(int team, int x, int y, int width, int height);
void AIBuild_ReservedAreaRemove(int team, int index);
int AIBuild_ReservedAreaIsCellReserved(int team, int x, int y);
int AIBuild_ReservedAreaIsAreaReserved(int team, int x, int y, int width, int height);
void AIBuild_ReservedAreaDump(int team);
void AIBuild_ResourceListNew();
void AIBuild_ResourceListDelete();
void* AIBuild_ResourceListFind(int resource, int index);
void* AIBuild_ResourceListFindBest(int team);
void AIBuild_ResourceListDump(int resource);
int AIBuild_CostOfObject(int id);
void AIBuild_BuildListUpdateRequest(AI_TEAM* team);
int AIBuild_BuildListUpdateRequested(AI_TEAM* team);
void AIBuild_BuildListInit(AI_TEAM* team);
void AIBuild_BuildListNodeAdd(AI_TEAM* team, int id, int account, int count, int kind, void* nodes, int node);
void AIBuild_BuildListRebuild(AI_TEAM* team);
int AIBuild_CanThisUpgradeToThat(std::uint16_t from, int to);
int AIBuild_BuildListWhatToMakeWith(AI_TEAM* team, std::uint16_t maker, int upgrade, int* account, int* x, int* y);
int AIBuild_CanUpgradeTo(std::uint16_t id, int team);
void AIBuild_BuildListGenerateUnitMatching(AI_TEAM* team);
void AIBuild_BuildListGenerateTransports(AI_TEAM* team);
int AIBuildListGeneratePriorityLevel_NUMBER_TO_HAVE(AI_TEAM* team, void* level, int account);
int AIBuildListGeneratePriorityLevel_NUMBER_TO_BUILD(AI_TEAM* team, void* level, int account);
int AIBuildListGeneratePriorityLevel_RATIO_TO_HAVE(AI_TEAM* team, void* level, int account);
int AIBuildListGeneratePriorityLevel_RATIO_TO_BUILD(AI_TEAM* team, void* level, int account);
void AIBuild_BuildListGenerateAccount(AI_TEAM* team, int account);
void AIBuild_ProcessBuilding(AI_TEAM* team, BUILDING* building);
void AIBuild_ProcessUnitConstruction(AI_TEAM* team);
int AIBuild_CanNonBridgeBuildHere(const BUILDING_TYPE* type, int x, int y);
int AIBuild_CanBridgeBuildHere(const BUILDING_TYPE* type, int x, int y);
int AIBuild_CanBuildHere(const BUILDING_TYPE* type, int x, int y);
int AIBuild_IsAreaFreeOfBuildings(int x, int y, int width, int height);
int AIBuild_IsAreaLevel(int x, int y, int width, int height);
int AIBuild_IsSpaceAroundFacility(AI_TEAM* team, const BUILDING_TYPE* type, int x, int y);
int AIBuild_CanMineFitExactlyHere(int team, const BUILDING_TYPE* type, int x, int y);
int AIBuild_CanMineFitHere(int team, const BUILDING_TYPE* type, int x, int y, int* result_x, int* result_y);
int AIBuild_CanUnitBuildHere(AI_TEAM* team, UNIT* unit, const BUILDING_TYPE* type, int x, int y);
int AIBuild_FindNormalFacilityLocation(AI_TEAM* team, int id, int* x, int* y);
int AIBuild_FindFacilityLocation(AI_TEAM* team, int id, int* x, int* y);
void AIBuild_ProcessFacilityConstruction(AI_TEAM* team);
void AIBuild_ProcessFacilityUpgrade(AI_TEAM* team);
void AIBuild_ProcessFacilityRepair(AI_TEAM* team);
void AIBuild_CheckPowerup(AI_TEAM* team);
void AIBuild_ProcessTransportsFindNumberToBuild(AI_TEAM* team);
void AIBuild_TransportCheckLoadType(UNIT* transport, BUILDING* building);
void AIBuild_ProcessTransportsAssignUnassigned(AI_TEAM* team);
void AIBuild_ProcessTransports(AI_TEAM* team);
void AIBuild_TeamProcess(AI_TEAM* team);
void AIBuild_CreditDump(AI_TEAM* team);
void AIBuild_CreditDistribute(int team);
void AIBuild_CreditSubtract(int team, int amount);
void AIBuild_CreditAdd(int team, int amount);
int AIBuild_CreditAddProportional(AI_TEAM* team, int amount);
void AIBuild_CreditAddNonProportional(AI_TEAM* team, int amount);
void AIBuild_CheckReserves(AI_TEAM* team);
void AIBuild_Budget(AI_TEAM* team, const int* weights, const int* caps);
void AIBuild_LocateBase(AI_TEAM* team);
void AIBuild_Init();
void AIBuild_Close();
void AIBuild_TeamInit(AI_TEAM* team);
void AIBuild_TeamClose(AI_TEAM* team);
void AIBuild_AccountDump(AI_TEAM* team, int account);
void AIBuild_TeamExecuteConstructionProgram(AI_TEAM* team, void* program);
void AIBuild_TeamClearConstructionProgram(AI_TEAM* team);
void AIBuild_TeamAddAccount(AI_TEAM* team, int index, void* account);
void AIBuild_TeamRemoveAccount(AI_TEAM* team, int index);
void* AIBuild_ConstructionProgramNew();
void AIBuild_ConstructionProgramDelete(void* address);
void AIBuild_PriorityLevelInit(void* address);
void AIBuild_ConstructionProgramAddAccount(void* address, int index, void* account);
void AIBuild_ConstructionProgramRemoveAccount(void* program, int index);
void* AIBuild_AccountNew(int levels);
void AIBuild_AccountDelete(void* account);
void AIBuild_PriorityLevelIs(void* account, int level, int first, int count, int kind);
void AIBuild_PriorityLevelNodeIs(void* account, int level, int node, int id, int count);
void AIBuild_PriorityLevelNodeChangeNumberToHave(void* account, int level, int node, int count);
void Aibuild_SaveLocal();

// The FacilityRepair pin at 0x44DE0E points to alignment before the 0x44DE10 prologue.

} // namespace dk
