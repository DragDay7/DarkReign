#include "menus/mm_instant_slider.h"
#include "core/dk_globals.h"

#include "render/backbuf.h"
#include "platform/dk_platform.h"
#include "render/graph.h"
#include "editor/me_bigmap.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace dk::mm_instant {
namespace {

Slider& slider(Layer* object) { return *reinterpret_cast<Slider*>(object); }

int add(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}

int subtract(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
}

int multiply(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) * static_cast<unsigned>(b));
}

template<class Function>
std::uintptr_t address(Function function) {
    return reinterpret_cast<std::uintptr_t>(function);
}

template<class Function>
Function slot(const std::uintptr_t* table, unsigned offset) {
    return reinterpret_cast<Function>(table[offset / 4]);
}

using SliderTable = std::array<std::uintptr_t, 18>; // IRect pair + 16 primary slots.

const SliderTable& io_table(const std::uintptr_t* object_table) {
    // 005B3450/005B3458
    static const auto table = [object_table] {
        SliderTable result;
        std::copy_n(object_table - 2, 17, result.begin());
        result[2] = address(DeleteIOSlider);
        result[2 + 0x14 / 4] = address(UpdateSlider);
        result[2 + 0x1C / 4] = address(SliderChildEvent);
        result[2 + 0x3C / 4] = address(RecalculateSlider);
        return result;
    }();
    return table;
}

const SliderTable& ti_table(const SliderTable& base) {
    // 005B2C78/005B2C80
    static const auto table = [&base] {
        auto result = base;
        result[2] = address(DeleteTISlider);
        result[2 + 0x20 / 4] = address(DrawTISlider);
        return result;
    }();
    return table;
}

void install_table(Slider& item, const SliderTable& table) {
    item.table = table.data() + 2;
    item.rect.vtable = table.data();
    item.grab.vtable = MakeNativePoint(0, 0).vtable;
}

void init_flags(Slider& item) {
    item.flags = (item.flags & ~0x10000U) | 0x122U;
    item.dragging = 0;
}

void attach_arrow(Layer* object, Layer* arrow) {
    mm_instant_ui::object_add(reinterpret_cast<mm_instant_ui::Object*>(object), nullptr,
                              reinterpret_cast<mm_instant_ui::Object*>(arrow));
}

void rename_arrow(String& destination, const char* slider_name, const char* suffix) {
    // Stock IString::set uses a 100+1-byte intermediate, then an IString
    // temporary; IString::operator= returns another temporary by value.
    auto* buffer = static_cast<char*>(AllocateObject(101));
    const auto length = std::strlen(slider_name);
    std::memcpy(buffer, slider_name, length);
    std::memcpy(buffer + length, suffix, 4);
    String name;
    ConstructString(&name, nullptr, buffer);
    DeleteObject(buffer);
    String result;
    AssignString(&destination, nullptr, &result, name.data);
    DestroyString(&result);
    DestroyString(&name);
}

void add_arrow(Layer* object, TIButton* button, bool increase) {
    if (!button) return;
    auto& item = slider(object);
    auto& track = item.rect.coordinates;
    auto& geometry = button->rect.coordinates;
    if (!geometry.x && !geometry.y && !geometry.width && !geometry.height) {
        if (item.orientation == 0) {
            const auto side = track.height;
            geometry = {increase ? add(subtract(track.x, side), track.width) : track.x, track.y, side, side};
            if (!increase) track.x = add(track.x, side);
            track.width = subtract(track.width, side);
        } else if (item.orientation == 1) {
            const auto side = track.width;
            geometry = {track.x, increase ? add(subtract(track.y, side), track.height) : track.y, side, side};
            if (!increase) track.y = add(track.y, side);
            track.height = subtract(track.height, side);
        }
    }
    auto* arrow = reinterpret_cast<Layer*>(button);
    attach_arrow(object, arrow);
    (increase ? item.increase : item.decrease) = arrow;
    rename_arrow(button->name, item.name.data, increase ? "Inc" : "Dec");
    button->listener = object;
    auto& flags = button->flags;
    flags = (flags & ~0x10000U) | 0x12U;
}

void redraw(Layer* object, const std::uintptr_t* table) {
    slot<decltype(&DrawTISlider)>(table, 0x20)(object, nullptr, nullptr);
}

void notify_change(Layer* object, mm_instant_ui::Mouse* mouse) {
    const auto* table = slider(object).table;
    redraw(object, table);
    using Event = void (*)(Layer*, void*, int, mm_instant_ui::Mouse*);
    slot<Event>(table, 4)(object, nullptr, 0xC, mouse);
}

void clamp_drag(Slider& item) {
    *item.position = (std::min)(subtract(*item.total, *item.page), *item.position);
    *item.position = (std::max)(0, *item.position);
}

const std::uint8_t* palette() {
    return ::dk::interface_frame_palette;
}

struct Frame { int left, top, right, bottom; };

Frame inset(Frame frame, int count) {
    return {add(frame.left, count), add(frame.top, count), subtract(frame.right, count),
            subtract(frame.bottom, count)};
}

void hollow_box(Frame frame, int colour) {
    Graph_BmpHollowBox(Backbuf_GetBackbuffer(), nullptr, nullptr, frame.left, frame.top,
                       add(subtract(frame.right, frame.left), 1),
                       add(subtract(frame.bottom, frame.top), 1), colour);
}

void solid_interior(Frame frame, int colour) {
    Graph_BmpFilledBox(Backbuf_GetBackbuffer(), nullptr, nullptr, add(frame.left, 1), add(frame.top, 1),
                       subtract(subtract(frame.right, frame.left), 1),
                       subtract(subtract(frame.bottom, frame.top), 1), colour);
}

void line(int x1, int y1, int x2, int y2, int colour) {
    Graph_BmpLine(Backbuf_GetBackbuffer(), nullptr, nullptr, x1, y1, x2, y2, colour);
}

void bevel(Frame frame, unsigned mode, bool fill) {
    const auto* colors = palette();
    const auto upper = colors[mode ? 2 : 0];
    const auto lower = colors[mode ? 0 : 2];
    line(frame.left, frame.top, frame.right, frame.top, upper);
    line(frame.left, frame.top, frame.left, frame.bottom, upper);
    line(frame.right, frame.top, frame.right, frame.bottom, lower);
    line(frame.left, frame.bottom, frame.right, frame.bottom, lower);
    if (fill) solid_interior(frame, colors[mode == 2 ? 4 : mode == 3 ? 3 : 1]);
}

// 005A8AF0 receives inclusive endpoints and the dragging byte as its mode.
void draw_thumb(Frame frame, unsigned mode, bool hot) {
    hollow_box(frame, palette()[hot ? (mode ? 7 : 6) : 5]);
    bevel(inset(frame, 1), mode, false);
    bevel(inset(frame, 2), mode, true);
}

} // namespace

Layer* ConstructIOSlider(Layer* object, void*, const char* name, LayerEvent event,
                                   const NativeRect* rect, int orientation, int* position,
                                   int* total, int* page, int* step, Layer* increase, Layer* decrease) {
    ConstructIObj(object, nullptr, name, event);
    auto& item = slider(object);
    install_table(item, io_table(item.table));
    item.increase = nullptr;
    item.decrease = nullptr;
    if (increase) {
        attach_arrow(object, increase);
        item.increase = increase;
        increase->field_44 = object;
    }
    if (decrease) {
        attach_arrow(object, decrease);
        item.decrease = decrease;
        decrease->field_44 = object;
    }
    item.rect.coordinates = rect->coordinates;
    item.position = position;
    item.total = total;
    item.page = page;
    item.step = step;
    item.orientation = orientation;
    init_flags(item);
    return object;
}

Layer* ConstructEmptyIOSlider(Layer* object, void*) {
    ConstructEmptyIObj(object, nullptr);
    auto& item = slider(object);
    install_table(item, io_table(item.table));
    item.increase = nullptr;
    item.decrease = nullptr;
    item.position = nullptr;
    item.total = nullptr;
    item.page = nullptr;
    item.thumb_length = 0;
    item.unused_5c = 0;
    item.thumb_offset = 0;
    item.minimum_thumb_delta = 0;
    item.orientation = 1;
    init_flags(item);
    return object;
}

Layer* ConstructTISlider(Layer* object, void*, const char* name, LayerEvent event,
                                   const NativeRect* rect, int orientation, int* position,
                                   int* total, int* page, int* step) {
    ConstructIOSlider(object, nullptr, name, event, rect, orientation, position, total, page, step,
                      nullptr, nullptr);
    auto& item = slider(object);
    install_table(item, ti_table(io_table(item.table)));
    item.rect.coordinates = rect->coordinates;
    return object;
}

void SliderAddDecreaseButton(Layer* object, void*, TIButton* button) {
    add_arrow(object, button, false);
}

void SliderAddIncreaseButton(Layer* object, void*, TIButton* button) {
    add_arrow(object, button, true);
}

void RecalculateSlider(Layer* object, void*) {
    auto& item = slider(object);
    const auto& rect = item.rect.coordinates;
    const int track = item.orientation == 0 ? rect.width : item.orientation == 1 ? rect.height : 0;
    if (!item.position || !item.total) return;
    const int total = *item.total;
    const int page = *item.page;
    if (page > total || !total) {
        item.thumb_offset = 0;
        item.thumb_length = track;
        return;
    }
    const int length = multiply(track, page) / total;
    item.thumb_length = (std::max)(length, 10);
    item.minimum_thumb_delta = subtract(item.thumb_length, length);
    item.thumb_offset = multiply(subtract(track, item.minimum_thumb_delta), *item.position) / total;
}

void UpdateSlider(Layer* object, void*, Layer** route, int event, mm_instant_ui::Mouse* mouse) {
    auto& item = slider(object);
    const auto& rect = item.rect.coordinates;
    const auto& position = reinterpret_cast<const MeMouse*>(mouse)->position;
    const int x = subtract(position.x, rect.x);
    const int y = subtract(position.y, rect.y);
    if (auto* target = *route) {
        const auto* target_table = target->vtable;
        slot<decltype(&UpdateSlider)>(target_table, 0x14)(target, nullptr, route - 1, event, mouse);
        return;
    }
    switch (event) {
        case 1:
            item.flags |= 0x400U;
            return;
        case 2:
            item.flags &= ~0x400U;
            item.dragging = 0;
            redraw(object, item.table);
            return;
        case 3:
            if (!item.dragging && (item.orientation == 0 || item.orientation == 1)) {
                item.grab.x = x;
                item.grab.y = y;
                const auto coordinate = item.orientation == 0 ? x : y;
                const auto old = *item.position;
                if (coordinate < item.thumb_offset) {
                    *item.position = subtract(old, *item.page);
                    *item.position = (std::max)(0, *item.position);
                    if (*item.position != old) notify_change(object, mouse);
                } else if (coordinate > add(item.thumb_offset, item.thumb_length)) {
                    *item.position = add(old, *item.page);
                    clamp_drag(item);
                    if (*item.position != old) notify_change(object, mouse);
                } else {
                    auto& grab = item.orientation == 0 ? item.grab.x : item.grab.y;
                    grab = subtract(coordinate, item.thumb_offset);
                    item.dragging = 1;
                }
            }
            redraw(object, item.table);
            return;
        case 4:
            item.dragging = 0;
            redraw(object, item.table);
            return;
        case 9:
            if (item.dragging) {
                const int old = *item.position;
                if (item.orientation == 0) {
                    *item.position = multiply(*item.total, subtract(x, item.grab.x))
                        / subtract(rect.width, item.minimum_thumb_delta);
                } else if (item.orientation == 1) {
                    *item.position = multiply(*item.total, subtract(y, item.grab.y))
                        / subtract(rect.height, item.minimum_thumb_delta);
                }
                clamp_drag(item);
                if (*item.position != old) notify_change(object, mouse);
            }
            return;
    }
}

void SliderChildEvent(Layer* object, void*, Layer* child, int event, mm_instant_ui::Mouse* mouse) {
    if (event != 0x11) return;
    auto& item = slider(object);
    if (child == item.increase) {
        const int maximum = (std::max)(0, subtract(*item.total, *item.page));
        const auto old = *item.position;
        const auto next = (std::min)(add(old, item.step ? *item.step : 1), maximum);
        if (old != next) {
            *item.position = next;
            notify_change(object, mouse);
        }
    } else if (child == item.decrease) {
        const auto old = *item.position;
        const auto next = (std::max)(subtract(old, item.step ? *item.step : 1), 0);
        if (old != next) {
            *item.position = next;
            notify_change(object, mouse);
        }
    }
}

void DrawTISlider(Layer* object, void*, const NativeRect* clip) {
    auto& item = slider(object);
    const auto& rect = item.rect.coordinates;
    const Frame track{rect.x, rect.y, add(rect.x, rect.width), add(rect.y, rect.height)};
    hollow_box(track, palette()[5]);
    solid_interior(track, palette()[3]);
    if (*item.page) {
        slot<decltype(&RecalculateSlider)>(item.table, 0x3C)(object, nullptr);
        auto thumb = track;
        if (item.orientation == 0) {
            thumb.left = add(thumb.left, item.thumb_offset);
            thumb.right = add(thumb.left, item.thumb_length);
        } else if (item.orientation == 1) {
            thumb.top = add(thumb.top, item.thumb_offset);
            thumb.bottom = add(thumb.top, item.thumb_length);
        }
        if (item.orientation == 0 || item.orientation == 1) {
            draw_thumb(thumb, item.dragging, (item.flags & 0x400U) != 0);
        }
    }
    mm_instant_ui::object_draw(reinterpret_cast<mm_instant_ui::Object*>(object), nullptr,
                               reinterpret_cast<const mm_instant_ui::Rect*>(clip));
}

void DestroyIOSlider(Layer* object, void*) {
    DestroyIObj(object, nullptr);
}

Layer* DeleteIOSlider(Layer* object, void*, unsigned flags) {
    DestroyIOSlider(object, nullptr);
    if (flags & 1U) DeleteObject(object);
    return object;
}

Layer* DeleteTISlider(Layer* object, void*, unsigned flags) {
    return DeleteIOSlider(object, nullptr, flags);
}

} // namespace dk::mm_instant
