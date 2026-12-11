#include "editor/me_minimap.h"

#include "render/backbuf.h"
#include "core/dk_globals.h"
#include "render/graph.h"
#include "sim/iterate.h"
#include "menus/mm_instant_desktop.h"
#include "world/terrain.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace dk {

struct MeMiniMap {
    mm_instant::BitmapLayer layer;
    TILE_BITMAP terrain, markers, composite;
    mm_instant::NativeRect viewport;
    mm_instant::NativePoint pan, view;
    MeBigMap* bigmap;
    unsigned flags;
};
std::size_t MeMiniMapStorageSize() noexcept { return sizeof(MeMiniMap); }
const TILE_BITMAP& MeMiniMap_Terrain(const MeMiniMap& map) noexcept { return map.terrain; }

namespace {

inline int& view_x() noexcept { return ::dk::view_pixel_origin.x; }
inline int& view_y() noexcept { return ::dk::view_pixel_origin.y; }
int& editor_zoom() noexcept { return editor_big_map.zoom; }
inline auto& frame_colors() noexcept { return ::dk::interface_frame_palette; }

constexpr int tile_size = 24;
constexpr unsigned panning = 1;
constexpr unsigned created = 2;
constexpr unsigned refresh_composite = 4;

const std::uintptr_t* minimap_vtable(const std::uintptr_t* layer_vtable) {
    static const auto table = [layer_vtable] {
        std::array<std::uintptr_t, 17> slots{};
        std::copy_n(layer_vtable - 2, slots.size(), slots.begin());
        slots[2] = reinterpret_cast<std::uintptr_t>(MeMiniMap_Delete);
        slots[7] = reinterpret_cast<std::uintptr_t>(MeMiniMap_Update);
        return slots;
    }();
    return table.data() + 2;
}

std::uint8_t team_color(int team) {
    return static_cast<std::uint8_t>(teams()[team].palette_colour);
}

std::size_t bitmap_size() {
    return static_cast<std::size_t>(map_width()) * map_height();
}

int pixel_index(int x, int y) {
    return y * map_width() + x;
}

void draw_marker(MeMiniMap& map, int offset, std::uint8_t color) {
    map.markers.pixels[offset] = color;
    map.composite.pixels[offset] = color;
}

int move_pan(int start, int delta, int limit) {
    const int next = start + delta;
    return next < 0 ? 0 : (std::min)(next, limit);
}

void desktop_mouse_slot(unsigned slot) {
    auto* desktop = static_cast<mm_instant::Desktop*>(me_editor_prefix().desktop);
    const auto* vtable = desktop->table;
    reinterpret_cast<void (*)(void*, void*)>(vtable[slot])(desktop, nullptr);
}

} // namespace

MeMiniMap* MeMiniMap_Construct(MeMiniMap* map, void*, const char* name,
                                          mm_instant::LayerEvent event, const mm_instant::NativeRect* rect,
                                          MeBigMap* bigmap) {
    mm_instant::ConstructPlainTILayer(reinterpret_cast<mm_instant::Layer*>(map), nullptr, name, event, rect, 0);
    auto& layer = map->layer;
    layer.base.vtable = minimap_vtable(layer.base.vtable);
    layer.base.rect.vtable = layer.base.vtable - 2;
    layer.base.flags |= 0x120;
    layer.flags |= 4;
    map->viewport.vtable = mm_instant::MakeNativeRect({}).vtable;
    map->pan.vtable = mm_instant::MakeNativePoint(0, 0).vtable;
    map->view.vtable = map->pan.vtable;
    map->bigmap = bigmap;
    map->flags &= ~panning;
    return map;
}

MeMiniMap* MeMiniMap_Delete(MeMiniMap* map, void*, unsigned flags) {
    MeMiniMap_Destroy(map, nullptr);
    mm_instant::DestroyTILayer(reinterpret_cast<mm_instant::Layer*>(map), nullptr);
    if (flags & 1) mm_instant::DeleteObject(map);
    return map;
}

void MeMiniMap_Create(MeMiniMap* map, void*) {
    const auto& rect = map->layer.base.rect.coordinates;
    const int available_width = rect.width - 12;
    const int available_height = rect.height - 12;
    Graph_BmpCreate(&map->terrain, map_width(), map_height(), nullptr);
    Graph_BmpCreate(&map->markers, map_width(), map_height(), nullptr);
    Graph_BmpCreate(&map->composite, map_width(), map_height(), nullptr);
    const int width = (std::min)(map_width(), available_width);
    const int height = (std::min)(map_height(), available_height);
    map->viewport.coordinates = {rect.x + 6 + (available_width - width) / 2,
                                 rect.y + 6 + (available_height - height) / 2, width, height};
    map->pan.x = 0;
    map->pan.y = 0;
    MeMiniMap_UpdateAll(map, nullptr);
    map->flags |= created;
}

void MeMiniMap_Destroy(MeMiniMap* map, void*) {
    if (!(map->flags & created)) return;
    Graph_BmpDispose(&map->composite);
    Graph_BmpDispose(&map->markers);
    Graph_BmpDispose(&map->terrain);
    map->flags &= ~created;
}

void MeMiniMap_Draw(MeMiniMap* map, void*) {
    if (!(map->flags & created)) return;
    const int size = 19 * editor_zoom();
    const int tile_x = view_x() / tile_size;
    const int tile_y = view_y() / tile_size;
    if (map->flags & refresh_composite) {
        std::memcpy(map->composite.pixels, map->terrain.pixels, bitmap_size());
        Graph_BmpOverlay(&map->composite, nullptr, nullptr, 0, 0, &map->markers, 0, 0,
                         map_width(), map_height());
        map->flags &= ~refresh_composite;
    }
    map->view.x = tile_x;
    map->view.y = tile_y;
    const auto& rect = map->viewport.coordinates;
    if (map->flags & panning) {
        if (tile_x - map->pan.x + size > rect.width) map->view.x = map->pan.x - size;
        if (tile_y - map->pan.y + size > rect.height) map->view.y = map->pan.y + size;
        map->view.x = (std::max)(map->view.x, map->pan.x);
        map->view.y = (std::max)(map->view.y, map->pan.y);
    } else {
        if (tile_x - map->pan.x + size > rect.width) map->pan.x = tile_x + size - rect.width;
        if (tile_y - map->pan.y + size > rect.height) map->pan.y = tile_y + size - rect.height;
        map->pan.x = (std::min)(map->pan.x, tile_x);
        map->pan.y = (std::min)(map->pan.y, tile_y);
    }
    const GRAPH_CLIP_RECT clip{rect.x, rect.y, rect.width, rect.height};
    Graph_BmpCopy(Backbuf_GetBackbuffer(), &clip, nullptr, rect.x - map->pan.x, rect.y - map->pan.y,
                  &map->composite, 0, 0, map_width(), map_height());
    const int x = rect.x + map->view.x - map->pan.x;
    const int y = rect.y + map->view.y - map->pan.y;
    Graph_BmpHollowBox(Backbuf_GetBackbuffer(), &clip, nullptr, x + 1, y + 1, size, size,
                       frame_colors()[4]);
    Graph_BmpHollowBox(Backbuf_GetBackbuffer(), &clip, nullptr, x, y, size, size,
                       frame_colors()[9]);
}

void MeMiniMap_UpdateAll(MeMiniMap* map, void*) {
    for (int x = 0; x < map_width(); ++x) {
        for (int y = 0; y < map_height(); ++y) {
            map->terrain.pixels[pixel_index(x, y)] = static_cast<std::uint8_t>(Terrain_ShadedAverageTileColor(x, y));
        }
    }
    std::memset(map->markers.pixels, 0, bitmap_size());
    ITERATOR iterator;
    Iterate_BuildInit(&iterator, 0, 7);
    while (const auto* building = Iterate_BuildNext(&iterator)) MeMiniMap_DrawBuilding(map, nullptr, building);
    Iterate_UnitInitAll(&iterator);
    while (const auto* unit = Iterate_UnitNext(&iterator)) MeMiniMap_DrawUnit(map, nullptr, unit);
    for (const auto* overlay = overlay_head(); overlay; overlay = overlay->next) {
        if (overlay->type != -1) MeMiniMap_DrawOverlay(map, nullptr, overlay);
    }
    map->flags |= refresh_composite;
}

void MeMiniMap_UpdateTile(MeMiniMap* map, void*, int x, int y) {
    Graph_BmpPoint(&map->terrain, nullptr, nullptr, x, y, Terrain_ShadedAverageTileColor(x, y));
    const int offset = pixel_index(x, y);
    if (!map->markers.pixels[offset]) map->composite.pixels[offset] = map->terrain.pixels[offset];
}

void MeMiniMap_UpdateArea(MeMiniMap* map, void*, int left, int top, int right, int bottom) {
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) MeMiniMap_UpdateTile(map, nullptr, x, y);
    }
}

void MeMiniMap_DrawBuilding(MeMiniMap* map, void*, const BUILDING* building) {
    if (!building->minimap) return;
    const auto& footprint = *building->minimap;
    for (int x = footprint.x; x < footprint.x + footprint.width; ++x) {
        for (int y = footprint.y; y < footprint.y + footprint.height; ++y) {
            draw_marker(*map, pixel_index(x, y), team_color(footprint.team));
        }
    }
}

void MeMiniMap_DrawUnit(MeMiniMap* map, void*, const UNIT* unit) {
    draw_marker(*map, pixel_index(unit->tile_x, unit->tile_y), team_color(static_cast<std::int8_t>(unit->team)));
}

void MeMiniMap_DrawOverlay(MeMiniMap* map, void*, const OVERLAY* overlay) {
    if (overlay->tile_x >= map_width() || overlay->tile_y >= map_height()) return;
    const int offset = pixel_index(overlay->tile_x, overlay->tile_y);
    if (!map->markers.pixels[offset]) draw_marker(*map, offset, rgb555_palette_indices[0x100]);
}

void MeMiniMap_Update(MeMiniMap* map, void*, mm_instant_ui::Object**, int event,
                                 const MeMouse* mouse) {
    switch (event) {
    case 3: MeMiniMap_LeftDown(map, nullptr, mouse); break;
    case 7: MeMiniMap_RightDown(map, nullptr, mouse); break;
    case 8: MeMiniMap_RightUp(map, nullptr, mouse); break;
    case 9:
        if (mouse->buttons & 1) MeMiniMap_LeftDown(map, nullptr, mouse);
        else MeMiniMap_MouseMoved(map, nullptr, mouse);
        break;
    default: break;
    }
}

void MeMiniMap_LeftDown(MeMiniMap* map, void*, const MeMouse* mouse) {
    const auto& rect = map->viewport.coordinates;
    const int x = map->pan.x + (std::clamp)(mouse->position.x - rect.x - 9, 0, rect.width);
    const int y = map->pan.y + (std::clamp)(mouse->position.y - rect.y - 9, 0, rect.height);
    MeBigMap_MoveTo(map->bigmap, nullptr, x * tile_size, y * tile_size);
}

void MeMiniMap_RightDown(MeMiniMap* map, void*, const MeMouse*) {
    if (map->flags & panning) return;
    desktop_mouse_slot(2);
    map->flags |= panning;
}

void MeMiniMap_RightUp(MeMiniMap* map, void*, const MeMouse*) {
    if (!(map->flags & panning)) return;
    desktop_mouse_slot(3);
    map->flags &= ~panning;
}

void MeMiniMap_MouseMoved(MeMiniMap* map, void*, const MeMouse* mouse) {
    if (!(map->flags & panning)) return;
    const auto& rect = map->viewport.coordinates;
    map->pan.x = move_pan(map->pan.x, mouse->position.x - mouse->press.x, map_width() - rect.width);
    map->pan.y = move_pan(map->pan.y, mouse->position.y - mouse->press.y, map_height() - rect.height);
    MeMiniMap_Draw(map, nullptr);
}

} // namespace dk
