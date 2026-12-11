#include "editor/me_brush_object.h"

#include "render/backbuf.h"
#include "sim/buildid.h"
#include "core/dk_globals.h"
#include "core/dk_imports.h"
#include "render/graph.h"
#include "sim/iterate.h"
#include "editor/me.h"
#include "editor/me_bigmap.h"
#include "editor/me_brush.h"
#include "editor/me_brush_build.h"
#include "editor/me_brush_ovl.h"
#include "editor/me_brush_region.h"
#include "editor/me_brush_start.h"
#include "editor/me_brush_unit.h"
#include "editor/me_font.h"
#include "editor/me_minimap.h"
#include "editor/me_orders.h"
#include "editor/me_path.h"
#include "editor/me_stats.h"
#include "editor/me_terrain.h"
#include "menus/mm_instant_scrollbox.h"
#include "world/region.h"
#include "render/sortdisp.h"
#include "render/sprite.h"

#include <algorithm>
#include <cstdlib>

namespace dk::me_brush {
namespace {

using namespace mm_instant;

auto& pending_selection() noexcept { return pending_editor_selection; }
auto& pending_removal() noexcept { return pending_editor_removal; }
auto& selection() noexcept { return editor_selection; }
std::uint8_t list_destruction_flags_storage{};
inline auto& list_destruction_flags() noexcept { return list_destruction_flags_storage; }
auto& map_object() noexcept { return map_editor.map_object; }
inline auto& map_clip() noexcept { return ::dk::map_clip_rectangle; }

template<class... Args>
void empty_node_operation(ObjectNode*, void*, Args...) {}

int node_false(ObjectNode*, void*) { return 0; }
int node_true(ObjectNode*, void*) { return 1; }
int node_unequal(ObjectNode*, void*, ObjectNode*) { return 0; }
void* node_null(ObjectNode*, void*) { return nullptr; }

ObjectNode* delete_base_node(ObjectNode* node, void*, unsigned flags) {
    return DeleteNode(node, flags);
}

NativeRect* empty_bounds(ObjectNode*, void*, NativeRect* result) {
    result->vtable = MakeNativeRect({}).vtable;
    return result;
}

int intersects(ObjectNode* node, void*, const NativeRect* query) {
    NativeRect bounds;
    slot<NativeRect* (*)(ObjectNode*, void*, NativeRect*)>(node, 0x10)(node, nullptr, &bounds);
    const auto& a = bounds.coordinates;
    const auto& b = query->coordinates;
    return b.x + b.width >= a.x && a.x + a.width >= b.x &&
           b.y + b.height >= a.y && a.y + a.height >= b.y;
}

template<class... Args>
void brush_call(ME_OBJECT_BRUSH* brush, unsigned offset, Args... args) {
    dispatch(&brush->base, offset, args...);
}

void remove(ObjectList& list, ObjectNode& node) {
    if (node.previous) node.previous->next = node.next;
    else list.head = node.next;
    if (node.next) node.next->previous = node.previous;
    else list.tail = node.previous;
    node.next = nullptr;
    node.previous = nullptr;
    --list.count;
}

ObjectNode* pop(ObjectList& list) {
    auto* node = list.head;
    if (node) remove(list, *node);
    return node;
}

void append(ObjectList& list, ObjectNode* node) {
    if (!node) return;
    node->previous = list.tail;
    if (list.tail) list.tail->next = node;
    else list.head = node;
    list.tail = node;
    ++list.count;
}

void destroy_node(ObjectNode* node) {
    slot<ObjectNode* (*)(ObjectNode*, void*, unsigned)>(node, 0)(node, nullptr, 1);
}

void destroy_list(ObjectList& list, unsigned flag) {
    auto& flags = list_destruction_flags();
    if (flags & flag) return;
    flags |= flag;
    while (auto* node = pop(list)) destroy_node(node);
}

template<class Visit>
void visit_selected(Visit visit) {
    for (auto* node = selection().head; node; node = node->next) visit(node);
}

ObjectNode* find_selected(ObjectNode* candidate) {
    for (auto* node = selection().head; node; node = node->next) {
        if (slot<int (*)(ObjectNode*, void*, ObjectNode*)>(node, 0x0C)(node, nullptr, candidate)) {
            return node;
        }
    }
    return nullptr;
}

void refresh_desktop() {
    auto* desktop = me_editor_prefix().desktop;
    const auto* table = static_cast<const mm_instant::Desktop*>(desktop)->table;
    reinterpret_cast<void (*)(void*, void*, const NativeRect*)>(table[0x78 / 4])(desktop, nullptr, nullptr);
}

void refresh_outstanding() {
    MeOutstanding_Update(&::dk::editor_outstanding, nullptr);
}

void highlight_selection(bool highlight) {
    visit_selected([highlight](ObjectNode* node) { call(node, highlight ? 0x14 : 0x18); });
    auto& flags = map_object()->flags;
    flags = highlight ? flags & ~8U : flags | 8U;
}

NativeRect brush_clip(const ME_OBJECT_BRUSH& brush) {
    const auto& r = brush.base.bounds;
    return {r.table, {r.x, r.y, r.width, r.height}};
}

const NativePoint* mouse_point(const Mouse* mouse) {
    return reinterpret_cast<const NativePoint*>(mouse);
}

void draw_outline(const ME_OBJECT_BRUSH& brush, const NativePoint& screen) {
    const auto& r = brush.base.bounds;
    const GRAPH_CLIP_RECT clip{r.x, r.y, r.width, r.height};
    const int half = brush.size * 12;
    if (brush.shape == 0) {
        Graph_BmpHollowBox(Backbuf_GetBackbuffer(), &clip, nullptr, screen.x - half, screen.y - half,
                           half * 2 + 13, half * 2 + 13, 15);
    } else if (brush.shape == 1) {
        const int inset = brush.size == 1 ? 6 : 18;
        const int radius = brush.size == 1 ? 18 : half + 12;
        Graph_BmpCircle(Backbuf_GetBackbuffer(), &clip, nullptr, screen.x + inset, screen.y + inset, radius, 15);
    } else if (brush.shape == 2) {
        const int start = (-1 - brush.size) / 2 * 24;
        const int left = screen.x + start;
        const int top = screen.y + start;
        const int mid_x = left + half + 12;
        const int mid_y = top + half + 12;
        const int right = left + (brush.size + 1) * 24;
        const int bottom = top + (brush.size + 1) * 24;
        const auto color = ::dk::interface_frame_palette[9];
        Graph_BmpLine(Backbuf_GetBackbuffer(), &clip, nullptr, left, mid_y, mid_x, top, color);
        Graph_BmpLine(Backbuf_GetBackbuffer(), &clip, nullptr, mid_x, top, right, mid_y, color);
        Graph_BmpLine(Backbuf_GetBackbuffer(), &clip, nullptr, mid_x, bottom, right, mid_y, color);
        Graph_BmpLine(Backbuf_GetBackbuffer(), &clip, nullptr, left, mid_y, mid_x, bottom, color);
    }
}

bool independent_unit(UNIT* unit) {
    return !BuildId_Valid(&unit->pickup_building) && !BuildId_Valid(&unit->service_building);
}

template<class Node, class Entity, auto Construct>
ObjectNode* allocate_node(Entity* entity) {
    auto* node = static_cast<Node*>(AllocateObject(sizeof(Node)));
    return node ? reinterpret_cast<ObjectNode*>(Construct(node, nullptr, entity)) : nullptr;
}

template<class Make>
void add_candidate(ME_OBJECT_BRUSH* brush, ObjectNode* probe, Make make) {
    const int action = slot<int (*)(ME_BRUSH*, void*, ObjectNode*)>(
        &brush->base, 0x7C)(&brush->base, nullptr, probe);
    if (action == 1) append(pending_selection(), make());
    else if (action == 2) append(pending_removal(), make());
}

struct RegionProbe {
    ObjectNode base;
    int right, bottom;
    REGION* region;
    int drag;
};

using me_brush_start::StartPosition;
struct StartProbe {
    ObjectNode base;
    StartPosition* position;
};

RegionProbe* construct_region(RegionProbe* node, void*, REGION* region) {
    me_brush_region::ConstructNode(reinterpret_cast<me_brush_region::RegionNode*>(node), nullptr, region);
    return node;
}

StartProbe* construct_start(StartProbe* node, void*, StartPosition* point) {
    me_brush_start::ConstructNode(reinterpret_cast<me_brush_start::StartNode*>(node), nullptr, point);
    return node;
}

StartPosition* start_point(TEAM& team) { return &team.start; }

} // namespace

const NodeTable& BaseNodeTable() {
    // Native MeObjectNode table at 005B2938. Inherited virtuals with no
    // operation retain their distinct argument counts for x86 callers.
    static const auto table = [] {
        NodeTable result;
        result.fill(reinterpret_cast<std::uintptr_t>(empty_node_operation<>));
        assign(result, 0, delete_base_node);
        for (unsigned offset : {4U, 0x1CU, 0x40U, 0x44U, 0x48U, 0x4CU, 0x5CU}) {
            assign(result, offset, node_false);
        }
        assign(result, 8, node_null);
        assign(result, 0x0C, node_unequal);
        assign(result, 0x10, empty_bounds);
        assign(result, 0x24, empty_node_operation<const NativePoint*, const NativePoint*>);
        assign(result, 0x30, empty_node_operation<const NativeRect*>);
        assign(result, 0x34, empty_node_operation<const NativeRect*>);
        assign(result, 0x38, empty_node_operation<int, int, int, int>);
        assign(result, 0x3C, intersects);
        assign(result, 0x50, node_null);
        assign(result, 0x54, empty_node_operation<const TRAIL*, int>);
        assign(result, 0x58, empty_node_operation<int>);
        assign(result, 0x68, node_true);
        return result;
    }();
    return table;
}

void ConstructNode(ObjectNode* node, const NodeTable& table) {
    node->table = table.data();
    node->next = nullptr;
    node->previous = nullptr;
    node->flags &= ~1U;
}

void DestroyObjectNode(ObjectNode* node, void*) {
    me_terrain::DestroyListNode(node, nullptr);
}

ObjectNode* DeleteNode(ObjectNode* node, unsigned flags) {
    DestroyObjectNode(node, nullptr);
    if (flags & 1U) DeleteObject(node);
    return node;
}

NativeRect* SpriteBounds(NativeRect* result, const DISPLAY_ELEMENT* element, int x, int y) {
    const auto rotation = Sortdisp_GetOrientation(element);
    const auto frame = Sortdisp_GetFrame(element);
    const auto* sprite = Sortdisp_GetSprite(element);
    int hotspot_x, hotspot_y;
    Sprite_Hotspot(sprite, 0, frame, rotation, &hotspot_x, &hotspot_y);
    *result = MakeNativeRect({x - hotspot_x, y - hotspot_y, Sprite_XSize(sprite), Sprite_YSize(sprite)});
    return result;
}

int IsNodeVisible(ObjectNode* node) {
    NativeRect rect;
    slot<NativeRect* (*)(ObjectNode*, void*, NativeRect*)>(node, 0x10)(node, nullptr, &rect);
    const auto& bounds = rect.coordinates;
    const int x = bounds.x - ::dk::view_pixel_origin.x;
    const int y = bounds.y - ::dk::view_pixel_origin.y;
    return x >= 0 && y >= 0 && x + bounds.width <= 456 && y + bounds.height <= 456;
}

void DrawFootprint(int x, int y, int width, int height, const std::uint8_t* status) {
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            const auto cell = status[row * width + column];
            if (!cell) continue;
            const auto tile = MakeNativePoint(x + column, y + row);
            NativePoint screen;
            Me_MapTileToScreen(&screen, &tile);
            const auto* remap = cell == 1 ? ::dk::active_shade_palette + 0x1900 :
                                           (::dk::palette_remaps + 0xA00);
            Graph_BmpRemap(Backbuf_GetBackbuffer(), map_clip(), nullptr, screen.x - 12, screen.y - 12, 24, 24, remap);
        }
    }
}

void DrawTeamText(int x, int y, int id, int team, const char* id_shadow, const char* id_text,
                  const char* team_shadow, const char* team_text) {
    const auto point = MakeNativePoint(x, y);
    NativePoint screen;
    Me_MapToScreen(&screen, &point);
    auto print = [&screen](const char* shadow, const char* format, int value) {
        const auto* clip = map_object() ? &map_object()->rect : nullptr;
        me_font::PrintFormat(map_editor.fonts[0], screen.x + 1, screen.y + 1, clip,
                             shadow, value);
        me_font::PrintFormat(map_editor.fonts[1], screen.x, screen.y, clip,
                             format, value);
    };
    if (map_editor.show_object_ids) {
        print(id_shadow, id_text, id);
        const auto* font = map_editor.fonts[2];
        screen.y += ::dk::g_latin_fonts ? ::dk::font_slot_height(font->index) :
                                           ::dk::japanese_font_height_word();
    }
    if (map_editor.show_object_owners) print(team_shadow, team_text, team + 1);
}

void CountUnit(const UNIT* unit, int team, int delta) {
    auto& stats = map_editor.teams[team];
    stats.units += delta;
    stats.worth += unit->type->material_cost * delta;
}

void ApplyEditorUnitDefaults(UNIT* unit) {
    const auto& defaults = me_orders::EditorOrders().defaults;
    unit->default_behavior[0] = unit->behavior[0] = static_cast<unsigned>(defaults.tenacity);
    unit->default_behavior[2] = unit->behavior[2] = static_cast<unsigned>(2 - defaults.preservation_position);
    unit->default_behavior[1] = unit->behavior[1] = static_cast<unsigned>(defaults.autonomy);
}

MeMiniMap* EditorMinimap() { return map_editor.minimap; }

void DestroySelectedList() { destroy_list(selection(), 1); }
void DestroyPendingSelection() { destroy_list(pending_selection(), 2); }
void DestroyPendingRemoval() { destroy_list(pending_removal(), 4); }

void InitializeSelectedList() {
    selection() = {};
    std::atexit(DestroySelectedList);
}

void InitializePendingSelection() {
    pending_selection() = {};
    std::atexit(DestroyPendingSelection);
}

void InitializePendingRemoval() {
    pending_removal() = {};
    std::atexit(DestroyPendingRemoval);
}

void ObjectBrushNewState(ME_OBJECT_BRUSH* brush, void*, int state) {
    NewState(&brush->base, nullptr, state);
    if (state == 1) brush_call(brush, 0xC4);
    auto& flags = map_object()->flags;
    flags = state == 1 ? flags | 8U : flags & ~8U;
}

void ObjectBrushDisplay(ME_OBJECT_BRUSH* brush, void*, const Mouse* mouse) {
    if (brush->base.state != 1 || (brush->base.flags & 2) || editor_big_map.zoom != 1) {
        Display(&brush->base, nullptr, reinterpret_cast<const MeMouse*>(mouse));
        return;
    }
    auto* list = static_cast<ScrollBox*>(brush->base.field_04);
    if (!list) return;
    int index = list->selected;
    auto* row = index < 0 ? nullptr : list->items.first;
    for (; row && index; --index) row = row->next;
    if (row) {
        const auto clip = brush_clip(*brush);
        reinterpret_cast<void (*)(ScrollItem*, void*, const Mouse*, const NativeRect*)>(
            row->vtable[0x24 / 4])(row, nullptr, mouse, &clip);
    }
    if (brush->size <= 1 || !(list->state & 4)) return;
    NativePoint tile, screen;
    Me_ScreenToMapTile(&tile, mouse_point(mouse));
    Me_MapTileToScreen(&screen, &tile);
    draw_outline(*brush, screen);
}

void ObjectBrushSight(ME_OBJECT_BRUSH* brush, void*) {
    const auto clip = brush_clip(*brush);
    visit_selected([&](ObjectNode* node) { call(node, 0x30, &clip); });
}

void ObjectBrushTeam(ME_OBJECT_BRUSH* brush, void*) {
    const auto clip = brush_clip(*brush);
    visit_selected([&](ObjectNode* node) { call(node, 0x34, &clip); });
}

void ObjectBrushSetAI(ME_OBJECT_BRUSH*, void*, int tenacity, int autonomy, int preservation, int automove) {
    visit_selected([&](ObjectNode* node) { call(node, 0x38, tenacity, autonomy, preservation, automove); });
}

void ObjectBrushPaint(ME_OBJECT_BRUSH* brush, void*, const Mouse* mouse) {
    if (brush->base.state != 1 || editor_big_map.zoom != 1 || !brush->base.field_04) return;
    auto* list = static_cast<Layer*>(brush->base.field_04);
    auto* row = ScrollBoxRandomSelected(list, nullptr);
    if (!row) return;
    const auto paint = reinterpret_cast<void (*)(ScrollItem*, void*, const Mouse*)>(row->vtable[0x20 / 4]);
    if (brush->size <= 1 || !(reinterpret_cast<ScrollBox*>(list)->state & 4)) {
        paint(row, nullptr, mouse);
        return;
    }
    const int extent = brush->size * 24;
    const auto random = &std::rand;
    const int dx = random() % extent - extent / 2;
    const int dy = random() % extent - extent / 2;
    const bool inside = brush->shape == 0 ||
        (brush->shape == 1 && dx * dx + dy * dy <= extent * extent) ||
        (brush->shape == 2 && std::abs(dx) + std::abs(dy) <= extent);
    if (inside) {
        auto shifted = *reinterpret_cast<const MeMouse*>(mouse);
        shifted.position.x += dx;
        shifted.position.y += dy;
        paint(row, nullptr, reinterpret_cast<const Mouse*>(&shifted));
    }
}

void ObjectBrushRelease(ME_OBJECT_BRUSH*, void*) {
    MeMiniMap_UpdateAll(EditorMinimap(), nullptr);
    refresh_outstanding();
    refresh_desktop();
}

void ObjectBrushSelect(ME_OBJECT_BRUSH* brush, void*) {
    while (auto* node = pop(pending_selection())) append(selection(), node);
    while (auto* candidate = pop(pending_removal())) {
        if (auto* node = find_selected(candidate)) {
            remove(selection(), *node);
            destroy_node(node);
        }
    }
    brush_call(brush, 0xCC);
}

void ObjectBrushUnselect(ME_OBJECT_BRUSH* brush, void*, int) {
    if (selection().count) {
        while (auto* node = pop(selection())) {
            call(node, 0x28);
            call(node, 0x18);
            destroy_node(node);
        }
    }
    if (brush->base.state == 1) {
        brush_call(brush, 0, 0);
        me::UnselectLists(&me_editor_prefix(), nullptr);
    }
    brush_call(brush, 0xCC);
}

void ObjectBrushPick(ME_OBJECT_BRUSH*, void*, Mouse*) {}

void ObjectBrushReset(ME_OBJECT_BRUSH*, void*) {
    while (pop(pending_selection())) {}
    while (pop(pending_removal())) {}
    while (auto* node = pop(selection())) {
        call(node, 0x28);
        call(node, 0x18);
        destroy_node(node);
    }
}

void ObjectBrushDeleteSelection(ME_OBJECT_BRUSH* brush, void*) {
    bool deleted = false;
    while (auto* node = pop(selection())) {
        call(node, 0x20);
        destroy_node(node);
        deleted = true;
    }
    if (!deleted) return;
    refresh_outstanding();
    brush_call(brush, 0xCC);
    MeMiniMap_UpdateAll(EditorMinimap(), nullptr);
    refresh_desktop();
}

void ObjectBrushUpdateSelection(ME_OBJECT_BRUSH* brush, void*) {
    while (auto* node = pop(pending_selection())) {
        call(node, 0x18);
        destroy_node(node);
    }
    while (auto* node = pop(pending_removal())) {
        call(node, 0x14);
        destroy_node(node);
    }
    brush_call(brush, 0x78);
}

int ObjectBrushIsSelected(ME_OBJECT_BRUSH*, void*, ObjectNode* node) {
    return find_selected(node) != nullptr;
}

int ObjectBrushSelectionAction(ME_OBJECT_BRUSH* brush, void*, ObjectNode* node) {
    const int left = (std::min)(brush->base.anchor.x, brush->base.current.x);
    const int top = (std::min)(brush->base.anchor.y, brush->base.current.y);
    const auto range = MakeNativeRect({left, top, std::abs(brush->base.anchor.x - brush->base.current.x) + 1,
                                                std::abs(brush->base.anchor.y - brush->base.current.y) + 1});
    NativeRect unused;
    slot<NativeRect* (*)(ObjectNode*, void*, NativeRect*)>(node, 0x10)(node, nullptr, &unused);
    if (!slot<int (*)(ObjectNode*, void*, const NativeRect*)>(node, 0x3C)(node, nullptr, &range)) return 0;
    if (slot<int (*)(ME_BRUSH*, void*, ObjectNode*)>(&brush->base, 0x80)(&brush->base, nullptr, node)) {
        call(node, 0x18);
        return 2;
    }
    call(node, 0x14);
    return 1;
}

void ObjectBrushMoveSelection(ME_OBJECT_BRUSH* brush, void*, const NativePoint* delta,
                                        const NativePoint* origin) {
    visit_selected([&](ObjectNode* node) { call(node, 0x24, delta, origin); });
    const auto zero = MakeNativePoint(0, 0);
    visit_selected([&](ObjectNode* node) { call(node, 0x24, &zero, origin); });
    brush->flags |= 1;
}

int ObjectBrushIsSelectedAt(ME_OBJECT_BRUSH*, void*, const Mouse* mouse) {
    NativePoint map;
    Me_ScreenToMap(&map, mouse_point(mouse));
    for (auto* node = selection().head; node; node = node->next) {
        if (ObjectNodeAt(nullptr, nullptr, node, &map)) return 1;
    }
    return 0;
}

void ObjectBrushLostControl(ME_OBJECT_BRUSH*, void*) { highlight_selection(false); }
void ObjectBrushGotControl(ME_OBJECT_BRUSH*, void*) { highlight_selection(true); }

void ObjectBrushOverlayRange(ME_OBJECT_BRUSH* brush, void*) {
    OverlayNode probe{};
    ConstructOverlayNode(&probe, nullptr, nullptr);
    const auto& a = brush->base.anchor;
    const auto& b = brush->base.current;
    const int left = (std::max)(0, ((std::min)(a.x, b.x) / 24 - ::dk::g_mapgrid_extents[2]) / 16);
    const int top = (std::max)(0, ((std::min)(a.y, b.y) / 24 - ::dk::g_mapgrid_extents[3]) / 16);
    const int right = (std::min)(::dk::g_mapgrid_width, (((std::max)(a.x, b.x) + 24) / 24 + 15) / 16);
    const int bottom = (std::min)(::dk::g_mapgrid_height, (((std::max)(a.y, b.y) + 24) / 24 + 15) / 16);
    auto** grid = ::dk::g_mapgrid_rows;
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            for (auto* overlay = grid[y][x].overlay_head; overlay;) {
                auto* next = overlay->grid_next;
                if (overlay->type != -1) {
                    probe.overlay = overlay;
                    add_candidate(brush, &probe.base, [overlay] {
                        return allocate_node<OverlayNode, OVERLAY, ConstructOverlayNode>(overlay);
                    });
                }
                overlay = next;
            }
        }
    }
}

void ObjectBrushBuildingRange(ME_OBJECT_BRUSH* brush, void*) {
    BuildingNode probe{};
    ConstructBuildingNode(&probe, nullptr, nullptr);
    ITERATOR iterator;
    Iterate_BuildInit(&iterator, 0, 7);
    while (auto* building = Iterate_BuildNext(&iterator)) {
        probe.building = building;
        add_candidate(brush, &probe.base, [building] {
            return allocate_node<BuildingNode, BUILDING, ConstructBuildingNode>(building);
        });
    }
}

void ObjectBrushUnitRange(ME_OBJECT_BRUSH* brush, void*) {
    UnitNode probe{};
    ConstructUnitNode(&probe, nullptr, nullptr);
    ITERATOR iterator;
    Iterate_UnitInitAll(&iterator);
    while (auto* unit = Iterate_UnitNext(&iterator)) {
        if (!independent_unit(unit)) continue;
        probe.unit = unit;
        add_candidate(brush, &probe.base, [unit] { return allocate_node<UnitNode, UNIT, ConstructUnitNode>(unit); });
    }
}

void ObjectBrushRegionRange(ME_OBJECT_BRUSH* brush, void*) {
    RegionProbe probe{};
    construct_region(&probe, nullptr, nullptr);
    for (auto* region = Region_Iterate(1); region; region = Region_Iterate(0)) {
        probe.region = region;
        add_candidate(brush, &probe.base, [region] {
            return allocate_node<RegionProbe, REGION, construct_region>(region);
        });
    }
}

void ObjectBrushStartRange(ME_OBJECT_BRUSH* brush, void*) {
    StartProbe probe{};
    construct_start(&probe, nullptr, nullptr);
    for (auto& team : teams()) {
        auto* point = start_point(team);
        probe.position = point;
        add_candidate(brush, &probe.base, [point] {
            return allocate_node<StartProbe, StartPosition, construct_start>(point);
        });
    }
}

void ObjectBrushSelectRange(ME_OBJECT_BRUSH* brush, void*) {
    ObjectBrushUnitRange(brush, nullptr);
    ObjectBrushBuildingRange(brush, nullptr);
    ObjectBrushOverlayRange(brush, nullptr);
    ObjectBrushRegionRange(brush, nullptr);
    ObjectBrushStartRange(brush, nullptr);
}

int ObjectNodeAt(ME_OBJECT_BRUSH*, void*, ObjectNode* node, const NativePoint* point) {
    const auto rect = MakeNativeRect({point->x, point->y, 1, 1});
    return slot<int (*)(ObjectNode*, void*, const NativeRect*)>(node, 0x3C)(node, nullptr, &rect);
}

ObjectNode* ObjectBrushUnitAt(ME_OBJECT_BRUSH* brush, void*, const NativePoint* point) {
    UnitNode probe{};
    ConstructUnitNode(&probe, nullptr, nullptr);
    ITERATOR iterator;
    Iterate_UnitInitAll(&iterator);
    while (auto* unit = Iterate_UnitNext(&iterator)) {
        probe.unit = unit;
        if (ObjectNodeAt(brush, nullptr, &probe.base, point)) return allocate_node<UnitNode, UNIT, ConstructUnitNode>(unit);
    }
    return nullptr;
}

ObjectNode* ObjectBrushBuildingAt(ME_OBJECT_BRUSH* brush, void*, const NativePoint* point) {
    BuildingNode probe{};
    ConstructBuildingNode(&probe, nullptr, nullptr);
    ITERATOR iterator;
    Iterate_BuildInit(&iterator, 0, 7);
    while (auto* building = Iterate_BuildNext(&iterator)) {
        probe.building = building;
        if (ObjectNodeAt(brush, nullptr, &probe.base, point)) {
            return allocate_node<BuildingNode, BUILDING, ConstructBuildingNode>(building);
        }
    }
    return nullptr;
}

ObjectNode* ObjectBrushOverlayAt(ME_OBJECT_BRUSH* brush, void*, const NativePoint* point) {
    OverlayNode probe{};
    ConstructOverlayNode(&probe, nullptr, nullptr);
    for (auto* overlay = overlay_head(); overlay; overlay = overlay->next) {
        if (overlay->type == -1) continue;
        probe.overlay = overlay;
        if (ObjectNodeAt(brush, nullptr, &probe.base, point)) {
            return allocate_node<OverlayNode, OVERLAY, ConstructOverlayNode>(overlay);
        }
    }
    return nullptr;
}

ObjectNode* ObjectBrushRegionAt(ME_OBJECT_BRUSH* brush, void*, const NativePoint* point) {
    RegionProbe probe{};
    construct_region(&probe, nullptr, nullptr);
    for (auto* region = Region_Iterate(1); region; region = Region_Iterate(0)) {
        probe.region = region;
        if (ObjectNodeAt(brush, nullptr, &probe.base, point)) {
            return allocate_node<RegionProbe, REGION, construct_region>(region);
        }
    }
    return nullptr;
}

ObjectNode* ObjectBrushStartAt(ME_OBJECT_BRUSH* brush, void*, const NativePoint* point) {
    StartProbe probe{};
    construct_start(&probe, nullptr, nullptr);
    for (auto& team : teams()) {
        auto* start = start_point(team);
        probe.position = start;
        if (ObjectNodeAt(brush, nullptr, &probe.base, point)) {
            return allocate_node<StartProbe, StartPosition, construct_start>(start);
        }
    }
    return nullptr;
}

void ObjectBrushNextTeam(ME_OBJECT_BRUSH*, void*) {
    visit_selected([](ObjectNode* node) { call(node, 0x2C); });
}

void ObjectBrushSelectTeamBuildings(ME_OBJECT_BRUSH* brush, void*, int team) {
    brush_call(brush, 0x5C, 0);
    ITERATOR iterator;
    Iterate_BuildInit(&iterator, 0, 7);
    while (auto* building = Iterate_BuildNext(&iterator)) {
        if (team != -1 && building->team != team) continue;
        if (auto* node = allocate_node<BuildingNode, BUILDING, ConstructBuildingNode>(building)) {
            call(node, 0x14);
            append(selection(), node);
        }
    }
}

void ObjectBrushSelectTeamUnits(ME_OBJECT_BRUSH* brush, void*, int team) {
    brush_call(brush, 0x5C, 0);
    ITERATOR iterator;
    Iterate_UnitInitAll(&iterator);
    while (auto* unit = Iterate_UnitNext(&iterator)) {
        if ((team != -1 && static_cast<std::int8_t>(unit->team) != team) || !independent_unit(unit)) continue;
        if (auto* node = allocate_node<UnitNode, UNIT, ConstructUnitNode>(unit)) {
            call(node, 0x14);
            append(selection(), node);
        }
    }
}

void ObjectBrushSelectAllOverlays(ME_OBJECT_BRUSH* brush, void*) {
    brush_call(brush, 0x5C, 0);
    for (auto* overlay = overlay_head(); overlay; overlay = overlay->next) {
        if (overlay->type == -1) continue;
        if (auto* node = allocate_node<OverlayNode, OVERLAY, ConstructOverlayNode>(overlay)) {
            call(node, 0x14);
            append(selection(), node);
        }
    }
}

void ObjectBrushResetSelected(ME_OBJECT_BRUSH*, void*) {
    visit_selected([](ObjectNode* node) { call(node, 0x28); });
    MeMiniMap_UpdateAll(EditorMinimap(), nullptr);
}

void ObjectBrushRemoveDuplicateOverlays(ME_OBJECT_BRUSH* brush, void*) {
    brush_call(brush, 0xC0);
    const auto type = [](ObjectNode* node) { return slot<int (*)(ObjectNode*, void*)>(node, 4)(node, nullptr); };
    visit_selected([&](ObjectNode* node) {
        if (type(node) != 3) return;
        for (auto* other = node->next; other;) {
            auto* next = other->next;
            if (type(other) == 3 && other->x == node->x && other->y == node->y) {
                call(other, 0x20);
                remove(selection(), *other);
            }
            other = next;
        }
    });
    MeMiniMap_UpdateAll(EditorMinimap(), nullptr);
}

void ObjectBrushUpdateMenus(ME_OBJECT_BRUSH*, void*) {
    auto& orders = me_orders::EditorOrders();
    auto& tenacity = orders.masks.tenacity;
    auto& autonomy = orders.masks.autonomy;
    auto& preservation = orders.masks.preservation_position;
    auto& automove = orders.order_mask;
    auto& trail_mode = map_editor.paths.direction_mask;
    tenacity = autonomy = preservation = automove = trail_mode = 0;
    visit_selected([&](ObjectNode* node) {
        const auto mask = [node](unsigned offset) {
            return slot<unsigned (*)(ObjectNode*, void*)>(node, offset)(node, nullptr);
        };
        automove |= mask(0x4C);
        if (!mask(0x4C)) {
            autonomy |= mask(0x44);
            preservation |= mask(0x48);
            tenacity |= mask(0x40);
        }
        trail_mode |= mask(0x5C);
    });
    me_orders::OnSelect(&orders, nullptr);
    me_path::OnSelect(&map_editor.paths, nullptr);
}

void ObjectBrushDuplicateSelection(ME_OBJECT_BRUSH*, void*) {
    const auto delta = MakeNativePoint(24, 24);
    const auto origin = MakeNativePoint(0, 0);
    visit_selected([&](ObjectNode* node) {
        call(node, 0x60);
        call(node, 0x24, &delta, &origin);
    });
    refresh_outstanding();
    refresh_desktop();
    MeMiniMap_UpdateAll(EditorMinimap(), nullptr);
}

void ObjectBrushDrawAfterMap(ME_OBJECT_BRUSH*, void*) {
    if (!selection().count) return;
    visit_selected([](ObjectNode* node) {
        if (slot<int (*)(ObjectNode*, void*)>(node, 0x68)(node, nullptr)) call(node, 0x64);
    });
}

void ObjectBrushShutdown(ME_OBJECT_BRUSH* brush, void*) {
    brush_call(brush, 0xC4);
}

ClipRegion* ConstructClipRegion(ClipRegion* region, void*, const NativeRect* rect) {
    if (rect) {
        const auto& r = rect->coordinates;
        region->bounds = {r.x, r.y, r.width, r.height};
        region->flags |= 1;
    } else {
        region->flags &= ~1U;
    }
    return region;
}

} // namespace dk::me_brush
