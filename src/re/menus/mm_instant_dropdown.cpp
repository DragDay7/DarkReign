#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_scrolltext.h"
#include "core/dk_globals.h"

#include "render/backbuf.h"
#include "platform/dk_platform.h"
#include "render/graph.h"

#include <algorithm>
#include <array>
#include <bit>

namespace dk::mm_instant {
namespace {

inline auto& frame_colors() noexcept { return ::dk::interface_frame_palette; }

DropDown& dropdown(Layer* layer) {
    return *reinterpret_cast<DropDown*>(layer);
}

auto& flags(Layer* layer) {
    return layer->flags;
}

auto* first_item(Layer* layer) {
    return dropdown(layer).scrollbox.items.first;
}

auto& table_at(Layer* layer) {
    return layer->vtable;
}

template<class Fn>
std::uintptr_t address(Fn fn) {
    return reinterpret_cast<std::uintptr_t>(fn);
}

const std::uintptr_t* vtable(const std::uintptr_t* base) {
    // 005B39F8 IRect pair, 005B3A00 primary table (30 slots).
    static const auto table = [base] {
        std::array<std::uintptr_t, 32> result;
        std::copy_n(base - 2, 31, result.data());
        result[2] = address(DeleteTIScrollDropDown);
        result[7] = address(mm_instant_ui::dropdown_update);
        result[10] = address(DrawTIScrollDropDown);
        result[11] = address(InitTIScrollDropDown);
        result[19] = address(DropDownSetSelectedIndex);
        result[21] = address(DropDownAddItem);
        result[22] = address(DropDownInsertItem);
        result[23] = address(DropDownRemoveItem);
        result[31] = address(DropDownSetSelectionValue);
        return result;
    }();
    return table.data() + 2;
}

void init_bitmap(Bitmap& bitmap) {
    bitmap.rect = {BitmapVtable(), {0, 0, 0, 0}};
    bitmap.filename = {};
    bitmap.pixels = nullptr;
    volatile auto& bitmap_flags = bitmap.flags;
    bitmap_flags = bitmap_flags & ~2U;
    bitmap_flags = bitmap_flags & ~1U;
    bitmap.remap = ::dk::palette_remaps;
    bitmap.remap_offset = 0;
}

int add(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}

int sub(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
}

struct Frame { int left, top, right, bottom; };

Frame inset(Frame frame, int amount) {
    return {add(frame.left, amount), add(frame.top, amount),
            sub(frame.right, amount), sub(frame.bottom, amount)};
}

Frame frame_of(const LayerRect& rect) {
    return {rect.x, rect.y, add(rect.x, rect.width), add(rect.y, rect.height)};
}

TILE_BITMAP* backbuffer() {
    return ::dk::Backbuf_GetBackbuffer();
}

// 005A89A0, modes 0, 1 and 2 as called from the dropdown.
void bevel(Frame frame, int mode, bool filled) {
    const auto* colors = frame_colors();
    const int first = colors[mode == 0 ? 0 : 2];
    const int last = colors[mode == 0 ? 2 : 0];
    const int center = colors[mode == 2 ? 4 : 1];
    const auto line = &::dk::Graph_BmpLine;
    line(backbuffer(), nullptr, nullptr, frame.left, frame.top, frame.right, frame.top, first);
    line(backbuffer(), nullptr, nullptr, frame.left, frame.top, frame.left, frame.bottom, first);
    line(backbuffer(), nullptr, nullptr, frame.right, frame.top, frame.right, frame.bottom, last);
    line(backbuffer(), nullptr, nullptr, frame.left, frame.bottom, frame.right, frame.bottom, last);
    if (filled) {
        ::dk::Graph_BmpFilledBox(
            backbuffer(), nullptr, nullptr, add(frame.left, 1), add(frame.top, 1),
            sub(sub(frame.right, frame.left), 1), sub(sub(frame.bottom, frame.top), 1), center);
    }
}

// 005A8AF0.
void draw_button(const LayerRect& rect, bool open, bool focused) {
    const auto frame = frame_of(rect);
    const auto color = frame_colors()[focused ? (open ? 7 : 6) : 5];
    ::dk::Graph_BmpHollowBox(
        backbuffer(), nullptr, nullptr, rect.x, rect.y, add(rect.width, 1), add(rect.height, 1), color);
    bevel(inset(frame, 1), open ? 1 : 0, false);
    bevel(inset(frame, 2), open ? 1 : 0, true);
}

void update_height(Layer* layer) {
    dropdown(layer).open_rect.coordinates.height = dropdown(layer).scrollbox.extent.y;
}

} // namespace

Layer* ConstructTIScrollDropDown(Layer* layer, void*, const char* name, LayerEvent event,
                                            const Bitmap* closed, const Bitmap* closed_focus,
                                            const Bitmap* open, const Bitmap* open_focus,
                                            const NativeRect* closed_rect, const NativeRect* open_rect,
                                            const ButtonPoint* cell, int columns) {
    // 005AEE72 passes its not-yet-filled closed member. The four base geometry
    // words are overwritten before the constructor returns; no call reads
    // those intermediate words.
    ConstructIOScrollBox(layer, nullptr, name, event, closed_rect, cell, columns, nullptr, nullptr);
    auto& control = dropdown(layer);
    for (auto& bitmap : control.bitmaps) init_bitmap(bitmap);
    control.closed_rect.vtable = MakeNativeRect({}).vtable;
    control.open_rect.vtable = control.closed_rect.vtable;
    const auto* table = vtable(table_at(layer));
    table_at(layer) = table;
    layer->rect.vtable = table - 2;

    const Bitmap* sources[]{closed, closed_focus, open, open_focus};
    for (unsigned i = 0; i < 4 && closed; ++i) {
        Bitmap temporary;
        temporary.flags = 0;
        AssignBitmap(&control.bitmaps[i], nullptr, &temporary, sources[i]);
        DestroyBitmap(&temporary, nullptr);
    }
    control.closed_rect.coordinates = closed_rect->coordinates;
    control.open_rect.coordinates = open_rect->coordinates;
    control.state &= ~1U;
    control.open_rect.coordinates.height = 5;
    flags(layer) |= 0x100U;
    control.selected = nullptr;
    layer->rect.coordinates = control.closed_rect.coordinates;
    return layer;
}

Layer* ConstructPlainTIScrollDropDown(Layer* layer, void*, const char* name, LayerEvent event,
                                                 const NativeRect* closed, const NativeRect* open,
                                                 const ButtonPoint* cell, int columns) {
    return ConstructTIScrollDropDown(layer, nullptr, name, event, nullptr, nullptr, nullptr, nullptr,
                                     closed, open, cell, columns);
}

void InitTIScrollDropDown(Layer* layer, void*) {
    for (auto& bitmap : dropdown(layer).bitmaps) {
        reinterpret_cast<decltype(&InitializeBitmap)>(bitmap.rect.vtable[2])(&bitmap, nullptr);
    }
}

void DrawTIScrollDropDown(Layer* layer, void*, const NativeRect*) {
    if ((flags(layer) & 0x2200U) != 0x2200U) return;
    const auto& control = dropdown(layer);
    const bool open = (control.state & 1U) != 0;
    const bool focused = (flags(layer) & 0x400U) != 0;
    const auto& bitmap = control.bitmaps[(open ? 2 : 0) + (focused ? 1 : 0)];
    const auto& closed_rect = control.closed_rect.coordinates;
    if (bitmap.pixels || (bitmap.flags & 2U)) {
        DrawBitmap(&bitmap, nullptr, closed_rect.x, closed_rect.y);
    } else {
        draw_button(closed_rect, open, focused);
    }

    if (auto* selected = control.selected) {
        const auto offset = MakeNativePoint(0, sub(closed_rect.height / 2, selected->rect.coordinates.height / 2));
        const auto state = 4 | ((control.state & 1U) ? 2 : 0) | ((flags(layer) & 0x400U) ? 1 : 0);
        reinterpret_cast<ScrollItemDraw>(selected->vtable[2])(selected, nullptr, &offset, &control.closed_rect, state);
    }
    if (control.state & 1U) {
        bevel(inset(frame_of(control.open_rect.coordinates), -2), 2, true);
        ScrollBoxDraw(layer, nullptr, nullptr);
    }
}

void DestroyTIScrollDropDown(Layer* layer, void*) {
    auto& bitmaps = dropdown(layer).bitmaps;
    for (unsigned i = 4; i != 0; --i) DestroyBitmap(&bitmaps[i - 1], nullptr);
    DestroyIOScrollBox(layer, nullptr);
}

Layer* DeleteTIScrollDropDown(Layer* layer, void*, unsigned delete_flags) {
    DestroyTIScrollDropDown(layer, nullptr);
    if (delete_flags & 1U) DeleteObject(layer);
    return layer;
}

void DropDownAddItem(Layer* layer, void*, ScrollItem* item) {
    auto& control = dropdown(layer);
    if (!control.selected) control.selected = item;
    ScrollBoxAddItem(layer, nullptr, item);
    update_height(layer);
}

void DropDownInsertItem(Layer* layer, void*, ScrollItem* item) {
    auto& control = dropdown(layer);
    if (!control.selected) control.selected = item;
    ScrollBoxInsertItem(layer, nullptr, item);
    update_height(layer);
}

void DropDownRemoveItem(Layer* layer, void*, ScrollItem* item) {
    auto& control = dropdown(layer);
    const bool was_selected = control.selected == item;
    ScrollBoxRemoveItem(layer, nullptr, item);
    update_height(layer);
    if (was_selected) control.selected = first_item(layer);
}

void DropDownSetSelectedIndex(Layer* layer, void*, int index) {
    flags(layer) |= 0x200U;
    dropdown(layer).scrollbox.selected = index;
    auto* item = first_item(layer);
    while (item && index != 0) {
        item = item->next;
        index = sub(index, 1);
    }
    dropdown(layer).selected = item;
}

void DropDownSetSelectionValue(Layer* layer, void*, int value) {
    int index = 0;
    for (auto* item = first_item(layer); item; item = item->next, index = add(index, 1)) {
        // The dropdown traverses TIScrollDropText rows and compares their
        // selection word, not the displayed string or the row index.
        if (reinterpret_cast<const ScrollDropText*>(item)->selection == value) {
            const auto target = reinterpret_cast<decltype(&DropDownSetSelectedIndex)>(table_at(layer)[0x44 / 4]);
            target(layer, nullptr, index);
            return;
        }
    }
}

} // namespace dk::mm_instant
