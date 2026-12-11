#pragma once

#include "editor/me_brush_object.h"

namespace dk::me_brush {

struct BuildingNode {
    ObjectNode base;
    std::uint8_t status[400];
    BUILDING* building;
    int unknown_1ac;
    NativePoint offset;
};

BuildingNode* ConstructBuildingNode(BuildingNode*, void*, BUILDING*);
void MoveUnitRelative(UNIT*, int dx, int dy);
void MoveBuildingRelative(BUILDING*, int dx, int dy);
void SetBuildingTeam(BUILDING*, int team);
NativeRect* BuildingBounds(BuildingNode*, void*, NativeRect*);
void MoveBuilding(BuildingNode*, void*, const NativePoint*, const NativePoint*);
void ResetBuilding(BuildingNode*, void*);
void HighlightBuilding(BuildingNode*, void*);
void UnhighlightBuilding(BuildingNode*, void*);
void RemoveBuilding(BuildingNode*, void*);
void NextBuildingTeam(BuildingNode*, void*);
void DrawBuildingTeam(BuildingNode*, void*, const NativeRect*);
void DuplicateBuilding(BuildingNode*, void*);
void DrawBuildingFootprint(BuildingNode*, void*);
int IsBuildingVisible(BuildingNode*, void*);
ObjectNode* DeleteBuildingNode(BuildingNode*, void*, unsigned);
int EqualBuilding(BuildingNode*, void*, ObjectNode*);
BUILDING* BuildingData(BuildingNode*, void*);
int BuildingNodeType(BuildingNode*, void*);

} // namespace dk::me_brush
