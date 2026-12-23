#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_chat_state.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"

#include "platform/dk_platform.h"
#include "menus/mm_chat.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_map_popup.h"
#include "menus/mm_instant_minimap.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_rules.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_slider.h"

#include <algorithm>
#include <array>

namespace dk::mm_instant {

int PlayInstantAction(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);      // 0053D470
int CancelInstantAction(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);    // 0053D1C0
int UpdateChatSlotSide(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);     // 00548730
int UpdateChatSlotAlliance(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*); // 00548D70
int UpdateChatSlotTeam(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);     // 00548DC0
int UpdateChatSlotHandicap(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*); // 00548E80

namespace {

inline auto& fonts() noexcept { return ::dk::mm_instant::active_menu.fonts; }
inline auto& chat_slots() noexcept { return ::dk::mm_instant::lobby_chat_controls; }
inline auto& chat_background() noexcept { return ::dk::lobby_background_asset; }
inline unsigned& latin_font() noexcept { return reinterpret_cast<unsigned&>(::dk::g_latin_fonts); }


template<class Fn>
std::uintptr_t address(Fn function) {
    return reinterpret_cast<std::uintptr_t>(function);
}

template<class... Args>
void call_slot(void* object, std::size_t offset, Args... args) {
    using Method = void (*)(void*, void*, Args...);
    reinterpret_cast<Method>((*static_cast<const std::uintptr_t* const*>(object))[offset / 4])(object, nullptr, args...);
}


ButtonPoint button_point(int x, int y) {
    const auto point = MakeNativePoint(x, y);
    return {point.vtable, point.x, point.y};
}

void append(Layer* parent, void* child) {
    mm_instant_ui::object_add(reinterpret_cast<mm_instant_ui::Object*>(parent), nullptr,
                             static_cast<mm_instant_ui::Object*>(child));
}

struct BitmapArt {
    const char* source;
    LayerRect rect;
    int flags = 0;
};

struct BitmapArgument {
    String filename;
    Bitmap bitmap;

    void construct(const BitmapArt& art) {
        ConstructString(&filename, nullptr, art.source ? art.source : chat_background());
        const auto rect = MakeNativeRect(art.rect);
        bitmap.flags = 0;
        ConstructBitmap(&bitmap, nullptr, &filename, &rect, art.flags);
    }

    void destroy() {
        DestroyBitmap(&bitmap, nullptr);
        DestroyString(&filename);
    }
};

// Art and temporary string arguments are listed in the native push order.
using ArtSet = std::array<BitmapArt, 4>;

constexpr ArtSet shared_art(LayerRect rect) {
    return {{{0, rect}, {0, rect}, {0, rect}, {0, rect}}};
}

constexpr ArtSet button_strip(const std::array<const char*, 4>& assets, int width, int height,
                              int focused, int active, int normal = 0) {
    return {{{assets[0], {active, 0, width, height}},
             {assets[1], {active, 0, width, height}},
             {assets[2], {focused, 0, width, height}},
             {assets[3], {normal, 0, width, height}}}};
}

TIButton* make_button(const char* name, LayerEvent event, LayerRect geometry, const ArtSet& art,
                      const char* title = 0, unsigned font = 0, std::size_t size = ti_button_size) {
    auto* button = static_cast<TIButton*>(AllocateObject(size));
    if (!button) return nullptr;
    std::array<BitmapArgument, 4> args;
    for (unsigned i = 0; i < args.size(); ++i) args[i].construct(art[i]);
    const auto rect = MakeNativeRect(geometry);
    button = ConstructTIButton(button, nullptr, name, event, &rect,
                               &args[3].bitmap, &args[2].bitmap, &args[1].bitmap, &args[0].bitmap,
                               title, title ? fonts()[font] : nullptr,
                               title ? fonts()[font + 1] : nullptr, title ? fonts()[font + 2] : nullptr);
    for (auto i = args.size(); i != 0; --i) args[i - 1].destroy();
    return button;
}

Layer* make_dropdown(const char* name, LayerEvent event, LayerRect closed, LayerRect open,
                     const ArtSet& art) {
    auto* drop = static_cast<Layer*>(AllocateObject(ti_scroll_dropdown_size));
    if (!drop) return nullptr;
    std::array<BitmapArgument, 4> args;
    for (unsigned i = 0; i < args.size(); ++i) args[i].construct(art[i]);
    const auto closed_rect = MakeNativeRect(closed);
    const auto open_rect = MakeNativeRect(open);
    const auto cell = button_point(open.width, open.height);
    drop = ConstructTIScrollDropDown(drop, nullptr, name, event,
                                    &args[3].bitmap, &args[2].bitmap, &args[1].bitmap, &args[0].bitmap,
                                    &closed_rect, &open_rect, &cell, 1);
    for (auto i = args.size(); i != 0; --i) args[i - 1].destroy();
    return drop;
}

Layer* make_slot_dropdown(const char* name, LayerEvent event, LayerRect rect, const ArtSet& art) {
    return make_dropdown(name, event, rect, {rect.x, rect.y + 12, rect.width, rect.height}, art);
}

struct Row {
    const char* fallback;
    const char* key;
    int value;
    unsigned font;
};

void add_row(Layer* drop, String& label, int* output, Row spec) {
    FormatChatPlayString(spec.key, &label, spec.fallback);
    auto* row = static_cast<ScrollDropText*>(AllocateObject(scroll_drop_text_size));
    if (row) {
        const int delta = spec.font == 4 ? 0 : 1;
        row = ConstructScrollDropText(row, nullptr, fonts()[spec.font], fonts()[spec.font + delta],
                                      fonts()[spec.font + 2 * delta], &label, output, spec.value, delta);
    }
    DropDownAddItem(drop, nullptr, reinterpret_cast<ScrollItem*>(row));
}

template<std::size_t N>
void add_rows(Layer* drop, String& label, int* output, const std::array<Row, N>& rows) {
    for (const auto& row : rows) add_row(drop, label, output, row);
}

void add_handicap_row(Layer* drop, int* output, int value) {
    auto* row = static_cast<ScrollDropText*>(AllocateObject(scroll_drop_text_size));
    if (row) {
        String label;
        ConstructString(&label, nullptr, original_data::handicap_labels[value].data());
        auto* font = fonts()[4];
        row = ConstructScrollDropText(row, nullptr, font, font, font, &label, output, value, 0);
        DestroyString(&label);
    }
    DropDownAddItem(drop, nullptr, reinterpret_cast<ScrollItem*>(row));
}

void add_label(Layer* page, const char* name, const char* title, LayerRect geometry,
               unsigned font, int alignment, void** destination = nullptr) {
    auto* label = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    if (label) {
        const auto rect = MakeNativeRect(geometry);
        label = ConstructStaticLabel(label, nullptr, name, nullptr, &rect, title, fonts()[font], alignment);
    }
    if (destination) *destination = label;
    append(page, label);
}

void menu_position(Layer* menu) {
    const auto& state = *reinterpret_cast<const ChatPositionMenu*>(menu);
    auto* position = state.position;
    if (!position) return;
    const auto* active = state.active;
    int index = 0;
    for (auto* child = menu->child; child; child = child->next, ++index) {
        if (child == active) {
            *position = index;
            return;
        }
    }
    *position = -1;
}

auto menu_mouse() {
    DesktopMouseState mouse{};
    const auto point = MakeNativePoint(0, 0);
    mouse.table = mouse.press_point_table = point.vtable;
    return mouse;
}

void menu_message(Layer* child, int event, mm_instant_ui::Mouse* mouse) {
    if (child) call_slot(child, 0x18, event, mouse, static_cast<void*>(nullptr));
}

// 005A2400: this operation notifies both buttons, then publishes the new index.
void select_menu_item(Layer* menu, Layer* child) {
    auto storage = menu_mouse();
    auto* mouse = reinterpret_cast<mm_instant_ui::Mouse*>(&storage);
    auto& active = reinterpret_cast<ChatPositionMenu*>(menu)->active;
    menu_message(active, 1, mouse);
    active = child;
    menu_message(active, 2, mouse);
    menu_position(menu);
}

void update_menu(Layer* menu, void*, Layer** route, int event, mm_instant_ui::Mouse* mouse) {
    auto* child = *route;
    if (!child) return;
    call_slot(child, 0x14, route - 1, event, mouse);
    auto& active = reinterpret_cast<ChatPositionMenu*>(menu)->active;
    if (!(child->flags & 0x1000U) || child == active) return;
    menu_message(active, 1, mouse);
    active = child;
    menu_position(menu);
    DesktopRefreshInterface(active_native_desktop, nullptr, reinterpret_cast<const mm_instant_ui::Rect*>(&child->rect));
    call_slot(menu, 4, 0xC, mouse);
}

void refresh_menu(Layer* menu, void*) {
    auto storage = menu_mouse();
    auto* mouse = reinterpret_cast<mm_instant_ui::Mouse*>(&storage);
    auto& state = *reinterpret_cast<ChatPositionMenu*>(menu);
    const auto index = *state.position;
    auto& active = state.active;
    auto* child = index < 0 ? nullptr : menu->child;
    for (int i = 0; child && i < index; ++i) child = child->next;
    if (child || index == -1) menu_message(active, 1, mouse);
    active = child;
    menu_message(active, 4, mouse);
    if (!mm_instant_ui::object_is_hidden(reinterpret_cast<mm_instant_ui::Object*>(menu), nullptr)) {
        call_slot(menu, 0x20, static_cast<const NativeRect*>(nullptr));
    }
}

Layer* make_menu(const char* name, LayerEvent event, int* index) {
    auto* state = static_cast<ChatPositionMenu*>(AllocateObject(sizeof(ChatPositionMenu)));
    if (!state) return nullptr;
    auto* menu = &state->base;
    ConstructIObj(menu, nullptr, name, event);
    // 005B27A0/005B27A8: extend the source IObj table with the menu operations.
    static const auto table = [base = menu->vtable] {
        std::array<std::uintptr_t, 18> result;
        std::copy_n(base - 2, 17, result.data());
        result[7] = address(update_menu);
        result[17] = address(refresh_menu);
        return result;
    }();
    menu->vtable = table.data() + 2;
    menu->rect = {table.data(), {}, menu};
    menu->flags &= ~0x10000U;
    state->active = nullptr;
    state->position = index;
    state->toggle = 1;
    return menu;
}

Layer* make_slot_layer(int x, int y, int width) {
    auto* storage = static_cast<Layer*>(AllocateObject(sizeof(BitmapLayer)));
    if (!storage) return nullptr;
    BitmapArgument art;
    art.construct({0, {0, y, width, 13}});
    const auto rect = MakeNativeRect({x, y, width, 13});
    auto* layer = ConstructTILayer(storage, nullptr, x ? original_data::str_00604DC4 : original_data::str_00604DB0, nullptr, &rect, &art.bitmap);
    art.destroy();
    return layer;
}

StaticLabel* make_slot_icon(int y, const char* name, const BitmapArt& source) {
    auto* icon = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    if (!icon) return nullptr;
    BitmapArgument art;
    art.construct(source);
    // The native bitmap-form label sets both low bits on its inline temporary.
    art.bitmap.flags |= static_cast<unsigned>(source.flags) & 2U;
    const auto geometry = MakeNativeRect({0, y - 1, 19, 13});
    ConstructStaticLabel(icon, nullptr, name, nullptr, &geometry, "", nullptr, 0);
    // Bitmap-form TIStatic (005A7790) uses the same primary table as the text form.
    Bitmap assigned;
    assigned.flags = 0;
    AssignBitmap(&icon->bitmap, nullptr, &assigned, &art.bitmap);
    DestroyBitmap(&assigned, nullptr);
    art.destroy();
    return icon;
}

} // namespace

void DrawChatAlliance(TIButton* button, void*, const NativeRect* clip) {
    if (button->flags & 0x2000U) {
        auto& bitmap = button->bitmaps[button->shown == 1 ? 2 : 0];
        const auto& rect = button->rect.coordinates;
        if (bitmap.pixels || (bitmap.flags & 2U)) DrawBitmap(&bitmap, nullptr, rect.x, rect.y);
    }
    mm_instant_ui::object_draw(reinterpret_cast<mm_instant_ui::Object*>(button), nullptr,
                               reinterpret_cast<const mm_instant_ui::Rect*>(clip));
}

namespace {

void set_alliance_button_table(TIButton* button) {
    static const auto table = [base = button->vtable] {
        std::array<std::uintptr_t, 17> result;
        std::copy_n(base - 2, result.size(), result.data());
        result[2] = address(DeleteChatAlliance);
        result[10] = address(DrawChatAlliance);
        return result;
    }();
    button->vtable = table.data() + 2;
    button->rect.vtable = table.data();
}

// 00538790: a chat slot holds its controls, but its two layer subtrees own them.
ChatSlot* make_chat_slot(int index) {
    auto* slot = static_cast<ChatSlot*>(AllocateObject(sizeof(ChatSlot)));
    *slot = {};
    String label{};
    const int y = 69 + index * 13;
    slot->y = y;
    slot->index = index;
    slot->side = slot->team = -1;
    slot->alliance = 1;

    auto* left = make_slot_layer(0, y, 181);
    slot->left = left;
    reinterpret_cast<BitmapLayer*>(left)->flags &= ~1U;
    auto* right = make_slot_layer(219, y, 231);
    slot->right = right;
    append(left, right);
    right->flags &= ~0x2000U;

    const auto add_icon = [&](Layer*& output, const char* name, const BitmapArt& art) {
        auto* icon = make_slot_icon(y, name, art);
        output = &icon->base;
        InitStaticLabel(icon, nullptr);
        icon->base.flags &= ~0x2000U;
        append(left, icon);
    };
    add_icon(slot->ready_icon, original_data::str_00604DE4, {original_data::str_00604DD8, {19, 0, 19, 13}, 3});
    add_icon(slot->missing_map_icon, original_data::str_00604E00, {original_data::str_00604DF4, {38, 0, 19, 13}, 2});

    const auto add_drop = [&](Layer*& output, Layer* parent, const char* name, LayerEvent event,
                              LayerRect rect, const ArtSet& art) {
        auto* drop = make_slot_dropdown(name, event, rect, art);
        output = drop;
        append(parent, drop);
        mm_instant_ui::object_disable(reinterpret_cast<mm_instant_ui::Object*>(drop), nullptr);
        return drop;
    };
    const LayerRect type_rect{19, y, 181, 13};
    auto* type = add_drop(slot->type_menu, left, original_data::str_00604E10, mm_instant_rules::UpdateChatSlotType, type_rect,
                          shared_art(type_rect));
    constexpr std::array type_rows{
        Row{original_data::str_00604E20, original_data::str_00604E2C, 0, 4}, Row{original_data::str_00604E44, original_data::str_00604E50, 2, 4},
        Row{original_data::str_00604E68, original_data::str_00604E74, 3, 4}, Row{original_data::str_00604E8C, original_data::str_00604E98, 4, 4},
    };
    add_rows(type, label, &slot->requested_type, type_rows);

    const LayerRect side_rect{219, y, 90, 13};
    auto* side = add_drop(slot->side_menu, right, original_data::str_00604EB0, UpdateChatSlotSide, side_rect, shared_art(side_rect));
    constexpr std::array side_rows{
        Row{original_data::str_00604EC0, original_data::str_00604EC8, 0, 4}, Row{original_data::str_00604EE0, original_data::str_00604EF0, 1, 4},
        Row{original_data::str_00604F0C, original_data::str_00604F18, 2, 4}, Row{original_data::str_00604F30, original_data::str_00604F38, 4, 4},
        Row{original_data::str_00604F50, original_data::str_00604F5C, 5, 4},
    };
    add_rows(side, label, &slot->side, side_rows);

    const LayerRect team_rect{309, y, 60, 13};
    auto* team = add_drop(slot->team_menu, right, original_data::str_00604F78, UpdateChatSlotTeam, team_rect, shared_art(team_rect));
    team->flags &= ~0x2000U;
    add_row(team, label, &slot->team, {original_data::str_00604F88, original_data::str_00604F90, 0, 4});
    for (int i = 1; i <= 8; ++i) {
        const auto* fallback = original_data::lobby_team_dropdown_labels[i - 1].data();
        add_row(team, label, &slot->team, {fallback, fallback + 8, i, 4});
    }

    auto* alliance = make_menu(original_data::str_00605064, UpdateChatSlotAlliance, &slot->alliance);
    slot->alliance_menu = alliance;
    append(right, alliance);
    for (int i = 0; i < 3; ++i) {
        const auto* base = original_data::lobby_alliance_button_text[i].data();
        const int x = i * 22;
        const ArtSet art{{{base, {66 + x, 0, 22, 18}, 1}, {base + 0x10, {66 + x, 0, 22, 18}, 1},
                          {base + 0x20, {x, 18, 22, 18}, 1}, {base + 0x30, {x, 0, 22, 18}, 1}}};
        auto* button = make_button(base + 0x40, nullptr, {304 + i * 20, y - 2, 22, 13}, art, 0, 0);
        if (button) set_alliance_button_table(button);
        slot->alliance_buttons[i] = reinterpret_cast<Layer*>(button);
        append(alliance, button);
        button->mode |= 1U;
    }

    const LayerRect handicap_rect{369, y, 81, 13};
    auto handicap_art = shared_art(handicap_rect);
    handicap_art[1].rect = {};
    auto* handicap = add_drop(slot->handicap_menu, right, original_data::str_00605170, UpdateChatSlotHandicap, handicap_rect, handicap_art);
    for (int i = 0; i <= 20; ++i) add_handicap_row(handicap, &slot->handicap, i);
    DestroyString(&label);
    return slot;
}

void add_briefing(Layer* page, bool solo) {
    const auto rect = MakeNativeRect(solo ? LayerRect{20, 191, 276, 182} : LayerRect{19, 190, 278, 61});
    const auto cell = button_point(279, 13);
    auto* box = static_cast<Layer*>(AllocateObject(ti_scrollbox_size));
    if (box) {
        BitmapArgument art;
        art.construct({0, rect.coordinates});
        box = ConstructTIScrollBox(box, nullptr, original_data::str_00602BE4, nullptr, &art.bitmap, &rect, &cell, 1);
        art.destroy();
    }
    append(page, box);
    chat_lobby.description = box;

    const auto slider_rect = MakeNativeRect({298, 176, 15, solo ? 197 : 75});
    auto* slider = static_cast<Layer*>(AllocateObject(slider_size));
    if (slider) {
        slider = ConstructTISlider(slider, nullptr, solo ? original_data::str_00602BF4 : original_data::str_00602C04, nullptr, &slider_rect, 1,
                                   nullptr, nullptr, nullptr, nullptr);
    }
    ScrollBoxAddVerticalSlider(box, nullptr, slider);
    auto& briefing = *reinterpret_cast<ScrollBox*>(box);
    briefing.limit = 200;
    briefing.state |= 0x100U;
    auto* decrease = make_button(original_data::str_00602C34, nullptr, {}, button_strip({original_data::str_00602C14, original_data::str_00602C1C, original_data::str_00602C24, original_data::str_00602C2C}, 16, 16, 16, 32));
    SliderAddDecreaseButton(slider, nullptr, decrease);
    auto* increase = make_button(original_data::str_00602C68, nullptr, {}, button_strip({original_data::str_00602C38, original_data::str_00602C44, original_data::str_00602C50, original_data::str_00602C5C}, 16, 16, 16, 32));
    SliderAddIncreaseButton(slider, nullptr, increase);
}

void add_rules(Layer* page, String& label) {
    using namespace mm_instant_ui;
    // The solo branch skips the separate chat-text scroll box at 0052C95E.
    const auto make_rule = [&](const char* name, LayerEvent event, LayerRect closed, LayerRect open,
                               const std::array<const char*, 4>& first, int active_x = 312) {
        auto* drop = make_dropdown(name, event, closed, open, button_strip(first, 156, 16, 156, active_x));
        append(page, drop);
        return drop;
    };
    const auto add = [&](Layer* drop, int& output, const auto& rows,
                         void*& destination, bool select = false) {
        auto* value = &output;
        add_rows(drop, label, value, rows);
        if (select) *value = 0;
        destination = drop;
        if (select) DropDownSetSelectedIndex(drop, nullptr, 0);
    };

    auto* locations = make_rule(original_data::str_00602D10, update_available_locations, {458, 338, 156, 16}, {468, 356, 145, 5}, {original_data::str_00602CE0, original_data::str_00602CEC, original_data::str_00602CF8, original_data::str_00602D04});
    add(locations, ::dk::mm_instant::chat_lobby.three_rigs, std::array{Row{original_data::str_00602D24, original_data::str_00602D34, 0, 9}, Row{original_data::str_00602D50, original_data::str_00602D5C, 1, 6}}, ::dk::mm_instant::chat_lobby.three_rigs_menu);
    auto* units = make_rule(original_data::str_00602DA8, update_starting_units, {458, 296, 156, 16}, {463, 314, 145, 5}, {original_data::str_00602D78, original_data::str_00602D84, original_data::str_00602D90, original_data::str_00602D9C}, 270);
    add(units, ::dk::mm_instant::chat_lobby.resource_visibility, std::array{Row{original_data::str_00602DC0, original_data::str_00602DCC, 0, 6}, Row{original_data::str_00602DE4, original_data::str_00602DF0, 3, 9}}, ::dk::mm_instant::chat_lobby.resource_visibility_menu, true);
    auto* visibility = make_rule(original_data::str_00602E38, ChatPlacementChanged, {458, 278, 156, 16}, {463, 296, 145, 5}, {original_data::str_00602E08, original_data::str_00602E14, original_data::str_00602E20, original_data::str_00602E2C});
    add(visibility, ::dk::g_manual_starts, std::array{Row{original_data::str_00602E4C, original_data::str_00602E60, 0, 6}, Row{original_data::str_00602E74, original_data::str_00602E84, 1, 9}}, ::dk::mm_instant::chat_lobby.manual_starts_menu, true);
    auto* fog = make_rule(original_data::str_00602EC8, update_fog_style, {458, 260, 156, 16}, {463, 278, 145, 5}, {original_data::str_00602E98, original_data::str_00602EA4, original_data::str_00602EB0, original_data::str_00602EBC});
    add(fog, ::dk::mm_instant::chat_lobby.fog, std::array{Row{original_data::str_00602ED8, original_data::str_00602EEC, 0, 6}, Row{original_data::str_00602F00, original_data::str_00602F14, 1, 9},
                                  Row{original_data::str_00602F28, original_data::str_00602F3C, 2, 9}, Row{original_data::str_00602F50, original_data::str_00602F64, 3, 9}}, ::dk::mm_instant::chat_lobby.fog_menu);

    const auto add_map = [&](const char* name, LayerEvent event, int y, const std::array<const char*, 4>& art,
                             const char* title, void*& destination) {
        auto* button = make_button(name, event, {458, y, 156, 16}, button_strip(art, 156, 16, 0, 0), title, 6);
        destination = button;
        append(page, button);
    };
    add_map(original_data::str_00602FB4, SelectChatRandomMap, 242, {original_data::str_00602F84, original_data::str_00602F90, original_data::str_00602F9C, original_data::str_00602FA8}, original_data::str_00602F78, ::dk::mm_instant::chat_lobby.random_map_button);
    add_map(original_data::str_00603000, SelectInstantMap, 224, {original_data::str_00602FD0, original_data::str_00602FDC, original_data::str_00602FE8, original_data::str_00602FF4}, original_data::str_00602FC4, ::dk::mm_instant::chat_lobby.select_map_button);

    auto* tech = make_rule(original_data::str_00603040, update_tech_level, {456, 182, 156, 16}, {461, 200, 145, 5}, {original_data::str_00603010, original_data::str_0060301C, original_data::str_00603028, original_data::str_00603034});
    add(tech, ::dk::mm_instant::chat_lobby.tech_level, std::array{Row{original_data::str_00603050, original_data::str_00603064, 100, 6}, Row{original_data::str_0060307C, original_data::str_0060308C, 90, 9},
                                  Row{original_data::str_0060309C, original_data::str_006030AC, 80, 9}, Row{original_data::str_006030BC, original_data::str_006030CC, 70, 9},
                                  Row{original_data::str_006030DC, original_data::str_006030EC, 60, 9}, Row{original_data::str_006030FC, original_data::str_0060310C, 50, 9},
                                  Row{original_data::str_0060311C, original_data::str_0060312C, 40, 9}}, ::dk::mm_instant::chat_lobby.tech_menu);
    const bool solo = ::dk::g_instant_action != 0;
    const int difficulty_y = solo ? 164 : 110;
    auto* difficulty = make_rule(original_data::str_006033E4, ChatTogranChanged, {456, difficulty_y, 156, 16},
                                 {461, difficulty_y + 18, 145, 5}, {original_data::str_006033B4, original_data::str_006033C0, original_data::str_006033CC, original_data::str_006033D8});
    add(difficulty, ::dk::mm_instant::chat_lobby.togran, std::array{Row{original_data::str_00603434, original_data::str_00603444, 0, 6}, Row{original_data::str_00603458, original_data::str_0060346C, 1, 9}}, ::dk::mm_instant::chat_lobby.togran_menu);
    if (!solo) {
        auto* alliances = make_rule(original_data::str_006032EC, ChatAlliancesChanged, {456, 146, 156, 16},
                                    {461, 164, 145, 5}, {original_data::str_006032BC, original_data::str_006032C8, original_data::str_006032D4, original_data::str_006032E0});
        add(alliances, ::dk::mm_instant::chat_lobby.individual_play, std::array{Row{original_data::str_006032FC, original_data::str_00603304, 0, 9},
                                          Row{original_data::str_00603318, original_data::str_00603324, 1, 9}}, ::dk::mm_instant::chat_lobby.alliance_menu);
        auto* handicap = make_rule(original_data::str_00603364, update_handicap, {456, 128, 156, 16},
                                   {461, 146, 145, 5}, {original_data::str_00603334, original_data::str_00603340, original_data::str_0060334C, original_data::str_00603358});
        add(handicap, ::dk::mm_instant::chat_lobby.handicaps, std::array{Row{original_data::str_00603374, original_data::str_00603384, 0, 9},
                                         Row{original_data::str_00603398, original_data::str_006033A4, 1, 9}}, ::dk::mm_instant::chat_lobby.handicap_menu);
        auto* giving = make_rule(original_data::str_006034B0, update_give_money, {456, 92, 156, 16},
                                 {461, 110, 145, 5}, {original_data::str_00603480, original_data::str_0060348C, original_data::str_00603498, original_data::str_006034A4});
        add(giving, ::dk::mm_instant::chat_lobby.giving, std::array{Row{original_data::str_006034C0, original_data::str_006034D4, 0, 9},
                                       Row{original_data::str_006034E8, original_data::str_006034F4, 1, 9}}, ::dk::mm_instant::chat_lobby.giving_menu);
        auto* capacity = make_rule(original_data::str_0060316C, update_max_players, {456, 164, 156, 16},
                                   {461, 182, 145, 5}, {original_data::str_0060313C, original_data::str_00603148, original_data::str_00603154, original_data::str_00603160});
        constexpr std::array<Row, 8> capacities{{
            {original_data::str_0060317C, original_data::str_00603190, 1, 9}, {original_data::str_006031A4, original_data::str_006031B8, 2, 9},
            {original_data::str_006031CC, original_data::str_006031E0, 3, 9}, {original_data::str_006031F4, original_data::str_00603208, 4, 9},
            {original_data::str_0060321C, original_data::str_00603230, 5, 9}, {original_data::str_00603244, original_data::str_00603258, 6, 9},
            {original_data::str_0060326C, original_data::str_00603280, 7, 9}, {original_data::str_00603294, original_data::str_006032A8, 8, 9},
        }};
        add(capacity, ::dk::mm_instant::chat_lobby.capacity, capacities, ::dk::mm_instant::chat_lobby.capacity_menu);
    }
}

} // namespace

TIButton* ConstructChatAlliance(TIButton* button, void*, const char* name,
    LayerEvent callback, const NativeRect* rect, const Bitmap* normal, const Bitmap* focus,
    const Bitmap* active, const Bitmap* active_focus) {
    ConstructTIButton(button, nullptr, name, callback, rect, normal, focus, active, active_focus,
        nullptr, nullptr, nullptr, nullptr);
    set_alliance_button_table(button);
    return button;
}

TIButton* DeleteChatAlliance(TIButton* button, void*, unsigned flags) {
    DestroyTIButton(button, nullptr);
    if (flags & 1U)
        DeleteObject(button);
    return button;
}

void DestroyChatIOButton(TIButton* button, void*) {
    DestroyIObj(reinterpret_cast<Layer*>(button), nullptr);
}

void PopulateChatPageControls(Layer* page) {
    using namespace mm_instant_ui;
    const bool non_latin = latin_font() == 0;
    add_label(page, original_data::str_0060264C, original_data::str_00602644, {19, 47 + 4 * non_latin, 100, 23}, 1, 0);
    add_label(page, original_data::str_00602668, original_data::str_00602660, {463, 202 + 4 * non_latin, 100, 16}, 1, 0);
    add_label(page, original_data::str_0060267C, original_data::str_00602674, {463, 353 + 4 * non_latin, 50, 16}, 1, 0);
    add_label(page, original_data::str_00602698, original_data::str_00602688, {463, 316 + 4 * non_latin, 100, 16}, 1, 0);
    add_label(page, original_data::str_006026B0, original_data::str_006026AC, {319, 209, 135, 16}, 4, 1, &::dk::mm_instant::chat_lobby.map_details);
    add_label(page, original_data::str_006026C8, original_data::str_006026C0, {319, 191 + 2 * non_latin, 135, 16}, 6, 1, &::dk::mm_instant::chat_lobby.map_type);
    const bool solo = ::dk::g_instant_action != 0;
    add_label(page, solo ? original_data::str_006026F4 : "ChatStaticTitle",
              solo ? original_data::str_006026DC : "Multi-Player Setup", {220, 0, 200, 23}, 0, 1);
    add_label(page, original_data::str_00602714, original_data::str_00602708, {23, 169 + 6 * non_latin, 100, 16}, 1, 0);

    chat_lobby.message_edit = nullptr;
    if (!solo) {
        add_label(page, original_data::str_00602754, original_data::str_00602748, {309, 47 + 4 * non_latin, 100, 23}, 1, 0, &::dk::mm_instant::chat_lobby.team_label);
        add_label(page, original_data::str_006027F0, original_data::str_006027E4, {23, 249 + 4 * non_latin, 100, 16}, 1, 0);
        // 00528C12 assigns the empty string before TIEdit copies its backing text.
        auto* message_text = ::dk::mm_instant::lobby_chat_input;
        String assigned{};
        AssignString(message_text, nullptr, &assigned, original_data::str_00602800);
        DestroyString(&assigned);
        const auto rect = MakeNativeRect({108, 359, 206, 19});
        const auto offset = MakeNativePoint(5, 3);
        auto* message = ConstructEditString(static_cast<Edit*>(AllocateObject(edit_size)), nullptr,
            original_data::str_00602804, ChatEditSubmit, &rect, &offset, 0, message_text,
            0x4FFF, 0, 120, 15, fonts()[4]);
        chat_lobby.message_edit = message;
        append(page, message);
        auto* session_name = ::dk::mm_instant::lobby_session_name;
        AssignString(session_name, nullptr, &assigned, original_data::str_00602818);
        DestroyString(&assigned);
        const auto name_rect = MakeNativeRect({459, 47, 155, 15});
        const auto name_offset = MakeNativePoint(5, 1);
        auto* name = ConstructEditString(static_cast<Edit*>(AllocateObject(edit_size)), nullptr,
            original_data::str_0060281C, ChatSessionNameChanged, &name_rect, &name_offset, 0,
            session_name, 0x4FFF, 0, 25, 15, fonts()[4]);
        chat_lobby.session_name = name;
        append(page, name);
    }
    auto* credits_text = ::dk::mm_instant::lobby_credit_text;
    String assigned;
    AssignString(credits_text, nullptr, &assigned, original_data::str_0060282C);
    DestroyString(&assigned);
    auto* credits = static_cast<Edit*>(AllocateObject(edit_size));
    if (credits) {
        const auto rect = MakeNativeRect({515, 356, 90, 15});
        const auto offset = MakeNativePoint(5, 1);
        credits = ConstructEditString(credits, nullptr, original_data::str_00602830, update_credits, &rect, &offset, 0,
                                      credits_text, 2, 0, 8, 15, fonts()[4]);
    }
    chat_lobby.starting_credits = credits;
    append(page, credits);

    auto* minimap = static_cast<Layer*>(AllocateObject(ChatMinimapStorageSize()));
    if (minimap) {
        const auto rect = MakeNativeRect({323, 227, 128, 128});
        minimap = ConstructChatMinimap(minimap, nullptr, original_data::str_00602840, nullptr, &rect);
    }
    chat_lobby.preview = minimap;
    append(page, minimap);
    auto* menu = make_menu(original_data::str_0060284C, nullptr, &::dk::mm_instant::chat_lobby.selected_slot);
    chat_lobby.map_menu = menu;
    append(page, menu);

    constexpr std::array<LayerEvent, 9> colours{
        update_colour<8>, update_colour<0>, update_colour<1>, update_colour<2>, update_colour<3>,
        update_colour<4>, update_colour<5>, update_colour<6>, update_colour<7>,
    };
    constexpr const char* colour_text[][5]{
        {original_data::str_0060285C, original_data::str_00602868, original_data::str_00602874,
         original_data::str_00602880, original_data::str_0060288C},
        {original_data::str_0060289C, original_data::str_006028A8, original_data::str_006028B4,
         original_data::str_006028C0, original_data::str_006028CC},
        {original_data::str_006028D4, original_data::str_006028E0, original_data::str_006028EC,
         original_data::str_006028F8, original_data::str_00602904},
        {original_data::str_0060290C, original_data::str_00602918, original_data::str_00602924,
         original_data::str_00602930, original_data::str_0060293C},
        {original_data::str_00602944, original_data::str_00602950, original_data::str_0060295C,
         original_data::str_00602968, original_data::str_00602974},
        {original_data::str_0060297C, original_data::str_00602988, original_data::str_00602994,
         original_data::str_006029A0, original_data::str_006029AC},
        {original_data::str_006029B4, original_data::str_006029C0, original_data::str_006029CC,
         original_data::str_006029D8, original_data::str_006029E4},
        {original_data::str_006029EC, original_data::str_006029F8, original_data::str_00602A04,
         original_data::str_00602A10, original_data::str_00602A1C},
        {original_data::str_00602A24, original_data::str_00602A30, original_data::str_00602A3C,
         original_data::str_00602A48, original_data::str_00602A54},
    };
    for (int i = 0; i < 9; ++i) {
        const auto& text = colour_text[i];
        const int x = i * 25;
        const ArtSet art{{{text[0], {x, 42, 25, 14}, 1}, {text[1], {x, 42, 25, 14}, 1},
                          {text[2], {x, 28, 25, 14}, 1}, {text[3], {x, 14, 25, 14}, 1}}};
        auto* button = make_button(text[4], colours[i], {27 + x, 33, 25, 14}, art);
        if (i) chat_lobby.color_buttons[i - 1] = button;
        append(page, button);
    }
    constexpr LayerRect show_map{319, 359, 135, 16};
    auto* show = make_button(original_data::str_00602A6C, update_show_map, show_map, shared_art(show_map), original_data::str_00602A5C, 6);
    chat_lobby.show_map_button = show;
    append(page, show);

    const auto pressed = button_point(0, 1);
    SetTIButtonPressOffset(&pressed, nullptr);
    const auto navigation_art = button_strip({original_data::str_00602B1C, original_data::str_00602B28,
                                              original_data::str_00602B34, original_data::str_00602B40},
                                             110, 32, 110, 220);
    if (!solo)
        append(page, make_button("ChatBack", ChatBack, {27, 414, 110, 32},
                                 navigation_art, "Previous Menu", 6));
    append(page, make_button(original_data::str_00602B4C, CancelInstantAction, {solo ? 27 : 140, 414, 110, 32},
                             navigation_art, original_data::str_00602B10, 6));
    append(page, make_button(original_data::str_00602B90, PlayInstantAction, {266, 410, 110, 32},
                              button_strip({original_data::str_00602B60, original_data::str_00602B6C, original_data::str_00602B78, original_data::str_00602B84}, 110, 32, 110, 220), original_data::str_00602B58, 6));
    if (!solo) {
        auto* kick = make_button(original_data::str_00602BD8, ChatKickSelected, {506, 414, 110, 32},
                                 button_strip({original_data::str_00602BA8, original_data::str_00602BB4, original_data::str_00602BC0, original_data::str_00602BCC}, 110, 32, 110, 220), original_data::str_00602B9C, 6);
        chat_lobby.kick_button = kick;
        append(page, kick);
    }
    add_briefing(page, solo);
    if (!solo) {
        const auto rect = MakeNativeRect({19, 272, 278, 83});
        const auto cell = button_point(279, 13);
        BitmapArgument art;
        art.construct({0, {19, 272, 278, 83}});
        auto* chat = ConstructTIScrollBox(static_cast<Layer*>(AllocateObject(ti_scrollbox_size)),
            nullptr, original_data::str_00602C6C, nullptr, &art.bitmap, &rect, &cell, 1);
        art.destroy();
        chat->flags &= ~0x3000U;
        append(page, chat);
        ::dk::mm_instant::lobby_transcript = chat;
        const auto slider_rect = MakeNativeRect({298, 255, 15, 100});
        auto* slider = ConstructTISlider(static_cast<Layer*>(AllocateObject(slider_size)), nullptr,
            original_data::str_00602C78, nullptr, &slider_rect, 1, nullptr, nullptr, nullptr, nullptr);
        ScrollBoxAddVerticalSlider(chat, nullptr, slider);
        auto& state = reinterpret_cast<ScrollBox*>(chat)->state;
        state = (state | 0x100U) & ~0x20U;
        SliderAddDecreaseButton(slider, nullptr, make_button(original_data::str_00602CA8, nullptr, {},
            button_strip({original_data::str_00602C88, original_data::str_00602C90, original_data::str_00602C98, original_data::str_00602CA0}, 16, 16, 16, 32)));
        SliderAddIncreaseButton(slider, nullptr, make_button(original_data::str_00602CDC, nullptr, {},
            button_strip({original_data::str_00602CAC, original_data::str_00602CB8, original_data::str_00602CC4, original_data::str_00602CD0}, 16, 16, 16, 32)));
        auto* destination = make_dropdown(original_data::str_00603504, nullptr, {19, 359, 84, 19},
            {24, 378, 64, 5}, shared_art({19, 359, 84, 19}));
        chat_lobby.recipient_menu = destination;
        append(page, destination);
    }
    String label{};
    add_rules(page, label);

    for (int i = 7; i >= 0; --i) {
        auto* slot = make_chat_slot(i);
        chat_slots()[i] = slot;
        append(page, slot->left);
    }
    constexpr ArtSet message_art{{{original_data::str_0060351C, {19, 0, 19, 13}, 1}, {original_data::str_00603528, {19, 0, 19, 13}, 1},
                                  {original_data::str_00603534, {0, 0, 19, 13}, 1}, {original_data::str_00603540, {0, 0, 19, 13}, 1}}};
    for (int i = 0; i < 8; ++i) {
        auto* slot = chat_slots()[i];
        auto* button = make_button(original_data::str_0060354C, nullptr, {slot->x + 200, slot->y, 19, 13},
                                   message_art);
        slot->start_button = button;
        append(menu, button);
        button->mode |= 1U;
        if (!i) select_menu_item(menu, reinterpret_cast<Layer*>(button));
    }
    DestroyString(&label);
}

} // namespace dk::mm_instant
