#include "editor/me_brush_terrain.h"

#include "render/backbuf.h"
#include "core/dk_globals.h"
#include "render/graph.h"
#include "core/line.h"
#include "world/map.h"
#include "editor/me_minimap.h"
#include "menus/mm_instant_scrollbox.h"
#include "world/terrain.h"
#include "sim/unitmisc.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace dk::me_brush_terrain {
namespace {
using mm_instant::Layer;
using mm_instant::NativePoint;

TerrainBrush& data(ME_BRUSH* brush) { return *reinterpret_cast<TerrainBrush*>(brush); }

MeMiniMap* minimap() { return map_editor.minimap; }
MeBigMap* bigmap() { return &editor_big_map; }
unsigned map_area() { return static_cast<unsigned>(map_width()) * static_cast<unsigned>(map_height()); }
unsigned random_word() { return static_cast<unsigned>(std::rand()); }
unsigned modifiers(const MeMouse* mouse) {
    return static_cast<unsigned>(mouse->modifiers);
}

bool inside(int x, int y, int scale = 1) {
    return x >= 0 && x < map_width() * scale && y >= 0 && y < map_height() * scale;
}

void include_tile(TerrainBrush& brush, int x, int y, int border) {
    if (brush.left == -1 || x < brush.left) brush.left = x;
    if (brush.top == -1 || y < brush.top) brush.top = y;
    if (brush.right == -1 || x >= brush.right) brush.right = x + border;
    if (brush.bottom == -1 || y >= brush.bottom) brush.bottom = y + border;
}

NativePoint paint_center(const MeMouse* mouse, int size) {
    NativePoint center;
    Me_ScreenToMapQuarterTile(&center, &mouse->position);
    const int parity = (size & 1) ? 0 : 1;
    if ((center.x & 1) != parity) --center.x;
    if ((center.y & 1) != parity) --center.y;
    return center;
}

void refresh_paint(TerrainBrush& brush) {
    if (brush.left == -1) return;
    const int view_x = ::dk::view_pixel_origin.x / 24;
    const int view_y = ::dk::view_pixel_origin.y / 24;
    const int border = brush.paint_altitude ? 2 : 0;
    const int left = (std::max)(0, brush.left - view_x - border);
    const int top = (std::max)(0, brush.top - view_y - border);
    const int right = brush.right - view_x + border;
    const int bottom = brush.bottom - view_y + border;
    if (right < 0 || bottom < 0) return;
    if (!brush.paint_altitude) {
        MeBigMap_Draw(bigmap(), nullptr, 0, left, top, right, bottom);
        return;
    }

    int x, y, width, height;
    Terrain_AltitudeChanged(brush.left, brush.top, brush.right - brush.left + 1, brush.bottom - brush.top + 1,
                            &x, &y, &width, &height);
    MeMiniMap_UpdateArea(minimap(), nullptr, x, y, x + width, y + height);
    x -= ::dk::view_tile_coordinates.x;
    y -= ::dk::view_tile_coordinates.y;
    MeBigMap_Draw(bigmap(), nullptr, 0, x, y, x + width, y + height);
}
} // namespace

ME_BRUSH* Construct(ME_BRUSH* brush, void*) {
    // Native table 005B2BA8.
    static const auto table = [] {
        auto result = me_brush::BaseTable();
        const auto assign = [&result](unsigned slot, auto method) {
            result[slot / 4] = reinterpret_cast<std::uintptr_t>(method);
        };
        assign(0x20, Draw);
        assign(0x24, Display);
        assign(0x38, Release);
        assign(0x3C, Initialize);
        assign(0x40, Shutdown);
        assign(0x5C, Unselect);
        assign(0x60, Pick);
        assign(0x8C, IncreaseSize);
        assign(0x90, DecreaseSize);
        assign(0x94, NextShape);
        assign(0x98, PreviousShape);
        assign(0x9C, ResetSize);
        return result;
    }();
    me_brush::ConstructBase(*brush, table);
    brush->state = 1;
    auto& state = data(brush);
    state.altitude = state.size = 2;
    state.texture = state.paint_texture = state.mask_inclusive = 1;
    state.variation = state.shape = state.spray = state.paint_altitude = state.reserved = 0;
    state.masks = 1;
    state.visited = state.mask = nullptr;
    state.mask_texture = -1;
    return brush;
}

void Release(ME_BRUSH* brush, void*) {
    if (auto* visited = data(brush).visited) std::memset(visited, 0, map_area());
}

void Unselect(ME_BRUSH* brush, void*, int) {
    me_brush::dispatch(brush, 0, 1);
    auto& state = data(brush);
    if (state.mask) std::memset(state.mask, 1, map_area() * 4U);
    state.mask_texture = -1;
    state.mask_inclusive = 1;
}

void Shutdown(ME_BRUSH* brush, void*) {
    auto& state = data(brush);
    if (state.visited) mm_instant::DeleteObject(state.visited);
    state.visited = nullptr;
    if (state.mask) mm_instant::DeleteObject(state.mask);
    state.mask = nullptr;
}

void Initialize(ME_BRUSH* brush, void*) {
    auto& state = data(brush);
    if (!map_width() || !map_height()) {
        state.visited = nullptr;
        state.mask = nullptr;
        return;
    }
    const auto count = map_area();
    state.visited = static_cast<std::uint8_t*>(mm_instant::AllocateObject(count));
    state.mask = static_cast<std::uint8_t*>(mm_instant::AllocateObject(count * 4U));
    Release(brush, nullptr);
    if (state.mask) std::memset(state.mask, 1, count * 4U);
}

int GetTileTexture(ME_BRUSH*, void*, int x, int y) {
    return Line_GetElement(x, y, original_data::str_005FE5C4, 0x59)->tile_variants & 15;
}

void SetTextureMask(ME_BRUSH* brush, void*, int texture) {
    auto& state = data(brush);
    state.mask_texture = texture;
    if (!state.mask) return;
    const auto stride = map_width() * 2;
    for (int y = 0; y < map_height(); ++y) {
        for (int x = 0; x < map_width(); ++x) {
            const auto tile = Map_TileId(x, y);
            for (int quarter = 0; quarter < 4; ++quarter) {
                const bool matches = static_cast<int>((tile >> (quarter * 4)) & 15U) == texture;
                state.mask[(y * 2 + quarter / 2) * stride + x * 2 + quarter % 2] =
                    matches == (state.mask_inclusive != 0);
            }
        }
    }
}

void DisplayMask(ME_BRUSH* brush, void*) {
    const auto* mask = data(brush).mask;
    if (!mask) return;
    const int zoom = bigmap()->zoom;
    const int extent = zoom * 40;
    const int x0 = ::dk::view_pixel_origin.x / 12;
    const int y0 = ::dk::view_pixel_origin.y / 12;
    for (int j = 0; j < extent; ++j) {
        for (int i = 0; i < extent; ++i) {
            const int x = x0 + i;
            const int y = y0 + j;
            if (!inside(x, y, 2) || mask[y * map_width() * 2 + x]) continue;
            const auto point = mm_instant::MakeNativePoint(x, y);
            NativePoint screen;
            Me_MapQuarterTileToScreen(&screen, &point);
            Graph_BmpRemap(Backbuf_GetBackbuffer(), ::dk::map_clip_rectangle, nullptr,
                           screen.x, screen.y, 12 / zoom, 12 / zoom, (::dk::palette_remaps + 0xA00));
        }
    }
}

void Display(ME_BRUSH* brush, void*, const MeMouse* mouse) {
    if (brush->flags & 2U) return;
    const auto keys = modifiers(mouse);
    if (brush->state == 6) {
        if (!(keys & 8U)) {
            me_brush::dispatch(brush, 0, 1);
            map_editor.map_object->flags |= 2U;
        } else if (keys & 3U) {
            DisplayMask(brush, nullptr);
        }
        return;
    }
    if (brush->state != 1) return;
    if (keys & 8U) {
        map_editor.map_object->flags &= ~2U;
        me_brush::dispatch(brush, 0, 6);
    }
    const auto& state = data(brush);
    auto position = paint_center(mouse, state.size);
    position.x -= state.shape == 1 ? 1 : state.size;
    position.y -= state.shape == 1 ? 1 : state.size;
    NativePoint screen;
    Me_MapQuarterTileToScreen(&screen, &position);
    const GRAPH_CLIP_RECT clip{brush->bounds.x, brush->bounds.y, brush->bounds.width, brush->bounds.height};
    const auto zoom = bigmap()->zoom;
    auto* backbuffer = Backbuf_GetBackbuffer();
    if (state.shape == 0) {
        const int extent = state.size * 24 / zoom + 1;
        Graph_BmpHollowBox(backbuffer, &clip, nullptr, screen.x, screen.y, extent, extent, 15);
    } else if (state.shape == 1) {
        const int offset = 24 / zoom;
        const int radius = state.size == 1 ? 18 : state.size == 2 ? 36 :
                           state.size == 3 ? 48 : (state.size * 3 + 3) * 4;
        Graph_BmpCircle(backbuffer, &clip, nullptr, screen.x + offset, screen.y + offset, radius / zoom, 15);
    } else if (state.shape == 2) {
        const int extent = (state.size + 1) * 24 / zoom;
        const int middle = extent / 2;
        const int color = ::dk::interface_frame_palette[9];
        Graph_BmpLine(backbuffer, &clip, nullptr, screen.x, screen.y + middle, screen.x + middle, screen.y, color);
        Graph_BmpLine(backbuffer, &clip, nullptr, screen.x + middle, screen.y, screen.x + extent, screen.y + middle, color);
        Graph_BmpLine(backbuffer, &clip, nullptr, screen.x + middle, screen.y + extent,
                      screen.x + extent, screen.y + middle, color);
        Graph_BmpLine(backbuffer, &clip, nullptr, screen.x, screen.y + middle, screen.x + middle, screen.y + extent, color);
    }
}

void SetTileTexture(ME_BRUSH* brush, void*, int x, int y, int northwest, int northeast,
                               int southeast, int southwest) {
    auto tile = Map_TileId(x, y);
    const auto& state = data(brush);
    if (state.paint_texture) {
        const int colors[]{northwest, northeast, southeast, southwest};
        bool changed = false;
        for (int quarter = 0; quarter < 4; ++quarter) {
            if (colors[quarter] == -1) continue;
            const int index = (y * 2 + quarter / 2) * map_width() * 2 + x * 2 + quarter % 2;
            if (state.mask && !state.mask[index]) continue;
            const int shift = quarter * 4;
            tile = (tile & ~(15U << shift)) | ((static_cast<unsigned>(colors[quarter]) & 15U) << shift);
            changed = true;
        }
        if (changed) {
            if (state.masks) {
                unsigned selection = random_word() & 3U;
                while (!(state.masks & (1U << selection))) selection = (selection + 1) & 3U;
                tile = (tile & ~0x30000U) | (selection << 16);
            }
            const auto variant = state.variation ? static_cast<unsigned>(state.variation - 1) : random_word();
            tile = (tile & ~0x1C0000U) | ((variant & 7U) << 18);
        }
        Map_SetTileId(x, y, tile);
        include_tile(data(brush), x, y, 1);
    }
    MeMiniMap_UpdateTile(minimap(), nullptr, x, y);
}

void SetQuarterTile(ME_BRUSH* brush, void*, int x, int y) {
    if (!inside(x, y, 2)) return;
    const int color = data(brush).texture;
    constexpr int quarters[]{0, 1, 3, 2};
    const int quarter = quarters[(x & 1) + 2 * (y & 1)];
    SetTileTexture(brush, nullptr, x / 2, y / 2, quarter == 0 ? color : -1, quarter == 1 ? color : -1,
                   quarter == 2 ? color : -1, quarter == 3 ? color : -1);
}

void SetTileAltitude(ME_BRUSH* brush, void*, int x, int y, int altitude) {
    auto& state = data(brush);
    if (!inside(x, y) || !state.paint_altitude || altitude == -3) return;
    const int index = y * map_width() + x;
    if ((altitude == -1 || altitude == -2) && state.visited && state.visited[index]) return;
    if (state.visited) state.visited[index] = 1;
    const int old = Line_GetElement(x, y, original_data::str_005FE5FC, 0x1A0)->height_word & 31;
    if (altitude == -1) altitude = (Line_GetElement(x, y, original_data::str_005FE634, 0x1A2)->height_word & 31) + 1;
    if (altitude == -2) altitude = (Line_GetElement(x, y, original_data::str_005FE66C, 0x1A3)->height_word & 31) - 1;
    altitude = std::clamp(altitude, 2, 11);
    if (altitude == old) return;
    Terrain_SetAltitude(x, y, altitude);
    if (state.left == -1 || x < state.left) state.left = x;
    if (state.top == -1 || y < state.top) state.top = y;
    if (x > state.right) state.right = x;
    if (y > state.bottom) state.bottom = y;
    MeMiniMap_UpdateTile(minimap(), nullptr, x, y);
}

void SmoothAltitude(ME_BRUSH* brush, void*, int x, int y, int altitude, int depth) {
    while (inside(x, y) && depth <= 7) {
        const int high = altitude + 1;
        const int low = altitude - 1;
        int next, paint;
        MAPCELL* cell;
        if ((Line_GetElement(x, y, original_data::str_005FE6A4, 0x1BD)->height_word & 31) > high) {
            cell = Line_GetElement(x, y, original_data::str_005FE6DC, 0x1BE);
            next = paint = high;
        } else {
            if ((Line_GetElement(x, y, original_data::str_005FE714, 0x1C1)->height_word & 31) >= low) return;
            cell = Line_GetElement(x, y, original_data::str_005FE74C, 0x1C2);
            next = low;
            paint = data(brush).altitude;
        }
        cell->height_word = static_cast<std::uint16_t>((cell->height_word & ~31U) | (static_cast<unsigned>(next) & 31U));
        Terrain_SetAltitude(x, y, paint);
        MeMiniMap_UpdateTile(minimap(), nullptr, x, y);
        include_tile(data(brush), x, y, 0);
        ++depth;
        SmoothAltitude(brush, nullptr, x - 1, y, next, depth);
        SmoothAltitude(brush, nullptr, x, y - 1, next, depth);
        SmoothAltitude(brush, nullptr, x, y + 1, next, depth);
        altitude = next;
        ++x;
    }
}

void Pick(ME_BRUSH* brush, void*, const MeMouse* mouse) {
    NativePoint tile;
    Me_ScreenToMapTile(&tile, &mouse->position);
    const int texture = GetTileTexture(brush, nullptr, tile.x, tile.y);
    auto& state = data(brush);
    if (modifiers(mouse) & 3U) {
        state.mask_inclusive = state.mask_texture == texture ? state.mask_inclusive ^ 1 : 1;
        SetTextureMask(brush, nullptr, texture);
        return;
    }
    state.texture = texture;
    const int variation = map_editor.terrain_brush.variation;
    auto* scrollbox = map_editor.textures;
    const auto* scrollbox_table = *reinterpret_cast<const std::uintptr_t* const*>(scrollbox);
    using SelectIndex = void (*)(Layer*, void*, int);
    reinterpret_cast<SelectIndex>(scrollbox_table[0x44 / 4])(scrollbox, nullptr, variation * 16 + texture);
    auto* desktop = me_editor_prefix().desktop;
    const auto* table = *static_cast<const std::uintptr_t**>(desktop);
    reinterpret_cast<void (*)(void*, void*, int)>(table[0x78 / 4])(desktop, nullptr, 0);
}

void Draw(ME_BRUSH* brush, void*, const MeMouse* mouse) {
    auto& state = data(brush);
    const int altitude = state.altitude;
    const int size = state.size;
    const auto center = paint_center(mouse, size);
    const int extension = (state.shape == 1 || state.shape == 2) && size > 1 ? 1 : 0;
    state.left = state.right = state.top = state.bottom = -1;
    for (int y = center.y - size; y < center.y + size + extension; y += 2) {
        for (int x = center.x - size; x < center.x + size + extension; x += 2) {
            if (state.spray && static_cast<int>(random_word() & 255U) >= (12 - size) * 5) continue;
            state.texture = mm_instant::ScrollBoxRandomSelectedIndex(static_cast<Layer*>(brush->field_04), nullptr);
            bool texture_allowed = true;
            if (!state.texture) {
                const int tx = (x + 1) / 2;
                const int ty = (y + 1) / 2;
                texture_allowed = inside(tx, ty);
                const int effect = (Line_GetElement(tx, ty, original_data::str_005FE784, 0x22C)->height_word >> 5) & 31;
                if (effect != 31 && effect != 2) texture_allowed = false;
                else if (Units_UnitAtMapLevel(1, tx, ty)) texture_allowed = false;
            }
            const int dx = x - center.x;
            const int dy = y - center.y;
            if (state.shape == 1 && size != 1 && dx * dx + dy * dy > size * size) continue;
            if (state.shape == 2 && std::abs(dx) + std::abs(dy) - 1 > size) continue;
            if (state.shape < 0 || state.shape > 2) continue;
            if (texture_allowed) {
                SetQuarterTile(brush, nullptr, x, y);
                SetQuarterTile(brush, nullptr, x + 1, y);
                SetQuarterTile(brush, nullptr, x, y + 1);
                SetQuarterTile(brush, nullptr, x + 1, y + 1);
            }
            SetTileAltitude(brush, nullptr, (x + 2) / 2, (y + 2) / 2, altitude);
        }
    }
    refresh_paint(state);
}

void IncreaseSize(ME_BRUSH* brush, void*) { if (data(brush).size < 10) ++data(brush).size; }
void DecreaseSize(ME_BRUSH* brush, void*) { if (data(brush).size > 1) --data(brush).size; }
void NextShape(ME_BRUSH* brush, void*) { auto& shape = data(brush).shape; shape = shape < 2 ? shape + 1 : 0; }
void PreviousShape(ME_BRUSH* brush, void*) { auto& shape = data(brush).shape; shape = shape > 0 ? shape - 1 : 2; }
void ResetSize(ME_BRUSH* brush, void*) { data(brush).size = 1; }

} // namespace dk::me_brush_terrain
