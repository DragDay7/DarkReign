#include "editor/me_brush_unit.h"

#include "render/backbuf.h"
#include "core/debug.h"
#include "core/dk_globals.h"
#include "render/graph.h"
#include "editor/me_bigmap.h"
#include "editor/me_brush_build.h"
#include "editor/me_desktop.h"
#include "editor/me_minimap.h"
#include "render/trail.h"
#include "sim/unitact.h"
#include "sim/unitmisc.h"
#include "sim/unitinit.h"

#include <algorithm>

namespace dk::me_brush {
namespace {

const auto& unit_table() {
    static const auto table = [] {
        auto result = BaseNodeTable();
        assign(result, 0x00, DeleteUnitNode);
        assign(result, 0x04, UnitNodeType);
        assign(result, 0x08, UnitData);
        assign(result, 0x0C, EqualUnit);
        assign(result, 0x10, UnitBounds);
        assign(result, 0x14, HighlightUnit);
        assign(result, 0x18, UnhighlightUnit);
        assign(result, 0x20, RemoveUnit);
        assign(result, 0x24, MoveUnit);
        assign(result, 0x28, ResetUnit);
        assign(result, 0x2C, NextUnitTeam);
        assign(result, 0x30, DrawUnitSight);
        assign(result, 0x34, DrawUnitTeam);
        assign(result, 0x38, SetUnitTacticalAI);
        assign(result, 0x40, UnitTenacity);
        assign(result, 0x44, UnitAutonomy);
        assign(result, 0x48, UnitSelfPreservation);
        assign(result, 0x4C, UnitAutomove);
        assign(result, 0x50, UnitTrail);
        assign(result, 0x54, CopyUnitTrail);
        assign(result, 0x58, SetUnitTrailMode);
        assign(result, 0x5C, UnitTrailMode);
        assign(result, 0x60, DuplicateUnit);
        return result;
    }();
    return table;
}

unsigned bit_for(unsigned shift) { return 1U << (shift & 31); }

} // namespace

UnitNode* ConstructUnitNode(UnitNode* node, void*, UNIT* unit) {
    ConstructNode(&node->base, unit_table());
    node->unit = unit;
    ResetUnit(node, nullptr);
    return node;
}

NativeRect* UnitBounds(UnitNode* node, void*, NativeRect* result) {
    const auto& unit = *node->unit;
    return SpriteBounds(result, unit.primary_part->element, unit.pixel_x, unit.pixel_y);
}

void MoveUnit(UnitNode* node, void*, const NativePoint* delta, const NativePoint*) {
    auto& unit = *node->unit;
    node->base.x += delta->x;
    node->base.y += delta->y;
    const int x = node->base.x / 24;
    const int y = node->base.y / 24;
    if (x == unit.tile_x && y == unit.tile_y) return;
    const int target_x = (std::min)((std::max)(x, 1), map_width() - 1);
    const int target_y = (std::min)((std::max)(y, 1), map_height() - 1);
    if (me::UnitIsValidLocation(unit.type, target_x, target_y)) {
        MoveUnitRelative(&unit, target_x - unit.tile_x, target_y - unit.tile_y);
    }
}

void ResetUnit(UnitNode* node, void*) {
    if (!node->unit) return;
    node->base.x = node->unit->tile_x * 24;
    node->base.y = node->unit->tile_y * 24;
}

void HighlightUnit(UnitNode* node, void*) {
    if (node->unit) Units_Hilite(node->unit);
}

void UnhighlightUnit(UnitNode* node, void*) {
    if (node->unit) Units_UnHilite(node->unit);
}

void RemoveUnit(UnitNode* node, void*) {
    if (!node->unit) return;
    CountUnit(node->unit, static_cast<std::int8_t>(node->unit->team), -1);
    Units_Delete(node->unit);
}

void NextUnitTeam(UnitNode* node, void*) {
    if (!node->unit) return;
    const int team = static_cast<std::int8_t>(node->unit->team);
    if (team >= 8) return;
    call(&node->base, 0x18);
    const int next_team = team + 1;
    Units_GiveUnitToOtherTeam(node->unit, next_team == 8 ? 0 : next_team);
    call(&node->base, 0x14);
}

void DrawUnitSight(UnitNode* node, void*, const NativeRect* clip) {
    if (!node->unit) return;
    const auto point = mm_instant::MakeNativePoint(node->unit->tile_x * 24, node->unit->tile_y * 24);
    NativePoint screen;
    Me_MapToScreen(&screen, &point);
    GRAPH_CLIP_RECT bounds{};
    if (clip) {
        const auto& r = clip->coordinates;
        bounds = {r.x, r.y, r.width, r.height};
    }
    Graph_BmpCircle(Backbuf_GetBackbuffer(), clip ? &bounds : nullptr, nullptr,
                    screen.x, screen.y, node->unit->type->sight * 24,
                    ::dk::interface_frame_palette[9]);
}

void DrawUnitTeam(UnitNode* node, void*, const NativeRect*) {
    if (!node->unit) return;
    DrawTeamText(node->unit->tile_x * 24, node->unit->tile_y * 24,
                 node->unit->id, static_cast<std::int8_t>(node->unit->team),
                 original_data::str_0060198C, original_data::str_00601994,
                 original_data::str_0060199C, original_data::str_006019A4);
}

void SetUnitTacticalAI(UnitNode* node, void*, int tenacity, int autonomy, int preservation,
                                   int automove) {
    if (!node->unit) return;
    if (automove != -1) {
        if (automove < 0 || automove > 2) {
            Debug_Assert(0x8D, original_data::str_006019D8, original_data::str_006019AC);
        }
        Units_SOrderAutomove(node->unit, automove);
        return;
    }
    Units_SOrderStop(node->unit);
    Units_SetUserTenacity(node->unit, tenacity);
    Units_SetUserAutonomy(node->unit, autonomy);
    Units_SetUserSelfPreservation(node->unit, preservation);
}

void CopyUnitTrail(UnitNode* node, void*, const TRAIL* trail, int mode) {
    auto* destination = node->unit->local_trail;
    Trail_ClearTrail(destination);
    Trail_Copy(destination, trail);
    Units_SOrderFollowLocalTrail(node->unit, mode);
}

void SetUnitTrailMode(UnitNode* node, void*, int mode) {
    if (slot<TRAIL* (*)(UnitNode*, void*)>(&node->base, 0x50)(node, nullptr)) {
        Units_SOrderFollowLocalTrail(node->unit, mode);
    }
}

void DuplicateUnit(UnitNode* node, void*) {
    call(&node->base, 0x18);
    const auto& source = *node->unit;
    node->unit = Units_NewAt(source.type, static_cast<std::int8_t>(source.team), -1, source.tile_x, source.tile_y);
    CountUnit(node->unit, static_cast<std::int8_t>(node->unit->team), 1);
    ApplyEditorUnitDefaults(node->unit);
    MeMiniMap_DrawUnit(EditorMinimap(), nullptr, node->unit);
    call(&node->base, 0x14);
}

ObjectNode* DeleteUnitNode(UnitNode* node, void*, unsigned flags) {
    return DeleteNode(&node->base, flags);
}

int EqualUnit(UnitNode* node, void*, ObjectNode* other) {
    return slot<void* (*)(ObjectNode*, void*)>(other, 8)(other, nullptr) == node->unit;
}

UNIT* UnitData(UnitNode* node, void*) { return node->unit; }
int UnitNodeType(UnitNode*, void*) { return 2; }
unsigned UnitTenacity(UnitNode* node, void*) { return bit_for(node->unit->default_behavior[0]); }
unsigned UnitAutonomy(UnitNode* node, void*) { return bit_for(node->unit->default_behavior[1]); }
unsigned UnitSelfPreservation(UnitNode* node, void*) { return bit_for(node->unit->default_behavior[2]); }

unsigned UnitAutomove(UnitNode* node, void*) {
    const auto& order = node->unit->current_order;
    return order.kind == 18 ? bit_for(order.data.words[0]) : 0;
}

TRAIL* UnitTrail(UnitNode* node, void*) {
    auto* trail = node->unit->local_trail;
    return trail->head ? trail : nullptr;
}

unsigned UnitTrailMode(UnitNode* node, void*) {
    const auto& order = node->unit->current_order;
    return order.kind == 9 ? bit_for(static_cast<unsigned>(order.data.trail.value)) : 0;
}

} // namespace dk::me_brush
