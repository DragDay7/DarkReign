#pragma once

#define DK_SAVEGET_RECORD_HOOK(K, va, name) K(va, name, "saveget.obj")
#define DK_SAVEGET_RECORD_WALKERS(X, K) \
    X(K, 0x004839B0U, Save_GetPartNodes) \
    X(K, 0x00483D10U, Save_GetWaypointNodes) \
    X(K, 0x00483D50U, Save_GetPathNodes) \
    X(K, 0x00483D90U, Save_GetUnitListNodes) \
    X(K, 0x00483DE0U, Save_GetBuildingPackage) \
    X(K, 0x00484030U, Save_GetUnitNodes) \
    X(K, 0x00484210U, Save_GetAcceleratedProductionBuildingList) \
    X(K, 0x004842E0U, Save_GetUnitsQueuedAtBuilding) \
    X(K, 0x00483FD0U, Save_GetTrail) \
    X(K, 0x00484DE0U, Save_GetIdList) \
    X(K, 0x00484E50U, Save_GetCriteria) \
    X(K, 0x00485060U, Save_GetConditions) \
    X(K, 0x00485100U, Save_GetTweakregions) \
    X(K, 0x00485190U, Save_GetSetFlag) \
    X(K, 0x00485230U, Save_GetSpecialForcesHave) \
    X(K, 0x004852E0U, Save_GetSpecialForcesTrigger) \
    X(K, 0x00485370U, Save_GetSpecialForcesRelease) \
    X(K, 0x004853E0U, Save_GetSpecialForcesGive) \
    X(K, 0x00485470U, Save_GetGiveBonusCredits) \
    X(K, 0x00485500U, Save_GetGameMsgData) \
    X(K, 0x00485590U, Save_GetAlliances) \
    X(K, 0x004855A0U, Save_GetCondState) \
    X(K, 0x00485860U, Save_GetConditionTree) \
    X(K, 0x00485A40U, Save_GetUnitList) \
    X(K, 0x00485A90U, Save_GetCLLDataNodes)

#define DK_SAVEGET_GLOBAL_WALKERS(X, K) \
    X(K, 0x004845F0U, Save_GetTeamData) \
    X(K, 0x00484970U, Save_GetAcceleratedProduction) \
    X(K, 0x00484C90U, Save_GetRegions) \
    X(K, 0x00485950U, Save_GetEndconditions)

namespace dk {

#define DK_SAVEGET_RECORD_DECL(_, va, name) void name(void* record);
DK_SAVEGET_RECORD_WALKERS(DK_SAVEGET_RECORD_DECL, unused)
#undef DK_SAVEGET_RECORD_DECL

#define DK_SAVEGET_GLOBAL_DECL(_, va, name) void name();
DK_SAVEGET_GLOBAL_WALKERS(DK_SAVEGET_GLOBAL_DECL, unused)
#undef DK_SAVEGET_GLOBAL_DECL

void Save_GetBuildingNodes(void* record);
void SaveGetCriteriaBoolean(void* record);

} // namespace dk
