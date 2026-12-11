#include "editor/me_edit.h"

#include "core/dk_globals.h"
#include "core/dk_structs.h"
#include "editor/me_controls.h"
#include "editor/me_menu_file.h"
#include "editor/me_player.h"
#include "editor/me_terrain.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_slider.h"
#include "sim/team.h"

#include <algorithm>
#include <array>

namespace dk::me_edit {
namespace {
using namespace mm_instant;

constexpr unsigned toggle_item_selection = 4U;
constexpr int clicked = 0x12;
constexpr int selection_changed = 0xC;

Object* object(void* control) { return static_cast<Object*>(control); }

void add(void* parent, void* child) {
    mm_instant_ui::object_add(object(parent), nullptr, object(child));
}

int interface_font_height(const InterfaceFont* font) {
    return ::dk::g_latin_fonts ?
        ::dk::font_slot_height(font->index) : ::dk::japanese_font_height_word();
}

template<Action action>
void apply_action(ME_BRUSH* brush) {
    if constexpr (action == Action::AllBuildings || action == Action::TeamBuildings ||
                  action == Action::AllUnits || action == Action::TeamUnits) {
        constexpr unsigned slot = action == Action::AllBuildings || action == Action::TeamBuildings ? 0xA8 : 0xAC;
        constexpr bool team_only = action == Action::TeamBuildings || action == Action::TeamUnits;
        const int team = team_only ? g_editor_selected_team : -1;
        using Select = void (*)(ME_BRUSH*, void*, int);
        reinterpret_cast<Select>(brush->table[slot / 4])(brush, nullptr, team);
    } else {
        constexpr unsigned slot = action == Action::Delete ? 0x70
                                : action == Action::IncrementTeam ? 0xA0
                                : action == Action::Copy ? 0xA4
                                : action == Action::AllOverlays ? 0xB0 : 0xC8;
        using Command = void (*)(ME_BRUSH*, void*);
        reinterpret_cast<Command>(brush->table[slot / 4])(brush, nullptr);
    }
}

struct BitmapSpec {
    const char* filename;
    LayerRect source;
};

void make_bitmap(Bitmap& bitmap, const BitmapSpec& spec) {
    String name;
    ConstructString(&name, nullptr, spec.filename);
    const auto rect = MakeNativeRect(spec.source);
    ConstructBitmap(&bitmap, nullptr, &name, &rect, 0);
    DestroyString(&name);
}

struct ButtonArt {
    const char* filename;
    int x;
    int width, height;
    std::array<int, 3> y;
};

struct ButtonBitmaps {
    std::array<Bitmap, 4> states;

    explicit ButtonBitmaps(const ButtonArt& art) {
        for (std::size_t i = 0; i < states.size(); ++i) {
            make_bitmap(states[i], {art.filename,
                {art.x, art.y[i < 3 ? i : 2], art.width, art.height}});
        }
    }

    ~ButtonBitmaps() {
        for (auto it = states.rbegin(); it != states.rend(); ++it) DestroyBitmap(&*it, nullptr);
    }
};

Layer* plain_layer(void* parent, const char* name, LayerRect bounds) {
    const auto rect = MakeNativeRect(bounds);
    auto* layer = ConstructPlainTILayer(static_cast<Layer*>(AllocateObject(sizeof(mm_instant::BitmapLayer))), nullptr, name, nullptr, &rect, 0);
    add(parent, layer);
    return layer;
}

Layer* bitmap_layer(void* parent, const char* name, LayerRect bounds, const BitmapSpec& spec) {
    Bitmap bitmap;
    make_bitmap(bitmap, spec);
    const auto rect = MakeNativeRect(bounds);
    auto* layer = ConstructTILayer(static_cast<Layer*>(AllocateObject(sizeof(mm_instant::BitmapLayer))), nullptr, name, nullptr, &rect, &bitmap);
    DestroyBitmap(&bitmap, nullptr);
    add(parent, layer);
    return layer;
}

Layer* entity_layer(ME_EDITOR_PREFIX*, const char* name) {
    auto* layer = plain_layer(map_editor.root, name, {448, 32, 192, 300});
    layer->flags &= ~0x2000U;
    return layer;
}

Layer* add_scroll_slider(Layer* list) {
    auto* slider = ConstructEmptyIOSlider(static_cast<Layer*>(AllocateObject(slider_size)), nullptr);
    // The editor constructs an empty IOSlider and installs the TISlider vtables.
    static const auto table = [slider] {
        std::array<std::uintptr_t, 18> entries;
        std::copy_n(slider->vtable - 2, entries.size(), entries.begin());
        entries[2] = reinterpret_cast<std::uintptr_t>(&DeleteTISlider);
        entries[10] = reinterpret_cast<std::uintptr_t>(&DrawTISlider);
        return entries;
    }();
    slider->vtable = table.data() + 2;
    slider->rect.vtable = table.data();
    ScrollBoxAddVerticalSlider(list, nullptr, slider);
    return slider;
}

void add_entity_scroll(ME_EDITOR_PREFIX* editor, Layer* panel, EntityList kind, const char* name,
                       LayerEvent event, int height) {
    const auto rect = MakeNativeRect({448, 32, 181, height});
    const ButtonPoint cell{MakeNativePoint(0, 0).vtable, 60, 50};
    auto* list = ConstructIOScrollBox(static_cast<Layer*>(AllocateObject(io_scrollbox_size)), nullptr,
                                     name, event, &rect, &cell, 3, nullptr, nullptr);
    map_editor.entity_lists[kind] = list;
    add(panel, list);
    // The native list retains two sliders; only the second is given arrows.
    add_scroll_slider(list);
    ScrollBoxSetDefault(list, nullptr, map_editor.default_entity_row);
    if (kind == OverlayList) reinterpret_cast<ScrollBox*>(list)->state |= toggle_item_selection;
    me_menu_file::AddArrows(editor, nullptr, add_scroll_slider(list));
}

struct EditButton {
    const char* name;
    const char* title;
    LayerEvent event;
    int x, y, width, bitmap_width;
    const char* bitmap;
};

TIButton* add_edit_button(ME_EDITOR_PREFIX*, void* parent, const EditButton& spec, int height) {
    const auto rect = MakeNativeRect({spec.x, spec.y, spec.width, height});
    const ButtonBitmaps art({spec.bitmap, 0, spec.bitmap_width, 19, {0, 19, 38}});
    auto* button = ConstructTIButton(static_cast<TIButton*>(AllocateObject(ti_button_size)), nullptr,
        spec.name, spec.event, &rect, &art.states[0], &art.states[1], &art.states[2], &art.states[3],
        spec.title, map_editor.fonts[0], map_editor.fonts[1], nullptr);
    add(parent, button);
    return button;
}

void initialize_default_row(ME_EDITOR_PREFIX*) {
    const ButtonBitmaps art({original_data::str_00600C94, 0, 60, 50, {0, 50, 100}});
    const auto size = MakeNativePoint(60, 50);
    auto* row = ConstructScrollBitmapObject(static_cast<ScrollBitmapObject*>(AllocateObject(scroll_bitmap_object_size)),
        nullptr, &art.states[0], &art.states[1], &art.states[2], &art.states[3], &size);
    auto* item = reinterpret_cast<ScrollItem*>(row);
    map_editor.default_entity_row = item;
    reinterpret_cast<ScrollItemInit>(item->vtable[1])(item, nullptr);
}

void add_heading(ME_EDITOR_PREFIX*, Layer* panel, const char* name, const char* title,
                 LayerRect bounds) {
    const auto rect = MakeNativeRect(bounds);
    auto* label = ConstructStaticLabel(static_cast<StaticLabel*>(AllocateObject(static_label_size)), nullptr,
                                       name, nullptr, &rect, title, map_editor.fonts[2], 1);
    add(panel, label);
}

TIButton* add_brush_shape(ME_MENU_BAR* bar, const char* name, int y, int source_x) {
    const auto rect = MakeNativeRect({457, y, 40, 31});
    const ButtonBitmaps art({original_data::str_00601060, source_x, 40, 31, {96, 127, 158}});
    auto* button = ConstructTIButton(static_cast<TIButton*>(AllocateObject(ti_button_size)), nullptr,
        name, nullptr, &rect, &art.states[0], &art.states[1], &art.states[2], &art.states[3],
        nullptr, nullptr, nullptr, nullptr);
    add(bar, button);
    button->mode |= 1U;
    return button;
}

DynamicLabel* add_readout(ME_EDITOR_PREFIX*, Layer* panel, const char* name, LayerRect bounds,
                          const BitmapSpec& spec, DynamicLabelText callback) {
    Bitmap bitmap;
    make_bitmap(bitmap, spec);
    const auto rect = MakeNativeRect(bounds);
    auto* label = ConstructBitmapDynamicLabel(static_cast<DynamicLabel*>(AllocateObject(dynamic_label_size)),
        nullptr, name, nullptr, &rect, &bitmap, callback, map_editor.fonts[0], 2);
    DestroyBitmap(&bitmap, nullptr);
    add(panel, label);
    return label;
}

TIButton* add_increment(Layer* panel, const char* name, LayerEvent event, LayerRect bounds,
                        const ButtonArt& spec, int* value, int step, int limit, DynamicLabel* readout) {
    const auto rect = MakeNativeRect(bounds);
    const ButtonBitmaps art(spec);
    auto* button = ConstructTIButtonInc(static_cast<TIButton*>(AllocateObject(sizeof(TI_VALUE_BUTTON))), nullptr, name, event,
        &rect, &art.states[0], &art.states[1], &art.states[2], &art.states[3], value, step, limit);
    add(panel, button);
    button->listener = readout;
    return button;
}

void add_overlay_tools(ME_EDITOR_PREFIX* editor, Layer* panel) {
    auto* shapes = bitmap_layer(panel, original_data::str_00600FC4, {448, 332, 58, 136},
                                {original_data::str_00600FB8, {0, 0, 58, 135}});
    plain_layer(panel, original_data::str_00600FC8, {448, 274, 68, 58});
    bitmap_layer(panel, original_data::str_00600FD8, {516, 274, 68, 58}, {original_data::str_00600FCC, {836, 242, 68, 58}});
    bitmap_layer(panel, original_data::str_00600FE8, {584, 274, 56, 58}, {original_data::str_00600FDC, {904, 242, 56, 58}});
    add_heading(editor, shapes, original_data::str_00600FF4, original_data::str_00600FEC, {450, 334, 54, 10});
    add_heading(editor, panel, original_data::str_0060100C, original_data::str_00601000, {518, 275, 64, 10});
    add_heading(editor, panel, original_data::str_00601024, original_data::str_0060101C, {586, 275, 52, 10});

    auto* bar = me_terrain::ConstructPositionMenuBar(static_cast<ME_MENU_BAR*>(AllocateObject(sizeof(ME_MENU_BAR))),
        nullptr, original_data::str_0060102C, nullptr, &map_editor.object_brush.shape);
    map_editor.object_brush_menu = bar;
    add(shapes, bar);
    me::SetMenuBarToggle(bar, nullptr, 0);
    auto* square = add_brush_shape(bar, original_data::str_0060106C, 346, 40);
    me::SetMenuBarActive(bar, nullptr, object(square));
    add_brush_shape(bar, original_data::str_006010AC, 386, 80);
    add_brush_shape(bar, original_data::str_006010EC, 426, 0);

    const int readout_height = interface_font_height(map_editor.fonts[0]);
    auto* zoom_label = add_readout(editor, panel, original_data::str_00601108, {620, 312, 16, readout_height},
        {original_data::str_006010FC, {884, 280, 17, 15}}, me_terrain::ZoomText);
    auto* zoom = &editor_big_map.zoom;
    map_editor.object_zoom_in = add_increment(panel, original_data::str_00601140, me_terrain::ZoomUpdate, {588, 289, 32, 18},
        {original_data::str_00601134, 522, 32, 18, {98, 135, 172}}, zoom, 1, 4, zoom_label);
    add_increment(panel, original_data::str_00601178, me_terrain::ZoomUpdate, {588, 305, 32, 21},
        {original_data::str_0060116C, 522, 32, 21, {114, 151, 188}}, zoom, -1, 1, zoom_label);

    ::dk::g_desktop_default_flags |= 0x12U;
    auto* size_label = add_readout(editor, panel, original_data::str_0060118C, {564, 312, 16, readout_height},
        {original_data::str_00601180, {940, 280, 17, 15}}, ObjectBrushSizeText);
    auto* size = &map_editor.object_brush.size;
    add_increment(panel, original_data::str_006011CC, nullptr, {520, 291, 40, 18},
        {original_data::str_006011C0, 558, 40, 18, {98, 133, 168}}, size, 1, 10, size_label);
    add_increment(panel, original_data::str_00601208, nullptr, {520, 309, 40, 17},
        {original_data::str_006011FC, 558, 40, 17, {116, 151, 186}}, size, -1, 1, size_label);
}

ME_MENU_BAR* position_menu(void* parent, const char* name, LayerEvent callback, int* selection) {
    auto* menu = me_terrain::ConstructPositionMenuBar(
        static_cast<ME_MENU_BAR*>(AllocateObject(sizeof(ME_MENU_BAR))), nullptr, name, callback, selection);
    add(parent, menu);
    me::SetMenuBarToggle(menu, nullptr, 0);
    return menu;
}

void add_player_options(ME_EDITOR_PREFIX* editor, Layer* panel) {
    auto* side_menu = position_menu(panel, original_data::str_005FF7E0, Me_TeamSideUpdate, &map_editor.selected_side);
    map_editor.side_menu = side_menu;
    add_heading(editor, panel, original_data::str_005FF7F8, original_data::str_005FF7EC, {448, 34, 192, 10});
    constexpr EditButton sides[]{
        {original_data::str_005FF838, original_data::str_005FF800, nullptr, 448, 50, 96, 97, original_data::str_005FF82C},
        {original_data::str_005FF87C, original_data::str_005FF844, nullptr, 448, 68, 96, 97, original_data::str_005FF870},
        {original_data::str_005FF8C0, original_data::str_005FF888, nullptr, 448, 86, 96, 97, original_data::str_005FF8B4},
        {original_data::str_005FF904, original_data::str_005FF8CC, nullptr, 448, 104, 96, 97, original_data::str_005FF8F8},
        {original_data::str_005FF948, original_data::str_005FF910, nullptr, 544, 50, 96, 97, original_data::str_005FF93C},
        {original_data::str_005FF98C, original_data::str_005FF954, nullptr, 544, 68, 96, 97, original_data::str_005FF980},
    };
    for (const auto& side : sides) add_edit_button(editor, side_menu, side, 18)->mode |= 1U;
    add_heading(editor, panel, original_data::str_005FF9A8, original_data::str_005FF998, {448, 142, 192, 10});
    add_edit_button(editor, panel,
        {original_data::str_005FF9F0, original_data::str_005FF9B4, Me_SetStartPosition, 496, 158, 96, 97, original_data::str_005FF9E4}, 18);

    const ButtonBitmaps art({original_data::str_005FFA20, 0, 97, 19, {0, 19, 38}});
    const auto closed = MakeNativeRect({496, 176, 96, 18});
    const auto open = MakeNativeRect({496, 196, 96, 18});
    const ButtonPoint cell{MakeNativePoint(0, 0).vtable, 200, 16};
    auto* group = ConstructTIScrollDropDown(static_cast<Layer*>(AllocateObject(ti_scroll_dropdown_size)),
        nullptr, original_data::str_005FFA2C, Me_GroupUpdate, &art.states[0], &art.states[1], &art.states[2], &art.states[3],
        &closed, &open, &cell, 1);
    map_editor.group_menu = group;
    add(panel, group);
    for (int index = 0; index != 8; ++index) {
        String title{};
        FormatChatPlayString(original_data::str_005FFA40, &title, original_data::str_005FFA38, 'A' + index);
        auto* row = ConstructScrollDropText(static_cast<ScrollDropText*>(AllocateObject(scroll_drop_text_size)),
            nullptr, map_editor.fonts[0], map_editor.fonts[1], map_editor.fonts[1], &title,
            &map_editor.selected_group, index, 1);
        DropDownAddItem(group, nullptr, reinterpret_cast<ScrollItem*>(row));
        DestroyString(&title);
    }
}

void add_start_credits(ME_EDITOR_PREFIX*, Layer* panel) {
    auto* body_font = map_editor.fonts[1];
    const int height = interface_font_height(body_font);
    const auto title_rect = MakeNativeRect({458, 203, 72, height});
    auto* label = ConstructStaticLabel(static_cast<StaticLabel*>(AllocateObject(static_label_size)), nullptr,
        original_data::str_005FFA64, nullptr, &title_rect, original_data::str_005FFA50, map_editor.fonts[2], 0);
    add(panel, label);

    const auto edit_rect = MakeNativeRect({561, 198, 60, height + 2});
    const auto inset = MakeNativePoint(2, 1);
    const int caret = ::dk::interface_frame_palette[9];
    auto* edit = ConstructEditString(static_cast<Edit*>(AllocateObject(edit_size)), nullptr,
        original_data::str_005FFA70, Me_StartCreditsUpdate, &edit_rect, &inset, 0,
        map_editor.credits_text, 0x4002, 0, 8, caret, body_font);
    add(panel, edit);
    edit->caret_flags |= 1U;
}

void add_player_relations(ME_EDITOR_PREFIX* editor, Layer* panel) {
    auto* relations = ConstructILayer(static_cast<Layer*>(AllocateObject(sizeof(Layer))), nullptr, original_data::str_005FFA7C, nullptr);
    map_editor.relations_panel = relations;
    add(panel, relations);
    auto& defaults = ::dk::g_desktop_default_flags;
    defaults &= ~0x100U;
    add_heading(editor, relations, original_data::str_005FFA94, original_data::str_005FFA80, {448, 232, 192, 10});

    constexpr const char* relation_names[]{original_data::str_005FFAF8, original_data::str_005FFB30, original_data::str_005FFB68};
    for (int index = 0; index != 8; ++index) {
        const int x = (index / 4) * 88;
        const int y = (index % 4) * 18;
        String label_name{}, label_title{};
        FormatString(&label_name, 32, original_data::str_005FFAA4, index);
        FormatString(&label_title, 32, original_data::str_005FFAB0, index + 1);
        const auto label_rect = MakeNativeRect({458 + x, 251 + y, 12, 18});
        auto* label = ConstructStaticLabel(static_cast<StaticLabel*>(AllocateObject(static_label_size)), nullptr,
            label_name.data, nullptr, &label_rect, label_title.data, map_editor.fonts[0], 0);
        add(relations, label);
        DestroyString(&label_title);
        DestroyString(&label_name);

        auto& control = map_editor.relations[index];
        auto& selection = control.selection;
        switch (Team_GetRelation(g_editor_selected_team, index)) {
        case 1: selection = 0; break;
        case 2: selection = 1; break;
        case 4: selection = 2; break;
        }
        const int initial_selection = selection;
        auto* menu = position_menu(relations, original_data::str_005FFAB4, Me_TeamRelationUpdate, &selection);
        control.menu = menu;
        for (int relation = 0; relation != 3; ++relation) {
            const auto rect = MakeNativeRect({470 + x + relation * 24, 247 + y, 24, 18});
            const ButtonBitmaps art({original_data::str_005FFAEC, relation * 24, 25, 19, {0, 19, 38}});
            auto* button = ConstructTIButton(static_cast<TIButton*>(AllocateObject(ti_button_size)), nullptr,
                relation_names[relation], nullptr, &rect, &art.states[0], &art.states[1],
                &art.states[2], &art.states[3], nullptr, nullptr, nullptr, nullptr);
            add(menu, button);
            button->mode |= 1U;
            if (initial_selection == relation) me::SetMenuBarActive(menu, nullptr, object(button));
        }
    }
    defaults |= 0x100U;
}
}

template<Action action>
int EditEvent(Object*, int event, Mouse*) {
    if (event == clicked) apply_action<action>(active_editor_brush);
    return 0;
}

template<Action action>
int EditMember(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*) {
    if (event == clicked) apply_action<action>(active_editor_brush);
    return 0;
}

template<EntityList kind>
int SelectEntity(Object*, int event, Mouse*) {
    if (event != selection_changed) return 0;
    const auto& list = *reinterpret_cast<const ScrollBox*>(map_editor.entity_lists[kind]);
    auto* item = list.selected < 0 ? nullptr : list.items.first;
    for (int index = list.selected; item && index > 0; --index) item = item->next;
    if (item) {
        auto* brush = &map_editor.object_brush.base;
        using SetMode = void (*)(ME_BRUSH*, void*, int);
        reinterpret_cast<SetMode>(brush->table[0])(brush, nullptr, 1);
    }
    return 0;
}

void ObjectBrushSizeText(String* label) {
    FormatString(label, 16, original_data::str_00600C40, map_editor.object_brush.size);
}

void InitUnitLayer(ME_EDITOR_PREFIX* editor, void*) {
    auto* panel = entity_layer(editor, original_data::str_00600C44);
    auto* commands = bitmap_layer(panel, original_data::str_00600C60, {448, 396, 58, 72},
                                  {original_data::str_00600C54, {385, 279, 58, 72}});
    initialize_default_row(editor);
    add_entity_scroll(editor, panel, UnitList, original_data::str_00600CA0, SelectEntity<UnitList>, 300);
    constexpr EditButton buttons[]{
        {original_data::str_00600CE4, original_data::str_00600CB0, EditEvent<Action::Delete>,        448, 395, 26, 27, original_data::str_00600CD8},
        {original_data::str_00600D24, original_data::str_00600CEC, EditEvent<Action::Copy>,          474, 395, 32, 32, original_data::str_00600D18},
        {original_data::str_00600D64, original_data::str_00600D2C, EditEvent<Action::AllUnits>,      448, 413, 57, 58, original_data::str_00600D58},
        {original_data::str_00600DAC, original_data::str_00600D74, EditEvent<Action::TeamUnits>,     448, 431, 57, 58, original_data::str_00600DA0},
        {original_data::str_00600DF4, original_data::str_00600DBC, EditEvent<Action::IncrementTeam>, 448, 449, 57, 58, original_data::str_00600DE8},
    };
    for (const auto& button : buttons) add_edit_button(editor, commands, button, 18);
}

void InitBuildingLayer(ME_EDITOR_PREFIX* editor, void*) {
    auto* panel = entity_layer(editor, original_data::str_00600DFC);
    auto* commands = bitmap_layer(panel, original_data::str_00600E1C, {448, 396, 58, 72},
                                  {original_data::str_00600E10, {385, 279, 58, 72}});
    add_entity_scroll(editor, panel, BuildingList, original_data::str_00600E30, SelectEntity<BuildingList>, 300);
    constexpr EditButton buttons[]{
        {original_data::str_00600E78, original_data::str_00600E44, EditEvent<Action::Delete>,        448, 395, 26, 27, original_data::str_00600E6C},
        {original_data::str_00600EB8, original_data::str_00600E80, EditEvent<Action::Copy>,          474, 395, 32, 32, original_data::str_00600EAC},
        {original_data::str_00600EF8, original_data::str_00600EC0, EditEvent<Action::AllBuildings>,  448, 413, 57, 58, original_data::str_00600EEC},
        {original_data::str_00600F44, original_data::str_00600F0C, EditEvent<Action::TeamBuildings>, 448, 431, 57, 58, original_data::str_00600F38},
        {original_data::str_00600F90, original_data::str_00600F58, EditEvent<Action::IncrementTeam>, 448, 449, 57, 58, original_data::str_00600F84},
    };
    for (const auto& button : buttons) add_edit_button(editor, commands, button, 18);
}

void InitOverlayLayer(ME_EDITOR_PREFIX* editor, void*) {
    auto* panel = entity_layer(editor, original_data::str_00600F98);
    add_entity_scroll(editor, panel, OverlayList, original_data::str_00600FA8, SelectEntity<OverlayList>, 242);
    add_overlay_tools(editor, panel);
    constexpr EditButton buttons[]{
        {original_data::str_00601248, original_data::str_00601214, EditEvent<Action::Delete>,           448, 274, 31, 32, original_data::str_0060123C},
        {original_data::str_00601288, original_data::str_00601250, EditEvent<Action::Copy>,             479, 274, 35, 36, original_data::str_0060127C},
        {original_data::str_006012C8, original_data::str_00601290, EditEvent<Action::AllOverlays>,      448, 293, 67, 68, original_data::str_006012BC},
        {original_data::str_00601310, original_data::str_006012D8, EditEvent<Action::RemoveDuplicates>, 448, 312, 67, 68, original_data::str_00601304},
    };
    for (const auto& button : buttons) add_edit_button(editor, panel, button, 19);
}

void InitPlayerLayer(ME_EDITOR_PREFIX* editor, void*) {
    auto* panel = bitmap_layer(map_editor.root, original_data::str_005FF7BC, {448, 32, 192, 300},
                               {original_data::str_005FF7B0, {960, 0, 192, 300}});
    panel->flags &= ~0x2000U;
    bitmap_layer(panel, original_data::str_005FF7D4, {448, 396, 58, 72}, {original_data::str_005FF7C8, {385, 279, 58, 72}});
    add_player_options(editor, panel);
    add_start_credits(editor, panel);
    add_player_relations(editor, panel);
}

template int EditMember<Action::Delete>(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
template int EditMember<Action::IncrementTeam>(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
template int EditMember<Action::AllBuildings>(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
template int EditMember<Action::TeamBuildings>(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
template int EditMember<Action::AllUnits>(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
template int EditMember<Action::TeamUnits>(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
template int EditMember<Action::AllOverlays>(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
}
