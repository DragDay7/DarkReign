#include "menus/mm_instant_ui.h"
#include "menus/mm_instant_chat_state.h"
#include "menus/mm_instant_entry.h"
#include "core/dk_data.h"
#include <cstdlib>

#include "core/debug.h"
#include "platform/dk_platform.h"
#include "menus/mm_chat.h"
#include "menus/mm_instant_layers.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_desktop.h"
#include "editor/me_bigmap.h"
#include "menus/mm_instant_match.h"
#include "menus/mm_instant_minimap.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_instant_rules.h"
#include "net/net_session.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dk::mm_instant_ui {

using Extent = mm_instant::LayerRect;

struct Rect {
    const void* vtable;
    Extent extent;
};

namespace {

const std::uintptr_t* vtable(void* object) {
    return *static_cast<const std::uintptr_t* const*>(object);
}

auto& box_state(Object* object) { return *reinterpret_cast<mm_instant::ScrollBox*>(object); }
const MeMouse& mouse_state(const Mouse* mouse) { return *reinterpret_cast<const MeMouse*>(mouse); }
auto& row_state(Object* object) { return *reinterpret_cast<mm_instant::ScrollItem*>(object); }

template<class Fn> Fn method(const std::uintptr_t* table, std::size_t slot) {
    return reinterpret_cast<Fn>(table[slot / 4]);
}

template<class... Args> void invoke_at(const std::uintptr_t* table, void* object, std::size_t slot, Args... args) {
    method<void (*)(void*, void*, Args...)>(table, slot)(object, nullptr, args...);
}

template<class... Args> void invoke(void* object, std::size_t slot, Args... args) {
    invoke_at(vtable(object), object, slot, args...);
}

constexpr int mouse_enter = 1;
constexpr int mouse_leave = 2;
constexpr int primary_press = 3;
constexpr int primary_release = 4;
constexpr int secondary_press = 7;
constexpr int secondary_release = 8;
constexpr int mouse_move = 9;
constexpr int edit_changed = 0x13;
constexpr int button_pressed = 0x11;
constexpr int button_released = 0x12;
constexpr int dropdown_opened = 0x15;
constexpr int selection_changed = 0x16;

constexpr std::uint32_t disabled = 1;
constexpr std::uint32_t dirty = 0x200;
constexpr std::uint32_t hovered = 0x400;
constexpr std::uint32_t pressed = 0x1000;
constexpr std::uint32_t visible = 0x2000;

mm_instant::Layer* layer(Object* object) { return reinterpret_cast<mm_instant::Layer*>(object); }
Object* object_of(mm_instant::Layer* layer) { return reinterpret_cast<Object*>(layer); }
std::uint32_t& flags(Object* object) { return layer(object)->flags; }
Rect* rect_of(Object* object) {
    return object ? reinterpret_cast<Rect*>(&layer(object)->rect) : nullptr;
}

void redraw(Object* object, const std::uintptr_t* table) {
    invoke_at(table, object, 0x20, static_cast<const Rect*>(nullptr));
}

void redraw(Object* object) {
    redraw(object, vtable(object));
}

void send_event(Object* object, int event, Mouse* mouse) {
    invoke(object, 4, event, mouse);
}

void send_event(Object* object, const std::uintptr_t* table, int event, Mouse* mouse) {
    invoke_at(table, object, 4, event, mouse);
}

void forward_update(Object* target, Object** route, int event, Mouse* mouse) {
    invoke(target, 0x14, route - 1, event, mouse);
}

constexpr std::int32_t add_words(std::int32_t a, std::int32_t b) {
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

constexpr std::int32_t subtract_words(std::int32_t a, std::int32_t b) {
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

bool contains(const Extent& rect, Mouse* mouse) {
    const auto x = mouse_state(mouse).position.x;
    const auto y = mouse_state(mouse).position.y;
    return x >= rect.x && x < add_words(rect.x, rect.width)
        && y >= rect.y && y < add_words(rect.y, rect.height);
}

bool button_down(Mouse* mouse) {
    return (mouse_state(mouse).buttons & 3) != 0;
}

void redraw_setup_rect(Object* control) {
    invoke(::dk::mm_instant::active_menu.desktop, 0x78, rect_of(control));
}

bool is_session_creator() {
    return mm_instant::IsLocalHost() != 0;
}

void assert_session_creator(int line) {
    if (!is_session_creator()) {
        Debug_Assert(line, original_data::str_00610B6C,
                     original_data::str_00610A9C);
    }
}

std::uint32_t& rule_bits() { return ::dk::net_current_session.rules.options; }

int read_rule(unsigned shift, std::uint32_t mask = 1) {
    return static_cast<int>((rule_bits() >> shift) & mask);
}

void write_rule(int line, int value, unsigned shift, std::uint32_t mask = 1) {
    assert_session_creator(line);
    auto& bits = rule_bits();
    bits = (bits & ~(mask << shift)) | ((static_cast<std::uint32_t>(value) & mask) << shift);
}

void announce_rules() {
    // Clears the eight ready flags and sends the settings packet.
    mm_instant_rules::AnnounceRules();
}

mm_instant::ChatSlot* setup_slot(int index) {
    return ::dk::mm_instant::lobby_chat_controls[static_cast<unsigned>(index)];
}

int local_slot() {
    return mm_instant::LocalSlot();
}

} // namespace

void object_disable(Object* object, void*) { flags(object) |= disabled; }
void object_enable(Object* object, void*) { flags(object) &= ~disabled; }
void object_set_invisible(Object* object, void*) { flags(object) &= ~visible; }

void object_event(Object* object, void*, int event, Mouse* mouse) {
    const auto callback = layer(object)->event;
    if (callback && callback(object, event, mouse)) return;
    if (auto* listener = layer(object)->field_44) {
        invoke(listener, 0x1C, object, event, mouse);
    }
}

void object_update(Object* object, void*, Object** route, int event, Mouse* mouse) {
    if (auto* target = *route) forward_update(target, route, event, mouse);
    else send_event(object, event, mouse);
}

void object_draw(Object* object, void*, const Rect* clip) {
    if (!(flags(object) & visible)) return;
    for (auto* child = layer(object)->child; child; child = child->next) {
        invoke(child, 0x20, clip);
    }
}

int object_is_hidden(Object* object, void*) {
    for (; object; object = object_of(layer(object)->parent)) {
        if (!(flags(object) & visible)) return 1;
    }
    return 0;
}

void object_add(Object* object, void*, Object* child) {
    auto* desktop = ::dk::mm_instant::active_native_desktop;
    layer(child)->parent = layer(object);
    if (!object) {
        layer(child)->next = desktop->first;
        desktop->first = layer(child);
    } else {
        auto** link = &layer(object)->child;
        while (*link) link = &(*link)->next;
        *link = layer(child);
    }
    ++desktop->object_count;
}

void object_push(Object* object, void*, Object* child) {
    auto* desktop = ::dk::mm_instant::active_native_desktop;
    auto& head = object ? layer(object)->child : desktop->first;
    layer(child)->parent = layer(object);
    layer(child)->next = head;
    head = layer(child);
    ++desktop->object_count;
}

void object_dirty_children(Object* object, void*) {
    for (auto* child = layer(object)->child; child; child = child->next) {
        object_dirty_children(object_of(child), nullptr);
    }
    flags(object) |= dirty;
}

void scrollbox_scroll(Object* box, void*, int dx, int dy) {
    auto& data = box_state(box);
    auto& state = data.state;
    auto& x = data.position.x;
    auto& y = data.position.y;
    if (state & 2) x = add_words(x, add_words(dx, dx / 4));
    if (state & 1) y = add_words(y, add_words(dy, dy / 4));
    const auto max_y = subtract_words(data.extent.y, data.rect.coordinates.height);
    if ((state & 0x30U) == 0x20U && subtract_words(max_y, data.cell.y) < y) {
        state &= ~0x30U;
    }
    y = std::max(0, std::min(y, max_y));
    x = std::max(0, std::min(x, subtract_words(data.extent.x, data.rect.coordinates.width)));
    flags(box) |= dirty;
    redraw(box);
}

namespace {

Object* scrollbox_item(Object* box, int index) {
    auto* item = box_state(box).items.first;
    while (item && index != 0) {
        item = item->next;
        index = subtract_words(index, 1);
    }
    return reinterpret_cast<Object*>(item);
}

constexpr int multiply_words(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) * static_cast<unsigned>(b));
}

struct ItemPoint {
    const void* vtable;
    int x, y;
};

} // namespace

void scrollbox_item_event(Object* box, void*, Object* item, const Mouse* mouse, int event) {
    if (!item) return;
    const auto& bounds = rect_of(box)->extent;
    const auto& data = box_state(box);
    const auto index = data.selected;
    const auto columns = data.columns;
    const auto x = subtract_words(multiply_words(index % columns, data.cell.x), data.position.x);
    const auto y = subtract_words(multiply_words(index / columns, data.cell.y), data.position.y);
    const ItemPoint point{
        mm_instant::MakeNativePoint(0, 0).vtable,
        subtract_words(subtract_words(mouse_state(mouse).position.x, bounds.x), x),
        subtract_words(subtract_words(mouse_state(mouse).position.y, bounds.y), y),
    };
    invoke(item, 0x14, &point, event);
}

void scrollbox_leave(Object* box, void*) {
    auto& hovered_row = box_state(box).hovered;
    const auto previous = hovered_row;
    hovered_row = -1;
    if (previous != -1) invoke(box, 0x3C, 0, previous);
}

void scrollbox_tooltip(Object* box, void*) {
    if (!box_state(box).tooltip.length) return;
    static char tooltip[128]{};
    const auto* default_text = box_state(box).tooltip.data;
    std::memcpy(tooltip, default_text, std::strlen(default_text) + 1);
    if (auto* item = scrollbox_item(box, box_state(box).hovered)) {
        using ItemText = const char* (*)(Object*, void*);
        const auto* text = method<ItemText>(vtable(item), 0x18)(item, nullptr);
        std::memcpy(tooltip, text, std::strlen(text) + 1);
    }
    invoke(::dk::mm_instant::active_native_desktop, 0x88, *tooltip ? tooltip : default_text);
}

void scrollbox_hover(Object* box, void*, Mouse* mouse) {
    const auto& bounds = rect_of(box)->extent;
    const auto hit = [](int value, int origin, int length, int scroll) {
        return subtract_words(add_words(std::min(std::max(value, origin), add_words(origin, length)), scroll),
                              origin);
    };
    auto& data = box_state(box);
    const int column = hit(mouse_state(mouse).position.x, bounds.x, bounds.width, data.position.x) / data.cell.x;
    const int row = hit(mouse_state(mouse).position.y, bounds.y, bounds.height, data.position.y) / data.cell.y;
    const int index = add_words(multiply_words(row, data.columns), column);
    auto& hovered_row = data.hovered;
    if (hovered_row == index) return;
    if (object_is_hidden(box, nullptr)) {
        hovered_row = index;
        return;
    }
    scrollbox_leave(box, nullptr);
    hovered_row = index;
    invoke(box, 0x3C, 0, index);
    scrollbox_tooltip(box, nullptr);
}

void scrollbox_select(Object* box, void*, int extend, Mouse* mouse, int event) {
    auto& data = box_state(box);
    auto& state = data.state;
    auto& selected = data.selected;
    const auto previous = selected;
    const auto index = data.hovered;
    if (previous == index && (state & 0xC0U)) return;
    auto* item = scrollbox_item(box, index);
    if (!item || (row_state(item).flags & 2U)) return;
    auto& item_flags = row_state(item).flags;
    const auto redraw_index = [&](int row) { invoke(box, 0x3C, 0, row); };

    if (!extend && !(state & 8U)) {
        bool cleared = false;
        for (auto* current = data.items.first; current; current = current->next) {
            auto& current_flags = current->flags;
            if (current_flags & 1U) {
                current_flags = (current_flags & ~1U) | 4U;
                cleared = true;
            }
        }
        selected = -1;
        if (cleared) invoke(box, 0x5C);
        else if (previous != -1) redraw_index(previous);
        selected = data.hovered;
        if (state & 4U) item_flags |= 1U;
        scrollbox_item_event(box, nullptr, item, mouse, event);
        redraw_index(selected);
        state = (state & ~0x80U) | 0x40U;
    } else if (state & 4U) {
        const auto drag = state & 0xC0U;
        if (!drag && (item_flags & 1U)) {
            item_flags &= ~1U;
            state = (state & ~0x40U) | 0x80U;
            selected = -1;
            if (previous != -1) redraw_index(previous);
            redraw_index(data.hovered);
        } else if (!drag || drag == 0x40U || drag == 0x80U) {
            if (drag == 0x80U) item_flags &= ~1U;
            else item_flags |= 1U;
            if (!drag) state = (state & ~0x80U) | 0x40U;
            selected = data.hovered;
            if (previous != -1) redraw_index(previous);
            redraw_index(data.hovered);
        }
    }
    if (selected != previous) send_event(box, 0xC, mouse);
}

void scrollbox_update(Object* scrollbox, void*, Object** route, int event, Mouse* mouse) {
    if (auto* target = *route) {
        forward_update(target, route, event, mouse);
        return;
    }

    const auto mouseover = [&] {
        scrollbox_hover(scrollbox, nullptr, mouse);
    };
    const auto select = [&] {
        const int extend = (mouse_state(mouse).modifiers & 4) != 0;
        scrollbox_select(scrollbox, nullptr, extend, mouse, event);
    };
    auto& state = box_state(scrollbox).state;

    switch (event) {
    case mouse_enter:
        mouseover();
        return;
    case mouse_leave:
        scrollbox_leave(scrollbox, nullptr);
        state &= ~0xC0U;
        return;
    case primary_press:
    case secondary_press:
        select();
        return;
    case primary_release:
    case secondary_release:
        state &= ~0xC0U;
        return;
    case mouse_move:
        if ((::dk::mm_instant::active_native_desktop->flags & 4)
            && (flags(scrollbox) & pressed)) {
            const auto& input = mouse_state(mouse);
            const auto dx = subtract_words(input.position.x, input.press.x);
            const auto dy = subtract_words(input.position.y, input.press.y);
            scrollbox_scroll(scrollbox, nullptr, dx, dy);
        } else {
            mouseover();
            if (button_down(mouse)) select();
        }
        return;
    default:
        return;
    }
}

void button_update(Object* button, void*, Object** route, int event, Mouse* mouse) {
    if (auto* target = *route) {
        forward_update(target, route, event, mouse);
        return;
    }

    auto& control = flags(button);
    auto& native = *reinterpret_cast<mm_instant::TIButton*>(button);
    auto& state = native.state;
    auto& shown = native.shown;
    const auto mode = [&] { return native.mode; };
    const auto clear_press = [&] {
        control &= ~pressed;
        state = shown = 0;
    };

    switch (event) {
    case mouse_enter:
        if (control & hovered) return;
        control |= hovered;
        if (button_down(mouse)) {
            control |= pressed;
            state = shown = 1;
            send_event(button, button_pressed, mouse);
        }
        redraw(button);
        return;
    case mouse_leave:
        if (!(control & hovered)) return;
        if (!(mode() & 1) && state == 1) clear_press();
        control &= ~hovered;
        redraw(button);
        return;
    case primary_press:
    case secondary_press:
        if (control & disabled) return;
        control |= hovered;
        if (!(mode() & 1)) {
            control |= pressed;
            if (!state) {
                state = shown = 1;
                redraw(button);
            }
            send_event(button, button_pressed, mouse);
        } else if (!state) {
            control |= pressed;
            if (!(mode() & 2)) state = 1;
            shown = 1;
            const auto* table = vtable(button);
            redraw(button, table);
            if (!(mode() & 2)) send_event(button, table, button_pressed, mouse);
        } else if (mode() & 4) {
            control &= ~pressed;
            if (!(mode() & 2)) state = 0;
            shown = 0;
            const auto* table = vtable(button);
            redraw(button, table);
            if (!(mode() & 2)) send_event(button, table, button_released, mouse);
        }
        return;
    case primary_release:
    case secondary_release:
        if (control & disabled) return;
        if (!(mode() & 1)) {
            if (state == 1) {
                clear_press();
                const auto* table = vtable(button);
                redraw(button, table);
                send_event(button, table, button_released, mouse);
            }
            return;
        }
        if ((mode() & 2) && contains(rect_of(button)->extent, mouse)) {
            const auto* table = vtable(button);
            if (!state) {
                control |= pressed;
                state = shown = 1;
                redraw(button, table);
                send_event(button, table, button_pressed, mouse);
            } else {
                clear_press();
                redraw(button, table);
                send_event(button, table, button_released, mouse);
            }
        }
        shown = state;
        return;
    case mouse_move:
        if ((control & disabled) || (mode() & 3) != 3) return;
        if (contains(rect_of(button)->extent, mouse)) {
            if (button_down(mouse) && shown == state) {
                shown = state != 1;
                redraw(button);
            }
        } else if (button_down(mouse) && shown != state) {
            shown = state;
            redraw(button);
        }
        return;
    default:
        return;
    }
}

void dropdown_update(Object* dropdown, void*, Object** route, int event, Mouse* mouse) {
    auto& control = flags(dropdown);
    auto& native = *reinterpret_cast<mm_instant::DropDown*>(dropdown);
    auto& drop_state = native.state;
    auto& bounds = *rect_of(dropdown);

    if (drop_state & 1) {
        if (event != mouse_leave && event != primary_release) {
            scrollbox_update(dropdown, nullptr, route, event, mouse);
            return;
        }
        if (!(control & hovered)) return;
        control &= ~hovered;
        auto* item = native.scrollbox.selected < 0 ? nullptr : native.scrollbox.items.first;
        for (int index = native.scrollbox.selected; item && index > 0; --index) {
            item = item->next;
        }
        if (item) {
            native.selected = item;
            invoke(item, 0x14, mouse, primary_release);
        }
        Rect damage{mm_instant::MakeNativeRect({}).vtable, bounds.extent};
        drop_state &= ~1U;
        control |= dirty;
        scrollbox_update(dropdown, nullptr, route, event, mouse);
        bounds.extent = native.closed_rect.coordinates;
        damage.extent.x = add_words(damage.extent.x, -2);
        damage.extent.y = add_words(damage.extent.y, -2);
        damage.extent.width = add_words(damage.extent.width, 6);
        damage.extent.height = add_words(damage.extent.height, 6);
        ::dk::mm_instant::active_native_desktop->flags |= 0x20;
        redraw(dropdown);
        invoke(::dk::mm_instant::active_native_desktop, 0x18, static_cast<Object*>(nullptr), &damage);
        if (const auto callback = native.scrollbox.event) {
            callback(dropdown, selection_changed, mouse);
        }
        return;
    }

    switch (event) {
    case mouse_enter:
        control |= hovered;
        redraw(dropdown);
        break;
    case mouse_leave:
        control &= ~hovered;
        redraw(dropdown);
        break;
    case primary_press:
        if (control & disabled) return;
        drop_state |= 1;
        bounds.extent = native.open_rect.coordinates;
        control |= hovered | dirty;
        redraw(dropdown);
        if (const auto callback = native.scrollbox.event) {
            callback(dropdown, dropdown_opened, mouse);
        }
        break;
    default:
        break;
    }
}

void ChangeChatColour(int colour) {
    const int local = mm_instant::LocalSlot();
    if (local < 0) return;
    const int selected = ::dk::mm_instant::chat_lobby.selected_slot;
    // The host can set an AI's colour; human players choose their own.
    if (is_session_creator() && selected >= 0 &&
        !mm_instant::EmptySlot(selected) && !mm_instant::HumanSlot(selected)) {
        if ((net_slots[selected].color_bits & 0x0F) != colour) {
            mm_instant_rules::SetSlotColour(selected, colour);
            announce_rules();
        }
    } else if ((net_local_slot.color_bits & 0x0F) != colour ||
               (net_slots[local].color_bits & 0x0F) != colour) {
        mm_instant_rules::SetLocalColour(colour);
        mm_instant_rules::PublishLocalSlot();
    }
}

template<int Colour>
int update_colour(Object*, int event, Mouse*) {
    static_assert(Colour >= 0 && Colour <= 8);
    if (event == button_released)
        ChangeChatColour(Colour);
    return 0;
}

template int update_colour<0>(Object*, int, Mouse*);
template int update_colour<1>(Object*, int, Mouse*);
template int update_colour<2>(Object*, int, Mouse*);
template int update_colour<3>(Object*, int, Mouse*);
template int update_colour<4>(Object*, int, Mouse*);
template int update_colour<5>(Object*, int, Mouse*);
template int update_colour<6>(Object*, int, Mouse*);
template int update_colour<7>(Object*, int, Mouse*);
template int update_colour<8>(Object*, int, Mouse*);

int update_give_money(Object*, int event, Mouse*) {
    if (event == selection_changed) {
        const auto value = ::dk::mm_instant::chat_lobby.giving;
        if (read_rule(0) != value) {
            write_rule(0x7C4, value, 0);
            announce_rules();
        }
    }
    return 0;
}

int update_handicap(Object*, int event, Mouse*) {
    if (event != selection_changed) return 0;
    const auto value = ::dk::mm_instant::chat_lobby.handicaps;
    if (read_rule(3) == value) return 0;

    write_rule(0x7E5, value, 3);
    if (::dk::mm_instant::chat_lobby.handicaps) {
        for (int i = 0; i < 8; ++i) invoke(setup_slot(i)->handicap_menu, 0xC);
    } else {
        for (int i = 0; i < 8; ++i) {
            mm_instant_rules::SetSlotHandicap(i, 0);
            invoke(setup_slot(i)->handicap_menu, 8);
        }
    }
    announce_rules();
    return 0;
}

int update_fog_style(Object*, int event, Mouse*) {
    if (event == selection_changed) {
        auto value = ::dk::mm_instant::chat_lobby.fog;
        write_rule(0x7FB, value == 0 || value == 2, 5);
        value = ::dk::mm_instant::chat_lobby.fog;
        write_rule(0x806, value == 0 || value == 1, 6);
        announce_rules();
    }
    return 0;
}

int update_available_locations(Object*, int event, Mouse*) {
    if (event != selection_changed) return 0;
    const auto value = ::dk::mm_instant::chat_lobby.three_rigs;
    if (read_rule(7) == value) return 0;

    write_rule(0x811, value, 7);
    if (::dk::mm_instant::chat_lobby.three_rigs) {
        for (int i = 0; i < 8; ++i) {
            auto* slot = setup_slot(i);
            const auto kind = slot->flags & 7;
            invoke(slot->side_menu, kind >= 2 && kind <= 4 ? 0xC : 8);
        }
        invoke(setup_slot(local_slot())->side_menu, 0xC);
    } else {
        for (int i = 0; i < 8; ++i) {
            invoke(setup_slot(i)->side_menu, 8);
            invoke(setup_slot(i)->side_menu, 0x44, 0);
        }
        for (int i = 0; i < 8; ++i) mm_instant_rules::SetSlotSide(i, -1);
    }
    announce_rules();
    return 0;
}

int update_credits(Object*, int event, Mouse*) {
    if (event != edit_changed || !is_session_creator()) return 0;
    const auto parse = &std::atoi;
    const auto input = [] { return ::dk::mm_instant::lobby_credit_text->data; };
    if (parse(input()) != ::dk::net_current_session.rules.credits) {
        const auto credits = parse(input());
        assert_session_creator(0x85F);
        ::dk::net_current_session.rules.credits = credits;
        announce_rules();
    }
    return 0;
}

int update_starting_units(Object*, int event, Mouse*) {
    if (event != selection_changed) return 0;
    const auto value = ::dk::mm_instant::chat_lobby.resource_visibility;
    if (read_rule(9, 3) == value) return 0;

    write_rule(0x827, value, 9, 3);
    auto* preview = static_cast<Object*>(::dk::mm_instant::chat_lobby.preview);
    reinterpret_cast<mm_instant::ChatMinimap*>(preview)->markers = ::dk::mm_instant::chat_lobby.resource_visibility;
    redraw_setup_rect(static_cast<Object*>(::dk::mm_instant::chat_lobby.preview));
    announce_rules();
    return 0;
}

int update_show_map(Object*, int event, Mouse*) {
    if (event == button_released) {
        static_cast<mm_instant::ChatMinimap*>(::dk::mm_instant::chat_lobby.preview)->show_bitmap = true;
        redraw_setup_rect(static_cast<Object*>(::dk::mm_instant::chat_lobby.preview));
        write_rule(0x832, 1, 11);
        announce_rules();
    }
    return 0;
}

int update_max_players(Object*, int event, Mouse*) {
    if (event == selection_changed) {
        const auto value = ::dk::mm_instant::chat_lobby.capacity;
        if (::dk::NET_SESSION_current_get_maxplayers() != value) {
            ::dk::NET_SESSION_current_set_maxplayers(value);
            announce_rules();
        }
    }
    return 0;
}

int update_tech_level(Object*, int event, Mouse*) {
    if (event == selection_changed) {
        const auto value = ::dk::mm_instant::chat_lobby.tech_level;
        if (::dk::net_current_session.rules.tech_level != value) {
            assert_session_creator(0x86A);
            ::dk::net_current_session.rules.tech_level = value;
            announce_rules();
            ::dk::mm_instant::ChatUpdateTechDescription();
        }
    }
    return 0;
}

} // namespace dk::mm_instant_ui
