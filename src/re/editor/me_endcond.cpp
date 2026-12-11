#include "editor/me_endcond.h"
#include "editor/me_edit.h"

#include "ai/ai.h"
#include "core/debug.h"
#include "core/dk_globals.h"
#include "sim/endcond.h"
#include "render/font.h"
#include "editor/me_brush_region.h"
#include "editor/me_menu_file.h"
#include "editor/me_path.h"
#include "editor/me_toggle_button.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_slider.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace dk::me_endcond {
namespace {

using namespace me_panel;

struct LocalString {
    String value{};
    ~LocalString() { DestroyString(&value); }
};


int font_height(const InterfaceFont* font) {
    if (!::dk::g_latin_fonts)
        return ::dk::japanese_font_height_word();
    return ::dk::font_slot_height(font->index);
}

int select_file(ME_EDITOR_PREFIX* editor, const char* name, const char* heading,
                const char* format, String* selected) {
    LocalString wildcards;
    FormatString(&wildcards.value, 256, format, ::dk::scenario_paths.directory, tactics_save_state.ai_directory);
    return me_menu_file::PopupFileBox(editor, nullptr, name, heading, selected, wildcards.value.data);
}

void wrap_roman_row(const std::uint8_t*& source, std::uint8_t (&row)[256], int width, int index) {
    const auto* widths = ::dk::font_width_bytes(index);
    const auto* begin = source;
    const std::uint8_t* last_space = nullptr;
    int used = 0;
    while (*source && source - begin < 255 && used + widths[*source] <= width) {
        if (*source == ' ') last_space = source;
        used += widths[*source++];
    }
    auto* end = source;
    if (last_space && used + widths[*source] > width) {
        end = last_space;
        source = last_space + 1;
    } else if (source == begin) {
        end = ++source;
    }
    const auto count = static_cast<std::size_t>(end - begin);
    std::memcpy(row, begin, count);
    row[count] = 0;
}

void update_description(DescriptionControls& state, int team, int kind, const char* name, InterfaceFont* font) {
    const auto* title = name ? name : "";
    auto* edit_buffer = state.name->text;
    const auto size = std::strlen(title);
    const auto count = size > 13U ? 13U : size;
    std::memcpy(edit_buffer, title, count);
    edit_buffer[count] = '\0';
    if (auto* backing = state.name->backing) {
        LocalString assigned;
        AssignString(backing, nullptr, &assigned.value, title);
    }
    state.name->caret = 0;
    dispatch(state.name, 0x20, static_cast<const NativeRect*>(nullptr));

    int borrowed = 0;
    const char* loaded = Endcond_LoadDescription(team, kind, &borrowed);
    char* owned = const_cast<char*>(loaded);
    if (borrowed) {
        LocalString localized;
        FormatChatPlayString(loaded, &localized.value, "");
        owned = Debug_ReleaseStrdup(localized.value.data);
    }
    dispatch(state.description, 0x60);
    const auto* cursor = reinterpret_cast<const std::uint8_t*>(owned);
    while (cursor && *cursor) {
        std::uint8_t row[256]{};
        const auto* start = cursor;
        const auto width = state.description->rect.coordinates.width;
        if (::dk::g_latin_fonts)
            wrap_roman_row(cursor, row, width, font->index);
        else
            Font_MakeRowWidth(font->index, &cursor, row, static_cast<int>(sizeof(row)), width, nullptr);
        if (cursor == start) break;
        auto* item = static_cast<ScrollText*>(AllocateObject(scroll_text_size));
        if (item) {
            LocalString text;
            ConstructString(&text.value, nullptr, reinterpret_cast<const char*>(row));
            item = ConstructScrollText(item, nullptr, font, &text.value);
        }
        dispatch(state.description, 0x4C, reinterpret_cast<ScrollItem*>(item));
    }
    if (owned) {
        void* allocation = owned;
        Debug_ReleaseFree(&allocation);
    }
    state.description->flags |= 0x200U;
    dispatch(state.description, 0x20, static_cast<const NativeRect*>(nullptr));
}

void add_toggle(ME_EDITOR_PREFIX*, Layer* parent, const char* name,
                const char* on_title, const char* off_title, int y, int& value) {
    const BitmapResource normal("but_58.bmp", {0, 0, 58, 19}, true);
    const BitmapResource focus("but_58.bmp", {0, 19, 58, 19}, true);
    const BitmapResource active("but_58.bmp", {0, 38, 58, 19}, true);
    LocalString on, off;
    ConstructString(&on.value, nullptr, on_title);
    ConstructString(&off.value, nullptr, off_title);
    const auto bounds = MakeNativeRect({448, y, 57, 18});
    auto* normal_font = map_editor.fonts[0];
    auto* focus_font = map_editor.fonts[1];
    attach(parent, ConstructBitmapTIButtonToggle(
        static_cast<TIButton*>(AllocateObject(ToggleButtonStorageSize())), nullptr, name, nullptr, &bounds,
        &normal.value, &focus.value, &active.value, &active.value, &on.value, &off.value,
        normal_font, focus_font, focus_font, &value, 1, 0));
}

Layer* make_description_slider() {
    auto* slider = static_cast<Layer*>(AllocateObject(slider_size));
    if (!slider) return nullptr;
    ConstructEmptyIOSlider(slider, nullptr);
    const auto* base = slider->vtable - 2;
    static const auto table = [base] {
        std::array<std::uintptr_t, 18> entries{};
        std::copy_n(base, entries.size(), entries.begin());
        entries[2] = reinterpret_cast<std::uintptr_t>(DeleteTISlider);
        entries[10] = reinterpret_cast<std::uintptr_t>(DrawTISlider);
        return entries;
    }();
    slider->vtable = table.data() + 2;
    slider->rect.vtable = table.data();
    return slider;
}

void add_description(ME_EDITOR_PREFIX* editor, Layer* parent, int y, const char* heading,
                     const char* heading_name, const char* name, const char* description,
                     LayerEvent select, DescriptionControls& state) {
    const auto bounds = MakeNativeRect({448, y, 192, 150});
    auto* layer = ConstructPlainTILayer(static_cast<Layer*>(AllocateObject(sizeof(mm_instant::BitmapLayer))),
        nullptr, "", nullptr, &bounds, 0);
    attach(parent, layer);
    reinterpret_cast<BitmapLayer*>(layer)->flags &= ~1U;
    label(editor, parent, heading_name, heading, {450, y + 2, 188, 10});
    button(editor, parent, "EndCondSelect", "Select", select, {462, y + 20, 76, 18}, 77);

    auto* font = map_editor.fonts[1];
    const auto* palette = ::dk::interface_frame_palette;
    const auto edit_bounds = MakeNativeRect({550, y + 20, 76, 18});
    const auto inset = MakeNativePoint(2, 1);
    state.name = ConstructEditString(static_cast<Edit*>(AllocateObject(edit_size)), nullptr,
        name, nullptr, &edit_bounds, &inset, 0, state.text, 0x4003, 0, 13, palette[9], font);
    attach(parent, state.name);
    state.name->caret_flags |= 1U;
    dispatch(state.name, 8);

    const auto list_bounds = MakeNativeRect({468, y + 50, 140, 74});
    const ButtonPoint cell{inset.vtable, 200, font_height(font)};
    state.description = ConstructIOScrollBox(static_cast<Layer*>(AllocateObject(io_scrollbox_size)),
        nullptr, description, nullptr, &list_bounds, &cell, 1, nullptr, nullptr);
    attach(parent, state.description);
    reinterpret_cast<ScrollBox*>(state.description)->state |= 0x300U;
    auto* slider = make_description_slider();
    ScrollBoxAddVerticalSlider(state.description, nullptr, slider);
    me_menu_file::AddArrows(editor, nullptr, slider);
}

} // namespace

void UpdateFsmDescription(DescriptionControls* state, void*, int team, InterfaceFont* font) {
    update_description(*state, team, 1, AI_FSMGetName(team, 0), font);
}

void UpdateEndConditionDescription(DescriptionControls* state, void*, int team, InterfaceFont* font) {
    update_description(*state, team, 0, Endcond_GetName(team), font);
}

int EditorNewRegion(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*) {
    auto*& active = active_editor_brush;
    auto* region = &map_editor.region_brush;
    if (event == 0x12 && active != region && editor_big_map.zoom == 1) {
        me_brush_region::SetPreviousBrush(region, nullptr, active);
        active = region;
        dispatch(region, 0, 1);
        dispatch(active, 0x44);
    }
    return 0;
}

int NewRegion(Object* object, int event, Mouse* mouse) {
    return EditorNewRegion(&me_editor_prefix(), nullptr, object, event, mouse);
}

int EditorSelectEndCondition(ME_EDITOR_PREFIX* editor, void*, Object*, int event, Mouse*) {
    if (event != 0x12) return 0;
    LocalString selected;
    if (select_file(editor, "EndCondSelect", "Select End Condition", "%s\\*.END;%s\\*.END",
            &selected.value) == 0x17) {
        LocalString assigned;
        AssignStringObject(map_editor.end_condition.text, nullptr, &assigned.value,
            &selected.value);
        Endcond_SetName(g_editor_selected_team, selected.value.length ? selected.value.data : "");
        UpdateEndConditionDescription(&map_editor.end_condition, nullptr,
            g_editor_selected_team, map_editor.fonts[1]);
    }
    return 0;
}

int EditorSelectFsm(ME_EDITOR_PREFIX* editor, void*, Object*, int event, Mouse*) {
    if (event != 0x12) return 0;
    LocalString selected;
    if (select_file(editor, "FSMSelect", "Select FSM", "%s\\*.FSM;%s\\*.FSM",
            &selected.value) == 0x17) {
        const int team = g_editor_selected_team;
        const char* name = selected.value.length ? selected.value.data : nullptr;
        for (int option = 0; option < 3; ++option) AI_FSMAdd(team, option, name);
        UpdateFsmDescription(&map_editor.fsm, nullptr,
            team, map_editor.fonts[1]);
    }
    return 0;
}

int SelectEndCondition(Object* object, int event, Mouse* mouse) {
    return EditorSelectEndCondition(&me_editor_prefix(), nullptr, object, event, mouse);
}

int SelectFsm(Object* object, int event, Mouse* mouse) {
    return EditorSelectFsm(&me_editor_prefix(), nullptr, object, event, mouse);
}

void InitLayer(ME_EDITOR_PREFIX* editor, void*) {
    auto* layer = panel(editor, "EndCondLayer", "EndCondLayer2", 384);
    auto* region_main = ConstructILayer(static_cast<Layer*>(AllocateObject(sizeof(Layer))), nullptr, "", nullptr);
    auto* region_footer = ConstructILayer(static_cast<Layer*>(AllocateObject(sizeof(Layer))), nullptr, "", nullptr);
    map_editor.condition_panel = region_main;
    map_editor.condition_footer = region_footer;
    attach(layer, region_main);
    auto* footer = layer->child;
    attach(footer, region_footer);
    button(editor, footer, "Delete", "Delete", &::dk::me_edit::EditEvent<me_edit::Action::Delete>, {448, 395, 57, 18}, 58);
    button(editor, region_footer, "RegionNew", "NewReg", NewRegion, {448, 413, 57, 18}, 58);
    add_toggle(editor, footer, "ToggleIDs", "Hide IDs", "Show IDs", 431, map_editor.show_object_ids);
    add_toggle(editor, footer, "TogglePlayer", "Hide Plr", "Show Plr", 449, map_editor.show_object_owners);
    add_description(editor, region_main, 32, "End Condition", "EndCond", "EndCondName", "EndCondDesc",
        SelectEndCondition, map_editor.end_condition);
    add_description(editor, region_main, 181, "Ai FSM", "FSM", "FSMName", "FSMDesc",
        SelectFsm, map_editor.fsm);
}

} // namespace dk::me_endcond
