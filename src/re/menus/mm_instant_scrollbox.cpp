#include "menus/mm_instant_scrollbox.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>
#include <cstdlib>

#include "render/backbuf.h"
#include "platform/dk_platform.h"
#include "render/graph.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace dk::mm_instant {
namespace {

struct SliderLinks {
    Layer base;
    int* position;
    int* extent;
    int* step;
    int* page;
};

inline unsigned& string_quantum() noexcept { return ::dk::g_string_allocation_quantum; }
inline auto& frame_colors() noexcept { return ::dk::interface_frame_palette; }
inline int& latin_font_mode() noexcept { return ::dk::g_latin_fonts; }


ScrollBox& box_of(Layer* layer) {
    return *reinterpret_cast<ScrollBox*>(layer);
}

template<class Value, class Select>
Value random_selected(const ScrollBox& box, Select select) {
    if (!box.items.count) return {};
    auto* candidates = static_cast<Value*>(AllocateObject(
        static_cast<std::uint32_t>(box.items.count) * sizeof(Value)));
    int count = 0;
    int index = 0;
    for (auto* item = box.items.first; item; item = item->next, ++index) {
        if ((item->flags & 1U) || index == box.selected) candidates[count++] = select(item, index);
    }
    const Value result = count ? candidates[std::rand() % count] : Value{};
    DeleteObject(candidates);
    return result;
}

mm_instant_ui::Object* object(Layer* layer) {
    return reinterpret_cast<mm_instant_ui::Object*>(layer);
}

Bitmap& background(Layer* layer) {
    return reinterpret_cast<TacticsScrollBox*>(layer)->background;
}

template<class Fn>
std::uintptr_t address(Fn fn) {
    return reinterpret_cast<std::uintptr_t>(fn);
}

template<class Fn, class T>
Fn slot(T& self, std::size_t offset) {
    return reinterpret_cast<Fn>(self.vtable[offset / 4]);
}

using Table = std::array<std::uintptr_t, 31>;

const Table& io_vtable(const std::uintptr_t* object_table) {
    // Secondary IRect table 005B33D0, primary IOScrollBox table 005B33D8.
    static const auto table = [object_table] {
        Table result;
        std::copy_n(object_table - 2, 17, result.data());
        result[2] = address(DeleteIOScrollBox);
        result[7] = address(mm_instant_ui::scrollbox_update);
        result[9] = address(ScrollBoxObjectEvent);
        result[10] = address(ScrollBoxDraw);
        result[11] = address(ScrollBoxInit);
        result[12] = address(ScrollBoxStat);
        result[17] = address(ScrollBoxDrawOne);
        result[18] = address(ScrollBoxSetSelectedItem);
        result[19] = address(ScrollBoxSetSelectedIndex);
        result[20] = address(ScrollBoxSetDefault);
        result[21] = address(ScrollBoxAddItem);
        result[22] = address(ScrollBoxInsertItem);
        result[23] = address(ScrollBoxRemoveItem);
        result[24] = address(ScrollBoxUnlinkItem);
        result[25] = address(ScrollBoxRefresh);
        result[26] = address(ScrollBoxClear);
        result[27] = address(ScrollBoxSetIndexPosition);
        result[28] = address(ScrollBoxPosition);
        result[29] = address(ScrollBoxSetPosition);
        result[30] = address(ScrollBoxDrawBackground);
        return result;
    }();
    return table;
}

const Table& ti_vtable(const std::uintptr_t* io_table) {
    // 005B3978 / 005B3980.
    static const auto table = [io_table] {
        Table result;
        std::copy_n(io_table - 2, result.size(), result.data());
        result[2] = address(DeleteTIScrollBox);
        result[11] = address(TIScrollBoxInit);
        result[30] = address(TIScrollBoxDrawBackground);
        return result;
    }();
    return table;
}

int add(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}

int sub(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
}

int mul(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) * static_cast<unsigned>(b));
}

void unlink(ItemList& list, ScrollItem* item) {
    if (item->previous) item->previous->next = item->next;
    else list.first = item->next;
    if (item->next) item->next->previous = item->previous;
    else list.last = item->previous;
    item->next = nullptr;
    item->previous = nullptr;
    list.count = sub(list.count, 1);
}

void delete_item(ScrollItem* item) {
    slot<ScrollItemDelete>(*item, 0)(item, nullptr, 1);
}

void delete_items(ItemList& list) {
    while (auto* item = list.first) {
        unlink(list, item);
        delete_item(item);
    }
}

void append(ItemList& list, ScrollItem* item) {
    if (list.last) {
        item->previous = list.last;
        list.last->next = item;
    } else {
        list.first = item;
    }
    list.last = item;
    list.count = add(list.count, 1);
}

void prepend(ItemList& list, ScrollItem* item) {
    if (list.first) {
        item->next = list.first;
        list.first->previous = item;
    } else {
        list.last = item;
    }
    list.first = item;
    list.count = add(list.count, 1);
}

ScrollItem* item_at(const ItemList& list, int index) {
    auto* item = list.first;
    while (item && index != 0) {
        item = item->next;
        index = sub(index, 1);
    }
    return item;
}

void init_item(ScrollItem* item) {
    slot<ScrollItemInit>(*item, 4)(item, nullptr);
}

void prepare_item(Layer* layer, ScrollItem* item) {
    auto& box = box_of(layer);
    item->owner = layer;
    // 005A1990/005A1AD0 cache the table before calling init, then call each
    // metric again only when it increases the cell dimensions.
    const auto* table = item->vtable;
    reinterpret_cast<ScrollItemInit>(table[1])(item, nullptr);
    const auto width = reinterpret_cast<ScrollItemMetric>(table[4]);
    if (width(item, nullptr) > box.cell.x) box.cell.x = width(item, nullptr);
    const auto height = reinterpret_cast<ScrollItemMetric>(table[3]);
    if (height(item, nullptr) > box.cell.y) box.cell.y = height(item, nullptr);
    if (box.limit == box.items.count && box.items.first) {
        auto* first = box.items.first;
        unlink(box.items, first);
        delete_item(first);
    }
}

void update_extent(ScrollBox& box) {
    box.extent.x = mul(box.cell.x, box.columns);
    box.extent.y = mul(sub(add(box.columns, box.items.count), 1) / box.columns, box.cell.y);
}

int last_y(const ScrollBox& box) {
    return sub(mul(box.items.count / box.columns, box.cell.y), box.rect.coordinates.height);
}

void refresh(Layer* layer) {
    slot<decltype(&ScrollBoxRefresh)>(box_of(layer), 0x5C)(layer, nullptr);
}

void added(Layer* layer, bool refresh_now) {
    auto& box = box_of(layer);
    update_extent(box);
    if ((box.state & 0x30U) == 0x10U) {
        box.position.y = std::max(last_y(box), 0);
        box.flags |= 0x200U;
    }
    if (refresh_now) refresh(layer);
}

void move_to(Layer* layer, int x, int y) {
    auto& box = box_of(layer);
    box.position.x = x;
    const auto bottom = last_y(box);
    box.position.y = bottom < y ? std::max(bottom, 0) : y;
    box.flags |= 0x200U;
    refresh(layer);
}

void connect_slider(Layer* layer, Layer* slider, bool set_step) {
    auto& box = box_of(layer);
    auto& links = *reinterpret_cast<SliderLinks*>(slider);
    links.base.field_44 = layer;
    links.position = &box.position.y;
    links.extent = &box.extent.y;
    links.page = &box.rect.coordinates.height;
    if (set_step) links.step = &box.cell.y;
}

TILE_BITMAP* backbuffer() {
    return ::dk::Backbuf_GetBackbuffer();
}

void fill(const GRAPH_CLIP_RECT* clip, int x, int y, int w, int h, int color) {
    ::dk::Graph_BmpFilledBox(backbuffer(), clip, nullptr, x, y, w, h, color);
}

// The scrollbox calls 005A8BA0 only with (fill=0, outer=1).
struct Frame { int l, t, r, b; };

Frame inset(Frame frame, int by) {
    return {add(frame.l, by), add(frame.t, by), sub(frame.r, by), sub(frame.b, by)};
}

void hollow(Frame f, int color) {
    ::dk::Graph_BmpHollowBox(
        backbuffer(), nullptr, nullptr, f.l, f.t, add(sub(f.r, f.l), 1), add(sub(f.b, f.t), 1), color);
}

void bevel(Frame f, unsigned mode) {
    const auto* colors = frame_colors();
    const int first = colors[mode == 0 ? 0 : 2];
    const int last = colors[mode == 0 ? 2 : 0];
    const auto draw_line = &::dk::Graph_BmpLine;
    draw_line(backbuffer(), nullptr, nullptr, f.l, f.t, f.r, f.t, first);
    draw_line(backbuffer(), nullptr, nullptr, f.l, f.t, f.l, f.b, first);
    draw_line(backbuffer(), nullptr, nullptr, f.r, f.t, f.r, f.b, last);
    draw_line(backbuffer(), nullptr, nullptr, f.l, f.b, f.r, f.b, last);
}

void draw_frame(const LayerRect& rect) {
    const Frame frame{sub(rect.x, 6), sub(rect.y, 6),
                      add(add(rect.x, rect.width), 6), add(add(rect.y, rect.height), 6)};
    hollow(frame, frame_colors()[5]);
    bevel(inset(frame, 1), frame_colors()[4]);
    hollow(inset(frame, 2), frame_colors()[1]);
    hollow(inset(frame, 3), frame_colors()[1]);
    hollow(inset(frame, 5), frame_colors()[4]);
    bevel(inset(frame, 4), 2);
}

void draw_cell_background(Layer* layer, int x, int y) {
    auto& box = box_of(layer);
    const auto& rect = box.rect.coordinates;
    const auto from = MakeNativePoint(add(rect.x, x), add(rect.y, y));
    const auto to = MakeNativePoint(std::min(add(from.x, box.cell.x), add(rect.x, rect.width)),
                                    std::min(add(from.y, box.cell.y), add(rect.y, rect.height)));
    slot<decltype(&ScrollBoxDrawBackground)>(box, 0x70)(layer, nullptr, &from, &to);
}

int draw_state(const ScrollBox& box, int index) {
    return (box.selected == index ? 2 : 0) + (box.hovered == index ? 1 : 0);
}

void draw_item(ScrollItem* item, const NativePoint& relative, const NativeRect& rect, int state) {
    slot<ScrollItemDraw>(*item, 8)(item, nullptr, &relative, &rect, state);
}

} // namespace

Layer* ConstructIOScrollBox(Layer* layer, void*, const char* name, LayerEvent event,
                                       const NativeRect* rect, const ButtonPoint* cell, int columns,
                                       Layer* vertical, Layer*) {
    ConstructIObj(layer, nullptr, name, event);
    auto& box = box_of(layer);
    box.position = MakeNativePoint(0, 0);
    box.extent = MakeNativePoint(0, 0);
    box.cell = MakeNativePoint(cell->x, cell->y);
    box.auxiliary = {};
    box.items = {};
    const auto& table = io_vtable(box.vtable);
    box.rect.vtable = table.data();
    box.vtable = table.data() + 2;
    box.rect.coordinates = rect->coordinates;
    box.default_item = nullptr;
    box.columns = columns;
    box.flags = (box.flags | 0x320U) & ~0x14U;
    box.state = (box.state & ~0x3FEU) | 1U;
    box.limit = box.selected = box.hovered = -1;
    box.vertical = box.horizontal = nullptr;
    if (vertical) {
        mm_instant_ui::object_add(object(layer), nullptr, object(vertical));
        box.vertical = vertical;
        connect_slider(layer, vertical, false);
    }
    // 005A0BDD tests the just-cleared horizontal member, not its argument.
    return layer;
}

Layer* ConstructTIScrollBox(Layer* layer, void*, const char* name, LayerEvent event,
                                       const Bitmap* source, const NativeRect* rect,
                                       const ButtonPoint* cell, int columns) {
    ConstructIOScrollBox(layer, nullptr, name, event, rect, cell, columns, nullptr, nullptr);
    auto& box = box_of(layer);
    auto& bitmap = background(layer);
    bitmap.rect = {BitmapVtable(), {0, 0, 0, 0}};
    bitmap.filename = {};
    bitmap.pixels = nullptr;
    volatile auto& flags = bitmap.flags;
    flags = flags & ~2U;
    flags = flags & ~1U;
    bitmap.remap = ::dk::palette_remaps;
    bitmap.remap_offset = 0;
    const auto& table = ti_vtable(box.vtable);
    box.vtable = table.data() + 2;
    box.rect.vtable = table.data();
    Bitmap temporary;
    temporary.flags = 0;
    AssignBitmap(&bitmap, nullptr, &temporary, source);
    DestroyBitmap(&temporary, nullptr);
    return layer;
}

void DestroyIOScrollBox(Layer* layer, void*) {
    auto& box = box_of(layer);
    delete_items(box.items);
    delete_items(box.auxiliary);
    DestroyIObj(layer, nullptr);
}

void DestroyTIScrollBox(Layer* layer, void*) {
    DestroyBitmap(&background(layer), nullptr);
    DestroyIOScrollBox(layer, nullptr);
}

Layer* DeleteIOScrollBox(Layer* layer, void*, unsigned flags) {
    DestroyIOScrollBox(layer, nullptr);
    if (flags & 1U) DeleteObject(layer);
    return layer;
}

Layer* DeleteTIScrollBox(Layer* layer, void*, unsigned flags) {
    DestroyTIScrollBox(layer, nullptr);
    if (flags & 1U) DeleteObject(layer);
    return layer;
}

void ScrollBoxAddVerticalSlider(Layer* layer, void*, Layer* slider) {
    auto& box = box_of(layer);
    auto& links = *reinterpret_cast<SliderLinks*>(slider);
    // 005A0620: formatted temporary uses the IString allocation domain and
    // keeps its own rounded-capacity allocation through attachment.
    auto* buffer = static_cast<char*>(AllocateObject(101));
    const auto length = static_cast<unsigned>(std::sprintf(buffer, original_data::str_006127B8, box.name.data));
    const auto quantum = string_quantum();
    const auto capacity = ((length + quantum + 1U) / quantum) * quantum;
    String name{static_cast<char*>(AllocateObject(capacity)), capacity, length};
    std::memcpy(name.data, buffer, length + 1U);
    DeleteObject(buffer);
    String assigned;
    AssignString(&links.base.name, nullptr, &assigned, name.data);
    DestroyString(&assigned);

    auto& rect = links.base.rect.coordinates;
    if (rect.x == 0 && rect.y == 0 && rect.height == 0 && rect.width == 0) {
        const auto& owner = box.rect.coordinates;
        const bool framed = (box.state & 0x200U) != 0;
        rect = {add(add(owner.x, owner.width), framed ? 6 : 0),
                sub(owner.y, framed ? 6 : 0), 12, add(owner.height, framed ? 12 : -1)};
    }
    connect_slider(layer, slider, true);
    mm_instant_ui::object_add(object(layer), nullptr, object(slider));
    box.vertical = slider;
    DestroyString(&name);
}

void ScrollBoxInit(Layer* layer, void*) {
    for (auto* item = box_of(layer).items.first; item; item = item->next) init_item(item);
}

void TIScrollBoxInit(Layer* layer, void*) {
    auto& bitmap = background(layer);
    reinterpret_cast<decltype(&InitializeBitmap)>(bitmap.rect.vtable[2])(&bitmap, nullptr);
    ScrollBoxInit(layer, nullptr);
}

void ScrollBoxAddItem(Layer* layer, void*, ScrollItem* item) {
    if (!item) return;
    prepare_item(layer, item);
    append(box_of(layer).items, item);
    added(layer, true);
}

void ScrollBoxInsertItem(Layer* layer, void*, ScrollItem* item) {
    if (!item) return;
    prepare_item(layer, item);
    auto& list = box_of(layer).items;
    auto* preceding = list.last;
    while (preceding && slot<ScrollItemCompare>(*preceding, 0x1C)(preceding, nullptr, item))
        preceding = preceding->previous;
    if (!preceding) {
        prepend(list, item);
    } else if (preceding == list.last) {
        append(list, item);
    } else {
        item->previous = preceding;
        item->next = preceding->next;
        preceding->next->previous = item;
        preceding->next = item;
        list.count = add(list.count, 1);
    }
    added(layer, false);
}

void ScrollBoxRemoveItem(Layer* layer, void*, ScrollItem* item) {
    auto& box = box_of(layer);
    // The native membership scan falls through to unlink even on a miss.
    unlink(box.items, item);
    delete_item(item);
    update_extent(box);
    const auto bottom = last_y(box);
    if (box.position.y > bottom) {
        box.position.y = std::max(bottom, 0);
        box.flags |= 0x200U;
    }
}

void ScrollBoxUnlinkItem(Layer* layer, void*, ScrollItem* item) {
    auto& box = box_of(layer);
    unlink(box.items, item);
    update_extent(box);
}

void ScrollBoxClear(Layer* layer, void*) {
    auto& box = box_of(layer);
    delete_items(box.items);
    box.position.x = box.position.y = 0;
    box.extent.x = box.extent.y = 0;
    box.flags |= 0x200U;
}

int ScrollBoxClearSelected(Layer* layer, void*) {
    int changed = 0;
    for (auto* item = box_of(layer).items.first; item; item = item->next) {
        if (item->flags & 1U) {
            item->flags = (item->flags & ~1U) | 4U;
            changed = 1;
        }
    }
    return changed;
}

void ScrollBoxGoToEnd(Layer* layer, void*) {
    auto& box = box_of(layer);
    box.position.y = std::max(last_y(box), 0);
    box.flags |= 0x200U;
}

ScrollItem* ScrollBoxRandomSelected(Layer* layer, void*) {
    return random_selected<ScrollItem*>(box_of(layer), [](ScrollItem* item, int) { return item; });
}

int ScrollBoxRandomSelectedIndex(Layer* layer, void*) {
    return random_selected<int>(box_of(layer), [](ScrollItem*, int index) { return index; });
}

void ScrollBoxSetSelectedItem(Layer* layer, void*, ScrollItem* item) {
    if (!item) return;
    auto& box = box_of(layer);
    int index = 0;
    for (auto* current = box.items.first; current; current = current->next, index = add(index, 1)) {
        if (current == item) {
            slot<decltype(&ScrollBoxSetSelectedIndex)>(box, 0x44)(layer, nullptr, index);
            return;
        }
    }
}

void ScrollBoxSetSelectedIndex(Layer* layer, void*, int index) {
    auto& box = box_of(layer);
    if (box.selected != index) {
        box.selected = index;
        box.flags |= 0x200U;
    }
}

void ScrollBoxSetDefault(Layer* layer, void*, ScrollItem* item) {
    box_of(layer).default_item = item;
}

void ScrollBoxRefresh(Layer* layer, void*) {
    if (!mm_instant_ui::object_is_hidden(object(layer), nullptr))
        slot<decltype(&ScrollBoxDraw)>(box_of(layer), 0x20)(layer, nullptr, nullptr);
}

void ScrollBoxSetIndexPosition(Layer* layer, void*, int index) {
    auto& box = box_of(layer);
    const auto x = mul(index, box.cell.x) % mul(box.columns, box.cell.y);
    const auto y = mul(index, box.cell.y) / box.columns;
    move_to(layer, x, y);
}

void ScrollBoxSetPosition(Layer* layer, void*, const NativePoint* point) {
    move_to(layer, point->x, point->y);
}

NativePoint* ScrollBoxPosition(Layer* layer, void*) {
    return &box_of(layer).position;
}

void ScrollBoxDrawBackground(Layer* layer, void*, const NativePoint* from, const NativePoint* to) {
    const auto& rect = box_of(layer).rect.coordinates;
    const GRAPH_CLIP_RECT clip{rect.x, rect.y, add(rect.width, 1), add(rect.height, 1)};
    const int bottom = sub(to->y, latin_font_mode() == 0 ? 1 : 0);
    fill(&clip, from->x, from->y, add(sub(to->x, from->x), 1), add(sub(bottom, from->y), 1), 0);
}

void TIScrollBoxDrawBackground(Layer* layer, void*, const NativePoint* from, const NativePoint* to) {
    const auto& rect = box_of(layer).rect.coordinates;
    const auto clip = MakeNativeRect({from->x, from->y, sub(to->x, from->x), sub(to->y, from->y)});
    DrawBitmapClipped(&background(layer), nullptr, rect.x, rect.y, &clip);
}

void ScrollBoxDrawOne(Layer* layer, void*, const NativeRect*, int index) {
    auto& box = box_of(layer);
    const auto rect = MakeNativeRect(box.rect.coordinates);
    const auto relative = MakeNativePoint(sub(mul(index % box.columns, box.cell.x), box.position.x),
                                          sub(mul(index / box.columns, box.cell.y), box.position.y));
    if (relative.x >= rect.coordinates.width || relative.y >= rect.coordinates.height) return;
    auto* item = item_at(box.items, index);
    const int state = draw_state(box, index);
    if (box.state & 0x100U) draw_cell_background(layer, relative.x, relative.y);
    if (!item) item = box.default_item;
    if (item) draw_item(item, relative, rect, state);
}

void ScrollBoxDraw(Layer* layer, void*, const NativeRect* clip) {
    auto& box = box_of(layer);
    const auto rect = MakeNativeRect(box.rect.coordinates);
    if (box.state & 0x200U) draw_frame(rect.coordinates);
    const int x = sub(0, box.position.x % box.cell.x);
    int first = add(mul(box.position.y / box.cell.y, box.columns), box.position.x / box.cell.x);
    auto* item = item_at(box.items, first);
    auto relative = MakeNativePoint(x, sub(0, box.position.y % box.cell.y));
    while (relative.y < box.rect.coordinates.height) {
        int column = 0;
        for (; relative.x < box.rect.coordinates.width && column < box.columns; ++column) {
            const int state = draw_state(box, add(first, column));
            const bool dirty = (box.flags & 0x200U) != 0;
            if ((box.state & 0x100U) && (dirty || (item && (item->flags & 4U))))
                draw_cell_background(layer, relative.x, relative.y);
            if (item) {
                if ((item->flags & 4U) || (box.flags & 0x200U)) {
                    draw_item(item, relative, rect, state);
                    item->flags &= ~4U;
                }
                item = item->next;
            } else if (box.default_item && (box.flags & 0x200U)) {
                draw_item(box.default_item, relative, rect, state);
            }
            relative.x = add(relative.x, box.cell.x);
        }
        relative.y = add(relative.y, box.cell.y);
        relative.x = x;
        const int after = add(first, column);
        first = add(first, box.columns);
        if (first != after) item = item_at(box.items, first);
    }
    mm_instant_ui::object_draw(object(layer), nullptr, reinterpret_cast<const mm_instant_ui::Rect*>(clip));
    box.flags &= ~0x200U;
}

void ScrollBoxObjectEvent(Layer* layer, void*, mm_instant_ui::Object*, int event,
                                    mm_instant_ui::Mouse*) {
    if (event == 0x0C) {
        box_of(layer).flags |= 0x200U;
        refresh(layer);
    }
}

const char* ScrollBoxStat(Layer* layer, void*) {
    const auto& box = box_of(layer);
    static char output[40]{};
    std::sprintf(output, original_data::str_0061279C, box.hovered, box.position.x, box.position.y,
                    box.items.count, static_cast<int>((box.state & 0xC0U) >> 6));
    return output;
}

} // namespace dk::mm_instant
