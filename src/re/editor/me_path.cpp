#include "editor/me_path.h"

#include "core/dk_globals.h"
#include "editor/me_brush_path.h"
#include "editor/me_controls.h"
#include "menus/mm_instant_entry.h"

namespace dk::me_panel {

BitmapResource::BitmapResource(const char* file, LayerRect source, bool use_editor_remap) {
    String name{};
    ConstructString(&name, nullptr, file);
    const auto rect = MakeNativeRect(source);
    ConstructBitmap(&value, nullptr, &name, &rect, 0);
    DestroyString(&name);
    if (use_editor_remap) {
        value.flags &= ~3U;
        value.remap = ::dk::palette_remaps;
        value.remap_offset = 0;
    }
}

BitmapResource::~BitmapResource() {
    DestroyBitmap(&value, nullptr);
}

void attach(void* parent, void* child) {
    mm_instant_ui::object_add(static_cast<Object*>(parent), nullptr, static_cast<Object*>(child));
}

Layer* panel(ME_EDITOR_PREFIX*, const char* name, const char* footer_name, int atlas_x) {
    const BitmapResource background("panels.bmp", {atlas_x, 0, 192, 300});
    const auto bounds = MakeNativeRect({448, 32, 192, 300});
    auto* layer = ConstructTILayer(static_cast<Layer*>(AllocateObject(sizeof(mm_instant::BitmapLayer))), nullptr,
        name, nullptr, &bounds, &background.value);
    attach(map_editor.root, layer);
    layer->flags &= ~0x2000U;
    const BitmapResource footer("terrain.bmp", {385, 279, 58, 72});
    const auto footer_bounds = MakeNativeRect({448, 396, 58, 72});
    attach(layer, ConstructTILayer(static_cast<Layer*>(AllocateObject(sizeof(mm_instant::BitmapLayer))), nullptr,
        footer_name, nullptr, &footer_bounds, &footer.value));
    return layer;
}

void label(ME_EDITOR_PREFIX*, void* parent, const char* name, const char* title,
           LayerRect bounds, int alignment) {
    const auto rect = MakeNativeRect(bounds);
    attach(parent, ConstructStaticLabel(static_cast<StaticLabel*>(AllocateObject(static_label_size)),
        nullptr, name, nullptr, &rect, title, map_editor.fonts[2], alignment));
}

TIButton* button(ME_EDITOR_PREFIX*, void* parent, const char* name, const char* title,
                 LayerEvent event, LayerRect bounds, int atlas_width) {
    const char* file = "but_121.bmp";
    switch (atlas_width) {
    case 33: file = "but_33.bmp"; break;
    case 58: file = "but_58.bmp"; break;
    case 77: file = "but_77.bmp"; break;
    default: break;
    }
    const BitmapResource normal(file, {0, 0, atlas_width, 19}, true);
    const BitmapResource focus(file, {0, 19, atlas_width, 19}, true);
    const BitmapResource active(file, {0, 38, atlas_width, 19}, true);
    const auto rect = MakeNativeRect(bounds);
    auto* control = ConstructTIButton(static_cast<TIButton*>(AllocateObject(ti_button_size)),
        nullptr, name, event, &rect, &normal.value, &focus.value, &active.value, &active.value,
        title, map_editor.fonts[0], map_editor.fonts[1], nullptr);
    attach(parent, control);
    return control;
}

TIButton* menu_button(ME_EDITOR_PREFIX* editor, ME_MENU_BAR* parent, const char* name,
                      const char* title, LayerRect bounds, int atlas_width, bool selected) {
    auto* control = button(editor, parent, name, title, nullptr, bounds, atlas_width);
    if (selected) me::SetMenuBarActive(parent, nullptr, reinterpret_cast<Object*>(control));
    control->mode |= 1U;
    return control;
}

ME_MENU_BAR* menu(void* parent, const char* name, LayerEvent event, int* position) {
    auto* bar = me::ConstructMenuBar(static_cast<ME_MENU_BAR*>(AllocateObject(sizeof(ME_MENU_BAR))),
        nullptr, name, event);
    bar->position = position;
    attach(parent, bar);
    return bar;
}

int decode_mask(int mask) {
    return mask == 1 || mask == 2 || mask == 4 ? mask / 2 : -1;
}

} // namespace dk::me_panel

namespace dk::me_path {
namespace {

using namespace me_panel;

using Paths = MapEditorState::PathControls;

Paths& paths() {
    return map_editor.paths;
}

} // namespace

void Init(void* self, void*) {
    auto& state = *static_cast<Paths*>(self);
    state.text = static_cast<String*>(AllocateObject(sizeof(String)));
    if (state.text) ConstructString(state.text, nullptr, "none");
    state.direction = 0;
}

void OnSelect(void* self, void*) {
    auto& state = *static_cast<Paths*>(self);
    state.direction = decode_mask(state.direction_mask);
    dispatch(state.direction_menu, 0x3C);
}

void OnDeselect(void* self, void*) {
    auto& state = *static_cast<Paths*>(self);
    state.direction = -1;
    state.direction_mask = 0;
    dispatch(state.direction_menu, 0x3C);
}

int AddWaypoint(Object*, int event, Mouse*) {
    if (event == 0x12) me_brush_path::Add(&me_path_brush(), nullptr);
    return 0;
}

int ClearWaypoints(Object*, int event, Mouse*) {
    if (event == 0x12) me_brush_path::Clear(&me_path_brush(), nullptr);
    return 0;
}

int DeleteWaypoints(Object*, int event, Mouse*) {
    if (event == 0x12) dispatch(me_active_brush(), 0x70);
    return 0;
}

int AssignWaypoints(Object*, int event, Mouse*) {
    if (event == 0x12) me_brush_path::Assign(&me_path_brush(), nullptr, paths().direction);
    return 0;
}

int CopyWaypoints(Object*, int event, Mouse*) {
    if (event == 0x12) me_brush_path::Copy(&me_path_brush(), nullptr);
    return 0;
}

int DirectionChanged(Object*, int event, Mouse*) {
    if (event == 0x0C) me_brush_path::SetMode(&me_path_brush(), nullptr, paths().direction);
    return 0;
}

void InitLayer(ME_EDITOR_PREFIX* editor, void*) {
    auto* layer = panel(editor, "PathsLayer", "PathsLayer2", 576);
    label(editor, layer, "PathWp", "Waypoints", {448, 34, 192, 10});
    button(editor, layer, "PathWpAdd", "Add Waypoints", AddWaypoint, {488, 50, 120, 18}, 121);
    button(editor, layer, "PathWpClear", "Clear All", ClearWaypoints, {488, 68, 120, 18}, 121);
    button(editor, layer, "PathWpDelete", "Delete", DeleteWaypoints, {488, 86, 120, 18}, 121);
    button(editor, layer, "PathWpAssign", "Assign path to unit", AssignWaypoints, {488, 104, 120, 18}, 121);
    button(editor, layer, "PathWpCopy", "Copy Waypoints", CopyWaypoints, {488, 122, 120, 18}, 121);
    label(editor, layer, "PathDir", "Path Direction", {448, 161, 192, 10});

    auto& state = paths();
    auto* bar = menu(layer, "PathDirMenu", DirectionChanged, &state.direction);
    state.direction_menu = bar;
    me::SetMenuBarToggle(bar, nullptr, 0);
    menu_button(editor, bar, "PathDirPingPong", "<->", {500, 176, 32, 18}, 33, true);
    menu_button(editor, bar, "PathDirLooped", "()", {532, 176, 32, 18}, 33);
    menu_button(editor, bar, "PathDirOnce", "->", {564, 176, 32, 18}, 33);
}

} // namespace dk::me_path
