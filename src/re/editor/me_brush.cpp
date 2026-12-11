#include "editor/me_brush.h"

#include "render/backbuf.h"
#include "render/cursor.h"
#include "core/dk_globals.h"
#include "render/graph.h"
#include "editor/me.h"

#include <algorithm>
#include <initializer_list>

namespace dk::me_brush {
namespace {
using mm_instant::NativePoint;

template<class... Args>
void no_action(ME_BRUSH*, void*, Args...) {}

template<class... Args>
int no_hit(ME_BRUSH*, void*, Args...) { return 0; }

constexpr unsigned focus = 1;
constexpr unsigned scrolling = 2;


MeBigMap* big_map() {
    return &editor_big_map;
}

void desktop_capture(unsigned slot) {
    auto* desktop = me_editor_prefix().desktop;
    const auto* table = *static_cast<const std::uintptr_t**>(desktop);
    reinterpret_cast<void (*)(void*, void*)>(table[slot / 4])(desktop, nullptr);
}

NativePoint screen_to_map(const MeMouse* mouse) {
    NativePoint result;
    Me_ScreenToMap(&result, &mouse->position);
    return result;
}

void track(ME_BRUSH* brush, const MeMouse* mouse) {
    const auto point = screen_to_map(mouse);
    brush->current.x = point.x;
    brush->current.y = point.y;
}

void begin(ME_BRUSH* brush, const MeMouse* mouse) {
    track(brush, mouse);
    brush->anchor.x = brush->current.x;
    brush->anchor.y = brush->current.y;
}

void finish(ME_BRUSH* brush, const MeMouse* mouse, bool released) {
    switch (brush->state) {
    case 1:
        dispatch(brush, 0x38);
        break;
    case 2:
    case 3:
    case 4:
        track(brush, mouse);
        dispatch(brush, 0x64);
        dispatch(brush, 0, 0);
        break;
    case 5:
        track(brush, mouse);
        dispatch(brush, 0, 0);
        if (released) {
            dispatch(brush, 0xC0);
            dispatch(brush, 0x38);
        }
        break;
    }
}
} // namespace

const BrushTable& BaseTable() {
    // Native table 005B26B0. Empty slots still have their own stack signatures.
    static const auto table = [] {
        BrushTable result;
        result.fill(reinterpret_cast<std::uintptr_t>(no_action<>));
        const auto assign = [&result](unsigned slot, auto method) {
            result[slot / 4] = reinterpret_cast<std::uintptr_t>(method);
        };
        assign(0x00, NewState);
        for (unsigned slot : {0x04U, 0x08U, 0x0CU}) assign(slot, no_hit<>);
        assign(0x10, me::PaintingCursor);
        assign(0x14, me::MovingCursor);
        assign(0x18, me::PickCursor);
        assign(0x1C, me::DragCursor);
        for (unsigned slot : {0x20U, 0x60U, 0xA8U, 0xACU}) assign(slot, no_action<void*>);
        assign(0x24, Display);
        assign(0x30, GotFocus);
        assign(0x34, LostFocus);
        assign(0x44, UpdateCursor);
        assign(0x48, LeftDown);
        assign(0x4C, LeftUp);
        assign(0x50, RightDown);
        assign(0x54, RightUp);
        assign(0x58, Moved);
        assign(0x5C, Unselect);
        assign(0x6C, no_action<void*, void*>);
        for (unsigned slot : {0x74U, 0x7CU, 0x80U}) assign(slot, no_hit<void*>);
        assign(0xBC, no_action<int, int, int, int>);
        return result;
    }();
    return table;
}

void ConstructBase(ME_BRUSH& brush, const BrushTable& table) {
    brush.table = table.data();
    brush.flags &= ~3U;
    brush.state = 0;
    brush.field_10 = 0;
    brush.anchor.table = brush.current.table = mm_instant::MakeNativePoint(0, 0).vtable;
    brush.bounds.table = mm_instant::MakeNativeRect({}).vtable;
}

void NewState(ME_BRUSH* brush, void*, int state) {
    brush->state = state;
    dispatch(brush, 0x44);
}

void UpdateCursor(ME_BRUSH* brush, void*) {
    unsigned slot;
    if (!(brush->flags & focus)) slot = 4;
    else if (brush->flags & scrolling) slot = 0x1C;
    else {
        constexpr unsigned slots[]{4, 0x10, 8, 0xC, 0, 0x14, 0x18};
        if (static_cast<unsigned>(brush->state) >= 7 || brush->state == 4) return;
        slot = slots[brush->state];
    }
    Cursor_SetCursor(dispatch<int>(brush, slot));
}

void LostFocus(ME_BRUSH* brush, void*, const MeMouse* mouse) {
    finish(brush, mouse, false);
    brush->flags &= ~focus;
    dispatch(brush, 0x44);
}

void GotFocus(ME_BRUSH* brush, void*) {
    brush->flags |= focus;
    dispatch(brush, 0x44);
}

void Unselect(ME_BRUSH* brush, void*, int) {
    if (brush->state != 1) return;
    dispatch(brush, 0, 0);
    if (brush->flags & focus) dispatch(brush, 0x30);
}

void RightDown(ME_BRUSH* brush, void*, const MeMouse* mouse) {
    if (brush->flags & scrolling) return;
    desktop_capture(8);
    brush->field_10 = static_cast<int>(mouse->time);
    brush->flags |= scrolling;
    dispatch(brush, 0x44);
}

void RightUp(ME_BRUSH* brush, void*, const MeMouse* mouse) {
    if (!(brush->flags & scrolling)) return;
    brush->flags &= ~scrolling;
    desktop_capture(0xC);
    if (mouse->time - static_cast<unsigned>(brush->field_10) < 220U) dispatch(brush, 0x5C, 1);
    dispatch(brush, 0x44);
}

void LeftDown(ME_BRUSH* brush, void*, const MeMouse* mouse) {
    if (brush->flags & scrolling) return;
    if (brush->state == 1) {
        begin(brush, mouse);
        dispatch(brush, 0x20, mouse);
        return;
    }
    if (brush->state == 6) {
        dispatch(brush, 0x60, mouse);
        return;
    }
    if (brush->state != 0) return;

    const auto modifiers = static_cast<unsigned>(mouse->modifiers);
    if (modifiers & 4U) {
        dispatch(brush, 0, 4);
        begin(brush, mouse);
        dispatch(brush, 0x68);
    } else if (modifiers & 8U) {
        dispatch(brush, 0x60, mouse);
    } else if (modifiers & 3U) {
        begin(brush, mouse);
        dispatch(brush, 0, 3);
        dispatch(brush, 0x68);
    } else if (dispatch<int>(brush, 0x74, mouse)) {
        dispatch(brush, 0, 5);
        begin(brush, mouse);
    } else {
        dispatch(brush, 0x5C, 0);
        begin(brush, mouse);
        dispatch(brush, 0, 2);
        dispatch(brush, 0x68);
    }
}

void LeftUp(ME_BRUSH* brush, void*, const MeMouse* mouse) {
    if (!(brush->flags & scrolling)) finish(brush, mouse, true);
}

void Moved(ME_BRUSH* brush, void*, const MeMouse* mouse) {
    const bool panning = (brush->flags & scrolling) != 0;
    if (panning) MeBigMap_Scroll(big_map(), nullptr, mouse);
    if (!(mouse->buttons & 1U)) return;

    switch (brush->state) {
    case 1:
        if (!panning) {
            track(brush, mouse);
            dispatch(brush, 0x20, mouse);
        }
        break;
    case 2:
    case 3:
    case 4:
        track(brush, mouse);
        dispatch(brush, 0x68);
        break;
    case 5: {
        auto delta = mm_instant::MakeNativePoint(0, 0);
        if (!panning) {
            brush->current.x = brush->anchor.x;
            brush->current.y = brush->anchor.y;
            const auto point = screen_to_map(mouse);
            brush->anchor.x = point.x;
            brush->anchor.y = point.y;
            delta.x = point.x - brush->current.x;
            delta.y = point.y - brush->current.y;
        }
        const auto point = screen_to_map(mouse);
        dispatch(brush, 0x6C, &delta, &point);
        break;
    }
    case 6:
        if (!panning) dispatch(brush, 0x60, mouse);
        break;
    }
}

GRAPH_CLIP_RECT DragBounds(const ME_BRUSH& brush) {
    return {(std::min)(brush.anchor.x, brush.current.x), (std::min)(brush.anchor.y, brush.current.y),
            (std::max)(brush.anchor.x, brush.current.x) - (std::min)(brush.anchor.x, brush.current.x) + 1,
            (std::max)(brush.anchor.y, brush.current.y) - (std::min)(brush.anchor.y, brush.current.y) + 1};
}

void DrawDragOutline(const ME_BRUSH& brush, int color) {
    auto rect = DragBounds(brush);
    if (rect.width <= 4 && rect.height <= 4) return;
    rect.x -= ::dk::view_pixel_origin.x;
    rect.y += 32 - ::dk::view_pixel_origin.y;
    const GRAPH_CLIP_RECT clip{brush.bounds.x, brush.bounds.y, brush.bounds.width, brush.bounds.height};
    Graph_BmpHollowBox(Backbuf_GetBackbuffer(), &clip, nullptr, rect.x, rect.y, rect.width + 1, rect.height + 1, color);
}

void Display(ME_BRUSH* brush, void*, const MeMouse*) {
    if (big_map()->zoom == 1 && brush->state >= 2 && brush->state <= 4) DrawDragOutline(*brush, 15);
}

NativePoint* CopyPoint(NativePoint* result, void*, const NativePoint* source) {
    *result = mm_instant::MakeNativePoint(source->x, source->y);
    return result;
}

} // namespace dk::me_brush
