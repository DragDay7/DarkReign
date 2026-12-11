#pragma once

#include "editor/me_brush_object.h"

namespace dk::me_brush {

struct OverlayNode {
    ObjectNode base;
    std::uint8_t status[400];
    OVERLAY* overlay;
    OVERLAY_EFFECT* effect;
    NativePoint offset;
};

OverlayNode* ConstructOverlayNode(OverlayNode*, void*, OVERLAY*);
void DestroyOverlayNode(OverlayNode*, void*);
NativeRect* OverlayBounds(OverlayNode*, void*, NativeRect*);
void MoveOverlay(OverlayNode*, void*, const NativePoint*, const NativePoint*);
void ResetOverlay(OverlayNode*, void*);
void HighlightOverlay(OverlayNode*, void*);
void UnhighlightOverlay(OverlayNode*, void*);
void RemoveOverlay(OverlayNode*, void*);
void DuplicateOverlay(OverlayNode*, void*);
void DrawOverlayFootprint(OverlayNode*, void*);
int IsOverlayVisible(OverlayNode*, void*);
void ApplyOverlayEffects(OverlayNode*, void*);
void RemoveOverlayEffects(OverlayNode*, void*);
ObjectNode* DeleteOverlayNode(OverlayNode*, void*, unsigned);
int EqualOverlay(OverlayNode*, void*, ObjectNode*);
OVERLAY* OverlayData(OverlayNode*, void*);
int OverlayNodeType(OverlayNode*, void*);

} // namespace dk::me_brush
