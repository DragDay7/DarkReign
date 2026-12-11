#include "editor/me.h"
#include <cctype>
#include <cstdlib>
#ifdef _WIN32
#include <io.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include "editor/me_bigmap.h"
#include "editor/me_brush.h"
#include "editor/me_brush_object.h"
#include "editor/me_brush_path.h"
#include "editor/me_brush_region.h"
#include "editor/me_brush_start.h"
#include "editor/me_brush_terrain.h"
#include "editor/me_edit.h"
#include "editor/me_endcond.h"
#include "editor/me_menu_file.h"
#include "editor/me_minimap.h"
#include "editor/me_orders.h"
#include "editor/me_path.h"
#include "editor/me_player.h"
#include "editor/me_stats.h"
#include "editor/me_terrain.h"
#include "core/tlog.h"

#include "render/cursor.h"
#include "render/display.h"
#include "core/dk_globals.h"
#include "world/fog.h"
#include "render/font.h"
#include "render/graph.h"
#include "core/line.h"
#include "editor/me_desktop.h"
#include "editor/me_font.h"
#include "editor/me_menu.h"
#include "core/mlstring.h"
#include "menus/mm_instant_desktop_live.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_shared_pages.h"
#include "render/ovl.h"
#include "render/palstuff.h"
#include "sim/prereq.h"
#include "world/region.h"
#include "core/str.h"
#include "core/tactics.h"
#include "sim/team.h"
#include "world/terrain.h"
#include "sim/unitinit.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace dk::me {
using namespace mm_instant;
using namespace mm_instant::transport;

namespace {
using Operation = void (*)(void*, void*);
using Delete = void* (*)(void*, void*, unsigned);
const std::array kBrushes{&map_editor.base_brush, &map_editor.terrain_brush.base, &map_editor.object_brush.base,
    &map_editor.start_brush, &map_editor.region_brush, &map_editor.path_brush.base};
constexpr std::size_t kBrushesShutdownFirst[]{5, 2, 1, 0, 3, 4};

using BrushTable = std::array<std::uintptr_t, 0xD0 / 4>;

template<class To, class From>
To brush_argument(From value) {
    if constexpr (std::is_convertible_v<From, To>) return value;
    else return reinterpret_cast<To>(value);
}

template<class Return, class Brush, class... Params, class... Args>
Return invoke_brush(Return (* operation)(Brush*, void*, Params...),
                    void* brush, Args... args) {
    return operation(static_cast<Brush*>(brush), nullptr, brush_argument<Params>(args)...);
}

template<auto Va, class Return = void, class... Args>
Return brush_call(void* brush, void*, Args... args) {
    return invoke_brush(Va, brush, args...);
}

template<class... Args>
void brush_no_action(void*, void*, Args...) {}

template<class... Args>
int brush_false(void*, void*, Args...) { return 0; }

int pointing_cursor(void*, void*) { return 0x22; }

template<class Fn>
void assign_slot(BrushTable& table, unsigned offset, Fn method) {
    table[offset / 4] = reinterpret_cast<std::uintptr_t>(method);
}

const BrushTable& base_brush_table() {
    // 005B26B0: all inherited empty slots have a distinct native stack ABI.
    static const auto table = [] {
        BrushTable result;
        result.fill(reinterpret_cast<std::uintptr_t>(brush_no_action<>));
        assign_slot(result, 0x00, brush_call<&::dk::me_brush::NewState, void, int>);
        for (unsigned offset : {0x04U, 0x08U, 0x0CU}) assign_slot(result, offset, brush_false<>);
        assign_slot(result, 0x10, PaintingCursor);
        assign_slot(result, 0x14, MovingCursor);
        assign_slot(result, 0x18, PickCursor);
        assign_slot(result, 0x1C, DragCursor);
        for (unsigned offset : {0x20U, 0x60U, 0xA8U, 0xACU}) assign_slot(result, offset, brush_no_action<void*>);
        assign_slot(result, 0x24, brush_call<&::dk::me_brush::Display, void, Mouse*>);
        assign_slot(result, 0x30, brush_call<&::dk::me_brush::GotFocus>);
        assign_slot(result, 0x34, brush_call<&::dk::me_brush::LostFocus, void, Mouse*>);
        assign_slot(result, 0x44, brush_call<&::dk::me_brush::UpdateCursor>);
        assign_slot(result, 0x48, brush_call<&::dk::me_brush::LeftDown, void, Mouse*>);
        assign_slot(result, 0x4C, brush_call<&::dk::me_brush::LeftUp, void, Mouse*>);
        assign_slot(result, 0x50, brush_call<&::dk::me_brush::RightDown, void, Mouse*>);
        assign_slot(result, 0x54, brush_call<&::dk::me_brush::RightUp, void, Mouse*>);
        assign_slot(result, 0x58, brush_call<&::dk::me_brush::Moved, void, Mouse*>);
        assign_slot(result, 0x5C, brush_call<&::dk::me_brush::Unselect, void, int>);
        assign_slot(result, 0x6C, brush_no_action<void*, void*>);
        for (unsigned offset : {0x74U, 0x7CU, 0x80U}) assign_slot(result, offset, brush_false<void*>);
        assign_slot(result, 0xBC, brush_no_action<int, int, int, int>);
        return result;
    }();
    return table;
}

const BrushTable& object_brush_table() {
    // 005B27F0
    static const auto table = [] {
        auto result = base_brush_table();
        assign_slot(result, 0x00, brush_call<&::dk::me_brush::ObjectBrushNewState, void, int>);
        assign_slot(result, 0x20, brush_call<&::dk::me_brush::ObjectBrushPaint, void, Mouse*>);
        assign_slot(result, 0x24, brush_call<&::dk::me_brush::ObjectBrushDisplay, void, Mouse*>);
        assign_slot(result, 0x2C, brush_call<&::dk::me_brush::ObjectBrushDrawAfterMap>);
        assign_slot(result, 0x38, brush_call<&::dk::me_brush::ObjectBrushRelease>);
        assign_slot(result, 0x40, brush_call<&::dk::me_brush::ObjectBrushShutdown>);
        assign_slot(result, 0x5C, brush_call<&::dk::me_brush::ObjectBrushUnselect, void, int>);
        assign_slot(result, 0x60, brush_no_action<Mouse*>);
        assign_slot(result, 0x64, brush_call<&::dk::me_brush::ObjectBrushSelect>);
        assign_slot(result, 0x68, brush_call<&::dk::me_brush::ObjectBrushUpdateSelection>);
        assign_slot(result, 0x6C, brush_call<&::dk::me_brush::ObjectBrushMoveSelection, void, NativePoint*, NativePoint*>);
        assign_slot(result, 0x70, brush_call<&::dk::me_brush::ObjectBrushDeleteSelection>);
        assign_slot(result, 0x74, brush_call<&::dk::me_brush::ObjectBrushIsSelectedAt, int, Mouse*>);
        assign_slot(result, 0x78, brush_call<&::dk::me_brush::ObjectBrushSelectRange>);
        assign_slot(result, 0x7C, brush_call<&::dk::me_brush::ObjectBrushSelectionAction, int, void*>);
        assign_slot(result, 0x80, brush_call<&::dk::me_brush::ObjectBrushIsSelected, int, void*>);
        assign_slot(result, 0x84, brush_call<&::dk::me_brush::ObjectBrushLostControl>);
        assign_slot(result, 0x88, brush_call<&::dk::me_brush::ObjectBrushGotControl>);
        assign_slot(result, 0x8C, IncreaseObjectBrushSize);
        assign_slot(result, 0x90, DecreaseObjectBrushSize);
        assign_slot(result, 0x94, NextObjectBrushShape);
        assign_slot(result, 0x98, PreviousObjectBrushShape);
        assign_slot(result, 0x9C, ResetObjectBrushSize);
        assign_slot(result, 0xA0, brush_call<&::dk::me_brush::ObjectBrushNextTeam>);
        assign_slot(result, 0xA4, brush_call<&::dk::me_brush::ObjectBrushDuplicateSelection>);
        assign_slot(result, 0xA8, brush_call<&::dk::me_brush::ObjectBrushSelectTeamBuildings, void, int>);
        assign_slot(result, 0xAC, brush_call<&::dk::me_brush::ObjectBrushSelectTeamUnits, void, int>);
        assign_slot(result, 0xB0, brush_call<&::dk::me_brush::ObjectBrushSelectAllOverlays>);
        assign_slot(result, 0xB4, brush_call<&::dk::me_brush::ObjectBrushSight>);
        assign_slot(result, 0xB8, brush_call<&::dk::me_brush::ObjectBrushTeam>);
        assign_slot(result, 0xBC, brush_call<&::dk::me_brush::ObjectBrushSetAI, void, int, int, int, int>);
        assign_slot(result, 0xC0, brush_call<&::dk::me_brush::ObjectBrushResetSelected>);
        assign_slot(result, 0xC4, brush_call<&::dk::me_brush::ObjectBrushReset>);
        assign_slot(result, 0xC8, brush_call<&::dk::me_brush::ObjectBrushRemoveDuplicateOverlays>);
        assign_slot(result, 0xCC, brush_call<&::dk::me_brush::ObjectBrushUpdateMenus>);
        return result;
    }();
    return table;
}

const BrushTable& path_brush_table() {
    // 005B2508
    static const auto table = [] {
        auto result = object_brush_table();
        assign_slot(result, 0x10, pointing_cursor);
        assign_slot(result, 0x20, brush_call<&::dk::me_brush_path::Draw, void, Mouse*>);
        assign_slot(result, 0x24, brush_call<&::dk::me_brush_path::Display, void, Mouse*>);
        assign_slot(result, 0x28, brush_call<&::dk::me_brush_path::DisplayAux>);
        assign_slot(result, 0x38, brush_call<&::dk::me_brush_path::Release>);
        assign_slot(result, 0x3C, brush_call<&::dk::me_brush_path::Init>);
        assign_slot(result, 0x40, brush_call<&::dk::me_brush_path::Shutdown>);
        assign_slot(result, 0x5C, brush_call<&::dk::me_brush_path::Unselect, void, int>);
        assign_slot(result, 0x64, brush_call<&::dk::me_brush_path::Select>);
        assign_slot(result, 0x6C, brush_call<&::dk::me_brush_path::MoveSelection, void, NativePoint*, NativePoint*>);
        assign_slot(result, 0x70, brush_call<&::dk::me_brush_path::DeleteSelection>);
        assign_slot(result, 0x74, brush_call<&::dk::me_brush_path::IsSelectedAt, int, Mouse*>);
        assign_slot(result, 0x78, brush_call<&::dk::me_brush_path::SelectRange>);
        return result;
    }();
    return table;
}

const BrushTable& terrain_brush_table() {
    // 005B2BA8
    static const auto table = [] {
        auto result = base_brush_table();
        assign_slot(result, 0x20, brush_call<&::dk::me_brush_terrain::Draw, void, Mouse*>);
        assign_slot(result, 0x24, brush_call<&::dk::me_brush_terrain::Display, void, Mouse*>);
        assign_slot(result, 0x38, brush_call<&::dk::me_brush_terrain::Release>);
        assign_slot(result, 0x3C, brush_call<&::dk::me_brush_terrain::Initialize>);
        assign_slot(result, 0x40, brush_call<&::dk::me_brush_terrain::Shutdown>);
        assign_slot(result, 0x5C, brush_call<&::dk::me_brush_terrain::Unselect, void, int>);
        assign_slot(result, 0x60, brush_call<&::dk::me_brush_terrain::Pick, void, Mouse*>);
        assign_slot(result, 0x8C, brush_call<&::dk::me_brush_terrain::IncreaseSize>);
        assign_slot(result, 0x90, brush_call<&::dk::me_brush_terrain::DecreaseSize>);
        assign_slot(result, 0x94, brush_call<&::dk::me_brush_terrain::NextShape>);
        assign_slot(result, 0x98, brush_call<&::dk::me_brush_terrain::PreviousShape>);
        assign_slot(result, 0x9C, brush_call<&::dk::me_brush_terrain::ResetSize>);
        return result;
    }();
    return table;
}

const BrushTable& region_brush_table() {
    // 005B2A68
    static const auto table = [] {
        auto result = base_brush_table();
        assign_slot(result, 0x10, pointing_cursor);
        assign_slot(result, 0x20, brush_call<&::dk::me_brush_region::DrawBrush, void, Mouse*>);
        assign_slot(result, 0x24, brush_call<&::dk::me_brush_region::DisplayBrush, void, Mouse*>);
        assign_slot(result, 0x38, brush_call<&::dk::me_brush_region::ReleaseBrush>);
        return result;
    }();
    return table;
}

const BrushTable& starting_brush_table() {
    // 005B25D8
    static const auto table = [] {
        auto result = base_brush_table();
        assign_slot(result, 0x10, pointing_cursor);
        assign_slot(result, 0x20, brush_call<&::dk::me_brush_start::Draw, void, Mouse*>);
        return result;
    }();
    return table;
}

void construct_brush(ME_BRUSH& brush, const BrushTable& table) {
    brush.table = table.data();
    brush.flags &= ~3U;
    brush.state = 0;
    brush.field_10 = 0;
    const auto* point_table = MakeNativePoint(0, 0).vtable;
    brush.anchor.table = point_table;
    brush.current.table = point_table;
    brush.bounds.table = MakeNativeRect({}).vtable;
}

void construct_object_brush(ME_OBJECT_BRUSH& brush, const BrushTable& table) {
    construct_brush(brush.base, table);
    brush.base.field_04 = nullptr;
    brush.size = 1;
    brush.shape = 0;
    brush.field_48 = 1;
    brush.flags &= ~1U;
}

Operation brush_method(ME_BRUSH* brush, unsigned slot) {
    return reinterpret_cast<Operation>(brush->table[slot / 4]);
}

void brush_operations(unsigned slot) {
    for (auto* brush : kBrushes) brush_method(brush, slot)(brush, nullptr);
}

template<class T> T* allocate() { return static_cast<T*>(AllocateObject(sizeof(T))); }

String* create_string(const char* value) {
    auto* string = allocate<String>();
    return string ? ConstructString(string, nullptr, value) : nullptr;
}

int relation_control_index(int relation) {
    switch (relation) {
    case 1: return 0;
    case 2: return 1;
    case 4: return 2;
    default: return -1;
    }
}

void refresh_side() {
    map_editor.selected_side = teams()[g_editor_selected_team].side;
    method<Operation>(map_editor.side_menu, 0x3C)(map_editor.side_menu, nullptr);
}

void refresh_team_scenario(ME_EDITOR_PREFIX* editor, bool update_lists) {
    ::dk::me_endcond::UpdateFsmDescription(&map_editor.fsm, nullptr, g_editor_selected_team,
                                map_editor.fonts[1]);
    ::dk::me_endcond::UpdateEndConditionDescription(&map_editor.end_condition, nullptr, g_editor_selected_team,
                                map_editor.fonts[1]);
    if (update_lists) UpdateDesktopLists(editor, nullptr);
    auto* list = map_editor.group_menu;
    const int entry = teams()[g_editor_selected_team].group;
    method<void (*)(void*, void*, int)>(list, 0x44)(list, nullptr, entry);
    method<Operation>(list, 0x5C)(list, nullptr);
    ::dk::Me_UpdateStartCredits();
}

template<class Type>
void append_type_row(Layer* list,
                     ScrollBitmapObject* (* constructor)(ScrollBitmapObject*, void*, Type*), void* type) {
    auto* row = static_cast<ScrollBitmapObject*>(AllocateObject(sizeof(TypePreview<Type>)));
    if (row) row = constructor(row, nullptr, static_cast<Type*>(type));
    ScrollBoxAddItem(list, nullptr, reinterpret_cast<ScrollItem*>(row));
}
}

ME_EDITOR_PREFIX* InitializeEditorSingleton() { return ConstructEditor(&me_editor_prefix(), nullptr); }

ME_OBJECT_BRUSH* ConstructObjectBrush(ME_OBJECT_BRUSH* brush, void*) {
    construct_object_brush(*brush, object_brush_table());
    return brush;
}

ME_EDITOR_PREFIX* ConstructEditor(ME_EDITOR_PREFIX* editor, void*) {
    ConstructObjectBrush(&map_editor.object_brush, nullptr);
    auto& terrain = map_editor.terrain_brush;
    construct_brush(terrain.base, terrain_brush_table());
    terrain.base.state = 1;
    terrain.altitude = terrain.size = 2;
    terrain.texture = terrain.paint_texture = terrain.mask_inclusive = 1;
    terrain.variation = terrain.shape = terrain.spray = terrain.paint_altitude = terrain.reserved = 0;
    terrain.masks = 1;
    terrain.visited = terrain.mask = nullptr;
    terrain.mask_texture = -1;
    construct_brush(map_editor.start_brush, starting_brush_table());
    construct_brush(map_editor.region_brush, region_brush_table());
    construct_object_brush(map_editor.path_brush, path_brush_table());
    construct_brush(map_editor.base_brush, base_brush_table());

    const auto* rect_table = MakeNativeRect({}).vtable;
    for (auto* brush : kBrushes) brush->bounds.table = rect_table;
    map_editor.main_menu = nullptr;
    me_terrain::ClearTerrainNames();
    editor->desktop = nullptr;
    map_editor.root = map_editor.scenario_list = nullptr;
    for (auto*& list : map_editor.entity_lists) list = nullptr;
    map_editor.region_list = map_editor.masks = map_editor.textures = nullptr;
    editor_big_map.zoom = 1;
    editor_big_map.edge_speed = 1;
    editor_big_map.drag_x = editor_big_map.drag_y = 0;
    g_editor_selected_team = 0;
    map_editor.map_object = nullptr;
    active_editor_brush = nullptr;
    map_editor.previous_start_brush = nullptr;
    map_editor.previous_region_brush = nullptr;
    return editor;
}

int TerrainNextEvent(Object* object, int event, mm_instant_ui::Mouse* mouse) {
    ::dk::me_terrain::NextTerrainEvent(
        &me_editor_prefix(), nullptr, object, event, mouse);
    return 0;
}

int TerrainPreviousEvent(Object* object, int event, mm_instant_ui::Mouse* mouse) {
    ::dk::me_terrain::PreviousTerrainEvent(
        &me_editor_prefix(), nullptr, object, event, mouse);
    return 0;
}

void InitializeSystem(ME_EDITOR_PREFIX* editor, void*) {
    Graph_BmpCreate(&::dk::map_editor.zoom_tile, 24, 24, nullptr);
    active_editor_brush = &map_editor.base_brush;
    g_editor_mode_flags &= ~0x3EU;
    map_editor.show_object_ids = 0;
    map_editor.show_object_owners = 0;
    if (::dk::g_latin_fonts) Font_Init(0x3200);
    Display_SetupRemapColours();
    Display_InitTerrainBuffer();

    Operation init[std::size(kBrushes)];
    for (std::size_t i = 0; i < std::size(kBrushes); ++i) {
        init[i] = brush_method(kBrushes[i], 0x3C);
        init[i](kBrushes[i], nullptr);
    }

    map_editor.pending_name = create_string(::dk::scenario_paths.name);
    map_editor.loaded_name = create_string(original_data::str_005FD2C0);
    map_editor.end_condition.text = create_string(original_data::str_005FD2C4);
    map_editor.fsm.text = create_string(original_data::str_005FD2C8);
    auto* credits = allocate<String>();
    if (credits) *credits = {};
    map_editor.credits_text = credits;
    FormatString(credits, 20, original_data::str_005FD2CC, 20000);
    auto* next_id = allocate<String>();
    if (next_id) *next_id = {};
    map_editor.tech_text = next_id;
    FormatString(next_id, 20, original_data::str_005FD2D0, ::dk::g_game_tech_level);

    for (const auto index : {1, 0, 2, 3}) {
        auto* font = allocate<InterfaceFont>();
        if (font) {
            font->remap = ::dk::palette_remaps;
            font->remap_offset = 0;
        }
        map_editor.fonts[index] = font;
    }
    Fog_DebugHide(1);
    for (auto& team : std::span{map_editor.teams}.first<8>())
        team.buildings = team.units = team.worth = 0;
    me_terrain::ResetPlasmaSettings();
    map_editor.overlay_count = map_editor.water_count = map_editor.crystal_count = 0;
    // Paths::init creates its editable name and clears the selected path.
    map_editor.paths = {};
    map_editor.paths.text = create_string(original_data::str_005FF4F8);
    for (const auto i : {5, 2, 1, 0, 3, 4}) init[i](kBrushes[i], nullptr);
    ::dk::g_editing_flags = 1;
    ::dk::tactics_run_options.editor_active = 1;
    ::dk::me_menu_file::ResetScenarioCrc(editor, nullptr);
}

void Shutdown(ME_EDITOR_PREFIX* editor, void*) {
    ::dk::tactics_run_options.editor_active = 0;
    ::dk::g_editing_flags = 0;

    Operation shutdown[std::size(kBrushes)];
    for (std::size_t i = 0; i < std::size(kBrushesShutdownFirst); ++i) {
        auto* brush = kBrushes[kBrushesShutdownFirst[i]];
        shutdown[i] = brush_method(brush, 0x40);
        shutdown[i](brush, nullptr);
    }
    for (auto index : {1, 0, 2, 3}) {
        DeleteObject(map_editor.fonts[index]);
        map_editor.fonts[index] = nullptr;
    }
    for (auto** name : {&map_editor.pending_name, &map_editor.loaded_name, &map_editor.credits_text,
                        &map_editor.tech_text, &map_editor.paths.text, &map_editor.fsm.text,
                        &map_editor.end_condition.text}) {
        if (!*name) continue;
        DestroyString(*name);
        DeleteObject(*name);
        *name = nullptr;
    }
    me_terrain::ClearTerrainNames();
    for (const auto i : {3, 2, 1, 4, 5, 0}) shutdown[i](kBrushes[kBrushesShutdownFirst[i]], nullptr);
    Display_ShutdownTerrainBuffer();
    if (::dk::g_latin_fonts) Font_Shutdown();
    Graph_BmpDispose(&::dk::map_editor.zoom_tile);
    PREREQ_Done();
    g_editor_mode_flags &= ~2U;
    if (editor->desktop) {
        method<Delete>(editor->desktop, 0)(editor->desktop, nullptr, 1);
        editor->desktop = nullptr;
    }
    for (auto** row : {&map_editor.default_entity_row, &map_editor.default_terrain_row}) {
        if (!*row) continue;
        method<Delete>(*row, 0)(*row, nullptr, 1);
        *row = nullptr;
    }
}

void InitializeBrushes(ME_EDITOR_PREFIX*, void*) { brush_operations(0x3C); }
void ShutdownBrushes(ME_EDITOR_PREFIX*, void*) { brush_operations(0x40); }

void UpdateTeam(ME_EDITOR_PREFIX* editor, void*) {
    for (int other = 0; other < 8; ++other) {
        auto& control = map_editor.relations[other];
        const int relation = relation_control_index(Team_GetRelation(::dk::g_editor_selected_team, other));
        if (relation >= 0) control.selection = relation;
        method<Operation>(control.menu, 0x3C)(control.menu, nullptr);
    }
    refresh_side();
    if (g_editor_mode_flags & 2U) refresh_team_scenario(editor, true);
    auto* desktop = static_cast<Desktop*>(editor->desktop);
    method<void (*)(Desktop*, void*, const NativeRect*)>(desktop, 0x78)(desktop, nullptr, nullptr);
}

void UpdateTeamRelations(ME_EDITOR_PREFIX*, void*, int restore) {
    for (int other = 0; other < 8; ++other) {
        auto& control = map_editor.relations[other];
        const int old_relation = Team_GetRelation(g_editor_selected_team, other);
        auto old_index = relation_control_index(old_relation);
        if (old_index < 0) {
            me_log_source() = original_data::str_005FD2D4;
            me_log_line() = 0x109;
            ::dk::tlog(1, original_data::str_005FD300, old_relation);
            old_index = old_relation;
        }
        const auto index = control.selection;
        if (old_index == index) continue;
        const auto selected = static_cast<unsigned>(restore ? old_index : index);
        if (selected < original_data::editor_team_relations.size()) {
            Team_SetRelation(::dk::g_editor_selected_team, other, original_data::editor_team_relations[selected]);
        }
        const int relation = relation_control_index(Team_GetRelation(g_editor_selected_team, other));
        if (relation >= 0) control.selection = relation;
        method<Operation>(control.menu, 0x3C)(control.menu, nullptr);
    }
}

void UpdateTeamSide(ME_EDITOR_PREFIX* editor, void*) {
    Team_SetSide(g_editor_selected_team, map_editor.selected_side);
    refresh_side();
    UpdateDesktopLists(editor, nullptr);
}

void UpdateRegions(ME_EDITOR_PREFIX*, void*) {
    if (!map_editor.region_list) return;
    for (auto* region = Region_Iterate(1); region; region = Region_Iterate(0)) {
        auto* row = static_cast<me_brush_region::RegionRow*>(AllocateObject(sizeof(me_brush_region::RegionRow)));
        if (row) {
            me_brush_region::ConstructRow(row, nullptr, map_editor.fonts[1], region);
            ScrollBoxAddItem(map_editor.region_list, nullptr, &row->item);
        }
    }
}

int ScenarioExists(ME_EDITOR_PREFIX*, void*, const char* name) {
    if (!name || !*name) return 0;
    auto access = &::_access;
    const auto* root = ::dk::tactics_save_state.scenarios_directory;
    char path[260];
    auto exists = [&](const char* extension, bool nested) {
        const int size = nested
            ? std::snprintf(path, sizeof(path), "%s\\%s\\tactics%s", root, name, extension)
            : std::snprintf(path, sizeof(path), "%s\\%s\\%s%s", root, name, name, extension);
        return size >= 0 && size < static_cast<int>(sizeof(path)) && access(path, 0) != -1;
    };
    return (exists(".scn", true) && exists(".map", true)) ||
           (exists(".scn", false) && exists(".map", false));
}

int ReadScenarioNames(ME_EDITOR_PREFIX*, void*, int select_current) {
    ScrollBoxClear(map_editor.scenario_list, nullptr);
    const auto* root = ::dk::tactics_save_state.scenarios_directory;
    char pattern[260];
    strmcpy(pattern, root, sizeof(pattern));
    strmcat(pattern, original_data::str_005FD364, sizeof(pattern));
    _finddata_t found{};
    const auto find_first = &::_findfirst;
    const auto search = find_first(pattern, &found);
    if (search == -1) {
        me_log_source() = original_data::str_005FD374;
        me_log_line() = 0x199;
        ::dk::tlog(1, original_data::str_005FD3A0, root);
        return 0;
    }

    const auto lower = &::_strlwr;
    const auto upper_char = static_cast<int(*)(int)>(static_cast<int(*)(int)>(&std::toupper));
    const auto compare = &::_stricmp;
    const auto find_next = &::_findnext;
    ScrollText* selection = nullptr;
    do {
        if (std::strcmp(found.name, original_data::str_005FD36C) == 0 ||
            std::strcmp(found.name, original_data::str_005FD370) == 0 ||
            (found.attrib & 0x10U) == 0) continue;
        lower(found.name);
        found.name[0] = static_cast<char>(upper_char(static_cast<signed char>(found.name[0])));
        auto* row = static_cast<ScrollText*>(AllocateObject(scroll_text_size));
        if (row) {
            String name;
            ConstructString(&name, nullptr, found.name);
            ConstructScrollText(row, nullptr, map_editor.fonts[1], &name);
            DestroyString(&name);
        }
        auto* list = map_editor.scenario_list;
        method<void (*)(Layer*, void*, ScrollText*)>(list, 0x50)(list, nullptr, row);
        if (select_current && !compare(found.name, ::dk::scenario_paths.name)) selection = row;
    } while (!find_next(search, &found));
    ::_findclose(search);

    auto* list = map_editor.scenario_list;
    list->flags |= 0x200U;
    if (selection) method<void (*)(Layer*, void*, ScrollText*)>(list, 0x40)(list, nullptr, selection);
    return 1;
}

void RandomiseMap(ME_EDITOR_PREFIX*, void*) {
    auto random = &std::rand;
    for (int x = 0; x < ::dk::g_map_width; ++x) {
        for (int y = 0; y < ::dk::g_map_height; ++y) {
            auto packed = Line_GetElement(x, y, original_data::str_005FD46C, 0x1F1)->tile_variants;
            const unsigned upper = static_cast<unsigned>(random()) << 6;
            const unsigned lower = static_cast<unsigned>(random()) << 4;
            packed = static_cast<std::uint16_t>((packed & ~0x1F0U) | (upper & 0x1C0U) | (lower & 0x30U));
            Line_GetElement(x, y, original_data::str_005FD498, 0x1F4)->tile_variants = packed;
        }
    }
    ::dk::MeBigMap_Draw(
        &editor_big_map, nullptr, 1, 0, 0, 0, 0);
    MeMiniMap_UpdateAll(map_editor.minimap, nullptr);
}

void RotateMap(ME_EDITOR_PREFIX*, void*) {
    const int width = ::dk::g_map_width;
    const int height = ::dk::g_map_height;
    const auto area = static_cast<std::uint32_t>(width) * static_cast<std::uint32_t>(height);
    auto* tiles = static_cast<std::uint16_t*>(AllocateObject(area * 2U));
    if (!tiles) return;
    auto* vertex = static_cast<std::uint8_t*>(AllocateObject(area));
    if (!vertex) {
        DeleteObject(tiles);
        return;
    }
    for (int x = 0; x < width; ++x) {
        for (int y = 0; y < height; ++y) {
            const auto destination = (height - 1 - y) * width + (width - 1 - x);
            tiles[destination] = Line_GetElement(x, y, original_data::str_005FD3BC, 0x1B6)->tile_variants;
            vertex[destination] = static_cast<std::uint8_t>(
                Line_GetElement(x, y, original_data::str_005FD3E8, 0x1B7)->height_word & 31U);
        }
    }
    for (int x = 0; x < width; ++x) {
        for (int y = 0; y < height; ++y) {
            Line_GetElement(x, y, original_data::str_005FD414, 0x1BF)->tile_variants = tiles[y * width + x];
            const int left = x == 0 ? width - 1 : x - 1;
            const int above = y == 0 ? height - 1 : y - 1;
            auto& packed = Line_GetElement(x, y, original_data::str_005FD440, 0x1C4)->height_word;
            packed = static_cast<std::uint16_t>((packed & ~31U) | vertex[above * width + left]);
        }
    }
    Terrain_AltitudeChanged(0, 0, width, height, nullptr, nullptr, nullptr, nullptr);
    for (auto& team : teams()) {
        auto& [start_x, start_y] = team.start;
        start_x = width * 24 - 1 - start_x;
        start_y = height * 24 - 1 - start_y;
    }
    DeleteObject(vertex);
    DeleteObject(tiles);
}

void UnselectLists(ME_EDITOR_PREFIX*, void*) {
    for (auto* list : map_editor.entity_lists) {
        ScrollBoxSetSelectedIndex(list, nullptr, -1);
        list->flags |= 0x200U;
        ScrollBoxRefresh(list, nullptr);
    }
}

void UpdateDesktopLists(ME_EDITOR_PREFIX*, void*) {
    for (auto* list : map_editor.entity_lists) ScrollBoxClear(list, nullptr);
    if (map_editor.region_list) ScrollBoxClear(map_editor.region_list, nullptr);
    if (!(g_editor_mode_flags & 2U)) return;

    for (int index = 0; index < Units_UnitTypeCount(); ++index) {
        auto* unit = Units_GetTypePtr(index);
        if (unit->side == map_editor.selected_side &&
            !(unit->flags & 0x80000000U) &&
            unit->tech_level <= ::dk::g_game_tech_level) {
            append_type_row(map_editor.entity_lists[me_edit::UnitList], &::dk::me::ConstructScrollUnit, unit);
        }
    }
    for (int index = 0; index < ::dk::g_building_type_count; ++index) {
        auto* building = &building_definitions[index];
        if (static_cast<std::int8_t>(building->placement >> 8) == map_editor.selected_side &&
            building->tech_level <= ::dk::g_game_tech_level) {
            append_type_row(map_editor.entity_lists[me_edit::BuildingList], &::dk::me::ConstructScrollBuilding, building);
        }
    }
    for (int index = 0; index < Ovl_NrTypes(); ++index) {
        auto* overlay = &overlay_types()[index];
        if (!(overlay->flags & 4U)) append_type_row(map_editor.entity_lists[me_edit::OverlayList], &::dk::me::ConstructScrollOverlay, overlay);
    }
}

void UpdateDesktop(ME_EDITOR_PREFIX* editor, void*) {
    if (!(g_editor_mode_flags & 2U)) return;
    UpdateRegions(editor, nullptr);
    UpdateTeamRelations(editor, nullptr, 1);
    UpdateTeamSide(editor, nullptr);
    UpdateDesktopLists(editor, nullptr);
    ::dk::me_terrain::UpdateTerrainList(editor, nullptr);
    ::dk::me_terrain::ResetTerrain(editor, nullptr);
    auto* brush = &map_editor.object_brush;
    method<Operation>(brush, 0xC4)(brush, nullptr);
    refresh_team_scenario(editor, false);
    ::dk::me_orders::RefreshButtons(&::dk::me_orders::EditorOrders(), nullptr);
}

void DrawAltitude(ME_EDITOR_PREFIX*, void*) {
    const auto clip = MakeNativeRect(map_editor.map_object->rect.coordinates);
    auto convert = &::dk::Me_MapToScreen;
    for (int row = 0; row < 20; ++row) {
        for (int column = 0; column < 20; ++column) {
            const int x = ::dk::view_pixel_origin.x / 24 + column;
            const int y = ::dk::view_pixel_origin.y / 24 + row;
            if (x < 0 || y < 0 || x >= ::dk::g_map_width || y >= ::dk::g_map_height) continue;
            const auto map = MakeNativePoint(24 * x, 24 * y);
            NativePoint screen;
            convert(&screen, &map);
            const auto altitude = [](MAPCELL* cell) {
                return ((cell->height_word >> 10) & 31) - 2;
            };
            me_font::PrintFormat(map_editor.fonts[0], screen.x, screen.y, &clip,
                                 original_data::str_005FD4F0, altitude(Line_GetElement(x, y, original_data::str_005FD4C4, 0x255)));
            me_font::PrintFormat(map_editor.fonts[1], screen.x - 1, screen.y - 1, &clip,
                                 original_data::str_005FD520, altitude(Line_GetElement(x, y, original_data::str_005FD4F4, 0x256)));
        }
    }
}

void InitializeTooltipLayer(ME_EDITOR_PREFIX* editor, void*) {
    auto make_bitmap = [](const char* name, LayerRect source) {
        String filename;
        ConstructString(&filename, nullptr, name);
        Bitmap bitmap{};
        const auto bounds = MakeNativeRect(source);
        ConstructBitmap(&bitmap, nullptr, &filename, &bounds, 0);
        DestroyString(&filename);
        return bitmap;
    };
    auto* root = reinterpret_cast<Object*>(map_editor.root);
    auto* tooltip = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    if (tooltip) {
        auto bitmap = make_bitmap(original_data::str_005FD52C, {385, 351, 192, 12});
        const auto rect = MakeNativeRect({448, 468, 190, 12});
        ConstructStaticBitmapLabel(tooltip, nullptr, original_data::str_005FD538, nullptr, &rect, &bitmap,
                                   original_data::str_005FD524, map_editor.fonts[3], 1);
        DestroyBitmap(&bitmap, nullptr);
    }
    mm_instant_ui::object_add(root, nullptr, reinterpret_cast<Object*>(tooltip));

    auto* trim = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    if (trim) {
        auto bitmap = make_bitmap(original_data::str_005FD548, {460, 0, 8, 32});
        const auto rect = MakeNativeRect({632, 0, 8, 32});
        ConstructStaticBitmap(trim, nullptr, original_data::str_005FD554, nullptr, &rect, &bitmap);
        DestroyBitmap(&bitmap, nullptr);
    }
    mm_instant_ui::object_add(root, nullptr, reinterpret_cast<Object*>(trim));
    tooltip->base.flags &= ~0x10000U;
    static_cast<Desktop*>(editor->desktop)->tooltip = &tooltip->base;
}

void InitializeBigMapLayer(ME_EDITOR_PREFIX*, void*) {
    ::dk::g_desktop_default_flags |= 0x100U;
    auto* zone = static_cast<Layer*>(AllocateObject(sizeof(Layer)));
    if (zone) {
        const auto rect = MakeNativeRect({0, 32, 448, 448});
        ConstructZone(zone, nullptr, original_data::str_005FD558, &::dk::MeBigMap_UpdateObject, &rect);
    }
    map_editor.map_object = zone;
    auto& flags = zone->flags;
    flags = (flags | 0x28U) & ~0x10000U;
    mm_instant_ui::object_add(reinterpret_cast<Object*>(map_editor.root), nullptr, reinterpret_cast<Object*>(zone));
    const auto& bounds = zone->rect.coordinates;
    for (auto* brush : kBrushes) {
        brush->bounds = {brush->bounds.table, bounds.x, bounds.y, bounds.width, bounds.height};
    }
    ::dk::g_desktop_default_flags &= ~0x100U;
}

void ConstructDesktop(ME_EDITOR_PREFIX* editor, void*) {
    auto* desktop = static_cast<Desktop*>(AllocateObject(desktop_size));
    if (desktop) {
        String filename;
        ConstructString(&filename, nullptr, original_data::str_005FD56C);
        const auto bounds = MakeNativeRect({0, 0, 640, 480});
        Bitmap background{};
        ConstructBitmap(&background, nullptr, &filename, &bounds, 0);
        desktop = ConstructTacticsDesktopEntry(desktop, nullptr, original_data::str_005FD578, DesktopBanner,
                                                &background, original_data::str_005FD560);
        DestroyBitmap(&background, nullptr);
        DestroyString(&filename);
    }
    editor->desktop = desktop;
    desktop->flags |= 0x10U;
    mm_instant::menu_button_scratch.press_offset.x = 1;
    mm_instant::menu_button_scratch.press_offset.y = 1;
    ::dk::interface_frame_palette = original_data::editor_frame_colors.data();

    if (::dk::g_latin_fonts) {
        constexpr const char* font_files[]{original_data::str_005FD580, original_data::str_005FD590, original_data::str_005FD5A0, original_data::str_005FD5AC};
        for (int i = 0; i < 4; ++i) {
            me_font::InitFile(map_editor.fonts[i], nullptr, i, font_files[i]);
        }
    } else {
        for (int i = 0; i < 4; ++i) {
            const auto* fallback = original_data::editor_font_defaults[i].data();
            const auto* value = MLString_KeyLookupPtrDef(fallback + 4, 1, fallback);
            me_font::InitColour(map_editor.fonts[i], nullptr, i,
                                static_cast<std::uint8_t>(*value));
        }
    }

    auto* root = static_cast<Layer*>(AllocateObject(sizeof(Layer)));
    if (root) ConstructILayer(root, nullptr, original_data::str_005FD618, nullptr);
    map_editor.root = root;
    root->parent = nullptr;
    root->next = desktop->first;
    desktop->first = root;
    ++desktop->object_count;
    desktop->tooltip_style = map_editor.fonts[1];
    desktop->fallback = DesktopKeyUpdate;
    desktop->poll = DesktopBanner;

    // 004DC930 is an interior address within this construction sequence.
    InitializeTooltipLayer(editor, nullptr);
    InitializeBigMapLayer(editor, nullptr);
    InitializeTeamMenu(editor, nullptr);
    ::dk::Me_InitLayerStatics(editor, nullptr);
    InitializeMainMenu(editor, nullptr);
    constexpr void (* layers[])(ME_EDITOR_PREFIX*, void*){
        &::dk::me_menu_file::InitFileLayer, &::dk::me_terrain::InitializeTerrainLayer, &::dk::me_edit::InitUnitLayer, &::dk::me_edit::InitBuildingLayer, &::dk::me_edit::InitOverlayLayer, &::dk::me_path::InitLayer,
        &::dk::me_orders::InitLayer, &::dk::me_edit::InitPlayerLayer, &::dk::me_endcond::InitLayer, &::dk::Me_InitLayerStats,
    };
    for (const auto operation : layers) operation(editor, nullptr);
    ::dk::me_terrain::ReadTerrainNames(
        editor, nullptr, tactics_save_state.data_directory);
    ::dk::me_terrain::ResetTerrain(editor, nullptr);
    ReadScenarioNames(editor, nullptr, 1);
    ::dk::me_menu_file::UpdateMode(editor, nullptr);
    if (const auto* terrain = me_terrain::CurrentTerrainName()) {
        Tactics_SetTerrainName(terrain);
        Tactics_LoadPackConfigFiles();
        Palstuff_Init(::dk::scenario_paths.terrain_palette);
    }
    Cursor_SetCursor(0);
}

void RunEditor(ME_EDITOR_PREFIX* editor, void*) {
    InitializeSystem(editor, nullptr);
    ConstructDesktop(editor, nullptr);
    for (const auto slot : {0x28U, 0x38U, 0x2CU, 0x24U}) {
        auto* desktop = editor->desktop;
        method<Operation>(desktop, slot)(desktop, nullptr);
    }
    Shutdown(editor, nullptr);
}

void* AllocateEditorObject(std::uint32_t size) { return AllocateObject(size); }
void DeleteEditorObject(void* object) { DeleteObject(object); }

NativeRect* CopyEditorRect(NativeRect* result, void*, const NativeRect* source) {
    *result = MakeNativeRect(source->coordinates);
    return result;
}

int PaintingCursor(void*, void*) { return 0x26; }
int MovingCursor(void*, void*) { return 0x28; }
int PickCursor(void*, void*) { return 0x27; }
int DragCursor(void*, void*) { return 0x28; }

void IncreaseObjectBrushSize(void* brush, void*) {
    auto& size = static_cast<ME_OBJECT_BRUSH*>(brush)->size;
    if (size < 10) ++size;
}
void DecreaseObjectBrushSize(void* brush, void*) {
    auto& size = static_cast<ME_OBJECT_BRUSH*>(brush)->size;
    if (size > 1) --size;
}
void NextObjectBrushShape(void* brush, void*) {
    auto& shape = static_cast<ME_OBJECT_BRUSH*>(brush)->shape;
    shape = shape < 2 ? shape + 1 : 0;
}
void PreviousObjectBrushShape(void* brush, void*) {
    auto& shape = static_cast<ME_OBJECT_BRUSH*>(brush)->shape;
    shape = shape > 0 ? shape - 1 : 2;
}
void ResetObjectBrushSize(void* brush, void*) { static_cast<ME_OBJECT_BRUSH*>(brush)->size = 1; }
}
