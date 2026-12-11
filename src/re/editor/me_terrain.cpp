#include "editor/me_terrain.h"
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include <cctype>
#ifdef _WIN32
#include <io.h>
#include <mmsystem.h>
#endif
#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_layers.h"

#include "render/anim.h"
#include "render/backbuf.h"
#include "core/debug.h"
#include "render/display.h"
#include "core/dk_globals.h"
#include "core/error.h"
#include "render/graph.h"
#include "core/line.h"
#include "world/map.h"
#include "editor/me_bigmap.h"
#include "editor/me_controls.h"
#include "editor/me_desktop.h"
#include "editor/me_menu_file.h"
#include "editor/me_minimap.h"
#include "editor/me_toggle_button.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_slider.h"
#include "platform/mouse.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "render/palstuff.h"
#include "sim/parts.h"
#include "render/plasma.h"
#include "core/random.h"
#include "core/tactics.h"
#include "world/terrain.h"
#include "io/tfbuild.h"
#include "io/tfovl.h"
#include "io/tfunit.h"
#include "world/tile.h"
#include "core/tlog.h"
#include "sim/unitinit.h"
#include "core/utils.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>

namespace dk::me_terrain {

struct TerrainNameNode {
    const std::uintptr_t* table;
    TerrainNameNode* next;
    TerrainNameNode* previous;
    String name;
};

struct Plasma {
    TILE_BITMAP preview;
    std::uint8_t* samples;
    std::uint8_t colors[16];
    int source_x, source_y;
    int x, y, width, height;
    std::uint32_t seed;
    int grain, water;
    Object* seed_edit;
    Object* preview_control;
};

namespace {

constexpr int value_changed = 0x0C;
constexpr int activated = 0x12;
constexpr int edit_submitted = 0x10;
constexpr int edit_finished = 0x13;
constexpr std::uint32_t terrain_ready = 2;

template<class Return = void, class... Args>
Return invoke(void* object, std::size_t slot, Args... args) {
    const auto* table = *static_cast<const std::uintptr_t* const*>(object);
    return reinterpret_cast<Return (*)(void*, void*, Args...)>(table[slot / 4])(object, nullptr, args...);
}

auto& terrain_names(ME_EDITOR_PREFIX*) {
    return map_editor.terrain_names;
}

TerrainNameNode*& current_terrain(ME_EDITOR_PREFIX*) {
    return map_editor.current_terrain;
}

MeBigMap& big_map() {
    return editor_big_map;
}

Plasma& plasma() {
    static Plasma state{};
    return state;
}

bool terrain_loaded(ME_EDITOR_PREFIX*) {
    return (g_editor_mode_flags & terrain_ready) != 0;
}

void update_brush_variation(ME_EDITOR_PREFIX*) {
    auto* list = map_editor.textures;
    const auto group = static_cast<unsigned>(map_editor.terrain_brush.variation) << 4;
    const auto variant = static_cast<unsigned>(reinterpret_cast<mm_instant::ScrollBox*>(list)->selected) & 0xFU;
    invoke(list, 0x44, group + variant);
    invoke(list, 0x64, group);
}

void update_mask_variation(ME_EDITOR_PREFIX*) {
    const auto& list = *reinterpret_cast<const mm_instant::ScrollBox*>(map_editor.masks);
    auto& mask = map_editor.terrain_brush.masks;
    mask = 0;
    auto* entry = list.items.first;
    for (int index = 0; entry; ++index, entry = entry->next) {
        if ((entry->flags & 1U) || index == list.selected) {
            mask |= 1U << (index & 31U);
        }
    }
}

void redraw_maps(bool minimap_first) {
    if (minimap_first) MeMiniMap_UpdateAll(map_editor.minimap, nullptr);
    MeBigMap_Draw(&big_map(), nullptr, 1, 0, 0, 0, 0);
    if (!minimap_first) MeMiniMap_UpdateAll(map_editor.minimap, nullptr);
}

void navigate_terrain(ME_EDITOR_PREFIX* editor, bool forward) {
    auto& current = current_terrain(editor);
    if (!current) return;
    current = forward ? current->next : current->previous;
    if (!current) current = forward ? terrain_names(editor).first : terrain_names(editor).last;
    Tactics_SetTerrainName(current->name.data);
    ChangeTerrain(editor, nullptr);
    Mouse_FlushBuffer();
    invoke(editor->desktop, 0x78, 0);
}

unsigned plasma_roughness(int grain) {
    // The pinned caller modifies AL only.
    const auto bits = static_cast<unsigned>(grain);
    return (bits & ~0xFFU) | ((bits + 3U) & 0xFFU);
}

int plasma_sample(std::uint8_t value) {
    return (9 * value + 72) / 144;
}

int parse_edit(Object* edit) {
    return std::atoi(reinterpret_cast<const mm_instant::Edit*>(edit)->text);
}

template<class Value>
void format_edit(Object* edit, Value value, const char* format, Plasma* seed_owner = nullptr) {
    String formatted{};
    mm_instant::FormatString(&formatted, 16, format, value);
    if (seed_owner) edit = seed_owner->seed_edit;
    auto* entry = reinterpret_cast<mm_instant::Edit*>(edit);
    std::memcpy(entry->text, formatted.data, formatted.length + 1U);
    if (auto* target = entry->backing) {
        String returned;
        mm_instant::AssignStringObject(target, nullptr, &returned, &formatted);
        mm_instant::DestroyString(&returned);
    }
    entry->caret = 0;
    invoke(edit, 0x20, 0);
    if (seed_owner) {
        invoke(seed_owner->seed_edit, 0x20, 0);
        UpdatePreview(seed_owner, nullptr);
    }
    mm_instant::DestroyString(&formatted);
}

void edit_level(Object* edit, int event, const char* format, bool regenerate) {
    if (event != edit_submitted && event != edit_finished) return;
    const int input = parse_edit(edit);
    const int limited = std::clamp(input, 0, 9);
    if (input != limited) format_edit(edit, limited, format);
    if (regenerate) UpdatePreview(&plasma(), nullptr);
    else UpdatePreviewWater(&plasma(), nullptr);
}

using mm_instant::InterfaceFont;
using mm_instant::Layer;
using mm_instant::LayerEvent;
using mm_instant::LayerRect;
using mm_instant::TIButton;

template<std::size_t Count>
class TerrainBitmaps {
public:
    TerrainBitmaps(const char* filename, const std::array<LayerRect, Count>& bounds) {
        String asset;
        mm_instant::ConstructString(&asset, nullptr, filename);
        for (std::size_t i = 0; i < Count; ++i) {
            const auto rect = mm_instant::MakeNativeRect(bounds[i]);
            mm_instant::ConstructBitmap(&bitmaps_[i], nullptr, &asset, &rect, 0);
        }
        mm_instant::DestroyString(&asset);
    }

    ~TerrainBitmaps() {
        for (std::size_t i = Count; i > 0; --i) mm_instant::DestroyBitmap(&bitmaps_[i - 1], nullptr);
    }

    TerrainBitmaps(const TerrainBitmaps&) = delete;
    TerrainBitmaps& operator=(const TerrainBitmaps&) = delete;

    const Bitmap* operator[](std::size_t index) const { return &bitmaps_[index]; }

private:
    Bitmap bitmaps_[Count]{};
};

std::array<LayerRect, 4> button_frames(int x, int y, int width, int height, int stride) {
    return {{{x, y, width, height}, {x, y + stride, width, height},
             {x, y + 2 * stride, width, height}, {x, y + 2 * stride, width, height}}};
}

template<class T>
T* allocate_control(std::size_t size) {
    return static_cast<T*>(mm_instant::AllocateObject(size));
}

void add_control(void* parent, void* child) {
    mm_instant_ui::object_add(static_cast<Object*>(parent), nullptr, static_cast<Object*>(child));
}

int terrain_font_height(const InterfaceFont* font) {
    return ::dk::g_latin_fonts ? ::dk::font_slot_height(font->index) :
                                    ::dk::japanese_font_height_word();
}

int previous_terrain_button(Object* object, int event, Mouse* mouse) {
    PreviousTerrainEvent(&me_editor_prefix(), nullptr, object, event, mouse);
    return 0;
}

int next_terrain_button(Object* object, int event, Mouse* mouse) {
    NextTerrainEvent(&me_editor_prefix(), nullptr, object, event, mouse);
    return 0;
}

} // namespace

int BrushVariation(Object*, int event, Mouse*) {
    if (event == value_changed) update_brush_variation(&me_editor_prefix());
    return 0;
}

int MaskVariation(Object*, int event, Mouse*) {
    if (event == value_changed) update_mask_variation(&me_editor_prefix());
    return 0;
}

int BrushMode(Object*, int event, Mouse*) {
    BrushModeEvent(&me_editor_prefix(), nullptr, nullptr, event, nullptr);
    return 0;
}

void ToggleBrushMode(ME_EDITOR_PREFIX*, void*, int toggle) {
    auto* child = map_editor.terrain_brush_menu->object.child;
    auto& mode = map_editor.terrain_brush.spray;
    if (toggle) mode ^= 1;

    const int base_y = 96 + (mode ? 93 : 0);
    constexpr int columns[] = {40, 80, 0};
    constexpr int vertical_offsets[] = {0, 31, 62, 62};
    String filename;
    mm_instant::ConstructString(&filename, nullptr, original_data::str_005FD6F8);
    for (const int x : columns) {
        Bitmap states[4]{};
        for (int index = 0; index < 4; ++index) {
            const auto rect = mm_instant::MakeNativeRect({x, base_y + vertical_offsets[index], 40, 31});
            mm_instant::ConstructBitmap(&states[index], nullptr, &filename, &rect, 0);
        }
        SetButtonBitmaps(reinterpret_cast<Object*>(child), nullptr, &states[0], &states[1], &states[2], &states[3]);
        for (int index = 3; index >= 0; --index) mm_instant::DestroyBitmap(&states[index], nullptr);
        invoke(child, 0x24);
        child = child->next;
    }
    mm_instant::DestroyString(&filename);
}

void BrushModeEvent(ME_EDITOR_PREFIX* editor, void*, Object*, int event, Mouse*) {
    if (event != value_changed) return;
    ToggleBrushMode(editor, nullptr, 0);
    invoke(map_editor.terrain_brush_menu, 0x3C);
}

void TerrainName(String* result) {
    mm_instant::FormatString(result, 16, original_data::str_005FD788, current_terrain(&me_editor_prefix())->name.data);
}

void ZoomText(String* result) {
    mm_instant::FormatString(result, 16, original_data::str_005FD78C, big_map().zoom);
}

int SetZoom(MeBigMap* map, void*, int zoom) {
    if (zoom < 1 || zoom > 4) Debug_Assert(0x5B, original_data::str_005FD7AC, original_data::str_005FD790);
    map->zoom = zoom;
    MeBigMap_MoveTo(map, nullptr, ::dk::view_pixel_origin.x, ::dk::view_pixel_origin.y);
    if (map->zoom == 1) Map_DirtyArea(0, 0, map_width() - 1, map_height() - 1);
    else MeBigMap_ZoomUpdate(map, nullptr, 1, 0, 0, 0, 0);
    return 1;
}

void SetZoomLimit() {
    editor_big_map.maximum_zoom = 4;
    for (auto* button : {map_editor.terrain_zoom_in, map_editor.object_zoom_in}) {
        if (button) reinterpret_cast<TI_VALUE_BUTTON*>(button)->first = editor_big_map.maximum_zoom;
    }
}

void ResetPlasmaSettings() {
    auto& state = plasma();
    state = {};
    state.seed = 1;
    state.grain = 3;
    state.water = 6;
}

int ZoomUpdate(Object*, int event, Mouse*) {
    if (event == value_changed) SetZoom(&big_map(), nullptr, big_map().zoom);
    return 0;
}

void BrushSizeText(String* result) {
    mm_instant::FormatString(result, 16, original_data::str_005FD7E0, map_editor.terrain_brush.size);
}

void InitializeTerrainLayer(ME_EDITOR_PREFIX* editor, void*) {
    using namespace mm_instant;
    constexpr auto panel_size = sizeof(BitmapLayer);
    auto* font = map_editor.fonts[0];
    auto* focus_font = map_editor.fonts[1];
    auto* heading_font = map_editor.fonts[2];

    const auto bitmap_layer = [](const char* name, LayerRect bounds, const char* asset, LayerRect source) {
        const auto rect = MakeNativeRect(bounds);
        const TerrainBitmaps<1> art(asset, {source});
        return ConstructTILayer(allocate_control<Layer>(panel_size), nullptr, name, nullptr, &rect, art[0]);
    };
    auto* panel = bitmap_layer("TerrainLayer", {448, 32, 192, 300}, "panels.bmp", {768, 0, 192, 300});
    add_control(map_editor.root, panel);
    panel->flags &= ~0x2000U;

    const auto plain_panel = [panel](LayerRect bounds) {
        const auto rect = MakeNativeRect(bounds);
        auto* child = ConstructPlainTILayer(allocate_control<Layer>(panel_size), nullptr, "", nullptr, &rect, 0);
        add_control(panel, child);
        reinterpret_cast<BitmapLayer*>(child)->flags &= ~1U;
    };
    plain_panel({448, 32, 136, 20});
    plain_panel({448, 52, 136, 170});
    auto* brush_panel = bitmap_layer("", {448, 332, 58, 136}, "terrain.bmp", {577, 215, 58, 130});
    add_control(panel, brush_panel);
    reinterpret_cast<BitmapLayer*>(brush_panel)->flags &= ~1U;
    plain_panel({584, 52, 56, 222});
    plain_panel({448, 274, 72, 58});
    plain_panel({520, 274, 64, 58});
    plain_panel({584, 274, 56, 58});
    plain_panel({448, 222, 136, 52});

    const auto button = [](const char* name, LayerEvent event, LayerRect bounds, const char* asset,
                           const std::array<LayerRect, 4>& frames, const char* caption,
                           InterfaceFont* normal, InterfaceFont* focus) {
        const auto rect = MakeNativeRect(bounds);
        const TerrainBitmaps<4> art(asset, frames);
        return ConstructTIButton(allocate_control<TIButton>(ti_button_size), nullptr, name, event,
            &rect, art[0], art[1], art[2], art[3], caption, normal, focus, nullptr);
    };
    const auto arrow_frames = button_frames(0, 0, 29, 19, 19);
    add_control(panel, button("TerrainDec", previous_terrain_button, {584, 32, 28, 19},
        "but_29.bmp", arrow_frames, "-", font, focus_font));
    add_control(panel, button("TerrainInc", next_terrain_button, {612, 32, 28, 19},
        "but_29.bmp", arrow_frames, "+", font, focus_font));

    const auto heading = [panel, heading_font](const char* name, const char* caption,
                                              LayerRect bounds, int alignment) {
        const auto rect = MakeNativeRect(bounds);
        auto* label = ConstructStaticLabel(allocate_control<StaticLabel>(static_label_size),
            nullptr, name, nullptr, &rect, caption, heading_font, alignment);
        add_control(panel, label);
    };
    const auto indicator = [font](const char* name, DynamicLabelText update, LayerRect bounds,
                                  LayerRect source, int alignment) {
        const auto rect = MakeNativeRect(bounds);
        const TerrainBitmaps<1> art("panels.bmp", {source});
        return ConstructBitmapDynamicLabel(allocate_control<DynamicLabel>(dynamic_label_size),
            nullptr, name, nullptr, &rect, art[0], update, font, alignment);
    };
    heading("TerrainName", "Terrain:", {464, 34, 60, 15}, 0);
    auto* terrain_name_label = indicator("TerrainName", TerrainName, {524, 35, 50, 15}, {844, 3, 50, 16}, 1);
    add_control(panel, terrain_name_label);
    heading("TerrainTiles", "Tiles", {450, 55, 132, 10}, 1);
    heading("TerrainBrush", "Brushes", {450, 333, 54, 10}, 1);
    heading("TerrainMask", "Masks", {450, 223, 132, 10}, 1);
    heading("TerrainAltitude", "Altitude", {586, 55, 52, 10}, 1);
    heading("TerrainBrushSize", "Brush Size", {522, 275, 60, 10}, 1);
    heading("TerrainZoom", "Zoom", {586, 275, 52, 10}, 1);
    heading("TerrainPaint", "Paint", {450, 275, 68, 10}, 1);

    auto* brush_bar = ConstructPositionMenuBar(allocate_control<ME_MENU_BAR>(sizeof(ME_MENU_BAR)), nullptr,
        "BrushMenu", nullptr, &map_editor.terrain_brush.shape);
    map_editor.terrain_brush_menu = brush_bar;
    add_control(panel, brush_bar);
    me::SetMenuBarToggle(brush_bar, nullptr, 0);
    auto& object_defaults = ::dk::g_desktop_default_flags;
    object_defaults &= ~0x100U;

    const auto brush_shape = [brush_bar, &button](const char* shape, int y, int source_x) {
        auto* control = button(shape, nullptr, {457, y, 40, 31}, "terrain.bmp",
            button_frames(source_x, 96, 40, 31, 31), nullptr, nullptr, nullptr);
        add_control(brush_bar, control);
        control->mode |= 1U;
        return reinterpret_cast<Object*>(control);
    };
    auto* square = brush_shape("BrushSquare", 345, 40);
    me::SetMenuBarActive(brush_bar, nullptr, square);
    brush_shape("BrushCircle", 376, 80);
    brush_shape("BrushDiamond", 407, 0);

    object_defaults |= 0x100U;
    {
        const auto rect = MakeNativeRect({448, 449, 57, 18});
        const TerrainBitmaps<4> art("but_58.bmp", button_frames(0, 0, 58, 19, 19));
        String solid, spray;
        ConstructString(&solid, nullptr, "Solid");
        ConstructString(&spray, nullptr, "Spray");
        auto* control = ConstructBitmapTIButtonToggle(allocate_control<TIButton>(ToggleButtonStorageSize()),
            nullptr, "BrushMode", BrushMode, &rect, art[0], art[1], art[2], art[3], &spray, &solid,
             font, focus_font, focus_font, &map_editor.terrain_brush.spray, 1, 0);
        DestroyString(&spray);
        DestroyString(&solid);
        add_control(panel, control);
    }
    const auto draw_tick = [panel, font, focus_font](const char* key, const char* caption, int y, int& value) {
        const auto bounds = MakeNativeRect({458, y, 96, 18});
        const auto inset = MakeNativeRect({14, 2, 60, 16});
        auto* control = ConstructTextTIButtonTick(allocate_control<TIButton>(TickButtonStorageSize()),
            nullptr, key, nullptr, &bounds, &inset, caption, font, focus_font, focus_font, &value, 1, 0);
        add_control(panel, control);
        control->mode |= 3U;
        control->flags |= 0x20U;
    };
    draw_tick("DrawAltitude", "Altitude", 290, map_editor.terrain_brush.paint_altitude);
    draw_tick("DrawTerrain", "Terrain", 308, map_editor.terrain_brush.paint_texture);

    const auto increment = [panel](const char* name, LayerEvent event, LayerRect bounds, int source_x, int source_y,
                                   int stride, int* value, int step, int limit, DynamicLabel* label) {
        const auto rect = MakeNativeRect(bounds);
        const TerrainBitmaps<4> art("terrain.bmp", button_frames(source_x, source_y, bounds.width, bounds.height, stride));
        auto* control = ConstructTIButtonInc(allocate_control<TIButton>(sizeof(TI_VALUE_BUTTON)), nullptr, name, event, &rect,
            art[0], art[1], art[2], art[3], value, step, limit);
        add_control(panel, control);
        control->listener = label;
        return control;
    };
    const int readout_height = terrain_font_height(font);
    auto* zoom_label = indicator("Zoom", ZoomText, {620, 312, 16, readout_height}, {884, 280, 17, 15}, 2);
    add_control(panel, zoom_label);
    auto* zoom = &editor_big_map.zoom;
    map_editor.terrain_zoom_in =
        increment("ZoomInc", ZoomUpdate, {588, 289, 32, 19}, 522, 98, 37, zoom, 1, 4, zoom_label);
    increment("ZoomDec", ZoomUpdate, {588, 305, 32, 21}, 522, 114, 37, zoom, -1, 1, zoom_label);

    object_defaults |= 0x12U;
    auto* brush_size = indicator("BrushSize", BrushSizeText, {564, 312, 16, readout_height}, {940, 280, 17, 15}, 2);
    add_control(panel, brush_size);
    auto* size = &map_editor.terrain_brush.size;
    increment("BrushInc", nullptr, {524, 291, 42, 18}, 558, 98, 35, size, 1, 10, brush_size);
    increment("BrushDec", nullptr, {524, 309, 42, 17}, 558, 116, 35, size, -1, 1, brush_size);
    object_defaults &= ~0x12U;

    auto* altitude_bar = me::ConstructMenuBar(allocate_control<ME_MENU_BAR>(sizeof(ME_MENU_BAR)), nullptr,
                                              "AltMenu", nullptr);
    add_control(panel, altitude_bar);
    me::SetMenuBarToggle(altitude_bar, nullptr, 0);
    const auto level = [](const char* key, LayerEvent callback, LayerRect bounds,
                          const std::array<LayerRect, 4>& frames, int minimum, int maximum, int* value,
                          const NativePoint& origin, const NativePoint& step) {
        const auto rect = MakeNativeRect(bounds);
        const TerrainBitmaps<4> art("terrain.bmp", frames);
        return me::ConstructBoundLevel(allocate_control<me::LevelControl>(me::LevelControlStorageSize()),
            nullptr, key, callback, &rect, art[0], art[1], art[2], art[3], minimum, maximum, value, &origin, &step);
    };
    auto* altitude = &map_editor.terrain_brush.altitude;
    auto* altitude_level = level("AltLevel", nullptr, {589, 73, 51, 125},
        {{{275, 161, 51, 125}, {326, 161, 51, 125}, {173, 161, 51, 125}, {224, 273, 51, 12}}},
        2, 11, altitude, MakeNativePoint(0, 136), MakeNativePoint(0, -12));
    add_control(altitude_bar, altitude_level);
    me::SetMenuBarActive(altitude_bar, nullptr, reinterpret_cast<Object*>(altitude_level));

    const auto altitude_button = [altitude_bar, altitude](const char* key, int y, int art_y, int value) {
        const auto rect = MakeNativeRect({585, y, 53, 27});
        const TerrainBitmaps<4> art("terrain.bmp", button_frames(120, art_y, 53, 27, 27));
        auto* control = ConstructTIButtonSet(allocate_control<TIButton>(sizeof(TI_VALUE_BUTTON)), nullptr, key, nullptr, &rect,
            art[0], art[1], art[2], art[3], altitude, value, value);
        add_control(altitude_bar, control);
        control->mode |= 1U;
    };
    altitude_button("AltInc", 203, 96, -1);
    altitude_button("AltDec", 235, 177, -2);

    auto* texture_bar = me::ConstructMenuBar(allocate_control<ME_MENU_BAR>(sizeof(ME_MENU_BAR)), nullptr,
                                             "TextureMenu", nullptr);
    DesktopAddLayer(static_cast<Desktop*>(editor->desktop), nullptr, reinterpret_cast<Layer*>(texture_bar), panel);
    me::SetMenuBarToggle(texture_bar, nullptr, 0);

    const auto cell = MakeNativePoint(32, 32);
    const TerrainBitmaps<4> blank_art("terrain.bmp", button_frames(490, 98, 32, 32, 32));
    auto* blank_row = ConstructScrollBitmapObject(allocate_control<ScrollBitmapObject>(scroll_bitmap_object_size),
        nullptr, blank_art[0], blank_art[1], blank_art[2], blank_art[3], &cell);
    map_editor.default_terrain_row = reinterpret_cast<ScrollItem*>(blank_row);
    InitializeScrollBitmapObject(blank_row, nullptr);

    const auto scroller = [panel, blank_row](const char* key, LayerEvent event, LayerRect bounds,
                                             Layer*& destination, int position) {
        const auto rect = MakeNativeRect(bounds);
        const auto point = MakeNativePoint(32, 32);
        const ButtonPoint cell_size{point.vtable, point.x, point.y};
        auto* control = ConstructIOScrollBox(allocate_control<Layer>(io_scrollbox_size),
            nullptr, key, event, &rect, &cell_size, 4, nullptr, nullptr);
        destination = control;
        add_control(panel, control);
        invoke(control, 0x48, reinterpret_cast<ScrollItem*>(blank_row));
        auto& flags = reinterpret_cast<ScrollBox*>(control)->state;
        flags &= ~3U;
        invoke(control, 0x44, position);
        flags |= 4U;
        return control;
    };
    auto& textures = map_editor.textures;
    auto& variation = map_editor.terrain_brush.variation;
    const auto selection = (static_cast<unsigned>(variation) << 4) + static_cast<unsigned>(map_editor.terrain_brush.texture);
    scroller("TextureScroller", nullptr, {455, 68, 128, 128}, textures, static_cast<int>(selection));

    const auto& texture_bounds = textures->rect.coordinates;
    auto* variation_level = level("TextureVariation", BrushVariation,
        {texture_bounds.x, texture_bounds.y + texture_bounds.height + 2, 127, 24},
        {{{292, 112, 127, 24}, {292, 112, 127, 24}, {292, 112, 127, 24}, {293, 137, 14, 22}}},
        0, 8, &variation, MakeNativePoint(1, 0), MakeNativePoint(14, 0));
    add_control(panel, variation_level);
    reinterpret_cast<Layer*>(variation_level)->flags |= 0x1000U;
    scroller("MaskScroller", MaskVariation, {454, 235, 128, 32}, map_editor.masks, 0);
}

void ChangeTerrain(ME_EDITOR_PREFIX* editor, void*) {
    if (!terrain_loaded(editor)) return;
    Tactics_LoadPackConfigFiles();
    int steps = Parts_PartTypeCount();
    steps += Units_UnitTypeCount();
    steps += Anim_AnimTypeCount();
    steps += Ovl_NrTypes();
    steps += ::dk::g_building_type_count + 7;

    String label{};
    mm_instant::FormatChatPlayString(original_data::str_005FDD4C, &label, original_data::str_005FDD30, current_terrain(editor)->name.data);
    auto& progress = me_menu_file::editor_progress;
    me_menu_file::InitProgress(&progress, nullptr, steps, original_data::str_005FDD70, original_data::str_005FDD60, label.data);
    const auto update = me_menu_file::ProgressUpdate;
    update(original_data::str_005FDD80);
    Tile_Done();
    Palstuff_Init(::dk::scenario_paths.terrain_palette);
    update(original_data::str_005FDD94);
    if (!Tile_Init(::dk::scenario_paths.terrain_tiles)) {
        ::dk::g_error_file = original_data::str_005FDDA8;
        ::dk::g_error_line = 0x240;
        _error(4, original_data::str_005FDDDC);
    }
    update(original_data::str_005FDDF0);
    Anim_ReloadAnimationSprites(update);
    update(original_data::str_005FDE04);
    Textfile_ReloadBuildingSprites(update);
    update(original_data::str_005FDE18);
    Textfile_ReloadUnitSprites(update);
    update(original_data::str_005FDE30);
    Textfile_ReCreateOverlayMenuImages(update);
    update(original_data::str_005FDE44);
    UpdateTerrainList(editor, nullptr);
    invoke(me_editor_prefix().desktop, 0x44, progress.popup, 0);
    invoke(editor->desktop, 0x78, 0);
    Display_UseTilePalette();
    Display_InitPaletteCycling();
    redraw_maps(false);
    mm_instant::DestroyString(&label);
}

void PreviousTerrainEvent(ME_EDITOR_PREFIX* editor, void*, Object*, int event, Mouse*) {
    if (event == activated) PreviousTerrain(editor, nullptr);
}

void NextTerrainEvent(ME_EDITOR_PREFIX* editor, void*, Object*, int event, Mouse*) {
    if (event == activated) NextTerrain(editor, nullptr);
}

void PreviousTerrain(ME_EDITOR_PREFIX* editor, void*) {
    navigate_terrain(editor, false);
}

void NextTerrain(ME_EDITOR_PREFIX* editor, void*) {
    navigate_terrain(editor, true);
}

void ResetTerrain(ME_EDITOR_PREFIX* editor, void*) {
    auto* first = terrain_names(editor).first;
    auto* candidate = first;
    const auto compare = &::_stricmp;
    while (candidate && compare(candidate->name.data, ::dk::scenario_paths.terrain_name) != 0) {
        candidate = candidate->next;
    }
    current_terrain(editor) = candidate ? candidate : first;
}

const char* CurrentTerrainName() noexcept {
    return map_editor.current_terrain ? map_editor.current_terrain->name.data : nullptr;
}

void ClearTerrainNames() {
    auto& names = map_editor.terrain_names;
    while (auto* node = names.first) {
        names.first = node->next;
        DeleteTerrainName(node, nullptr, 1);
    }
    names = {};
    map_editor.current_terrain = nullptr;
}

int ReadTerrainNames(ME_EDITOR_PREFIX* editor, void*, char* directory) {
    struct Diagnostic {
        const char* file;
        const char* message;
        int line;
    };
    struct Source {
        const char* config;
        const char* section;
        const char* pack;
        const char* terrain_config;
        Diagnostic found, missing, unmapped;
    };
    constexpr Source sources[]{
        {original_data::str_005FDE58, original_data::str_005FDE70, original_data::str_005FDE7C, original_data::str_005FDE8C,
         {original_data::str_005FDEA0, original_data::str_005FDED4, 0x2B5}, {original_data::str_005FDEE0, original_data::str_005FDF14, 0x2B8}, {original_data::str_005FDF2C, original_data::str_005FDF60, 0x2BC}},
        {original_data::str_005FDF7C, original_data::str_005FDF98, original_data::str_005FDFA4, original_data::str_005FDFB8,
         {original_data::str_005FDFCC, original_data::str_005FE000, 0x2DF}, {original_data::str_005FE00C, original_data::str_005FE040, 0x2E2}, {original_data::str_005FE058, original_data::str_005FE08C, 0x2E6}},
    };
    const auto profile = &::GetPrivateProfileStringA;
    const auto access = &::_access;
    const auto lower = &::_strlwr;
    const auto upper = static_cast<int(*)(int)>(static_cast<int(*)(int)>(&std::toupper));
    auto& list = terrain_names(editor);
    static const std::uintptr_t node_table[]{reinterpret_cast<std::uintptr_t>(&DeleteTerrainName)};
    char config[0x104], terrain[0x104], path[0x104], names[0x1000];
    for (const auto& source : sources) {
        Utils_MakeFN(config, directory, "", "", source.config, "");
        if (!profile(source.section, nullptr, "", names, sizeof(names), config)) continue;
        for (auto* name = names; *name; name += std::strlen(name) + 1) {
            const Diagnostic* diagnostic = &source.unmapped;
            if (PackMan_GetTerrainDir(::dk::tactics_save_state.data_directory, source.pack, name, terrain, sizeof(terrain))) {
                Utils_MakeFN(path, terrain, "", "", source.terrain_config, "");
                diagnostic = &source.missing;
                if (access(path, 4) != -1) {
                    lower(name);
                    *name = static_cast<char>(upper(*name));
                    if (auto* node = static_cast<TerrainNameNode*>(mm_instant::AllocateObject(sizeof(TerrainNameNode)))) {
                        node->table = node_table;
                        node->next = nullptr;
                        node->previous = list.last;
                        mm_instant::ConstructString(&node->name, nullptr, name);
                        if (list.last) list.last->next = node;
                        else list.first = node;
                        list.last = node;
                        ++list.count;
                    }
                    diagnostic = &source.found;
                }
            }
            ::dk::g_trace_file = diagnostic->file;
            ::dk::g_trace_line = diagnostic->line;
            tlog(4, diagnostic->message, name);
        }
    }
    return 1;
}

void BrushVariationEvent(ME_EDITOR_PREFIX* editor, void*, Object*, int event, Mouse*) {
    if (event == value_changed) update_brush_variation(editor);
}

void MaskVariationEvent(ME_EDITOR_PREFIX* editor, void*, Object*, int event, Mouse*) {
    if (event == value_changed) update_mask_variation(editor);
}

void SetTile(int x, int y, int variant) {
    if (x <= 0 || y <= 0) return;
    auto& tile = Line_GetElement(x, y, original_data::str_005FE0A4, 0x407)->tile_variants;
    if (tile & 0xFU) tile = static_cast<std::uint16_t>((tile & 0xFFF0U) | (variant & 0xFU));
}

void AutoEdge(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*) {
    if (event != activated) return;
    const auto height = [](int x, int y, const char* file, int line) {
        return static_cast<int>(Line_GetElement(x, y, file, line)->height_word & 0x1FU);
    };
    const auto variant = [](int x, int y) {
        return Line_GetElement(x, y, original_data::str_005FE514, 0x412)->tile_variants & 0xFU;
    };
    const auto cliff = [&variant](int x, int y) { return variant(x, y) >= 12; };
    const auto set_edge_flag = [](int x, int y, const char* file, int line) {
        auto& tile = Line_GetElement(x, y, file, line)->tile_variants;
        tile = (tile & 0xFFDFU) | 0x10U;
    };
    // The column-major pass tests and edits the live variants in place.
    for (int x = 1; x < map_width(); ++x) {
        for (int y = 1; y < map_height(); ++y) {
            const int west = height(x - 1, y, original_data::str_005FE0D8, 0x434) - height(x, y, original_data::str_005FE10C, 0x434);
            const int north = height(x, y - 1, original_data::str_005FE140, 0x435) - height(x, y, original_data::str_005FE174, 0x435);
            const int north_edge = height(x - 1, y - 1, original_data::str_005FE1A8, 0x436) - height(x, y - 1, original_data::str_005FE1DC, 0x436);
            const int west_edge = height(x - 1, y - 1, original_data::str_005FE210, 0x437) - height(x - 1, y, original_data::str_005FE244, 0x437);
            const int diagonal = height(x - 1, y - 1, original_data::str_005FE278, 0x438) - height(x, y, original_data::str_005FE2AC, 0x438);

            const int west_slope = std::abs(west);
            const int north_slope = std::abs(north);
            const int north_edge_slope = std::abs(north_edge);
            const int west_edge_slope = std::abs(west_edge);
            if ((std::max)({west_slope, north_slope, north_edge_slope, west_edge_slope}) < 4 &&
                variant(x, y) >= 10) {
                SetTile(x, y, 1);
            }

            if (west_slope >= 7) {
                if (west < 0) {
                    SetTile(x, y, 14);
                    if (north_slope < 7 && north_edge_slope >= 7) {
                        set_edge_flag(x, y - 1, original_data::str_005FE2E0, 0x458);
                        SetTile(x, y - 1, 14);
                    }
                } else {
                    SetTile(x - 1, y, 13);
                    if (north_slope >= 7) {
                        if (north < 0) SetTile(x, y - 1, 14);
                    } else if (north_edge_slope >= 7) {
                        SetTile(x, y, 13);
                    } else if (west_edge_slope >= 7) {
                        SetTile(x - 1, y, 12);
                    }
                }
            } else if (west_slope >= 4) {
                SetTile(x, y, west < 0 ? 11 : 10);
            }

            if (north_slope >= 7) {
                if (north < 0) {
                    SetTile(x, y, 14);
                    if (north_edge_slope < 7 && west_edge_slope >= 7) {
                        set_edge_flag(x - 1, y, original_data::str_005FE314, 0x489);
                        SetTile(x - 1, y, 14);
                    }
                } else {
                    SetTile(x, y, 13);
                    if (north_edge_slope < 7 && west_edge_slope >= 7) SetTile(x, y - 1, 13);
                }
            } else if (north_slope >= 4) {
                SetTile(x, y, north < 0 ? 11 : 10);
            }

            if (north_edge_slope >= 7) {
                if (north_edge < 0) {
                    if (west_edge_slope >= 7) SetTile(x, y, 14);
                } else if (north_slope >= 7) {
                    SetTile(x - 1, y, 15);
                }
            }

            if (cliff(x - 1, y - 1) && cliff(x, y - 1) && cliff(x - 1, y) && !cliff(x, y)) {
                SetTile(x, y, 2);
            }
            if (cliff(x - 1, y - 1) && cliff(x, y - 1) && cliff(x, y) && x > 1 && !cliff(x - 1, y)) {
                SetTile(x - 1, y, 2);
            }
            if (cliff(x - 1, y - 1) && cliff(x, y) && cliff(x - 1, y) && y > 1 && !cliff(x, y - 1)) {
                SetTile(x, y - 1, 2);
            }
            if (cliff(x, y) && cliff(x, y - 1) && cliff(x - 1, y) && x > 1 && y > 1 && !cliff(x - 1, y - 1)) {
                SetTile(x - 1, y - 1, 2);
            }
            // The original measures the diagonal but never uses it to pick a tile.
            (void)diagonal;
        }
    }
    redraw_maps(false);
}

void GenerateTerrain(ME_EDITOR_PREFIX*, void*, int grain, std::uint32_t seed, int water) {
    ::timeGetTime();
    auto* samples = static_cast<std::uint8_t*>(mm_instant::AllocateObject(map_width() * map_height()));
    PLASMA_gen(samples, static_cast<std::int16_t>(map_width()), static_cast<std::int16_t>(map_height()),
               plasma_roughness(grain), seed);
    const auto random = &std::rand;
    auto* sample = samples;
    for (int y = 0; y < map_height(); ++y) {
        for (int x = 0; x < map_width(); ++x, ++sample) {
            const int level = plasma_sample(*sample) - water;
            std::uint32_t tile = 0;
            if (level <= 0) {
                auto& altitude = Line_GetElement(x, y, original_data::str_005FE348, 0x4F8)->height_word;
                altitude = (altitude & 0xFFE2U) | 2U;
                auto& shade = Line_GetElement(x, y, original_data::str_005FE37C, 0x4F9)->height_word;
                shade = (shade & 0x8BFFU) | 0x0800U;
            } else {
                const auto height = static_cast<unsigned>(level) + 2U;
                auto& altitude = Line_GetElement(x, y, original_data::str_005FE3B0, 0x501)->height_word;
                altitude = static_cast<std::uint16_t>((altitude & 0xFFE0U) | (height & 0x1FU));
                auto& shade = Line_GetElement(x, y, original_data::str_005FE3E4, 0x502)->height_word;
                shade = static_cast<std::uint16_t>((shade & 0x83FFU) | ((height << 10) & 0x7C00U));
                tile = 0x1111U;
            }
            tile |= (static_cast<unsigned>(random() % 8) & 7U) << 18;
            tile |= (static_cast<unsigned>(random() % 4) & 3U) << 16;
            Map_SetTileId(x, y, tile);
        }
    }
    Terrain_AltitudeChanged(0, 0, map_width(), map_height(), nullptr, nullptr, nullptr, nullptr);
    mm_instant::DeleteObject(samples);
    redraw_maps(true);
}

void EditGrain(Object* edit, int event, Mouse*) {
    edit_level(edit, event, original_data::str_005FE418, true);
}

void EditWater(Object* edit, int event, Mouse*) {
    edit_level(edit, event, original_data::str_005FE41C, false);
}

void RandomisePlasma(Plasma* state, void*) {
    state->seed = Random_NonSync(0xFFFFFFFFU);
    format_edit(nullptr, state->seed, original_data::str_005FE420, state);
}

void UpdateSeed(Plasma* state, void*) {
    state->seed = static_cast<std::uint32_t>(parse_edit(state->seed_edit));
    format_edit(nullptr, state->seed, original_data::str_005FE424, state);
}

void OpenPreview(Plasma* state, void*) {
    state->samples = static_cast<std::uint8_t*>(mm_instant::AllocateObject(map_width() * map_height()));
    Graph_BmpCreate(&state->preview, map_width(), map_height(), nullptr);
    const auto rect = reinterpret_cast<mm_instant::Layer*>(state->preview_control)->rect.coordinates;
    const int available_width = rect.width - 12;
    const int available_height = rect.height - 12;
    state->width = (std::min)(map_width(), available_width);
    state->height = (std::min)(map_height(), available_height);
    state->x = rect.x + 6 + (available_width - state->width) / 2;
    state->y = rect.y + 6 + (available_height - state->height) / 2;
    state->colors[0] = rgb555_palette_indices[0x14];
    for (int level = 1; level <= 10; ++level) {
        state->colors[level] = rgb555_palette_indices[0x1084 + (level - 1) * 0x842U];
    }
    state->source_x = 0;
    state->source_y = 0;
}

void ClosePreview(Plasma* state, void*) {
    mm_instant::DeleteObject(state->samples);
    Graph_BmpDispose(&state->preview);
}

void UpdatePreview(Plasma* state, void*) {
    PLASMA_gen(state->samples, static_cast<std::int16_t>(map_width()), static_cast<std::int16_t>(map_height()),
               plasma_roughness(state->grain), state->seed);
    UpdatePreviewWater(state, nullptr);
}

void UpdatePreviewWater(Plasma* state, void*) {
    auto* pixel = state->preview.pixels;
    const auto* sample = state->samples;
    for (int row = 0; row < map_height(); ++row) {
        for (int column = 0; column < map_width(); ++column) {
            const int level = plasma_sample(*sample++);
            const int palette_index = level > state->water ? level : 0;
            // Native level 16 indexes the byte immediately after the color
            // array, which is source_x's low byte in this layout.
            *pixel++ = palette_index == 16 ? static_cast<std::uint8_t>(state->source_x)
                : state->colors[palette_index];
        }
    }

    GRAPH_CLIP_RECT clip;
    if (state->preview_control) {
        const auto rect = reinterpret_cast<mm_instant::Layer*>(state->preview_control)->rect.coordinates;
        clip = {rect.x, rect.y, rect.width, rect.height};
    }
    Graph_BmpCopy(Backbuf_GetBackbuffer(), state->preview_control ? &clip : nullptr, nullptr, state->x, state->y,
                  &state->preview, state->source_x, state->source_y, state->width, state->height);
}

int RandomisePlasmaEvent(Object*, int event, Mouse*) {
    if (event == activated) RandomisePlasma(&plasma(), nullptr);
    return 0;
}

int EditSeedEvent(Object*, int event, Mouse*) {
    if (event == edit_submitted || event == edit_finished) UpdateSeed(&plasma(), nullptr);
    return 0;
}

int SlideGrain(Object*, int event, Mouse*) {
    if (event == value_changed) UpdatePreview(&plasma(), nullptr);
    return 0;
}

int SlideWater(Object*, int event, Mouse*) {
    if (event == value_changed) UpdatePreviewWater(&plasma(), nullptr);
    return 0;
}

void RandomTerrainDialog(ME_EDITOR_PREFIX* editor, void*) {
    using namespace mm_instant;
    auto& state = plasma();
    auto* normal_font = map_editor.fonts[0];
    auto* focus_font = map_editor.fonts[1];
    const auto font_height = [](InterfaceFont* font) {
        if (::dk::g_latin_fonts) return ::dk::font_slot_height(font->index);
        return ::dk::japanese_font_height_word();
    };
    const int label_height = font_height(normal_font);
    const int row_spacing = label_height + 4;
    String seed{}, grain{}, water{};
    FormatString(&seed, 32, original_data::str_005FE428, state.seed);
    FormatString(&grain, 32, original_data::str_005FE42C, static_cast<unsigned>(state.grain));
    FormatString(&water, 32, original_data::str_005FE430, static_cast<unsigned>(state.water));

    const auto popup_dimensions = MakeNativePoint(420, 300);
    auto* popup = ::dk::mm_instant::ConstructMenuTextPopup(
        static_cast<Layer*>(AllocateObject(popup_size)), nullptr, original_data::str_005FE44C, nullptr,
        &popup_dimensions, normal_font, original_data::str_005FE434);
    mm_instant_ui::object_add(reinterpret_cast<Object*>(map_editor.root), nullptr, reinterpret_cast<Object*>(popup));
    const auto add = [popup](void* control) {
        mm_instant_ui::object_add(reinterpret_cast<Object*>(popup), nullptr, static_cast<Object*>(control));
    };
    const auto button = [normal_font, focus_font](const char* name, const char* caption,
                                               LayerRect bounds, LayerEvent event) {
        const auto rect = MakeNativeRect(bounds);
        return ::dk::mm_instant::ConstructTextTIButton(
            static_cast<TIButton*>(AllocateObject(ti_button_size)), nullptr, name, event,
            &rect, caption, normal_font, focus_font, nullptr);
    };
    const LayerRect footer{0, 0, 64, label_height + 6};
    AddPopupButton(popup, nullptr, reinterpret_cast<Layer*>(button(original_data::str_005FE45C, original_data::str_005FE454, footer, nullptr)), 1);
    AddPopupButton(popup, nullptr, reinterpret_cast<Layer*>(button(original_data::str_005FE470, original_data::str_005FE46C, footer, nullptr)), 0);
    const auto popup_rect = popup->rect.coordinates;
    int x = popup_rect.x + 12;
    int y = popup_rect.y + 34;
    const auto preview_rect = MakeNativeRect({x, y, 256, 256});
    const auto plain_layer = &::dk::mm_instant::ConstructPlainTILayer;
    state.preview_control = reinterpret_cast<Object*>(plain_layer(static_cast<Layer*>(AllocateObject(sizeof(mm_instant::BitmapLayer))), nullptr,
        original_data::str_005FE47C, nullptr, &preview_rect, 0));
    add(state.preview_control);
    auto& preview_control = *reinterpret_cast<BitmapLayer*>(state.preview_control);
    preview_control.flags |= 4U;
    preview_control.base.flags |= 0x10000U;

    x += 264;
    add(button(original_data::str_005FE498, original_data::str_005FE48C, {x, y, 128, 18}, RandomisePlasmaEvent));
    y += 24;

    const auto label = [add, x, normal_font, label_height](const char* name, const char* caption, int top) {
        const auto rect = MakeNativeRect({x, top, 64, label_height});
        add(ConstructStaticLabel(static_cast<StaticLabel*>(AllocateObject(static_label_size)), nullptr,
                                 name, nullptr, &rect, caption, normal_font, 0));
    };
    label(original_data::str_005FE4B0, original_data::str_005FE4A8, y);
    const auto edit_rect = MakeNativeRect({x + 64, y - 1, 64, font_height(focus_font) + 2});
    const auto inset = MakeNativePoint(2, 1);
    auto* caret_palette = ::dk::interface_frame_palette;
    state.seed_edit = reinterpret_cast<Object*>(ConstructEditString(static_cast<Edit*>(AllocateObject(edit_size)),
        nullptr, original_data::str_005FE4BC, EditSeedEvent, &edit_rect, &inset, 0, &seed, 0x4002, 0, 10,
        caret_palette[9], focus_font));
    add(state.seed_edit);
    reinterpret_cast<Edit*>(state.seed_edit)->caret_flags |= 1U;

    // Each slider borrows its range and step fields until the modal is removed.
    int grain_total = 7, grain_page = 1, grain_step = 1;
    int water_total = 10, water_page = 1, water_step = 1;
    const auto slider = [add, x](const char* name, LayerEvent event, int top, int* position, int* total,
                                 int* page, int* step) {
        const auto rect = MakeNativeRect({x + 64, top + 2, 64, 12});
        auto* control = ConstructTISlider(static_cast<Layer*>(AllocateObject(slider_size)), nullptr,
            name, event, &rect, 0, position, total, page, step);
        add(control);
        control->flags |= 0x10000U;
    };
    y += row_spacing;
    label(original_data::str_005FE4D4, original_data::str_005FE4CC, y);
    slider(original_data::str_005FE4E0, SlideGrain, y, &state.grain, &grain_total, &grain_page, &grain_step);
    y += row_spacing;
    label(original_data::str_005FE4FC, original_data::str_005FE4EC, y);
    slider(original_data::str_005FE508, SlideWater, y, &state.water, &water_total, &water_page, &water_step);

    auto& flags = g_editor_mode_flags;
    flags &= ~4U;
    OpenPreview(&state, nullptr);
    me_menu_file::BlueScreen(editor, nullptr);
    invoke(editor->desktop, 0x48, popup);
    UpdatePreview(&state, nullptr);
    const int result = invoke<int>(editor->desktop, 0x3C, popup, 0);
    const auto seed_value = static_cast<unsigned>(parse_edit(state.seed_edit));
    const int grain_value = state.grain;
    const int water_value = state.water;
    flags |= 4U;
    invoke(editor->desktop, 0x44, popup, 0);
    invoke(editor->desktop, 0x78, 0);
    ClosePreview(&state, nullptr);
    if (result == 0x17) {
        state.seed = seed_value;
        state.grain = grain_value;
        state.water = water_value;
        GenerateTerrain(editor, nullptr, grain_value, seed_value, water_value);
    }
    DestroyString(&water);
    DestroyString(&grain);
    DestroyString(&seed);
}

void RandomTerrainEvent(ME_EDITOR_PREFIX* editor, void*, Object*, int event, Mouse*) {
    if (event == activated && terrain_loaded(editor)) RandomTerrainDialog(editor, nullptr);
}

void UpdateTerrainList(ME_EDITOR_PREFIX* editor, void*) {
    if (!terrain_loaded(editor)) return;
    ScrollBoxClear(map_editor.textures, nullptr);
    ScrollBoxClear(map_editor.masks, nullptr);

    const auto texture = &::dk::me::ConstructScrollTexture;
    auto* texture_selection = &map_editor.terrain_brush.texture;
    for (int variant = 0; variant < 9; ++variant) {
        for (int index = 0; index < 16; ++index) {
            auto* storage = allocate_control<mm_instant::ScrollBitmapObject>(sizeof(me::TexturePreview));
            auto* item = storage ? texture(storage, nullptr, index, variant > 0 ? variant - 1 : 0, texture_selection) : nullptr;
            ScrollBoxAddItem(map_editor.textures, nullptr, reinterpret_cast<mm_instant::ScrollItem*>(item));
        }
    }

    const auto mask = &::dk::me::ConstructScrollMask;
    for (int index = 0; index < 4; ++index) {
        auto* storage = allocate_control<mm_instant::ScrollBitmapObject>(sizeof(me::MaskPreview));
        auto* item = storage ? mask(storage, nullptr, index, nullptr) : nullptr;
        ScrollBoxAddItem(map_editor.masks, nullptr, reinterpret_cast<mm_instant::ScrollItem*>(item));
    }
}

NativePoint* AddPoint(const NativePoint* point, void*, NativePoint* result, const NativePoint* other) {
    return ConstructPoint(result, nullptr, point->x + other->x, point->y + other->y);
}

NativePoint* ScalePoint(const NativePoint* point, void*, NativePoint* result, int scale) {
    return ConstructPoint(result, nullptr, point->x * scale, point->y * scale);
}

NativePoint* ConstructPoint(NativePoint* point, void*, int x, int y) {
    *point = mm_instant::MakeNativePoint(x, y);
    return point;
}

NativePoint* ConstructEmptyPoint(NativePoint* point, void*) {
    point->vtable = mm_instant::MakeNativePoint(0, 0).vtable;
    return point;
}

NativeRect* ConstructRect(NativeRect* rect, void*, int x, int y, int width, int height) {
    *rect = mm_instant::MakeNativeRect({x, y, width, height});
    return rect;
}

NativeRect* ConstructRectFromPoints(NativeRect* rect, void*, const NativePoint* origin, const NativePoint* size) {
    return ConstructRect(rect, nullptr, origin->x, origin->y, size->x, size->y);
}

void SetRect(NativeRect* rect, void*, const NativeRect* source) {
    rect->coordinates = source->coordinates;
}

void SetButtonBitmaps(Object* button, void*, const Bitmap* normal, const Bitmap* focus,
                                const Bitmap* active, const Bitmap* active_focus) {
    const Bitmap* states[] = {normal, focus, active, active_focus};
    for (int index = 0; index < 4; ++index) {
        Bitmap returned;
        auto& target = reinterpret_cast<mm_instant::TIButton*>(button)->bitmaps[index];
        mm_instant::AssignBitmap(&target, nullptr, &returned, states[index]);
        mm_instant::DestroyBitmap(&returned, nullptr);
    }
}

void DestroyListNode(void* node, void*) {
    static const std::uintptr_t table[]{reinterpret_cast<std::uintptr_t>(&DeleteListNode)};
    *static_cast<const std::uintptr_t**>(node) = table;
}

void* DeleteListNode(void* node, void*, unsigned flags) {
    DestroyListNode(node, nullptr);
    if (flags & 1U) mm_instant::DeleteObject(node);
    return node;
}

const char* ObjectStat(Object*, void*) {
    return original_data::str_005FE548;
}

void DestroyTreeNode(void* node, void*) {
    static const std::uintptr_t table[]{reinterpret_cast<std::uintptr_t>(&DeleteTreeNode)};
    *static_cast<const std::uintptr_t**>(node) = table;
}

void* DeleteTreeNode(void* node, void*, unsigned flags) {
    DestroyTreeNode(node, nullptr);
    if (flags & 1U) mm_instant::DeleteObject(node);
    return node;
}

ME_MENU_BAR* ConstructPositionMenuBar(ME_MENU_BAR* bar, void*, const char* name,
                                                 mm_instant::LayerEvent event, int* position) {
    me::ConstructMenuBar(bar, nullptr, name, event);
    bar->object.rect.coordinates = {};
    bar->position = position;
    return bar;
}

void* DeleteTerrainName(void* node, void*, unsigned flags) {
    mm_instant::DestroyString(&static_cast<TerrainNameNode*>(node)->name);
    return DeleteListNode(node, nullptr, flags);
}

} // namespace dk::me_terrain
