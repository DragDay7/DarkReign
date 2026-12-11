#include "editor/me_brush_path.h"

#include "render/backbuf.h"
#include "core/dk_globals.h"
#include "render/graph.h"
#include "editor/me.h"
#include "editor/me_bigmap.h"
#include "editor/me_font.h"
#include "editor/me_minimap.h"
#include "menus/mm_instant_entry.h"
#include "render/trail.h"

#include <algorithm>

namespace dk::me_brush_path {
namespace {

using mm_instant::MakeNativePoint;
using mm_instant::MakeNativeRect;

constexpr int waypoint_type = 6;

TRAIL& trail(ME_OBJECT_BRUSH* brush) {
    return static_cast<EditorPathBrush*>(brush)->trail;
}

unsigned& trail_flags(ME_OBJECT_BRUSH* brush) {
    return static_cast<EditorPathBrush*>(brush)->trail_flags;
}

ObjectList& selection() {
    return me_brush::editor_selection;
}

template<class Result = void, class... Args>
Result dispatch(void* self, unsigned slot, Args... args) {
    const auto* table = *static_cast<const std::uintptr_t**>(self);
    return reinterpret_cast<Result (*)(void*, void*, Args...)>(table[slot / 4])(
        self, nullptr, args...);
}

void unlink(ObjectList& list, ObjectNode* node) {
    if (node->previous) node->previous->next = node->next;
    else list.head = node->next;
    if (node->next) node->next->previous = node->previous;
    else list.tail = node->previous;
    node->previous = nullptr;
    node->next = nullptr;
    --list.count;
}

void release_node(ObjectList& list, ObjectNode* node) {
    unlink(list, node);
    dispatch(node, 0x28);
    dispatch(node, 0x18);
    dispatch<void*>(node, 0, 1U);
}

auto brush_bounds(const ME_OBJECT_BRUSH* brush) {
    return GRAPH_CLIP_RECT{brush->base.bounds.x, brush->base.bounds.y,
        brush->base.bounds.width, brush->base.bounds.height};
}

const auto* colors() {
    return ::dk::interface_frame_palette;
}

NativePoint screen_point(int x, int y) {
    const auto tile = MakeNativePoint(x, y);
    NativePoint screen;
    Me_MapTileToScreen(&screen, &tile);
    return screen;
}

NativePoint cursor_tile(const Mouse* mouse) {
    const auto& position = reinterpret_cast<const MeMouse*>(mouse)->position;
    const auto cursor = MakeNativePoint(position.x + 12, position.y + 12);
    NativePoint tile;
    Me_ScreenToMapTile(&tile, &cursor);
    return tile;
}

const me_brush::NodeTable& waypoint_table() {
    static const auto table = [] {
        auto entries = me_brush::BaseNodeTable();
        me_brush::assign(entries, 0x00, DeleteWaypointNode);
        me_brush::assign(entries, 0x04, WaypointType);
        me_brush::assign(entries, 0x08, WaypointData);
        me_brush::assign(entries, 0x0C, EqualWaypoint);
        me_brush::assign(entries, 0x10, WaypointBounds);
        me_brush::assign(entries, 0x20, RemoveWaypointNode);
        me_brush::assign(entries, 0x24, MoveWaypointNode);
        me_brush::assign(entries, 0x28, ResetWaypointNode);
        me_brush::assign(entries, 0x3C, InRange);
        return entries;
    }();
    return table;
}

bool contains_node(const ObjectList& list, ObjectNode* sought) {
    for (auto* node = list.head; node; node = node->next)
        if (dispatch<int>(node, 0x0C, sought)) return true;
    return false;
}

void select_trail_range(ME_OBJECT_BRUSH* brush, TRAIL* source) {
    WaypointNode probe{};
    ConstructWaypointNode(&probe, nullptr, source, nullptr);
    for (auto* waypoint = source->head; waypoint; waypoint = waypoint->next) {
        probe.waypoint = waypoint;
        const int action = dispatch<int>(brush, 0x7C, &probe.base);
        if (action != 1 && action != 2) continue;
        auto* node = static_cast<WaypointNode*>(mm_instant::AllocateObject(sizeof(WaypointNode)));
        if (!node) continue;
        ConstructWaypointNode(node, nullptr, source, waypoint);
        AddNode(action == 1 ? &me_brush::pending_editor_selection : &me_brush::pending_editor_removal,
                nullptr, &node->base);
    }
    DestroyWaypointNode(&probe, nullptr);
}

} // namespace

int DisplayWaypoint(ME_OBJECT_BRUSH* brush, void*, TRAIL* source, WAYPOINT* waypoint, int local) {
    WaypointNode probe{};
    ConstructWaypointNode(&probe, nullptr, source, waypoint);
    const bool selected = (contains_node(selection(), &probe.base) ||
        contains_node(me_brush::pending_editor_selection, &probe.base)) &&
        !contains_node(me_brush::pending_editor_removal, &probe.base);
    const auto screen = screen_point(waypoint->x, waypoint->y);
    const auto clip = brush_bounds(brush);
    auto* bitmap = Backbuf_GetBackbuffer();
    const auto* palette = colors();
    const int shadow_offset = selected ? 3 : 2;
    Graph_BmpCircle(bitmap, &clip, nullptr,
        screen.x + shadow_offset, screen.y + shadow_offset, 8, palette[4]);
    const int color = palette[selected ? 9 : (local ? 10 : 12)];
    Graph_BmpCircle(bitmap, &clip, nullptr, screen.x, screen.y, 8, color);
    if (selected) {
        Graph_BmpCircle(bitmap, &clip, nullptr, screen.x + 1, screen.y, 8, color);
        Graph_BmpCircle(bitmap, &clip, nullptr, screen.x, screen.y + 1, 8, color);
        Graph_BmpCircle(bitmap, &clip, nullptr, screen.x + 1, screen.y + 1, 8, color);
    }
    DestroyWaypointNode(&probe, nullptr);
    return selected;
}

void DisplayWaypointNumber(ME_OBJECT_BRUSH* brush, void*, WAYPOINT* waypoint, int number) {
    const auto screen = screen_point(waypoint->x, waypoint->y);
    const auto bounds = brush_bounds(brush);
    const auto clip = MakeNativeRect({bounds.x, bounds.y, bounds.width, bounds.height});
    me_font::PrintFormat(map_editor.fonts[0], screen.x - 4, screen.y - 5, &clip, "%02d", number);
    me_font::PrintFormat(map_editor.fonts[1], screen.x - 5, screen.y - 6, &clip, "%02d", number);
}

void DisplayTrail(ME_OBJECT_BRUSH* brush, void*, TRAIL* source, int local) {
    auto* first = source->head;
    if (!first) return;
    const auto clip = brush_bounds(brush);
    auto* bitmap = Backbuf_GetBackbuffer();
    const int color = colors()[local ? 10 : 12];
    auto previous = screen_point(first->x, first->y);
    int previous_selected = DisplayWaypoint(brush, nullptr, source, first, local);
    for (auto* waypoint = first->next; waypoint; waypoint = waypoint->next) {
        const auto current = screen_point(waypoint->x, waypoint->y);
        const int selected = DisplayWaypoint(brush, nullptr, source, waypoint, local);
        Graph_BmpLine(bitmap, &clip, nullptr, previous.x, previous.y, current.x, current.y, color);
        if (previous_selected || selected) {
            Graph_BmpLine(bitmap, &clip, nullptr, previous.x + 1, previous.y, current.x + 1, current.y, color);
            Graph_BmpLine(bitmap, &clip, nullptr, previous.x, previous.y + 1, current.x, current.y + 1, color);
            Graph_BmpLine(bitmap, &clip, nullptr, previous.x + 1, previous.y + 1, current.x + 1, current.y + 1, color);
        }
        previous = current;
        previous_selected = selected;
    }
    int number = 0;
    for (auto* waypoint = first; waypoint; waypoint = waypoint->next)
        DisplayWaypointNumber(brush, nullptr, waypoint, number++);
}

WaypointNode* ConstructWaypointNode(WaypointNode* node, void*, TRAIL* source, WAYPOINT* waypoint) {
    me_brush::ConstructNode(&node->base, waypoint_table());
    node->trail = source;
    node->waypoint = waypoint;
    ResetWaypointNode(node, nullptr);
    return node;
}

void RemoveWaypointNode(WaypointNode* node, void*) {
    Trail_RemoveWaypoint(node->trail, node->waypoint);
    node->waypoint = nullptr;
}

int WaypointAt(WaypointNode* node, void*, int x, int y) {
    return Trail_FindWaypoint(node->trail, x, y) != nullptr;
}

void MoveWaypointNode(WaypointNode* node, void*, const NativePoint* delta, const NativePoint*) {
    node->base.x += delta->x;
    node->base.y += delta->y;
    auto* waypoint = node->waypoint;
    const int x = node->base.x / 24;
    const int y = node->base.y / 24;
    if (x == waypoint->x && y == waypoint->y) return;
    const int tile_x = (std::min)((std::max)(x, 1), map_width() - 1);
    const int tile_y = (std::min)((std::max)(y, 1), map_height() - 1);
    if (WaypointAt(node, nullptr, tile_x, tile_y)) return;
    waypoint->x = tile_x;
    waypoint->y = tile_y;
}

NativeRect* WaypointBounds(WaypointNode* node, void*, NativeRect* result) {
    *result = MakeNativeRect({node->waypoint->x * 24 - 6, node->waypoint->y * 24 - 6, 12, 12});
    return result;
}

void ResetWaypointNode(WaypointNode* node, void*) {
    if (!node->waypoint) return;
    node->base.x = node->waypoint->x * 24;
    node->base.y = node->waypoint->y * 24;
}

void SelectWaypointRange(ME_OBJECT_BRUSH* brush, void*) {
    select_trail_range(brush, &trail(brush));
    for (auto* node = selection().head; node; node = node->next)
        if (auto* source = dispatch<TRAIL*>(node, 0x50)) select_trail_range(brush, source);
}

void SelectRange(ME_OBJECT_BRUSH* brush, void*) {
    SelectWaypointRange(brush, nullptr);
    me_brush::ObjectBrushUnitRange(brush, nullptr);
}

int Contains(ME_OBJECT_BRUSH* brush, void*, int x, int y) {
    return Trail_FindWaypoint(&trail(brush), x, y) != nullptr;
}

void Display(ME_OBJECT_BRUSH* brush, void*, Mouse* mouse) {
    if (brush->base.state == 1 && !(brush->base.flags & 2U)) {
        const auto tile = cursor_tile(mouse);
        const auto cursor = screen_point(tile.x, tile.y);
        const auto clip = brush_bounds(brush);
        auto* bitmap = Backbuf_GetBackbuffer();
        const auto* palette = colors();
        if (const auto* tail = trail(brush).tail) {
            const auto previous = screen_point(tail->x, tail->y);
            Graph_BmpLine(bitmap, &clip, nullptr, cursor.x, cursor.y, previous.x, previous.y, palette[9]);
        }
        Graph_BmpCircle(bitmap, &clip, nullptr, cursor.x + 2, cursor.y + 2, 8, palette[4]);
        Graph_BmpCircle(bitmap, &clip, nullptr, cursor.x, cursor.y, 8, palette[9]);
    }
    me_brush::ObjectBrushDisplay(brush, nullptr, mouse);
}

void DisplayAux(ME_OBJECT_BRUSH* brush, void*) {
    for (auto* node = selection().head; node; node = node->next) {
        if (dispatch<TRAIL*>(node, 0x50))
            DisplayTrail(brush, nullptr, dispatch<TRAIL*>(node, 0x50), 0);
    }
    if (trail(brush).head) DisplayTrail(brush, nullptr, &trail(brush), 1);
}

void MoveSelection(ME_OBJECT_BRUSH*, void*, const NativePoint* delta, const NativePoint* point) {
    for (auto* node = selection().head; node; node = node->next)
        if (dispatch<int>(node, 4) == waypoint_type) dispatch(node, 0x24, delta, point);
}

void Unselect(ME_OBJECT_BRUSH* brush, void*, int leave_waypoint_mode) {
    if (brush->base.state == 1) {
        dispatch(brush, 0, 0);
        me::UnselectLists(&me_editor_prefix(), nullptr);
        return;
    }
    auto& list = selection();
    if (trail_flags(brush) & 1U) {
        bool removed = false;
        for (auto* node = list.head; node;) {
            auto* next = node->next;
            if (dispatch<int>(node, 4) == waypoint_type) {
                release_node(list, node);
                removed = true;
            }
            node = next;
        }
        if (removed || !leave_waypoint_mode) return;
        trail_flags(brush) &= ~1U;
    }
    while (list.head) release_node(list, list.head);
}

void Select(ME_OBJECT_BRUSH* brush, void*) {
    me_brush::ObjectBrushSelect(brush, nullptr);
    if ((trail_flags(brush) & 1U) || !selection().count) return;
    for (auto* node = selection().head; node; node = node->next) {
        if (!dispatch<TRAIL*>(node, 0x50)) continue;
        trail_flags(brush) |= 1U;
        return;
    }
}

int IsSelectedAt(ME_OBJECT_BRUSH* brush, void*, Mouse* mouse) {
    if (!(trail_flags(brush) & 1U))
        return me_brush::ObjectBrushIsSelectedAt(brush, nullptr, mouse);
    NativePoint map_point;
    Me_ScreenToMap(&map_point, &reinterpret_cast<const MeMouse*>(mouse)->position);
    const auto bounds = MakeNativeRect({map_point.x, map_point.y, 1, 1});
    for (auto* node = selection().head; node; node = node->next) {
        if (dispatch<int>(node, 4) == waypoint_type && dispatch<int>(node, 0x3C, &bounds)) return 1;
    }
    return 0;
}

void DeleteSelection(ME_OBJECT_BRUSH*, void*) {
    auto& list = selection();
    bool removed = false;
    for (auto* node = list.head; node;) {
        auto* next = node->next;
        if (dispatch<int>(node, 4) == waypoint_type) {
            dispatch(node, 0x20);
            unlink(list, node);
            dispatch<void*>(node, 0, 1U);
            removed = true;
        }
        node = next;
    }
    if (!removed) return;
    MeMiniMap_UpdateAll(map_editor.minimap, nullptr);
    dispatch(me_editor_prefix().desktop, 0x78, static_cast<const NativeRect*>(nullptr));
}

void Draw(ME_OBJECT_BRUSH* brush, void*, mm_instant_ui::Mouse* mouse) {
    if (!(trail_flags(brush) & 2U)) return;
    const auto tile = cursor_tile(mouse);
    if (Contains(brush, nullptr, tile.x, tile.y)) return;
    Trail_AddWaypoint(&trail(brush), 0, tile.x, tile.y, 0);
    trail_flags(brush) &= ~2U;
}

void Assign(ME_OBJECT_BRUSH* brush, void*, int mode) {
    for (auto* node = selection().head; node; node = node->next)
        dispatch(node, 0x54, &trail(brush), mode);
    Clear(brush, nullptr);
}

void Clear(ME_OBJECT_BRUSH* brush, void*) {
    Trail_ClearTrail(&trail(brush));
}

void Add(ME_OBJECT_BRUSH* brush, void*) {
    dispatch(brush, 0, 1);
    trail_flags(brush) |= 3U;
}

void Release(ME_OBJECT_BRUSH* brush, void*) {
    trail_flags(brush) |= 2U;
    me_brush::ObjectBrushRelease(brush, nullptr);
}

void Init(ME_OBJECT_BRUSH* brush, void*) {
    trail_flags(brush) = (trail_flags(brush) & ~1U) | 2U;
    Trail_InitTrail(&trail(brush));
}

void Shutdown(ME_OBJECT_BRUSH* brush, void*) {
    Clear(brush, nullptr);
    me_brush::ObjectBrushShutdown(brush, nullptr);
}

void Copy(ME_OBJECT_BRUSH* brush, void*) {
    auto& list = selection();
    for (auto* node = list.head; node; node = node->next) {
        if (dispatch<TRAIL*>(node, 0x50)) {
            Clear(brush, nullptr);
            Trail_Copy(&trail(brush), dispatch<TRAIL*>(node, 0x50));
            unlink(list, node);
            AddNode(&list, nullptr, node);
            return;
        }
    }
}

void SetMode(ME_OBJECT_BRUSH*, void*, int mode) {
    for (auto* node = selection().head; node; node = node->next)
        dispatch(node, 0x58, mode);
}

void DestroyWaypointNode(WaypointNode* node, void*) {
    me_brush::DestroyObjectNode(&node->base, nullptr);
}

ObjectNode* DeleteWaypointNode(WaypointNode* node, void*, unsigned flags) {
    return me_brush::DeleteNode(&node->base, flags);
}

void AddNode(ObjectList* list, void*, ObjectNode* node) {
    if (!node) return;
    if (list->tail) {
        node->previous = list->tail;
        list->tail->next = node;
    } else {
        list->head = node;
    }
    list->tail = node;
    ++list->count;
}

ObjectNode* ConstructBaseNode(ObjectNode* node, void*) {
    me_brush::ConstructNode(node, me_brush::BaseNodeTable());
    return node;
}

NativeRect* BaseNodeBounds(ObjectNode*, void*, NativeRect* result) {
    result->vtable = MakeNativeRect({}).vtable;
    return result;
}

int BaseNodeSelected(ObjectNode*, void*) { return 0; }

int InRange(ObjectNode* node, void*, const NativeRect* range) {
    NativeRect bounds;
    dispatch<NativeRect*>(node, 0x10, &bounds);
    const auto& a = bounds.coordinates;
    const auto& b = range->coordinates;
    return a.x + a.width >= b.x && b.x + b.width >= a.x &&
        a.y + a.height >= b.y && b.y + b.height >= a.y;
}

int BaseNodeVisible(ObjectNode*, void*) { return 1; }

ObjectNode* DeleteBaseNode(ObjectNode* node, void*, unsigned flags) {
    return me_brush::DeleteNode(node, flags);
}

int EqualWaypoint(WaypointNode* node, void*, ObjectNode* other) {
    return dispatch<void*>(other, 8) == node->waypoint;
}

WAYPOINT* WaypointData(WaypointNode* node, void*) { return node->waypoint; }

int WaypointType(WaypointNode*, void*) { return waypoint_type; }

} // namespace dk::me_brush_path
