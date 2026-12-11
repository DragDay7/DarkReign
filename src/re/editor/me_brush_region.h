#pragma once

#include "editor/me_brush.h"
#include "menus/mm_instant_scrollbox.h"

namespace dk::me_brush_region {

struct RegionNode {
    const std::uintptr_t* table;
    RegionNode* next;
    RegionNode* previous;
    int x, y;
    unsigned flags;
    int right, bottom;
    REGION* region;
    int drag;
};
struct RegionRow {
    mm_instant::ScrollItem item;
    REGION* region;
    mm_instant::InterfaceFont* font;
    const void* remap;
    unsigned remap_offset;
};

void InitializeLayer(ME_EDITOR_PREFIX*, void*);
ME_BRUSH* Construct(ME_BRUSH*, void*);
void SetPreviousBrush(ME_BRUSH*, void*, ME_BRUSH*);
void DrawBrush(ME_BRUSH*, void*, const MeMouse*);
void DisplayBrush(ME_BRUSH*, void*, const MeMouse*);
void ReleaseBrush(ME_BRUSH*, void*);
int PaintingCursor(ME_BRUSH*, void*);
void DisplayRegions(ME_EDITOR_PREFIX*, void*);
RegionRow* ConstructRow(RegionRow*, void*, mm_instant::InterfaceFont*, REGION*);
void DrawRow(RegionRow*, void*, const mm_instant::NativePoint*, const mm_instant::NativeRect*, unsigned);
int RowHeight(RegionRow*, void*);
int RowWidth(RegionRow*, void*);
RegionRow* DeleteRow(RegionRow*, void*, unsigned);
const char* ScrollTooltip(void*, void*);
void* DeleteScrollObject(void*, void*, unsigned);
void DestroyScrollObject(void*, void*);

RegionNode* ConstructNode(RegionNode*, void*, REGION*);
void RemoveNode(RegionNode*, void*);
void MoveNode(RegionNode*, void*, const mm_instant::NativePoint*, const mm_instant::NativePoint*);
mm_instant::NativeRect* NodeBounds(RegionNode*, void*, mm_instant::NativeRect*);
void ResetNode(RegionNode*, void*);
void HighlightNode(RegionNode*, void*);
void UnhighlightNode(RegionNode*, void*);
int NodeInRange(RegionNode*, void*, const mm_instant::NativeRect*);
RegionNode* DeleteNode(RegionNode*, void*, unsigned);
int EqualNode(RegionNode*, void*, void*);
void* NodeData(RegionNode*, void*);
int NodeType(RegionNode*, void*);

} // namespace dk::me_brush_region
