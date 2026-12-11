#pragma once

#include "editor/me_brush_object.h"

namespace dk::me_brush {

struct UnitNode {
    ObjectNode base;
    UNIT* unit;
};

UnitNode* ConstructUnitNode(UnitNode*, void*, UNIT*);
NativeRect* UnitBounds(UnitNode*, void*, NativeRect*);
void MoveUnit(UnitNode*, void*, const NativePoint*, const NativePoint*);
void ResetUnit(UnitNode*, void*);
void HighlightUnit(UnitNode*, void*);
void UnhighlightUnit(UnitNode*, void*);
void RemoveUnit(UnitNode*, void*);
void NextUnitTeam(UnitNode*, void*);
void DrawUnitSight(UnitNode*, void*, const NativeRect*);
void DrawUnitTeam(UnitNode*, void*, const NativeRect*);
void SetUnitTacticalAI(UnitNode*, void*, int, int, int, int);
void CopyUnitTrail(UnitNode*, void*, const TRAIL*, int);
void SetUnitTrailMode(UnitNode*, void*, int);
void DuplicateUnit(UnitNode*, void*);
ObjectNode* DeleteUnitNode(UnitNode*, void*, unsigned);
int EqualUnit(UnitNode*, void*, ObjectNode*);
UNIT* UnitData(UnitNode*, void*);
int UnitNodeType(UnitNode*, void*);
unsigned UnitTenacity(UnitNode*, void*);
unsigned UnitAutonomy(UnitNode*, void*);
unsigned UnitSelfPreservation(UnitNode*, void*);
unsigned UnitAutomove(UnitNode*, void*);
TRAIL* UnitTrail(UnitNode*, void*);
unsigned UnitTrailMode(UnitNode*, void*);

} // namespace dk::me_brush
