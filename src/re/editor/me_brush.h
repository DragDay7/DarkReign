#pragma once

#include "core/dk_structs.h"
#include "editor/me_bigmap.h"

#include <array>

namespace dk::me_brush {

using BrushTable = std::array<std::uintptr_t, 51>;

const BrushTable& BaseTable();
void ConstructBase(ME_BRUSH&, const BrushTable&);

template<class Return = void, class... Args>
Return dispatch(ME_BRUSH* brush, unsigned slot, Args... args) {
    return reinterpret_cast<Return (*)(ME_BRUSH*, void*, Args...)>(brush->table[slot / 4])(
        brush, nullptr, args...);
}

void NewState(ME_BRUSH*, void*, int state);
void UpdateCursor(ME_BRUSH*, void*);
void LostFocus(ME_BRUSH*, void*, const MeMouse*);
void GotFocus(ME_BRUSH*, void*);
void Unselect(ME_BRUSH*, void*, int);
void RightDown(ME_BRUSH*, void*, const MeMouse*);
void RightUp(ME_BRUSH*, void*, const MeMouse*);
void LeftDown(ME_BRUSH*, void*, const MeMouse*);
void LeftUp(ME_BRUSH*, void*, const MeMouse*);
void Moved(ME_BRUSH*, void*, const MeMouse*);
void Display(ME_BRUSH*, void*, const MeMouse*);
mm_instant::NativePoint* CopyPoint(mm_instant::NativePoint*, void*, const mm_instant::NativePoint*);

GRAPH_CLIP_RECT DragBounds(const ME_BRUSH&);
void DrawDragOutline(const ME_BRUSH&, int color);

} // namespace dk::me_brush
