#include "editor/me_brush_ovl.h"

#include "core/dk_globals.h"
#include "render/effects.h"
#include "core/id.h"
#include "core/line.h"
#include "world/map.h"
#include "editor/me_minimap.h"
#include "render/ovl.h"

#include <algorithm>

namespace dk::me_brush {
namespace {

const auto& overlay_table() {
    static const auto table = [] {
        auto result = BaseNodeTable();
        assign(result, 0x00, DeleteOverlayNode);
        assign(result, 0x04, OverlayNodeType);
        assign(result, 0x08, OverlayData);
        assign(result, 0x0C, EqualOverlay);
        assign(result, 0x10, OverlayBounds);
        assign(result, 0x14, HighlightOverlay);
        assign(result, 0x18, UnhighlightOverlay);
        assign(result, 0x20, RemoveOverlay);
        assign(result, 0x24, MoveOverlay);
        assign(result, 0x28, ResetOverlay);
        assign(result, 0x60, DuplicateOverlay);
        assign(result, 0x64, DrawOverlayFootprint);
        assign(result, 0x68, IsOverlayVisible);
        return result;
    }();
    return table;
}

int clamp_tile(int tile, int limit) {
    return (std::min)((std::max)(tile, 1), limit - 1);
}

void adjust_effects(const OverlayNode& node, bool apply) {
    const auto& effect = *node.effect;
    const int left = node.overlay->tile_x + node.offset.x;
    const int top = node.overlay->tile_y + node.offset.y;
    if (apply && Map_ValidLocation(left, top)) {
        Line_GetElement(left, top, original_data::str_00601874, 0xD1);
    }
    const auto* cells = static_cast<const std::int8_t*>(effect.cells);
    for (int row = 0; row < effect.height; ++row) {
        for (int column = 0; column < effect.width; ++column) {
            const int x = left + column;
            const int y = top + row;
            if (!Map_ValidLocation(x, y)) continue;
            auto& cell = *Line_GetElement(x, y, apply ? original_data::str_006018A8 : original_data::str_006018DC,
                                         apply ? 0xDA : 0x100);
            const int terrain = *cells++;
            const int delta = *cells++;
            if (!apply && terrain != 31) Map_SetEffects(x, y, 31);
            const int height = std::clamp((cell.height_word & 31) + (apply ? delta : -delta), 0, 16);
            cell.height_word = static_cast<std::uint16_t>((cell.height_word & ~31U) | height);
            if (apply && terrain != 31) Map_SetEffects(x, y, terrain);
        }
    }
}

} // namespace

OverlayNode* ConstructOverlayNode(OverlayNode* node, void*, OVERLAY* overlay) {
    ConstructNode(&node->base, overlay_table());
    node->offset.vtable = mm_instant::MakeNativePoint(0, 0).vtable;
    node->overlay = overlay;
    if (!overlay) return node;
    ResetOverlay(node, nullptr);
    const char* name = overlay_types()[overlay->type].name;
    node->effect = Effects_FindOvlEffect(name);
    int x, y;
    Ovl_GetEffectsPos(overlay, &x, &y);
    node->offset.x = x - overlay->tile_x;
    node->offset.y = y - overlay->tile_y;
    RemoveOverlayEffects(node, nullptr);
    Ovl_CanBuildHere(name, x, y, node->status, 0);
    ApplyOverlayEffects(node, nullptr);
    return node;
}

void DestroyOverlayNode(OverlayNode* node, void*) {
    DestroyObjectNode(&node->base, nullptr);
}

NativeRect* OverlayBounds(OverlayNode* node, void*, NativeRect* result) {
    const auto& overlay = *node->overlay;
    return SpriteBounds(result, overlay.element, overlay.x, overlay.y);
}

void MoveOverlay(OverlayNode* node, void*, const NativePoint* delta, const NativePoint*) {
    auto* overlay = node->overlay;
    node->base.x += delta->x;
    node->base.y += delta->y;
    const int x = node->base.x / 24;
    const int y = node->base.y / 24;
    if (x == overlay->tile_x && y == overlay->tile_y) return;
    const int target_x = clamp_tile(x, map_width());
    const int target_y = clamp_tile(y, map_height());
    const char* name = overlay_types()[overlay->type].name;
    RemoveOverlayEffects(node, nullptr);
    if (Ovl_CanBuildHere(name, target_x + node->offset.x, target_y + node->offset.y, node->status, 0)) {
        Ovl_MoveTo(overlay, target_x, target_y);
    }
    ApplyOverlayEffects(node, nullptr);
}

void ResetOverlay(OverlayNode* node, void*) {
    if (!node->overlay) return;
    node->base.x = node->overlay->tile_x * 24;
    node->base.y = node->overlay->tile_y * 24;
}

void HighlightOverlay(OverlayNode* node, void*) {
    if (node->overlay) Ovl_Hilite(node->overlay);
}

void UnhighlightOverlay(OverlayNode* node, void*) {
    if (node->overlay) Ovl_UnHilite(node->overlay, 0);
}

void RemoveOverlay(OverlayNode* node, void*) {
    if (!node->overlay) return;
    RemoveOverlayEffects(node, nullptr);
    Ovl_Delete(node->overlay);
    --::dk::map_editor.overlay_count;
}

void DuplicateOverlay(OverlayNode* node, void*) {
    call(&node->base, 0x18);
    const auto& source = *node->overlay;
    const auto& type = overlay_types()[source.type];
    node->overlay = Ovl_New(type.index, Id_New(), -1, type.display_layer, type.sprite,
                            type.x_extent, type.y_extent, source.tile_x, source.tile_y);
    ApplyOverlayEffects(node, nullptr);
    if (node->overlay->type != -1) ++::dk::map_editor.overlay_count;
    MeMiniMap_DrawOverlay(EditorMinimap(), nullptr, node->overlay);
    call(&node->base, 0x14);
}

void DrawOverlayFootprint(OverlayNode* node, void*) {
    const int x = clamp_tile(node->base.x / 24, map_width()) + node->offset.x;
    const int y = clamp_tile(node->base.y / 24, map_height()) + node->offset.y;
    DrawFootprint(x, y, node->effect->width, node->effect->height, node->status);
}

int IsOverlayVisible(OverlayNode* node, void*) { return IsNodeVisible(&node->base); }

void ApplyOverlayEffects(OverlayNode* node, void*) { adjust_effects(*node, true); }

void RemoveOverlayEffects(OverlayNode* node, void*) {
    if (node->overlay) adjust_effects(*node, false);
}

ObjectNode* DeleteOverlayNode(OverlayNode* node, void*, unsigned flags) {
    return DeleteNode(&node->base, flags);
}

int EqualOverlay(OverlayNode* node, void*, ObjectNode* other) {
    return slot<void* (*)(ObjectNode*, void*)>(other, 8)(other, nullptr) == node->overlay;
}

OVERLAY* OverlayData(OverlayNode* node, void*) { return node->overlay; }
int OverlayNodeType(OverlayNode*, void*) { return 3; }

} // namespace dk::me_brush
