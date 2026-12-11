#include "editor/me_brush_build.h"

#include "sim/build.h"
#include "core/debug.h"
#include "core/dk_globals.h"
#include "world/mapgrid.h"
#include "editor/me_desktop.h"
#include "editor/me_minimap.h"
#include "editor/me_stats.h"
#include "render/ovl.h"
#include "sim/prereq.h"
#include "sim/unitid.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <algorithm>

namespace dk::me_brush {
namespace {

const auto& building_table() {
    static const auto table = [] {
        auto result = BaseNodeTable();
        assign(result, 0x00, DeleteBuildingNode);
        assign(result, 0x04, BuildingNodeType);
        assign(result, 0x08, BuildingData);
        assign(result, 0x0C, EqualBuilding);
        assign(result, 0x10, BuildingBounds);
        assign(result, 0x14, HighlightBuilding);
        assign(result, 0x18, UnhighlightBuilding);
        assign(result, 0x20, RemoveBuilding);
        assign(result, 0x24, MoveBuilding);
        assign(result, 0x28, ResetBuilding);
        assign(result, 0x2C, NextBuildingTeam);
        assign(result, 0x34, DrawBuildingTeam);
        assign(result, 0x60, DuplicateBuilding);
        assign(result, 0x64, DrawBuildingFootprint);
        assign(result, 0x68, IsBuildingVisible);
        return result;
    }();
    return table;
}

int dimension(const BUILDING_TYPE& type, unsigned shift) {
    const auto nibble = (type.placement >> shift) & 15;
    return static_cast<int>(nibble ^ 8) - 8;
}

MINI_BUILDING*& minimap_node(BUILDING& building) {
    return building.minimap;
}

const char* effect_name(const BUILDING& building) { return building.type->base_sprite_name; }

template<class Visit>
void visit_units(BUILDING& building, Visit visit) {
    auto& extra = building.service_unit;
    if (UnitId_Valid(&extra)) visit(extra.pointer);
    for (auto& occupant : building.occupants) {
        if (UnitId_Valid(&occupant)) visit(occupant.pointer);
    }
}

void adjust_building_stats(BUILDING& building, int delta, bool resources) {
    auto& stats = map_editor.teams[building.team];
    stats.buildings += delta;
    stats.worth += Me_TotalBuildingValue(building.type) * delta;
    if (!resources) return;
    if (building.type->resources[0].generation > 0) ::dk::map_editor.water_count += delta;
    if (building.type->resources[1].generation > 0) ::dk::map_editor.crystal_count += delta;
}

} // namespace

void MoveUnitRelative(UNIT* unit, int dx, int dy) {
    if (!unit) return;
    Units_RemoveFromMap(unit);
    Units_SetUnitPosition(unit, unit->tile_x + dx, unit->tile_y + dy);
    Units_AddToMap(unit);
}

void MoveBuildingRelative(BUILDING* building, int dx, int dy) {
    Build_DestroyMiniBuilding(minimap_node(*building));
    Mapgrid_RemoveBuilding(building, building->tile_x, building->tile_y);
    building->tile_x += dx;
    building->tile_y += dy;
    Ovl_MoveRel(building->overlays[0], dx, dy);
    Ovl_MoveRel(building->overlays[1], dx, dy);
    if (auto* overlay = building->action_overlay) Ovl_MoveRel(overlay, dx, dy);
    if (building->extra_overlay) Ovl_MoveRel(building->extra_overlay, dx, dy);
    MoveUnitRelative(UnitId_Ptr(&building->service_unit), dx, dy);
    for (unsigned index = 0; index < 4; ++index) {
        auto* occupant = building->occupants[index].pointer;
        if (!occupant) continue;
        const auto& slot = building->type->active_parts[index];
        MoveUnitRelative(occupant, dx, dy);
        occupant->pixel_x = building->tile_x * 24 + slot.x - 12;
        occupant->pixel_y = building->tile_y * 24 + slot.y - 12;
        Units_UpdateDisplay(occupant);
    }
    Mapgrid_PutBuilding(building, building->tile_x, building->tile_y);
    minimap_node(*building) = Build_AddMiniBuilding(building);
}

BuildingNode* ConstructBuildingNode(BuildingNode* node, void*, BUILDING* building) {
    ConstructNode(&node->base, building_table());
    node->building = building;
    node->offset.vtable = mm_instant::MakeNativePoint(0, 0).vtable;
    ResetBuilding(node, nullptr);
    return node;
}

NativeRect* BuildingBounds(BuildingNode* node, void*, NativeRect* result) {
    const auto& overlay = *node->building->overlays[0];
    return SpriteBounds(result, overlay.element, overlay.x, overlay.y);
}

void MoveBuilding(BuildingNode* node, void*, const NativePoint* delta, const NativePoint*) {
    auto& building = *node->building;
    node->base.x += delta->x;
    node->base.y += delta->y;
    const int x = node->base.x / 24;
    const int y = node->base.y / 24;
    if (x == building.tile_x && y == building.tile_y) return;
    const int max_x = map_width() - dimension(*building.type, 16) - 1;
    const int max_y = map_height() - dimension(*building.type, 20) - 1;
    const int target_x = (std::min)((std::max)(x, 1), max_x);
    const int target_y = (std::min)((std::max)(y, 1), max_y);
    Ovl_ReplaceEffects(effect_name(building), building.tile_x, building.tile_y);
    if (Build_CanBuildHere(building.type, target_x, target_y, node->status, &building) &&
        me::BuildingIsValidLocation(building.type, target_x, target_y)) {
        MoveBuildingRelative(&building, target_x - building.tile_x, target_y - building.tile_y);
    }
    Ovl_GetEffects(effect_name(building), building.tile_x, building.tile_y);
}

void ResetBuilding(BuildingNode* node, void*) {
    auto* building = node->building;
    if (!building) return;
    node->base.x = building->tile_x * 24;
    node->base.y = building->tile_y * 24;
    Ovl_ReplaceEffects(effect_name(*building), building->tile_x, building->tile_y);
    Build_CanBuildHere(building->type, building->tile_x, building->tile_y, node->status, building);
    Ovl_GetEffects(effect_name(*building), building->tile_x, building->tile_y);
}

void HighlightBuilding(BuildingNode* node, void*) {
    auto& building = *node->building;
    Ovl_Hilite(building.overlays[0]);
    Ovl_Hilite(building.overlays[1]);
    if (auto* overlay = building.action_overlay) Ovl_Hilite(overlay);
    visit_units(building, Units_Hilite);
}

void UnhighlightBuilding(BuildingNode* node, void*) {
    auto& building = *node->building;
    Ovl_UnHilite(building.overlays[0], 0);
    Ovl_UnHilite(building.overlays[1], 0);
    if (auto* overlay = building.action_overlay) Ovl_UnHilite(overlay, 0);
    visit_units(building, Units_UnHilite);
}

void RemoveBuilding(BuildingNode* node, void*) {
    auto* building = node->building;
    if (!building) return;
    visit_units(*building, [building](UNIT* unit) {
        CountUnit(unit, building->team, -1);
        Units_Delete(unit);
    });
    adjust_building_stats(*building, -1, true);
    Build_Delete(building);
    node->building = nullptr;
}

void SetBuildingTeam(BUILDING* building, int team) {
    if (team < 0 || team >= 9) {
        Debug_Assert(0xB7, original_data::str_00601934, original_data::str_00601910);
    }
    if (!building) return;
    const int previous = building->team;
    visit_units(*building, [previous, team](UNIT* unit) {
        CountUnit(unit, previous, -1);
        Units_GiveUnitToOtherTeam(unit, team);
        CountUnit(unit, team, 1);
    });
    adjust_building_stats(*building, -1, false);
    Build_DestroyMiniBuilding(minimap_node(*building));

    auto* following = building->team_next;
    auto* preceding = building->team_previous;
    if (following) following->team_previous = preceding;
    if (preceding) preceding->team_next = following;
    else teams()[previous].building_head = following;
    const auto prereq = building->type->prerequisite_id;
    PREREQ_Remove(prereq, static_cast<std::uint8_t>(previous));
    Mapgrid_RemoveBuilding(building, building->tile_x, building->tile_y);
    Build_AdjustResourceDatabase(building, -1);

    building->team = team;
    auto*& head = teams()[team].building_head;
    building->team_previous = nullptr;
    building->team_next = head;
    if (head) head->team_previous = building;
    head = building;
    building->grid_previous = nullptr;
    building->grid_next = nullptr;
    Build_AdjustResourceDatabase(building, 1);
    Build_UpdateAllRenderInfo(building);
    Mapgrid_PutBuilding(building, building->tile_x, building->tile_y);
    PREREQ_Add(prereq, static_cast<std::uint8_t>(team));
    minimap_node(*building) = Build_AddMiniBuilding(building);
    adjust_building_stats(*building, 1, false);
}

void NextBuildingTeam(BuildingNode* node, void*) {
    const auto* building = node->building;
    if (!building || building->team >= 8) return;
    const int next_team = building->team + 1;
    call(&node->base, 0x18);
    SetBuildingTeam(node->building, next_team == 8 ? 0 : next_team);
    call(&node->base, 0x14);
}

void DrawBuildingTeam(BuildingNode* node, void*, const NativeRect*) {
    const auto* building = node->building;
    if (!building) return;
    DrawTeamText(building->tile_x * 24 + 12, building->tile_y * 24 + 12,
                 building->id, building->team, original_data::str_0060196C, original_data::str_00601974,
                 original_data::str_0060197C, original_data::str_00601984);
}

void DuplicateBuilding(BuildingNode* node, void*) {
    call(&node->base, 0x18);
    const auto& source = *node->building;
    auto* building = Build_NewAtCompleted(source.type, source.team, -1, source.tile_x, source.tile_y);
    node->building = building;
    adjust_building_stats(*building, 1, true);
    MeMiniMap_DrawBuilding(EditorMinimap(), nullptr, building);
    visit_units(*building, [building](UNIT* unit) {
        CountUnit(unit, building->team, 1);
        MeMiniMap_DrawUnit(EditorMinimap(), nullptr, unit);
    });
    call(&node->base, 0x14);
}

void DrawBuildingFootprint(BuildingNode* node, void*) {
    const auto& type = *node->building->type;
    DrawFootprint(node->base.x / 24, node->base.y / 24,
                  dimension(type, 16), dimension(type, 20), node->status);
}

int IsBuildingVisible(BuildingNode* node, void*) { return IsNodeVisible(&node->base); }

ObjectNode* DeleteBuildingNode(BuildingNode* node, void*, unsigned flags) {
    return DeleteNode(&node->base, flags);
}

int EqualBuilding(BuildingNode* node, void*, ObjectNode* other) {
    return slot<void* (*)(ObjectNode*, void*)>(other, 8)(other, nullptr) == node->building;
}

BUILDING* BuildingData(BuildingNode* node, void*) { return node->building; }
int BuildingNodeType(BuildingNode*, void*) { return 1; }

} // namespace dk::me_brush
