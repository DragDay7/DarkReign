#include "editor/me_controls.h"
#include <cstdio>

#include "core/dk_globals.h"
#include "menus/mm_instant_desktop_live.h"
#include "menus/mm_instant_shared_pages.h"

#include <algorithm>
#include <array>

namespace dk::me {
using namespace mm_instant;
using namespace mm_instant::transport;

struct LevelControl {
    Layer object;
    Bitmap bitmaps[4];
    int* level;
    int remembered_level;
    int minimum;
    int maximum;
    NativePoint origin;
    NativePoint step;
};
std::size_t LevelControlStorageSize() noexcept { return sizeof(LevelControl); }

namespace {
constexpr unsigned kSelected = 0x1000;
constexpr unsigned kHover = 0x400;

using Draw = void (*)(void*, void*, const NativeRect*);
using Event = void (*)(void*, void*, int, Mouse*);
using Update = void (*)(Object*, void*, Object**, int, Mouse*);
using Message = void (*)(Object*, void*, int, Mouse*, void*);

DesktopMouseState neutral_mouse() {
    DesktopMouseState state{};
    state.table = LiveDesktopConstructionServices().list_table;
    state.press_point_table = MakeNativePoint(0, 0).vtable;
    return state;
}

template<auto Delete, auto UpdateOverride = nullptr, auto DrawOverride = nullptr,
         auto InitOverride = nullptr, auto MessageOverride = nullptr, auto StatOverride = nullptr,
         auto RefreshOverride = nullptr>
void install_table(Layer* base) {
    // The source IObj table supplies the inherited methods and the two IRect slots.
    static const auto table = [base] {
        std::array<std::uintptr_t, RefreshOverride == nullptr ? 17 : 18> result{};
        std::copy_n(base->vtable - 2, 17, result.begin());
        result[2] = reinterpret_cast<std::uintptr_t>(Delete);
        if constexpr (UpdateOverride != nullptr) result[2 + 0x14 / 4] = reinterpret_cast<std::uintptr_t>(UpdateOverride);
        if constexpr (DrawOverride != nullptr) result[2 + 0x20 / 4] = reinterpret_cast<std::uintptr_t>(DrawOverride);
        if constexpr (InitOverride != nullptr) result[2 + 0x24 / 4] = reinterpret_cast<std::uintptr_t>(InitOverride);
        if constexpr (MessageOverride != nullptr) result[2 + 0x18 / 4] = reinterpret_cast<std::uintptr_t>(MessageOverride);
        if constexpr (StatOverride != nullptr) result[2 + 0x28 / 4] = reinterpret_cast<std::uintptr_t>(StatOverride);
        if constexpr (RefreshOverride != nullptr) result[2 + 0x3C / 4] = reinterpret_cast<std::uintptr_t>(RefreshOverride);
        return result;
    }();
    base->vtable = table.data() + 2;
    base->rect.vtable = table.data();
}

void send(Object* target, int message, Mouse* mouse) {
    method<Message>(target, 0x18)(target, nullptr, message, mouse, nullptr);
}

Object* first_child(ME_MENU_BAR* bar) { return reinterpret_cast<Object*>(bar->object.child); }
Object* next_sibling(Object* object) { return reinterpret_cast<Object*>(reinterpret_cast<Layer*>(object)->next); }

bool drawable(const Bitmap& bitmap) {
    return bitmap.pixels || (bitmap.flags & 2U);
}

void redraw(LevelControl* control) {
    method<Draw>(control, 0x20)(control, nullptr, nullptr);
}

void level_event(LevelControl* control, int event, Mouse* mouse) {
    method<Event>(control, 4)(control, nullptr, event, mouse);
}
}

ME_MENU_BAR* ConstructMenuBar(ME_MENU_BAR* bar, void*, const char* name, LayerEvent event) {
    auto* base = ConstructIObj(reinterpret_cast<Layer*>(bar), nullptr, name, event);
    install_table<DeleteMenuBar, UpdateMenuBar, nullptr, nullptr, nullptr, nullptr, RefreshMenuBar>(base);
    bar->object.flags &= ~0x10000U;
    bar->active = nullptr;
    bar->position = nullptr;
    bar->toggle = 1;
    return bar;
}

ME_MENU_BAR* DeleteMenuBar(ME_MENU_BAR* bar, void*, unsigned flags) {
    DestroyIObj(reinterpret_cast<Layer*>(bar), nullptr);
    if (flags & 1U) DeleteObject(bar);
    return bar;
}

void SetMenuBarToggle(ME_MENU_BAR* bar, void*, int toggle) {
    bar->toggle = (bar->toggle & ~1) | (toggle != 0);
}

void UpdateMenuBarPosition(ME_MENU_BAR* bar, void*) {
    if (!bar->position) return;
    int position = 0;
    for (auto* child = first_child(bar); child; child = next_sibling(child), ++position) {
        if (child == bar->active) {
            *bar->position = position;
            return;
        }
    }
    *bar->position = -1;
}

void UpdateMenuBar(ME_MENU_BAR* bar, void*, Object** route, int event, Mouse* mouse) {
    auto* child = *route;
    if (!child) return;
    method<Update>(child, 0x14)(child, nullptr, route - 1, event, mouse);
    if (!(reinterpret_cast<Layer*>(child)->flags & kSelected) || child == bar->active) return;
    if (bar->active) send(static_cast<Object*>(bar->active), 1, mouse);
    bar->active = child;
    UpdateMenuBarPosition(bar, nullptr);
    method<Event>(bar, 4)(bar, nullptr, 0xC, mouse);
}

void SetMenuBarActive(ME_MENU_BAR* bar, void*, Object* active) {
    auto state = neutral_mouse();
    auto* mouse = reinterpret_cast<Mouse*>(&state);
    if (bar->active) send(static_cast<Object*>(bar->active), 1, mouse);
    bar->active = active;
    if (active) send(active, 2, mouse);
    UpdateMenuBarPosition(bar, nullptr);
}

void RefreshMenuBar(ME_MENU_BAR* bar, void*) {
    const int target = *bar->position;
    auto* child = target < 0 ? nullptr : first_child(bar);
    for (int position = 0; child && position < target; ++position) child = next_sibling(child);
    if (child || target == -1) {
        auto state = neutral_mouse();
        auto* mouse = reinterpret_cast<Mouse*>(&state);
        if (bar->active) send(static_cast<Object*>(bar->active), 1, mouse);
        bar->active = child;
        if (child) send(child, 4, mouse);
    } else {
        bar->active = nullptr;
    }
    if (!mm_instant_ui::object_is_hidden(reinterpret_cast<Object*>(bar), nullptr)) {
        method<Draw>(bar, 0x20)(bar, nullptr, nullptr);
    }
}

Layer* ConstructZone(Layer* zone, void*, const char* name, LayerEvent event, const NativeRect* bounds) {
    ConstructIObj(zone, nullptr, name, event);
    install_table<DeleteZone>(zone);
    zone->rect.coordinates = bounds->coordinates;
    return zone;
}

Layer* DeleteZone(Layer* zone, void*, unsigned flags) {
    DestroyIObj(zone, nullptr);
    if (flags & 1U) DeleteObject(zone);
    return zone;
}

LevelControl* ConstructLevel(LevelControl* control, void*, const char* name, LayerEvent event) {
    auto* base = ConstructIObj(reinterpret_cast<Layer*>(control), nullptr, name, event);
    install_table<DeleteLevel, UpdateLevel, DrawLevel, InitializeLevel, MessageLevel, LevelStatus>(base);
    for (auto& bitmap : control->bitmaps) {
        bitmap.rect = {BitmapVtable(), {}};
        bitmap.filename = {};
        bitmap.pixels = nullptr;
        bitmap.flags &= ~3U;
        bitmap.remap = ::dk::palette_remaps;
        bitmap.remap_offset = 0;
    }
    control->origin.vtable = MakeNativePoint(0, 0).vtable;
    control->step.vtable = control->origin.vtable;
    return control;
}

LevelControl* ConstructBoundLevel(LevelControl* control, void*, const char* name, LayerEvent event,
                                             const NativeRect* bounds, const Bitmap* normal, const Bitmap* hover,
                                             const Bitmap* selected, const Bitmap* fill, int minimum, int maximum,
                                             int* level, const NativePoint* origin, const NativePoint* step) {
    ConstructLevel(control, nullptr, name, event);
    control->object.rect.coordinates = bounds->coordinates;
    const Bitmap* const bitmaps[]{normal, hover, selected, fill};
    for (int i = 0; i < 4; ++i) {
        Bitmap result;
        AssignBitmap(&control->bitmaps[i], nullptr, &result, bitmaps[i]);
        DestroyBitmap(&result, nullptr);
    }
    control->minimum = minimum;
    control->maximum = maximum;
    control->level = level;
    control->origin.x = origin->x;
    control->origin.y = origin->y;
    control->step.x = step->x;
    control->step.y = step->y;
    control->remembered_level = *level;
    control->object.flags |= 0x20U;
    return control;
}

LevelControl* DeleteLevel(LevelControl* control, void*, unsigned flags) {
    for (int index = 3; index >= 0; --index) DestroyBitmap(&control->bitmaps[index], nullptr);
    DestroyIObj(reinterpret_cast<Layer*>(control), nullptr);
    if (flags & 1U) DeleteObject(control);
    return control;
}

void DrawLevel(LevelControl* control, void*, const NativeRect* clip) {
    const auto& bounds = control->object.rect.coordinates;
    const auto flags = control->object.flags;
    auto& bitmaps = control->bitmaps;
    if (drawable(bitmaps[0]) && drawable(bitmaps[1]) && drawable(bitmaps[2]) && bounds.width && bounds.height) {
        if (flags & kSelected) {
            const int value = *control->level;
            const auto point = MakeNativePoint(bounds.x + control->origin.x + control->step.x * value,
                                               bounds.y + control->origin.y + control->step.y * value);
            DrawBitmap(&bitmaps[2], nullptr, bounds.x, bounds.y);
            if (drawable(bitmaps[3])) {
                const int fill = *control->level - control->minimum;
                const auto& source = bitmaps[3].rect.coordinates;
                const auto size = MakeNativePoint(source.width, source.height);
                const auto offset = MakeNativePoint(control->step.x * fill, control->step.y * fill);
                DrawBitmapSubrect(&bitmaps[3], nullptr, &point, &size, &offset);
            }
        } else {
            DrawBitmap(&bitmaps[(flags & kHover) != 0], nullptr, bounds.x, bounds.y);
        }
    }
    mm_instant_ui::object_draw(reinterpret_cast<Object*>(control), nullptr,
                              reinterpret_cast<const mm_instant_ui::Rect*>(clip));
}

void InitializeLevel(LevelControl* control, void*) {
    for (auto& bitmap : control->bitmaps) {
        method<void (*)(Bitmap*, void*)>(&bitmap, 8)(&bitmap, nullptr);
    }
}

void MessageLevel(LevelControl* control, void*, int message, Mouse* mouse, void*) {
    auto& flags = control->object.flags;
    if (message == 1 && (flags & kSelected)) {
        flags &= ~kSelected;
        redraw(control);
        level_event(control, 0x12, mouse);
    } else if (message == 2 && !(flags & kSelected)) {
        flags |= kSelected;
        redraw(control);
        level_event(control, 0x11, mouse);
    }
}

void UpdateLevel(LevelControl* control, void*, Object** route, int event, Mouse* mouse) {
    if (auto* child = *route) {
        method<Update>(child, 0x14)(child, nullptr, route - 1, event, mouse);
        return;
    }
    auto& flags = control->object.flags;
    if (event == 1 || event == 2) {
        flags = event == 1 ? flags | kHover : flags & ~kHover;
        redraw(control);
        return;
    }
    const auto& point = *reinterpret_cast<const DesktopMouseState*>(mouse);
    if ((event != 3 && event != 9) || !(point.buttons & 1U)) return;
    if (!(flags & kSelected)) {
        flags |= kSelected;
        *control->level = control->remembered_level;
        redraw(control);
        return;
    }
    const auto& bounds = control->object.rect.coordinates;
    int value;
    if (control->step.y) {
        const int y = point.y - bounds.y - control->origin.y;
        value = (y + control->step.y) / control->step.y;
    } else if (control->step.x) {
        value = (point.x - bounds.x - control->step.x / 2) / control->step.x;
    } else {
        return;
    }
    if (value < control->minimum) value = control->minimum;
    else if (value > control->maximum) value = control->maximum;
    control->remembered_level = value;
    if (*control->level == value) return;
    *control->level = value;
    redraw(control);
    level_event(control, 0xC, mouse);
}

const char* LevelStatus(LevelControl* control, void*) {
    static char text_buffer[32]{};
    std::sprintf(
        text_buffer, original_data::str_006130D4, *control->level);
    return text_buffer;
}
}
