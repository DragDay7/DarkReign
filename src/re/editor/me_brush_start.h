#pragma once

#include "editor/me_brush.h"
#include "core/dk_structs.h"

namespace dk::me_brush_start {

using StartPosition = TeamStartPosition;
struct StartNode {
    const std::uintptr_t* table;
    StartNode* next;
    StartNode* previous;
    StartPosition tracked;
    unsigned flags;
    StartPosition* position;
};

void DisplayLocations(ME_EDITOR_PREFIX*, void*);
void Draw(ME_BRUSH*, void*, const MeMouse*);
StartNode* ConstructNode(StartNode*, void*, StartPosition*);
void RemoveNode(StartNode*, void*);
void MoveNode(StartNode*, void*, const mm_instant::NativePoint* delta, const mm_instant::NativePoint*);
mm_instant::NativeRect* NodeBounds(StartNode*, void*, mm_instant::NativeRect*);
void ResetNode(StartNode*, void*);
StartNode* DeleteNode(StartNode*, void*, unsigned flags);
int EqualNode(StartNode*, void*, void*);
void* NodeData(StartNode*, void*);
int NodeType(StartNode*, void*);

} // namespace dk::me_brush_start
