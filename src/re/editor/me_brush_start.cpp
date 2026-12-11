#include "editor/me_brush_start.h"

#include "render/backbuf.h"
#include "core/dk_globals.h"
#include "render/graph.h"
#include "editor/me_brush_object.h"
#include "editor/me_font.h"
#include "editor/me_terrain.h"

#include <algorithm>

namespace dk::me_brush_start {

namespace {
using namespace mm_instant;

const std::uintptr_t* node_table() {
    // Native table 005B29A8 inherits every slot except these overrides.
    static const auto table = [] {
        auto result = me_brush::BaseNodeTable();
        me_brush::assign(result, 0x00, DeleteNode);
        me_brush::assign(result, 0x04, NodeType);
        me_brush::assign(result, 0x08, NodeData);
        me_brush::assign(result, 0x0C, EqualNode);
        me_brush::assign(result, 0x10, NodeBounds);
        me_brush::assign(result, 0x20, RemoveNode);
        me_brush::assign(result, 0x24, MoveNode);
        me_brush::assign(result, 0x28, ResetNode);
        return result;
    }();
    return table.data();
}

StartPosition& team_position(unsigned team) {
    return teams()[team].start;
}

int constrain(int value, int extent) {
    return value < 1 ? 1 : (std::min)(value, extent * 24 - 2);
}
} // namespace

void DisplayLocations(ME_EDITOR_PREFIX*, void*) {
    auto* clipping = map_editor.map_object;
    const auto* rect = clipping ? &clipping->rect : nullptr;
    GRAPH_CLIP_RECT clip;
    if (rect) {
        const auto& bounds = rect->coordinates;
        clip = {bounds.x, bounds.y, bounds.width, bounds.height};
    }
    for (unsigned team = 0; team < 8; ++team) {
        auto& point = team_position(team);
        if (point.x <= 0 || point.y <= 0) continue;
        StartNode item{};
        ConstructNode(&item, nullptr, &point);
        auto* brush = active_editor_brush;
        const bool selected = me_brush::dispatch<int>(brush, 0x80, &item) != 0;
        const auto* colors = ::dk::interface_frame_palette;
        const auto map = MakeNativePoint(point.x, point.y);
        NativePoint screen;
        Me_MapToScreen(&screen, &map);
        const int shadow = colors[selected ? 2 : 4];
        const int color = selected ? colors[9] : teams()[team].palette_colour;
        auto* buffer = Backbuf_GetBackbuffer();
        const auto* graph_clip = rect ? &clip : nullptr;
        const int x = screen.x;
        const int y = screen.y;
        Graph_BmpLine(buffer, graph_clip, nullptr, x - 3, y - 3, x + 7, y + 7, shadow);
        Graph_BmpLine(buffer, graph_clip, nullptr, x + 7, y - 3, x - 3, y + 7, shadow);
        Graph_BmpLine(buffer, graph_clip, nullptr, x - 5, y - 5, x + 5, y + 5, color);
        Graph_BmpLine(buffer, graph_clip, nullptr, x + 5, y - 5, x - 5, y + 5, color);
        me_font::PrintFormat(map_editor.fonts[0], x - 15, y - 18, rect, "Player %d", team + 1);
        me_font::PrintFormat(map_editor.fonts[1], x - 16, y - 19, rect, "Player %d", team + 1);
    }
}

void Draw(ME_BRUSH*, void*, const MeMouse* mouse) {
    auto*& previous = map_editor.previous_start_brush;
    if (!previous) return;
    NativePoint point;
    Me_ScreenToMap(&point, &mouse->position);
    team_position(reinterpret_cast<unsigned&>(::dk::g_editor_selected_team)) = {point.x, point.y};
    me_active_brush() = previous;
    previous = nullptr;
    me_brush::dispatch(me_active_brush(), 0x44);
    me_brush::dispatch(me_active_brush(), 0x30);
}

StartNode* ConstructNode(StartNode* node, void*, StartPosition* position) {
    node->table = node_table();
    node->next = node->previous = nullptr;
    node->flags &= ~1U;
    node->position = position;
    ResetNode(node, nullptr);
    return node;
}

void RemoveNode(StartNode* node, void*) { *node->position = {-1, -1}; }

void MoveNode(StartNode* node, void*, const NativePoint* delta, const NativePoint*) {
    node->tracked.x += delta->x;
    node->tracked.y += delta->y;
    *node->position = {constrain(node->tracked.x, map_width()), constrain(node->tracked.y, map_height())};
}

NativeRect* NodeBounds(StartNode* node, void*, NativeRect* output) {
    *output = MakeNativeRect({node->position->x - 5, node->position->y - 5, 10, 10});
    return output;
}

void ResetNode(StartNode* node, void*) {
    if (node->position) node->tracked = *node->position;
}

StartNode* DeleteNode(StartNode* node, void*, unsigned flags) {
    return static_cast<StartNode*>(me_terrain::DeleteListNode(node, nullptr, flags));
}

int EqualNode(StartNode* node, void*, void* other) {
    const auto* table = *static_cast<const std::uintptr_t* const*>(other);
    return node->position == reinterpret_cast<void* (*)(void*, void*)>(table[2])(other, nullptr);
}

void* NodeData(StartNode* node, void*) { return node->position; }
int NodeType(StartNode*, void*) { return 5; }

} // namespace dk::me_brush_start
