#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_entry.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "menus/mm_instant_io.h"
#include <cstdio>

#include "render/backbuf.h"
#include "platform/dk_platform.h"
#include "core/dk_structs.h"
#include "render/graph.h"
#include "core/mlstring.h"
#include "menus/mm_instant_layers.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_ui.h"

#include <algorithm>
#include <bit>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace dk::mm_instant {

void InitializeIOEditLanguage(const char* (*lookup)(const char*, int, const char*)) {
    constexpr struct {
        const char* key;
        const char* fallback;
        const char* EditCharacterSets::* output;
    } entries[]{
        {original_data::str_006127DC, original_data::str_006127D0, &EditCharacterSets::digits},
        {original_data::str_006127EC, original_data::str_006127E8, &EditCharacterSets::space},
        {original_data::str_006127FC, original_data::str_006127F8, &EditCharacterSets::period},
        {original_data::str_00612824, original_data::str_00612804, &EditCharacterSets::punctuation},
        {original_data::str_00612840, original_data::str_00612830, &EditCharacterSets::hexadecimal},
        {original_data::str_00612864, original_data::str_00612848, &EditCharacterSets::lowercase},
        {original_data::str_0061288C, original_data::str_00612870, &EditCharacterSets::uppercase},
        {original_data::str_006128A0, original_data::str_00612898, &EditCharacterSets::word_break},
        {original_data::str_006128B0, original_data::str_006128AC, &EditCharacterSets::backslash},
        {original_data::str_006128C0, original_data::str_006128BC, &EditCharacterSets::colon},
    };
    for (const auto& entry : entries) {
        character_sets.*entry.output = lookup(entry.key, 1, entry.fallback);
    }
}

namespace {

template<class Function>
Function virtual_slot(void* object, std::size_t offset) {
    const auto* vtable = *static_cast<const std::uintptr_t* const*>(object);
    return reinterpret_cast<Function>(vtable[offset / 4]);
}

using DesktopOperation = void (*)(Desktop*, void*);
using DesktopLayerOperation = void (*)(Desktop*, void*, Layer*);
using DesktopDrawOperation = void (*)(Desktop*, void*, Layer*, const mm_instant_ui::Rect*);
using LayerDrawOperation = void (*)(Layer*, void*, const mm_instant_ui::Rect*);

using MouseState = DesktopMouseState;

MouseState& mouse_state(Desktop* desktop) { return desktop->mouse; }
Mouse* mouse_argument(Desktop* desktop) { return reinterpret_cast<Mouse*>(&mouse_state(desktop)); }

void copy_mouse_fields(MouseState& destination, const MouseState& source) {
    destination.x = source.x;
    destination.y = source.y;
    destination.motion = source.motion;
    destination.buttons = source.buttons;
    destination.modifiers = source.modifiers;
}

int wrap_add(int base, int delta) {
    return std::bit_cast<int>(static_cast<unsigned>(base) + static_cast<unsigned>(delta));
}

std::uint32_t& layer_flags(Layer* layer) {
    return layer->flags;
}

struct ScopedString {
    String value{};
    ~ScopedString() { DestroyString(&value); }
};

struct ScopedBitmap {
    Bitmap value{};
    ~ScopedBitmap() { DestroyString(&value.filename); }
};

// IString copy construction (005A0220), also the result copy at the
// fresh-destination branch of IString assignment (005A0380).
void copy_string(String& destination, const String& source) {
    if (!source.data) {
        destination = {};
        return;
    }
    destination.capacity = source.capacity;
    destination.length = source.length;
    destination.data = static_cast<char*>(AllocateObject(source.capacity));
    std::memcpy(destination.data, source.data, source.length + 1U);
}

void assign_bitmap(Bitmap& destination, const Bitmap& source,
                   const DesktopConstructionServices& services) {
    // TIBitmap assignment (004E5D40) returns a distinct, by-value bitmap.
    destination.rect.coordinates = source.rect.coordinates;
    {
        ScopedString result;
        copy_string(destination.filename, source.filename);
        copy_string(result.value, destination.filename);
    }
    destination.pixels = source.pixels;
    destination.flags = (destination.flags & ~3U) | (source.flags & 3U);
    destination.remap = source.remap;
    destination.remap_offset = source.remap_offset;

    ScopedBitmap returned;
    auto& result = returned.value;
    result.rect.vtable = services.bitmap_base_table;
    result.rect.coordinates = destination.rect.coordinates;
    copy_string(result.filename, destination.filename);
    result.pixels = destination.pixels;
    result.flags = destination.flags & 3U;
    result.remap = destination.remap;
    result.remap_offset = destination.remap_offset;
    result.rect.vtable = services.bitmap_table;
}

// IOEdit::setupmultilanguage (005A33C0) is called by the IDesktop
// constructor, before the derived state or its asset directory is published.
void init_edit_text(const DesktopConstructionServices& services) {
    InitializeIOEditLanguage(services.lookup_text);
}

void construct_interface(Desktop* desktop, const char* name,
                         const DesktopConstructionServices& services) {
    *desktop = {};
    desktop->table = services.interface_table;
    desktop->name = name;
    for (auto* mouse : {&desktop->mouse, &desktop->previous_mouse, &desktop->drag_mouse}) {
        mouse->table = services.list_table;
        mouse->press_point_table = services.list_base_table;
    }
    auto& flags = desktop->flags;
    flags = (flags & ~7U) | 1U;
    ::dk::g_desktop_default_flags = 0x36200;
    ::dk::mm_instant::active_native_desktop = desktop;
    desktop->repeat_delay = 300;
    desktop->repeat_period = 75;
    flags = (flags & ~0x18U) | 8U;
    init_edit_text(services);
}

int load_bitmap_palette(std::uint8_t** palette, const char* name, const char* directory,
                        const DesktopBitmapServices& services) {
    char filename[0x104];
    services.make_filename(filename, ::dk::tactics_save_state.interface_directory, directory, name,
                           original_data::str_00612D40, original_data::str_00612D3C);
    std::uint8_t* pixels;
    int width, height, depth;
    const auto result = services.read_bitmap(filename, &pixels, palette, &width, &height, &depth);
    if (result) {
        ::dk::g_trace_file = original_data::str_00612D44;
        ::dk::g_trace_line = 0x2C;
        services.log(1, original_data::str_00612D74, filename, static_cast<int>(result));
        return 0;
    }
    void* allocation = pixels;
    services.release_pixels(&allocation);
    if (*palette) {
        for (std::size_t i = 0; i < 0x300; ++i) (*palette)[i] >>= 2U;
    }
    return 1;
}

Layer* next_init_layer(Layer* layer) {
    if (auto* child = layer->child) return child;
    while (layer) {
        if (auto* sibling = layer->next) return sibling;
        layer = layer->parent;
    }
    return nullptr;
}

// IDesktop stores a null-prefixed leaf-to-root path. The update route
// points one element before its root, which acts as the initial receiver.
struct RouteMembers {
    Layer* Desktop::*leaf;
    Layer* Desktop::*receiver;
    Layer** Desktop::*route;
    Layer* (Desktop::*path)[10];
    unsigned Desktop::*count;
};
constexpr RouteMembers pointer_route{&Desktop::pointer_leaf, &Desktop::pointer_receiver,
    &Desktop::pointer_route, &Desktop::pointer_path, &Desktop::pointer_depth};
constexpr RouteMembers keyboard_route{&Desktop::keyboard_leaf, &Desktop::keyboard_receiver,
    &Desktop::keyboard_route, &Desktop::keyboard_path, &Desktop::keyboard_depth};

Layer*& route_leaf(Desktop* desktop, RouteMembers route) {
    return desktop->*route.leaf;
}

void clear_route(Desktop* desktop, RouteMembers route) {
    route_leaf(desktop, route) = nullptr;
    desktop->*route.receiver = nullptr;
    desktop->*route.route = nullptr;
}

void install_route(Desktop* desktop, RouteMembers route, Layer* leaf) {
    if (!leaf) {
        clear_route(desktop, route);
        return;
    }
    route_leaf(desktop, route) = leaf;
    auto& count = desktop->*route.count;
    auto& path = desktop->*route.path;
    count = 0;
    path[count++] = nullptr;
    for (auto* layer = leaf; layer; layer = layer->parent) {
        path[count++] = layer;
    }
    desktop->*route.receiver = path[count - 1];
    desktop->*route.route = path + count - 2;
}

void dispatch_route(Desktop* desktop, RouteMembers route, int event) {
    auto* receiver = desktop->*route.receiver;
    using Update = void (*)(Layer*, void*, Layer**, int, Mouse*);
    virtual_slot<Update>(receiver, 0x14)(
        receiver, nullptr, desktop->*route.route, event, mouse_argument(desktop));
}

void leave_route(Desktop* desktop, RouteMembers route, int event) {
    dispatch_route(desktop, route, event);
    clear_route(desktop, route);
}

void dispatch_key(Desktop* desktop) {
    auto* receiver = desktop->keyboard_receiver;
    using Key = void (*)(Layer*, void*, Layer**, DesktopKey*);
    virtual_slot<Key>(receiver, 0x30)(
        receiver, nullptr, desktop->keyboard_route, &desktop->key);
}

void select_pointer_target(Desktop* desktop, Layer* layer) {
    virtual_slot<DesktopLayerOperation>(desktop, 0x14)(desktop, nullptr, layer);
}

void select_key_target(Desktop* desktop, Layer* layer) {
    using Select = void (*)(Desktop*, void*, Layer*, int);
    virtual_slot<Select>(desktop, 0x64)(desktop, nullptr, layer, 1);
}

bool has_ancestor(Layer* layer, Layer* ancestor) {
    if (layer) {
        while ((layer = layer->parent) != nullptr) {
            if (layer == ancestor) return true;
        }
    }
    return false;
}

// 005B0150: prefer the last sibling, then children, then the object.
template<class Point>
Layer* find_pointer_target(const Point& point, Layer* layer) {
    if (auto* next = layer->next) {
        if (auto* result = find_pointer_target(point, next)) return result;
    }
    auto flags = layer_flags(layer);
    if (!(flags & 0x2000U)) return nullptr;
    if (auto* child = layer->child) {
        if (auto* result = find_pointer_target(point, child)) return result;
    }
    flags = layer_flags(layer);
    if (!(flags & 0x4000U)) return nullptr;
    if (flags & 0x40000U) return layer;
    const auto& rect = layer->rect.coordinates;
    return point.x >= rect.x && point.x < wrap_add(rect.x, rect.width)
        && point.y >= rect.y && point.y < wrap_add(rect.y, rect.height) ? layer : nullptr;
}

std::uint32_t desktop_timer(Desktop* desktop) {
    using Timer = std::uint32_t (*)(Desktop*, void*);
    return virtual_slot<Timer>(desktop, 0x10)(desktop, nullptr);
}

Layer* next_tab_stop(Layer* focus) {
    auto* next = focus;
    do {
        next = next->next;
        if (!next) next = focus->parent->child;
        if (next == focus) return nullptr;
    } while (!(layer_flags(next) & 0x8000U));
    return next;
}

void update_mouse_route(Desktop* desktop) {
    auto& flags = desktop->flags;
    auto& event = desktop->mouse_event;
    auto*& target = desktop->target;
    auto*& focus = route_leaf(desktop, pointer_route);
    auto& mouse = mouse_state(desktop);
#ifdef DARKREIGN_PORTMASTER
    // A queued press can follow cursor motion before the next desktop frame.
    // Resolve the press at its own coordinates rather than the old hover.
    const bool pointer_press = event == 3 && !(mouse.buttons & 2U);
#else
    constexpr bool pointer_press = false;
#endif
    if (event == 9 || (flags & 0x20U) || pointer_press) {
        flags &= ~0x20U;
        const auto buttons = mouse.buttons;
        if (pointer_press) mouse.buttons &= ~1U;
        copy_mouse_fields(desktop->previous_mouse, mouse);
        if (!(flags & 4U)) target = find_pointer_target(mouse, desktop->first);
        if (!focus) {
            if (target) {
                select_pointer_target(desktop, target);
                dispatch_route(desktop, pointer_route, 1);
            }
        } else if (target == focus) {
            if (!pointer_press && (layer_flags(focus) & 0x20U)) dispatch_route(desktop, pointer_route, event);
        } else if (!pointer_press && (layer_flags(focus) & 0x100U) && (mouse.buttons & 3U)) {
            if (layer_flags(focus) & 0x20U) dispatch_route(desktop, pointer_route, event);
        } else {
            dispatch_route(desktop, pointer_route, 2);
            select_pointer_target(desktop, target);
            if (focus) dispatch_route(desktop, pointer_route, 1);
        }
        if (pointer_press) mouse.buttons = buttons;
        if (!pointer_press) return;
    }
    if (!event) return;
    if ((event == 3 || event == 7) && route_leaf(desktop, keyboard_route)) select_key_target(desktop, nullptr);
    if (!focus) return;
    if (event == 3 || event == 7) {
        if (layer_flags(focus) & (event == 3 ? 2U : 4U)) {
            desktop->repeat_deadline = desktop_timer(desktop) + static_cast<unsigned>(desktop->repeat_delay);
        }
    } else if ((event == 4 || event == 8) && target != focus && !(mouse.buttons & 3U)) {
#ifdef DARKREIGN_PORTMASTER
        // A drag started on the captured widget must release it before the
        // pointer route can follow the cursor to a different widget.
        if (event == 4) {
            dispatch_route(desktop, pointer_route, event);
            if (!focus || !(flags & 2U)) return;
            if (!(flags & 4U)) target = find_pointer_target(mouse, desktop->first);
            if (target == focus) return;
        }
#endif
        dispatch_route(desktop, pointer_route, 2);
        select_pointer_target(desktop, target);
        if (focus) dispatch_route(desktop, pointer_route, 1);
        return;
    }
    dispatch_route(desktop, pointer_route, event);
}

void update_key_route(Desktop* desktop) {
    auto& event = desktop->key_event;
    auto* focus = route_leaf(desktop, keyboard_route);
    auto& key = desktop->key;
    if (focus) {
        if (event != 0xD) {
            dispatch_route(desktop, keyboard_route, 0xE);
            return;
        }
        if (key.scan == 0xF) {
            if (auto* next = next_tab_stop(focus)) {
                dispatch_key(desktop);
                select_key_target(desktop, next);
            }
        }
        dispatch_key(desktop);
        return;
    }
    if (event == 0xD) {
        if (const auto fallback = desktop->fallback) {
            fallback(&key, mouse_argument(desktop));
        }
    }
    event = 0;
}

void dispatch_button_repeat(Desktop* desktop, unsigned button, unsigned continuous,
                            unsigned repeat, int event) {
    if (!(mouse_state(desktop).buttons & button)) return;
    const auto flags = layer_flags(route_leaf(desktop, pointer_route));
    if (!(flags & continuous)) {
        if (!(flags & repeat) || desktop_timer(desktop) <= desktop->repeat_deadline) return;
        desktop->repeat_deadline = desktop_timer(desktop) + static_cast<unsigned>(desktop->repeat_period);
    }
    dispatch_route(desktop, pointer_route, event);
}

void dispatch_poll(Desktop* desktop, int modal) {
    if (const auto poll = desktop->poll; poll && !modal) {
        poll(mouse_argument(desktop));
    }
}

bool erase_layer(Desktop* desktop, Layer* layer) {
    if (!layer) return false;
    while (auto* child = layer->child) {
        if (!erase_layer(desktop, child)) return false;
    }
    auto* parent = layer->parent;
    auto** link = parent ? &parent->child : &desktop->first;
    for (; *link; link = &(*link)->next) {
        if (*link == layer) {
            *link = layer->next;
            using Delete = void* (*)(Layer*, void*, unsigned);
            virtual_slot<Delete>(layer, 0)(layer, nullptr, 1);
            --desktop->object_count;
            return true;
        }
    }
    return false;
}

void draw_layers(Desktop* desktop, Layer* layer, const mm_instant_ui::Rect* clip) {
    for (auto* current = layer ? layer : desktop->first; current; current = current->next) {
        virtual_slot<LayerDrawOperation>(current, 0x20)(current, nullptr, clip);
    }
}

int desktop_clear_colour() {
    return ::dk::interface_frame_palette[4];
}

// Two lists embedded in IDesktop (+6C, +9C) share the LList node layout.
void destroy_desktop_list(Desktop* desktop, std::size_t offset) {
    auto& [head, tail, count] = offset == 0x6C ? desktop->first_list : desktop->second_list;
    while (auto* node = head) {
        auto*& next = node->next;
        auto*& previous = node->previous;
        if (previous) previous->next = next;
        else head = next;
        if (next) next->previous = previous;
        else tail = previous;
        next = previous = nullptr;
        --count;
        using Delete = void* (*)(void*, void*, unsigned);
        virtual_slot<Delete>(node, 0)(node, nullptr, 1);
    }
}

} // namespace

Desktop* ConstructDesktop(void* storage, const char* name, const char* background,
                          const char* asset_directory, const DesktopConstructionServices& services) {
    if (!storage) return nullptr;

    // Mm::init (0051F97B–0051FA3C) prepares a descriptor, not decoded pixels.
    ScopedString filename;
    ConstructString(&filename.value, nullptr, background);
    ScopedBitmap descriptor;
    auto& source = descriptor.value;
    source.rect.vtable = services.bitmap_base_table;
    source.remap = ::dk::palette_remaps;
    source.rect.vtable = services.bitmap_table;
    {
        ScopedString result;
        copy_string(source.filename, filename.value);
        copy_string(result.value, source.filename);
    }
    source.rect.coordinates = {0, 0, 1, 1};
    source.flags |= 3U; // Mm::init sets bits 0 and 1 before TIDesktop copies the descriptor.

    return ConstructTacticsDesktop(static_cast<Desktop*>(storage), name, nullptr,
                                   &source, asset_directory, services);
}

Desktop* ConstructTacticsDesktop(Desktop* desktop, const char* name, MenuPoll poll, const Bitmap* source,
                                 const char* asset_directory, const DesktopConstructionServices& services) {
    const Bitmap descriptor = *source;
    ConstructInterfaceDesktop(desktop, name, poll, services);
    desktop->bitmaps = {};
    auto& bitmap = desktop->background;
    bitmap.rect.vtable = services.bitmap_base_table;
    bitmap.filename = {};
    bitmap.rect.coordinates = {};
    bitmap.pixels = nullptr;
    bitmap.remap = ::dk::palette_remaps;
    bitmap.remap_offset = 0;
    bitmap.rect.vtable = services.bitmap_table;
    desktop->table = services.tactics_table;
    bitmap.flags &= ~3U;
    desktop->directory = asset_directory;
    active_desktop_bitmaps = reinterpret_cast<BitmapList*>(&desktop->bitmaps);
    desktop->bitmaps.directory = asset_directory;
    ::dk::desktop_assets = asset_directory;
    desktop->tooltip_style = nullptr;
    desktop->tooltip = nullptr;
    assign_bitmap(bitmap, descriptor, services);
    desktop->palette = nullptr;
    desktop->key_handler = nullptr;

    return desktop;
}

Desktop* ConstructInterfaceDesktop(Desktop* desktop, const char* name, MenuPoll poll,
                                    const DesktopConstructionServices& services) {
    construct_interface(desktop, name, services);
    desktop->poll = poll;
    return desktop;
}

Layer* DesktopFindObjectRecursive(Desktop*, void*, const NativePoint* point, Layer* layer) {
    return find_pointer_target(*point, layer);
}

Layer* DesktopFindObject(Desktop* desktop, void*, const NativePoint* point) {
    return find_pointer_target(*point, desktop->first);
}

void DesktopTabStop(Desktop* desktop, void*) {
    if (auto* focus = route_leaf(desktop, keyboard_route)) {
        if (auto* next = next_tab_stop(focus)) {
            dispatch_key(desktop);
            virtual_slot<decltype(&DesktopSetKeyFocus)>(desktop, 0x64)(desktop, nullptr, next, 1);
        }
    }
}

int DesktopIsChild(Desktop*, void*, Layer* child, Layer* parent) {
    return has_ancestor(child, parent);
}

void DesktopEraseAll(Desktop* desktop, void*) {
    for (auto* layer = desktop->first; layer; layer = next_init_layer(layer)) {
        const auto& bounds = layer->rect.coordinates;
        if (bounds.width > 0 && bounds.height > 0) {
            ::dk::Graph_BmpFilledBox(
                ::dk::Backbuf_GetBackbuffer(), nullptr, nullptr,
                bounds.x, bounds.y, bounds.width, bounds.height, 0);
        }
    }
}

int LoadBitmapPaletteWith(std::uint8_t** palette, const char* name, const char* directory,
                          const DesktopBitmapServices& services) {
    return load_bitmap_palette(palette, name, directory, services);
}

void DesktopInitialize(Desktop* desktop, Layer* layer, const DesktopBitmapServices& services) {
    if (!layer) {
        LoadBitmapPaletteWith(&desktop->palette, desktop->background.filename.data,
                              desktop->directory, services);
    }
    DesktopInitInterface(desktop, nullptr, layer);
}

void DesktopInitInterface(Desktop* desktop, void*, Layer* layer) {
    using InitLayer = void (*)(Layer*, void*);
    if (layer) {
        virtual_slot<InitLayer>(layer, 0x24)(layer, nullptr);
        virtual_slot<DesktopLayerOperation>(desktop, 0x20)(desktop, nullptr, layer->child);
        return;
    }
    for (auto* current = desktop->first; current; current = next_init_layer(current)) {
        virtual_slot<InitLayer>(current, 0x24)(current, nullptr);
    }
}

void DesktopInitChildren(Desktop* desktop, void*, Layer* layer) {
    for (; layer; layer = layer->next) {
        using InitLayer = void (*)(Layer*, void*);
        virtual_slot<InitLayer>(layer, 0x24)(layer, nullptr);
        if (auto* child = layer->child) {
            virtual_slot<DesktopLayerOperation>(desktop, 0x20)(desktop, nullptr, child);
        }
    }
}

int DesktopRunInterface(Desktop* desktop, void*) {
    virtual_slot<DesktopLayerOperation>(desktop, 0x1C)(desktop, nullptr, nullptr);
    virtual_slot<DesktopOperation>(desktop, 0x34)(desktop, nullptr);
    virtual_slot<DesktopOperation>(desktop, 0x8C)(desktop, nullptr);
    virtual_slot<DesktopDrawOperation>(desktop, 0x18)(desktop, nullptr, nullptr, nullptr);
    using Run = int (*)(Desktop*, void*, Layer*, int);
    virtual_slot<Run>(desktop, 0x3C)(desktop, nullptr, nullptr, 0);
    virtual_slot<DesktopOperation>(desktop, 0x40)(desktop, nullptr);
    return desktop->result;
}

int DesktopRunProcess(Desktop* desktop, void*, Layer*, int modal) {
    auto& flags = desktop->flags;
    flags |= 2U;
    // Bit 0 belongs to the outer desktop run; bit 1 to the current run_proc.
    while ((flags & 3U) == 3U) {
        desktop->mouse_event = 0;
        desktop->key_event = 0;
        virtual_slot<DesktopOperation>(desktop, 0x4C)(desktop, nullptr);
        virtual_slot<DesktopOperation>(desktop, 0x50)(desktop, nullptr);
        virtual_slot<DesktopOperation>(desktop, 0x54)(desktop, nullptr);
        update_mouse_route(desktop);
        update_key_route(desktop);
        if (route_leaf(desktop, pointer_route)) {
            dispatch_button_repeat(desktop, 1U, 8U, 2U, 3);
            dispatch_button_repeat(desktop, 2U, 0x10U, 4U, 7);
        }
        dispatch_poll(desktop, modal);
        virtual_slot<DesktopOperation>(desktop, 0x58)(desktop, nullptr);
    }
    return desktop->modal_result;
}

void DesktopRunPreInterface(Desktop* desktop, void*) {
    if (desktop->flags & 0x10U) {
        virtual_slot<DesktopLayerOperation>(desktop, 0x84)(desktop, nullptr, nullptr);
    }
}

void DesktopOpenLayer(Desktop* desktop, void*, Layer* layer) {
    if (route_leaf(desktop, pointer_route)) leave_route(desktop, pointer_route, 2);
    if (route_leaf(desktop, keyboard_route)) leave_route(desktop, keyboard_route, 0x10);
    select_key_target(desktop, layer);
    virtual_slot<DesktopLayerOperation>(desktop, 0x1C)(desktop, nullptr, layer);
    if (desktop->flags & 0x10U) {
        virtual_slot<DesktopLayerOperation>(desktop, 0x84)(desktop, nullptr, layer);
    }
    virtual_slot<DesktopDrawOperation>(desktop, 0x18)(desktop, nullptr, layer, nullptr);
    virtual_slot<DesktopOperation>(desktop, 0x4C)(desktop, nullptr);
    virtual_slot<DesktopOperation>(desktop, 0x58)(desktop, nullptr);
}

void DesktopCloseLayer(Desktop* desktop, Layer* layer, int modal, const DesktopCloseServices& services) {
    if (!layer) services.assertion(0x20F, original_data::str_00613198, original_data::str_00613194);
    // A local IRect with inclusive edges converted to the invalidated extent.
    struct Clip {
        const std::uintptr_t* table;
        LayerRect coordinates;
    } clip{services.rect_table, layer->rect.coordinates};
    clip.coordinates.width = wrap_add(clip.coordinates.width, 1);
    clip.coordinates.height = wrap_add(clip.coordinates.height, 1);
    virtual_slot<DesktopLayerOperation>(desktop, 0x80)(desktop, nullptr, layer);
    using Refresh = void (*)(Desktop*, void*, const mm_instant_ui::Rect*);
    virtual_slot<Refresh>(desktop, 0x78)(
        desktop, nullptr, reinterpret_cast<const mm_instant_ui::Rect*>(&clip));
    dispatch_poll(desktop, modal);
    desktop->flags |= 2U;
}

void DesktopDrawInterface(Desktop* desktop, void*, Layer* layer, const mm_instant_ui::Rect* clip) {
    draw_layers(desktop, layer, clip);
}

void DesktopUpdateInterface(Desktop* desktop, void*) {
    draw_layers(desktop, nullptr, nullptr);
}

void DesktopRefreshInterface(Desktop* desktop, void*, const mm_instant_ui::Rect* clip) {
    for (auto* layer = desktop->first; layer; layer = layer->next) {
        mm_instant_ui::object_dirty_children(reinterpret_cast<mm_instant_ui::Object*>(layer), nullptr);
    }
    virtual_slot<DesktopDrawOperation>(desktop, 0x18)(desktop, nullptr, nullptr, clip);
}

void DesktopDragOnInterface(Desktop* desktop, void*) {
    copy_mouse_fields(desktop->drag_mouse, mouse_state(desktop));
    desktop->flags |= 4U;
}

void DesktopDragOffInterface(Desktop* desktop, void*) {
    desktop->flags &= ~4U;
    copy_mouse_fields(mouse_state(desktop), desktop->drag_mouse);
}

void DesktopNewObject(Desktop* desktop, void*, Layer* layer) {
    install_route(desktop, pointer_route, layer);
}

void DesktopSetKeyFocus(Desktop* desktop, void*, Layer* layer, int enable) {
    auto* old_focus = route_leaf(desktop, keyboard_route);
    if (!enable && (!old_focus || old_focus != layer)) return;
    if (old_focus) dispatch_route(desktop, keyboard_route, 0x10);
    install_route(desktop, keyboard_route, enable ? layer : nullptr);
    if (enable && layer) dispatch_route(desktop, keyboard_route, 0xF);
}

Layer* DesktopKeyFocus(Desktop* desktop, void*) {
    return route_leaf(desktop, keyboard_route);
}

Layer* DesktopFindLayer(Desktop* desktop, void*, const char* name) {
    for (auto* layer = desktop->first; layer; layer = next_init_layer(layer)) {
        if (!_stricmp(layer->name.data, name)) return layer;
    }
    return nullptr;
}

void DesktopClearFocus(Desktop* desktop, void*, Layer* layer) {
    if (!layer) layer = desktop->first;
    if (has_ancestor(route_leaf(desktop, pointer_route), layer)) leave_route(desktop, pointer_route, 2);
    if (has_ancestor(route_leaf(desktop, keyboard_route), layer)) leave_route(desktop, keyboard_route, 0x10);
    desktop->flags |= 0x20U;
}

void DesktopRemoveRoutes(Desktop* desktop, void*, Layer* layer) {
    if (route_leaf(desktop, pointer_route) == layer) leave_route(desktop, pointer_route, 2);
    if (route_leaf(desktop, keyboard_route) == layer) leave_route(desktop, keyboard_route, 0x10);
    if (auto* child = layer->child) {
        virtual_slot<DesktopLayerOperation>(desktop, 0x7C)(desktop, nullptr, child);
    }
    if (auto* next = layer->next) {
        virtual_slot<DesktopLayerOperation>(desktop, 0x7C)(desktop, nullptr, next);
    }
}

void DesktopRemoveLayer(Desktop* desktop, void*, Layer* layer) {
    if (!layer) return;
    virtual_slot<DesktopLayerOperation>(desktop, 0x7C)(desktop, nullptr, layer);
    erase_layer(desktop, layer);
}

void DesktopShutdownInterface(Desktop* desktop, void*) {
    while (auto* layer = desktop->first) {
        erase_layer(desktop, layer);
    }
}

int DesktopFreeTreeNode(Desktop* desktop, void*, Layer* layer) {
    return erase_layer(desktop, layer);
}

void DesktopAddLayer(Desktop* desktop, void*, Layer* layer, Layer* parent) {
    layer->parent = parent;
    if (!parent) {
        auto*& head = desktop->first;
        layer->next = head;
        head = layer;
    } else {
        auto** link = &parent->child;
        while (*link) link = &(*link)->next;
        *link = layer;
    }
    ++desktop->object_count;
}

void DesktopLoadSettings(Desktop* desktop, const DesktopSettingsServices& services) {
    auto*& config = desktop->config;
    if (!config) return;
    services.load(config, nullptr);
    services.push(config, nullptr, desktop->name);
    services.read_int(config, nullptr, original_data::str_00613154, &desktop->repeat_delay);
    services.read_int(config, nullptr, original_data::str_00613168, &desktop->repeat_period);
    services.pop(config, nullptr);
}

void DesktopSaveSettings(Desktop* desktop, const DesktopSettingsServices& services) {
    auto*& config = desktop->config;
    if (!config) return;
    services.push(config, nullptr, desktop->name);
    services.write_int(config, nullptr, original_data::str_00613174, &desktop->repeat_delay);
    services.write_int(config, nullptr, original_data::str_00613188, &desktop->repeat_period);
    services.pop(config, nullptr);
    services.save(config, nullptr);
}

Desktop* DesktopDeleteInterface(Desktop* desktop, unsigned flags, const DesktopDestructionServices& services) {
    destroy_desktop_list(desktop, 0x9C);
    destroy_desktop_list(desktop, 0x6C);
    desktop->table = services.desktop_base_table;
    DesktopShutdownInterface(desktop, nullptr);
    if (flags & 1U) DeleteObject(desktop);
    return desktop;
}

Desktop* DesktopDeleteTactics(Desktop* desktop, unsigned flags, const DesktopDestructionServices& services) {
    services.destroy_background(&desktop->background, nullptr);
    services.destroy_bitmap_list(&desktop->bitmaps, nullptr);
    return DesktopDeleteInterface(desktop, flags, services);
}

void DesktopLoad(Desktop* desktop) {
    virtual_slot<DesktopOperation>(desktop, 0x28)(desktop, nullptr);
}

void DesktopRun(Desktop* desktop) {
    using Run = int (*)(Desktop*, void*);
    virtual_slot<Run>(desktop, 0x38)(desktop, nullptr);
}

void DesktopSave(Desktop* desktop) {
    virtual_slot<DesktopOperation>(desktop, 0x2C)(desktop, nullptr);
}

void DesktopShutdown(Desktop* desktop) {
    virtual_slot<DesktopOperation>(desktop, 0x24)(desktop, nullptr);
}

void DesktopDelete(Desktop* desktop) {
    using Delete = void* (*)(Desktop*, void*, unsigned);
    virtual_slot<Delete>(desktop, 0)(desktop, nullptr, 1);
}

// IDesktop::setvisible (005B0BD0) uses the base object walk, then draws
// through the layer's own slot only when the entire parent chain is visible.
void DesktopSetVisible(Desktop*, Layer* layer) {
    auto* object = reinterpret_cast<mm_instant_ui::Object*>(layer);
    layer_flags(layer) |= 0x2000U;
    mm_instant_ui::object_dirty_children(object, nullptr);
    if (!mm_instant_ui::object_is_hidden(object, nullptr)) {
        using Draw = void (*)(mm_instant_ui::Object*, void*, const mm_instant_ui::Rect*);
        const auto* vtable = *reinterpret_cast<const std::uintptr_t* const*>(layer);
        reinterpret_cast<Draw>(vtable[0x20 / 4])(object, nullptr, nullptr);
    }
}

// IDesktop::setinvisible (005B0C40) detaches input routing before clearing visibility.
void DesktopSetInvisible(Desktop* desktop, Layer* layer) {
    virtual_slot<DesktopLayerOperation>(desktop, 0x74)(desktop, nullptr, layer);
    layer_flags(layer) &= ~0x2000U;
}

void DesktopSetVisibleSlot(Desktop* desktop, void*, Layer* layer) {
    DesktopSetVisible(desktop, layer);
}

void DesktopSetInvisibleSlot(Desktop* desktop, void*, Layer* layer) {
    DesktopSetInvisible(desktop, layer);
}

std::uint32_t DesktopTacticsTimer(const DesktopFrameServices& services) {
    return services.timer_ms();
}

void DesktopTacticsRunPre(Desktop* desktop, const DesktopFrameServices& services) {
    services.mouse_double_click(0);
    services.mouse_show();
    DesktopRunPreInterface(desktop, nullptr);
}

void DesktopTacticsRunPost(const DesktopFrameServices& services) {
    services.mouse_drag_off();
    services.mouse_double_click(1);
}

void DesktopTacticsUpdatePre(const DesktopFrameServices& services) {
    services.pump_messages();
}

void DesktopTacticsUpdateKeyboard(Desktop* desktop, const DesktopFrameServices& services) {
    auto& event = desktop->key_event;
    if (event) return;
    DK_KEY_EVENT input;
    if (!services.peek_key(&input)) return;
    services.get_key(&input);
    event = 0xD;
    auto& key = desktop->key;
    key.character = std::bit_cast<std::int8_t>(input.key);
    key.scan = input.scan;
    key.modifiers = std::bit_cast<std::int8_t>(input.modifiers);
    if (const auto handler = DesktopGetTacticsKeyHandler(desktop, nullptr)) handler(&key);
}

void DesktopTacticsUpdateMouse(Desktop* desktop, const DesktopFrameServices& services) {
    auto& event = desktop->mouse_event;
    if (event) return;
    auto& mouse = mouse_state(desktop);
    DK_MOUSE_EVENT input;
    if (services.peek_mouse(&input)) {
        if (!services.get_mouse(&input)) return;
        switch (input.flags) {
            case 0x002: event = 3; break;
            case 0x004: event = 4; break;
            case 0x008: event = 7; break;
            case 0x010: event = 8; break;
            case 0x200: event = 0xA; break;
            default: return;
        }
        mouse.x = input.x;
        mouse.y = input.y;
        mouse.buttons = input.buttons;
        mouse.modifiers = input.modifiers;
        mouse.time = input.time;
        if (event == 3) {
            mouse.press_x = input.x;
            mouse.press_y = input.y;
        }
        return;
    }
    auto& flags = desktop->flags;
    auto& previous = desktop->previous_mouse;
    if (flags & 4U) {
        previous.x = 320;
        previous.y = 240;
    }
    int x, y;
    unsigned buttons;
    services.mouse_current(&x, &y, &buttons);
    mouse.buttons = buttons;
    mouse.x = x;
    mouse.y = y;
    mouse.modifiers = services.key_state();
    if (previous.x != mouse.x || previous.y != mouse.y) {
        event = 9;
        if (flags & 4U) services.mouse_position(320, 240);
    }
}

void DesktopTacticsNewObject(Desktop* desktop, void*, Layer* layer) {
    DesktopNewObject(desktop, nullptr, layer);
    if (desktop->tooltip) {
        const char* name = layer && layer->secondary_name.length ? layer->secondary_name.data : nullptr;
        DesktopChangeTooltip(desktop, nullptr, name);
    }
}

void DesktopLoadTooltips(Desktop* desktop, void*, Layer* layer) {
    for (auto* current = layer ? layer : desktop->first; current; current = current->next) {
        if (layer_flags(current) & 0x10000U) {
            char key[64];
            const auto* name = current->name.data;
            const auto length = std::strlen(name);
            std::memcpy(key, name, length);
            std::memcpy(key + length, original_data::str_006130CC, 4);
            ScopedString result;
            AssignString(&current->secondary_name, nullptr, &result.value,
                         MLString_KeyLookupPtrDef(key, 1, original_data::str_006130D0));
        }
        if (layer_flags(current) & 0x20000U) {
            using LoadLanguage = void (*)(Layer*, void*);
            virtual_slot<LoadLanguage>(current, 0x34)(current, nullptr);
        }
        if (auto* child = current->child) {
            virtual_slot<DesktopLayerOperation>(desktop, 0x84)(desktop, nullptr, child);
        }
    }
}

void DesktopChangeTooltip(Desktop* desktop, void*, const char* name) {
    if (auto* tooltip = desktop->tooltip) {
        using Change = void (*)(Layer*, void*, const char*);
        virtual_slot<Change>(tooltip, 0x40)(tooltip, nullptr, name);
    }
}

void* DesktopDrawTooltip(Desktop* desktop, void* result, const char* tip, const Mouse* mouse,
                         DesktopTooltipDraw draw) {
    const auto& point = *reinterpret_cast<const MouseState*>(mouse);
    draw(result, point.x, point.y, tip, desktop->tooltip_style);
    return result;
}

void DesktopTacticsUpdatePost(Desktop* desktop, const DesktopFrameServices& services) {
    if (::dk::g_mono_screen_active) {
        static std::uint32_t last_tick{}, interval{}, spinner{};
        const auto now = services.timer_ms();
        const auto elapsed = now - last_tick;
        last_tick = now;
        const auto frame = spinner++;
        interval = (200U * interval + 56U * elapsed) >> 8U;
        services.debug_character(0x4E, 0, original_data::desktop_debug_spinner[frame]);
        spinner &= 3U;
        const auto* tooltip = original_data::str_0061301C;
        const auto* name = original_data::str_00613018;
        if (auto* layer = route_leaf(desktop, pointer_route)) {
            tooltip = layer->secondary_name.data;
            name = layer->name.data;
        }
        const auto& mouse = mouse_state(desktop);
        char status[0x1F4];
        services.debug_format(status, original_data::str_00613020, tooltip,
                              mouse.buttons & 1U ? 'L' : ' ', mouse.buttons & 2U ? 'R' : ' ',
                              1000U / interval, mouse.x, mouse.y, name);
        services.debug_string(0, 0, status);
    }
    services.update_cursor();
    services.present();
}

void DesktopTacticsDragOn(Desktop* desktop, const DesktopFrameServices& services) {
    DesktopDragOnInterface(desktop, nullptr);
    services.mouse_drag_on();
    services.mouse_position(320, 240);
    auto& mouse = mouse_state(desktop);
    mouse.x = mouse.press_x = 320;
    mouse.y = mouse.press_y = 240;
    copy_mouse_fields(desktop->previous_mouse, mouse);
}

void DesktopTacticsDragOff(Desktop* desktop, const DesktopFrameServices& services) {
    DesktopDragOffInterface(desktop, nullptr);
    services.mouse_drag_off();
    auto& mouse = mouse_state(desktop);
    services.mouse_position(mouse.x, mouse.y);
    copy_mouse_fields(desktop->previous_mouse, mouse);
}

void DesktopTacticsDraw(Desktop* desktop, Layer* layer, const mm_instant_ui::Rect* clip,
                        const DesktopFrameServices& services) {
    auto& bitmap = desktop->background;
    if (bitmap.pixels || (bitmap.flags & 2U)) services.draw_background(&bitmap, clip);
    DesktopDrawInterface(desktop, nullptr, layer, clip);
}

void DesktopTacticsDrawPre(Desktop* desktop, const DesktopFrameServices& services) {
    if (auto* palette = desktop->palette) {
        services.fill_backbuffer(0, 0, 641, 481, desktop_clear_colour());
        services.present();
        services.set_palette(palette, 0, 256);
    }
}

void DesktopTacticsRefresh(Desktop* desktop, const mm_instant_ui::Rect* clip,
                           const DesktopFrameServices& services) {
    if (clip) {
        const auto& bounds = reinterpret_cast<const NativeRect*>(clip)->coordinates;
        services.fill_backbuffer(bounds.x, bounds.y, bounds.width, bounds.height, desktop_clear_colour());
    }
    DesktopRefreshInterface(desktop, nullptr, clip);
}

void DesktopTacticsShutdown(Desktop* desktop, const DesktopFrameServices& services) {
    services.mouse_hide();
    const std::uint8_t black[0x300]{};
    services.set_palette(black, 0, 256);
    services.fill_backbuffer(0, 0, 641, 481, 0);
    services.present();
    if (auto* palette = desktop->palette) services.release_palette(palette);
    DesktopShutdownInterface(desktop, nullptr);
}

void DesktopSetTacticsKeyHandler(Desktop* desktop, void*, DesktopKeyHandler handler) {
    desktop->key_handler = handler;
}

DesktopKeyHandler DesktopGetTacticsKeyHandler(Desktop* desktop, void*) {
    return desktop->key_handler;
}

String* ConstructString(String* string, void*, const char* text) {
    if (!text) {
        *string = {};
        return string;
    }
    const auto quantum = ::dk::g_string_allocation_quantum;
    const auto length = static_cast<std::uint32_t>(std::strlen(text));
    const auto capacity = ((length + quantum + 1U) / quantum) * quantum;
    auto* data = static_cast<char*>(AllocateObject(capacity));
    std::memcpy(data, text, length + 1U);
    *string = {data, capacity, length};
    return string;
}

String* CopyString(String* destination, void*, const String* source) {
    copy_string(*destination, *source);
    return destination;
}

String* FillString(String* string, void*, std::uint32_t count, char character) {
    if (!count) {
        *string = {};
        return string;
    }
    const auto quantum = ::dk::g_string_allocation_quantum;
    const auto capacity = ((count + quantum + 1U) / quantum) * quantum;
    auto* data = static_cast<char*>(AllocateObject(capacity));
    std::memset(data, static_cast<unsigned char>(character), count);
    data[count] = '\0';
    *string = {data, capacity, count};
    return string;
}

String* AssignString(String* string, void*, String* result, const char* text) {
    // Copy before freeing the old allocation: text may refer to string->data.
    String replacement{};
    ConstructString(&replacement, nullptr, text);
    DestroyString(string);
    *string = replacement;
    if (string->data) {
        auto* data = static_cast<char*>(AllocateObject(string->capacity));
        std::memcpy(data, string->data, string->length + 1U);
        *result = {data, string->capacity, string->length};
    } else {
        *result = {};
    }
    return result;
}

// Pinned IString::~IString at 005A0820.
void DestroyString(String* string) {
    if (string->data) DeleteObject(string->data);
    string->data = nullptr;
}

void DestroyStringEntry(String* string, void*) {
    DestroyString(string);
}

void FormatString(String* string, std::uint32_t buffer_length, const char* format, ...) {
    auto* buffer = static_cast<char*>(AllocateObject(buffer_length + 1U));
    std::va_list arguments;
    va_start(arguments, format);
    string->length = static_cast<std::uint32_t>(FormatDesktopText(buffer, format, arguments));
    va_end(arguments);
    const auto quantum = ::dk::g_string_allocation_quantum;
    const auto capacity = ((string->length + quantum + 1U) / quantum) * quantum;
    if (string->capacity < capacity) {
        string->capacity = capacity;
        if (string->data) DeleteObject(string->data);
        string->data = static_cast<char*>(AllocateObject(capacity));
    }
    std::memcpy(string->data, buffer, string->length + 1U);
    DeleteObject(buffer);
}

namespace {

int compare_strings(const String& left, const char* right, std::size_t right_length) {
    if (!left.data) return right ? 0 : 1;
    if (!right) return 2;
    const auto left_length = static_cast<std::size_t>(left.length);
    const int order = ::_strnicmp(left.data, right, (std::min)(left_length, right_length));
    if (order < 0 || (order == 0 && left_length < right_length)) return 0;
    if (order > 0 || left_length > right_length) return 2;
    return 1;
}

} // namespace

int CompareStringText(const String* string, void*, const char* text) {
    return compare_strings(*string, text, string->data && text ? std::strlen(text) : 0);
}

int CompareStrings(const String* left, void*, const String* right) {
    return compare_strings(*left, right->data, right->length);
}

int StringHasSpaces(const String* string, void*) {
    return string->length && std::memchr(string->data, ' ', string->length) != nullptr;
}

void ReplaceStringSpaces(String* string, void*) {
    for (std::uint32_t i = 0; i < string->length; ++i) {
        if (string->data[i] == ' ') string->data[i] = '_';
    }
}

// TI localized format helper (005A8EE0): the legacy CRT writes into the
// 512-byte temporary, then native string assignment copies the result.
void FormatChatPlayString(const char* key, String* result, const char* fallback, ...) {
    auto* buffer = static_cast<char*>(AllocateObject(0x200));
    const auto* format = MLString_KeyLookupPtrDef(key, 1, fallback);
    std::va_list arguments;
    va_start(arguments, fallback);
    FormatDesktopText(buffer, format, arguments);
    va_end(arguments);
    {
        ScopedString assigned;
        AssignString(result, nullptr, &assigned.value, buffer);
    }
    DeleteObject(buffer);
}

} // namespace dk::mm_instant
