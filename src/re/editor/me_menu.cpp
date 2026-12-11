#include "editor/me_menu.h"
#include "editor/me.h"
#include "editor/me_bigmap.h"
#include "editor/me_edit.h"
#include "editor/me_stats.h"

#include "core/dk_globals.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_instant_shared_pages.h"

namespace dk::me {
using namespace mm_instant;
using namespace mm_instant::transport;

namespace {
constexpr auto kShow = 0x11;
constexpr auto kHide = 0x12;
constexpr auto kVisible = 0x2000U;

using BrushOperation = void (*)(void*, void*);
using Draw = void (*)(Layer*, void*, const NativeRect*);
using FindLayer = Layer* (*)(Desktop*, void*, const char*);
using Visibility = void (*)(Desktop*, void*, Layer*);

auto& active_brush() { return active_editor_brush; }
bool map_open() { return (::dk::g_editor_mode_flags & 2U) != 0; }
bool visible(Layer* layer) { return (layer->flags & kVisible) != 0; }

void switch_brush(ME_BRUSH& brush, bool set_list = false, void* list = nullptr) {
    auto*& current = active_brush();
    method<BrushOperation>(current, 0x84)(current, nullptr);
    current = &brush;
    if (set_list) current->field_04 = list;
    method<BrushOperation>(current, 0x88)(current, nullptr);
}

bool update_object_menu(const char* name, int event, void* list = nullptr) {
    auto* layer = UpdateMenuLayer(name, event);
    if (!layer) return false;
    if (!map_open()) {
        if (active_brush() == &me_object_brush().base) switch_brush(me_base_brush());
        return false;
    }
    if (visible(layer)) switch_brush(me_object_brush().base, true, list);
    return true;
}

Object* make_menu_button(ME_EDITOR_PREFIX*, const char* name, const char* title,
                          const char* first_bitmap, LayerEvent event, LayerRect bounds,
                         const LayerRect (&source)[4]) {
    auto* button = static_cast<TIButton*>(AllocateObject(ti_button_size));
    if (!button) return nullptr;
    Bitmap images[4]{};
    for (int i = 3; i >= 0; --i) {
        String filename;
        ConstructString(&filename, nullptr, first_bitmap + (3 - i) * 12);
        const auto rect = MakeNativeRect(source[i]);
        ConstructBitmap(&images[i], nullptr, &filename, &rect, 0);
        DestroyString(&filename);
    }
    const auto rect = MakeNativeRect(bounds);
    auto* result = ConstructTIButton(button, nullptr, name, event, &rect,
                                     &images[0], &images[1], &images[2], &images[3], title,
                                    map_editor.fonts[0], map_editor.fonts[1], nullptr);
    for (auto& image : images) DestroyBitmap(&image, nullptr);
    return reinterpret_cast<Object*>(result);
}

ME_MENU_BAR* add_menu_bar(ME_EDITOR_PREFIX*, const char* name, LayerEvent event, int* position) {
    auto* bar = static_cast<ME_MENU_BAR*>(AllocateObject(sizeof(ME_MENU_BAR)));
    if (bar) {
        ConstructMenuBar(bar, nullptr, name, event);
        bar->position = position;
    }
    mm_instant_ui::object_add(reinterpret_cast<Object*>(map_editor.root), nullptr, reinterpret_cast<Object*>(bar));
    SetMenuBarToggle(bar, nullptr, 0);
    return bar;
}

void add_menu_button(ME_MENU_BAR* bar, Object* button) {
    mm_instant_ui::object_add(reinterpret_cast<Object*>(bar), nullptr, button);
    reinterpret_cast<TIButton*>(button)->mode |= 1U;
}
}

int UpdateTeamMenu(Object*, int event, Mouse* mouse) {
    if (event != 0xC) return 0;
    const bool center_map = (reinterpret_cast<const DesktopMouseState*>(mouse)->modifiers & 3) != 0;
    ::dk::me::UpdateTeam(&me_editor_prefix(), nullptr);
    if (center_map) {
        const auto team = reinterpret_cast<unsigned&>(::dk::g_editor_selected_team);
        const auto [x, y] = teams()[team].start;
        if (x && y) ::dk::MeBigMap_MoveTo(&editor_big_map, nullptr, x, y);
    }
    return 0;
}

Layer* UpdateMenuLayer(const char* name, int event) {
    if (event != kShow && event != kHide) return nullptr;
    auto* desktop = static_cast<Desktop*>(me_editor_prefix().desktop);
    auto* layer = method<FindLayer>(desktop, 0x5C)(desktop, nullptr, name);
    if (!layer) return nullptr;
    if (event == kShow) {
        auto* backdrop = reinterpret_cast<Layer*>(map_editor.main_menu);
        method<Draw>(backdrop, 0x20)(backdrop, nullptr, nullptr);
        desktop = static_cast<Desktop*>(me_editor_prefix().desktop);
    }
    method<Visibility>(desktop, event == kShow ? 0x6C : 0x70)(desktop, nullptr, layer);
    return layer;
}

int UpdateFileMenu(Object*, int event, Mouse*) {
    update_object_menu(original_data::str_00601320, event);
    return 0;
}

int UpdateTerrainMenu(Object*, int event, Mouse*) {
    auto* layer = UpdateMenuLayer(original_data::str_0060132C, event);
    if (!layer) return 0;
    if (visible(layer) && map_open()) switch_brush(me_terrain_brush());
    else if (active_brush() == &me_terrain_brush()) switch_brush(me_base_brush());
    return 0;
}

int UpdateAddUnitMenu(Object*, int event, Mouse*) {
    update_object_menu(original_data::str_0060133C, event, map_editor.entity_lists[me_edit::UnitList]);
    return 0;
}

int UpdateAddBuildingMenu(Object*, int event, Mouse*) {
    update_object_menu(original_data::str_0060134C, event, map_editor.entity_lists[me_edit::BuildingList]);
    return 0;
}

int UpdateAddObjectMenu(Object*, int event, Mouse*) {
    update_object_menu(original_data::str_00601360, event, map_editor.entity_lists[me_edit::OverlayList]);
    return 0;
}

int UpdatePathsMenu(Object*, int event, Mouse*) {
    auto* layer = UpdateMenuLayer(original_data::str_00601370, event);
    if (!layer) return 0;
    if (!map_open()) {
        if (active_brush() == &me_object_brush().base) switch_brush(me_base_brush());
    } else if (visible(layer)) {
        switch_brush(me_path_brush().base);
    }
    return 0;
}

int UpdateOrdersMenu(Object*, int event, Mouse*) {
    update_object_menu(original_data::str_0060137C, event);
    return 0;
}

int UpdateCommsMenu(Object*, int event, Mouse*) {
    update_object_menu(original_data::str_00601388, event);
    return 0;
}

int UpdateEndConditionMenu(Object*, int event, Mouse*) {
    update_object_menu(original_data::str_00601394, event);
    return 0;
}

int UpdateStatsMenu(Object*, int event, Mouse*) {
    ::dk::Me_UpdateStats();
    if (update_object_menu(original_data::str_006013A4, event)) {
        ::dk::MeOutstanding_Update(&::dk::editor_outstanding, nullptr);
    }
    return 0;
}

int UpdatePlayerMenu(Object*, int event, Mouse*) {
    ::dk::Me_UpdateStats();
    update_object_menu(original_data::str_006013B0, event);
    return 0;
}

void InitializeMainMenu(ME_EDITOR_PREFIX* editor, void*) {
    struct MenuButton {
        const char* title;
        const char* name;
        LayerEvent event;
    };
    constexpr MenuButton buttons[]{
        {original_data::str_006013C8, original_data::str_00601400, UpdateFileMenu},
        {original_data::str_00601408, original_data::str_00601440, UpdateTerrainMenu},
        {original_data::str_00601448, original_data::str_00601480, UpdateAddUnitMenu},
        {original_data::str_00601488, original_data::str_006014C4, UpdateAddBuildingMenu},
        {original_data::str_006014D0, original_data::str_00601508, UpdateAddObjectMenu},
        {original_data::str_00601514, original_data::str_0060154C, UpdatePathsMenu},
        {original_data::str_00601554, original_data::str_0060158C, UpdateOrdersMenu},
        {original_data::str_00601594, original_data::str_006015C8, UpdateEndConditionMenu},
        {original_data::str_006015CC, original_data::str_00601604, UpdatePlayerMenu},
        {original_data::str_0060160C, original_data::str_00601644, UpdateStatsMenu},
    };
    constexpr int width = 46;
    constexpr int height = 32;
    auto* bar = add_menu_bar(editor, original_data::str_006013BC, nullptr, nullptr);
    ::dk::g_desktop_default_flags &= ~0x100U;
    int x = 0;
    for (const auto& descriptor : buttons) {
        const LayerRect source[]{
            {x, 0, width, height}, {x, height, width, height},
            {x + 2 * width, height, width, height}, {x + 2 * width, 0, width, height},
        };
        const auto* art = original_data::editor_menu_button_art[&descriptor - buttons].data();
        auto* button = make_menu_button(editor, descriptor.name, descriptor.title, art,
                                        descriptor.event, {172 + x, 0, width, height}, source);
        add_menu_button(bar, button);
        if (!x) SetMenuBarActive(bar, nullptr, button);
        x += width;
    }
}

void InitializeTeamMenu(ME_EDITOR_PREFIX* editor, void*) {
    auto* bar = static_cast<ME_MENU_BAR*>(AllocateObject(sizeof(ME_MENU_BAR)));
    if (bar) {
        ConstructMenuBar(bar, nullptr, original_data::str_0060164C, UpdateTeamMenu);
        bar->position = &::dk::g_editor_selected_team;
    }
    map_editor.main_menu = bar;
    mm_instant_ui::object_add(reinterpret_cast<Object*>(map_editor.root), nullptr, reinterpret_cast<Object*>(bar));
    SetMenuBarToggle(bar, nullptr, 0);
    constexpr LayerRect source[]{{0, 0, 20, 22}, {0, 22, 20, 22}, {0, 44, 20, 22}, {0, 44, 20, 22}};
    for (int i = 0; i < 9; ++i) {
        const auto* title = original_data::editor_team_button_text[i].data();
        const auto rect = LayerRect{448 + (i % 3) * 19, 332 + (i / 3) * 21, 19, 21};
        auto* button = make_menu_button(editor, title + 0x34U, title, title + 4U, nullptr, rect, source);
        add_menu_button(bar, button);
        if (!i) SetMenuBarActive(bar, nullptr, button);
    }
}

NativePoint* AddMenuPoint(NativePoint* point, void*, NativePoint* result, const NativePoint* addend) {
    const int x = point->x + addend->x;
    const int y = point->y + addend->y;
    point->x = x;
    point->y = y;
    *result = MakeNativePoint(x, y);
    return result;
}
}
