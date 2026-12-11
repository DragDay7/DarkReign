#pragma once

#include "core/dk_structs.h"
#include "editor/me_brush_object.h"

namespace dk::me_brush_path {

using me_brush::ObjectList;
using me_brush::ObjectNode;
using mm_instant::NativePoint;
using mm_instant::NativeRect;
using mm_instant_ui::Mouse;

struct WaypointNode {
    ObjectNode base;
    WAYPOINT* waypoint;
    TRAIL* trail;
};

int DisplayWaypoint(ME_OBJECT_BRUSH*, void*, TRAIL*, WAYPOINT*, int);
void DisplayWaypointNumber(ME_OBJECT_BRUSH*, void*, WAYPOINT*, int);
void DisplayTrail(ME_OBJECT_BRUSH*, void*, TRAIL*, int);
WaypointNode* ConstructWaypointNode(WaypointNode*, void*, TRAIL*, WAYPOINT*);
void RemoveWaypointNode(WaypointNode*, void*);
int WaypointAt(WaypointNode*, void*, int, int);
void MoveWaypointNode(WaypointNode*, void*, const NativePoint*, const NativePoint*);
NativeRect* WaypointBounds(WaypointNode*, void*, NativeRect*);
void ResetWaypointNode(WaypointNode*, void*);
void SelectWaypointRange(ME_OBJECT_BRUSH*, void*);
void SelectRange(ME_OBJECT_BRUSH*, void*);
void Display(ME_OBJECT_BRUSH*, void*, Mouse*);
void DisplayAux(ME_OBJECT_BRUSH*, void*);
void MoveSelection(ME_OBJECT_BRUSH*, void*, const NativePoint*, const NativePoint*);
void Unselect(ME_OBJECT_BRUSH*, void*, int);
void Select(ME_OBJECT_BRUSH*, void*);
int IsSelectedAt(ME_OBJECT_BRUSH*, void*, Mouse*);
void DeleteSelection(ME_OBJECT_BRUSH*, void*);
void Draw(ME_OBJECT_BRUSH*, void*, mm_instant_ui::Mouse*);
void Assign(ME_OBJECT_BRUSH*, void*, int);
void Clear(ME_OBJECT_BRUSH*, void*);
void Add(ME_OBJECT_BRUSH*, void*);
void Release(ME_OBJECT_BRUSH*, void*);
void Init(ME_OBJECT_BRUSH*, void*);
void Shutdown(ME_OBJECT_BRUSH*, void*);
void Copy(ME_OBJECT_BRUSH*, void*);
void SetMode(ME_OBJECT_BRUSH*, void*, int);
int Contains(ME_OBJECT_BRUSH*, void*, int, int);
void DestroyWaypointNode(WaypointNode*, void*);
ObjectNode* DeleteWaypointNode(WaypointNode*, void*, unsigned);
void AddNode(ObjectList*, void*, ObjectNode*);
ObjectNode* ConstructBaseNode(ObjectNode*, void*);
NativeRect* BaseNodeBounds(ObjectNode*, void*, NativeRect*);
int BaseNodeSelected(ObjectNode*, void*);
int InRange(ObjectNode*, void*, const NativeRect*);
int BaseNodeVisible(ObjectNode*, void*);
ObjectNode* DeleteBaseNode(ObjectNode*, void*, unsigned);
int EqualWaypoint(WaypointNode*, void*, ObjectNode*);
WAYPOINT* WaypointData(WaypointNode*, void*);
int WaypointType(WaypointNode*, void*);

} // namespace dk::me_brush_path

// The index's 004E9E4C is inside IsSelectedAt; its entry is 004E9E40.
