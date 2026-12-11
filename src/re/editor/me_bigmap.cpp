#include "editor/me_bigmap.h"

#include "core/debug.h"
#include "core/dk_globals.h"
#include "render/graph.h"
#include "platform/key.h"
#include "world/map.h"
#include "world/terrain.h"
#include "world/tile.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace dk {
namespace {

inline int& view_x() noexcept { return ::dk::view_pixel_origin.x; }
inline int& view_y() noexcept { return ::dk::view_pixel_origin.y; }
inline int& view_tile_x() noexcept { return ::dk::view_tile_coordinates.x; }
inline int& view_tile_y() noexcept { return ::dk::view_tile_coordinates.y; }
inline auto& editor_flags() noexcept { return reinterpret_cast<int&>(::dk::g_editor_mode_flags); }
int& editor_zoom() noexcept { return editor_big_map.zoom; }
auto& zoom_tile() noexcept { return map_editor.zoom_tile; }
TILE_BITMAP& terrain_buffer() noexcept { return map_terrain_buffer; }

constexpr int tile_size = 24;
constexpr int map_screen_top = 32;
constexpr int zoom_scroll_limit = 456;
constexpr int zoom_buffer_pitch = 480;

struct XY { int x, y; };


XY screen_to_map(const mm_instant::NativePoint& point) {
    const auto zoom = editor_zoom();
    if (zoom > 1) {
        return {point.x * zoom + view_tile_x() * tile_size,
                (point.y - map_screen_top) * zoom + view_tile_y() * tile_size};
    }
    return {point.x + view_x(), point.y - map_screen_top + view_y()};
}

mm_instant::NativePoint* to_tile(mm_instant::NativePoint* result,
                                const mm_instant::NativePoint* point, int divisor, int bias) {
    const auto map = screen_to_map(*point);
    *result = mm_instant::MakeNativePoint((map.x + bias) / divisor, (map.y + bias) / divisor);
    return result;
}

mm_instant::NativePoint* to_screen(mm_instant::NativePoint* result,
                                  const mm_instant::NativePoint* point, int scale, int bias) {
    int x = point->x * scale + bias;
    int y = point->y * scale + bias;
    const auto zoom = editor_zoom();
    if (zoom > 1) {
        x = (x - view_tile_x() * tile_size) / zoom;
        y = (y - view_tile_y() * tile_size) / zoom;
    } else {
        x -= view_x();
        y -= view_y();
    }
    *result = mm_instant::MakeNativePoint(x, y + map_screen_top);
    return result;
}

int drag_speed(int delta, int previous) {
    delta += delta / 5;
    if (std::abs(delta) < 20) previous /= 2;
    if ((previous > 0 && delta < 0) || (previous < 0 && delta > 0)) previous = 0;
    return delta + previous;
}

} // namespace

void MeBigMap_MoveTo(MeBigMap* map, void*, int x, int y) {
    if (map->zoom == 1) {
        Map_ScrollTo(x, y);
        return;
    }
    const int old_x = view_tile_x();
    const int old_y = view_tile_y();
    Map_ScrollToZoom(x, y, map->zoom);
    const int dx = view_tile_x() - old_x;
    const int dy = view_tile_y() - old_y;
    if (!dx && !dy) return;

    const int scaled_tile = tile_size / map->zoom;
    const int shift_x = dx * scaled_tile;
    const int shift_y = dy * scaled_tile;
    if (std::abs(shift_x) >= zoom_scroll_limit || std::abs(shift_y) >= zoom_scroll_limit) {
        MeBigMap_ZoomUpdate(map, nullptr, 1, 0, 0, 0, 0);
        return;
    }
    const int shift = shift_y * zoom_buffer_pitch + shift_x;
    const int bytes = 0x356E8 - std::abs(shift);
    if (bytes <= 0 || bytes >= 0x38400) {
        Debug_Assert(0x49, original_data::str_005FFE60, original_data::str_005FFE3C);
    }
    auto* pixels = terrain_buffer().pixels;
    std::memmove(pixels + (std::max)(0, -shift), pixels + (std::max)(0, shift), bytes);

    const int extent = zoom_scroll_limit / scaled_tile;
    const int rows = (std::abs(shift_y) + scaled_tile - 1) / scaled_tile;
    const int columns = (std::abs(shift_x) + scaled_tile - 1) / scaled_tile;
    if (shift_y < 0) MeBigMap_ZoomUpdate(map, nullptr, 0, 0, 0, extent, rows);
    else MeBigMap_ZoomUpdate(map, nullptr, 0, 0, extent - rows, extent, extent);
    if (shift_x < 0) MeBigMap_ZoomUpdate(map, nullptr, 0, 0, 0, columns, extent);
    else MeBigMap_ZoomUpdate(map, nullptr, 0, extent - columns, 0, extent, extent);
}

void MeBigMap_MoveBy(MeBigMap* map, void*, int dx, int dy) {
    MeBigMap_MoveTo(map, nullptr, view_x() + dx * map->zoom, view_y() + dy * map->zoom);
}

int MeBigMap_EdgeScroll(MeBigMap* map, void*, const MeMouse* mouse,
                                  int top, int left, int bottom, int right) {
    const int old_x = view_x();
    const int old_y = view_y();
    const int step = map->edge_speed;
    if (mouse->position.x <= left || Key_Pressed(0x4B) || Key_Pressed(0xCB)) {
        MeBigMap_MoveBy(map, nullptr, -step, 0);
    } else if (mouse->position.x >= right || Key_Pressed(0x4D) || Key_Pressed(0xCD)) {
        MeBigMap_MoveBy(map, nullptr, step, 0);
    }
    if (mouse->position.y <= top || Key_Pressed(0x48) || Key_Pressed(0xC8)) {
        MeBigMap_MoveBy(map, nullptr, 0, -step);
    } else if (mouse->position.y >= bottom || Key_Pressed(0x50) || Key_Pressed(0xD0)) {
        MeBigMap_MoveBy(map, nullptr, 0, step);
    }
    const bool moved = old_x != view_x() || old_y != view_y();
    map->edge_speed = moved ? (std::min)(map->edge_speed + 1, 24) : 4;
    return moved;
}

void MeBigMap_Scroll(MeBigMap* map, void*, const MeMouse* mouse) {
    map->drag_x = drag_speed(mouse->position.x - mouse->press.x, map->drag_x);
    map->drag_y = drag_speed(mouse->position.y - mouse->press.y, map->drag_y);
    MeBigMap_MoveBy(map, nullptr, map->drag_x, map->drag_y);
}

mm_instant::NativePoint* Me_ScreenToMap(mm_instant::NativePoint* result,
                                                  const mm_instant::NativePoint* point) {
    const auto map = screen_to_map(*point);
    *result = mm_instant::MakeNativePoint(map.x, map.y);
    return result;
}

mm_instant::NativePoint* Me_ScreenToMapTile(mm_instant::NativePoint* result,
                                                      const mm_instant::NativePoint* point) {
    return to_tile(result, point, tile_size, 0);
}

mm_instant::NativePoint* Me_ScreenToMapTile2(mm_instant::NativePoint* result,
                                                       const mm_instant::NativePoint* point) {
    return to_tile(result, point, tile_size, tile_size / 2);
}

mm_instant::NativePoint* Me_MapTile2ToScreen(mm_instant::NativePoint* result,
                                                       const mm_instant::NativePoint* point) {
    return to_screen(result, point, tile_size, -tile_size / 2);
}

mm_instant::NativePoint* Me_ScreenToMapQuarterTile(mm_instant::NativePoint* result,
                                                             const mm_instant::NativePoint* point) {
    return to_tile(result, point, tile_size / 2, 0);
}

mm_instant::NativePoint* Me_MapToScreen(mm_instant::NativePoint* result,
                                                  const mm_instant::NativePoint* point) {
    return to_screen(result, point, 1, 0);
}

mm_instant::NativePoint* Me_MapTileToScreen(mm_instant::NativePoint* result,
                                                      const mm_instant::NativePoint* point) {
    return to_screen(result, point, tile_size, 0);
}

mm_instant::NativePoint* Me_MapQuarterTileToScreen(mm_instant::NativePoint* result,
                                                             const mm_instant::NativePoint* point) {
    return to_screen(result, point, tile_size / 2, 0);
}

void MeBigMap_Draw(MeBigMap* map, void*, int all, int left, int top,
                             int right, int bottom) {
    if (map->zoom > 1) {
        MeBigMap_ZoomUpdate(map, nullptr, all, left, top, right, bottom);
    } else if (all) {
        Map_DirtyArea(0, 0, map_width() - 1, map_height() - 1);
    } else {
        Map_DirtyArea(left + view_tile_x(), top + view_tile_y(),
                      right + view_tile_x(), bottom + view_tile_y());
    }
}

int MeBigMap_UpdateObject(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse* mouse) {
    if (!(editor_flags() & 2)) return 0;
    constexpr unsigned slots[] = {0x30, 0x34, 0x48, 0x4C, 0, 0, 0x50, 0x54, 0x58};
    if (event < 1 || event > 9 || !slots[event - 1]) return 0;
    auto* tool = active_editor_brush;
    const auto* vtable = tool->table;
    const auto entry = vtable[slots[event - 1] / 4];
    if (event == 1) reinterpret_cast<void (*)(void*, void*)>(entry)(tool, nullptr);
    else reinterpret_cast<void (*)(void*, void*, mm_instant_ui::Mouse*)>(entry)(tool, nullptr, mouse);
    return 0;
}

void MeBigMap_ZoomUpdate(MeBigMap* map, void*, int all, int left, int top,
                                   int right, int bottom) {
    const int scale = tile_size / map->zoom;
    const int extent = 20 * map->zoom;
    right = all ? extent : (std::min)(right, extent);
    bottom = all ? extent : (std::min)(bottom, extent);
    left = (std::max)(left, 0);
    top = (std::max)(top, 0);
    const int map_x = view_x() / tile_size;
    const int map_y = view_y() / tile_size;
    const int draw_right = (std::min)(right, map_width() - map_x);
    const int draw_bottom = (std::min)(bottom, map_height() - map_y);
    for (int x = left; x < draw_right; ++x) {
        for (int y = top; y < draw_bottom; ++y) {
            const int tx = view_x() / tile_size + x;
            const int ty = view_y() / tile_size + y;
            auto& tile = zoom_tile();
            Tile_Pixmap(&tile, 0, Map_TileId(tx, ty));
            Terrain_ShadeTile(tx, ty, tile.pixels);
            Graph_BmpScaledCopy(&terrain_buffer(), nullptr, nullptr, x * scale, y * scale,
                                scale, scale, &tile, 0, 0, tile_size, tile_size);
        }
    }
    const auto clear = [scale](int x, int y, int w, int h) {
        Graph_BmpFilledBox(&terrain_buffer(), nullptr, nullptr, x * scale, y * scale, w * scale, h * scale, 0);
    };
    if (draw_right < right && top < draw_bottom) {
        clear(draw_right, top, right - draw_right, draw_bottom - top);
    }
    if (draw_bottom < bottom && left < draw_right) {
        clear(left, draw_bottom, draw_right - left, bottom - draw_bottom);
    }
    if (draw_right < right && top < draw_bottom && draw_bottom < bottom && left < draw_right) {
        clear(draw_right, draw_bottom, right - draw_right, bottom - draw_bottom);
    }
}

} // namespace dk
