#include "world/mapgrid.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "render/sortdisp.h"
#include "sim/team.h"
#include "core/tlog.h"
#include "sim/unitinit.h"

#include "core/dk_globals.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <functional>

namespace dk {
namespace {

inline auto& mapgrid_rows() noexcept { return ::dk::g_mapgrid_rows; }
inline auto& grid_width() noexcept { return ::dk::g_mapgrid_width; }
inline auto& grid_height() noexcept { return ::dk::g_mapgrid_height; }
inline auto& grid_extents() noexcept { return ::dk::g_mapgrid_extents; }
inline auto& unit_influence() noexcept { return mapgrid_unit_influence; }
std::int32_t building_influence_storage[16]{};
inline auto& building_influence() noexcept { return building_influence_storage; }
inline auto& building_type_count() noexcept { return ::dk::g_building_type_count; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline std::int32_t& log_line() noexcept { return ::dk::g_trace_line; }

std::int32_t grid_sum(std::int32_t value, std::uint32_t offset) {
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(value) + offset);
}

std::int32_t distance(std::int32_t a, std::int32_t b) {
    const auto delta = grid_sum(a, 0U - static_cast<std::uint32_t>(b));
    return delta >= 0 ? delta : grid_sum(b, 0U - static_cast<std::uint32_t>(a));
}

template<class... Args>
void grid_log(int level, const char* file, int line, const char* format, Args... args) {
    log_file() = file;
    log_line() = line;
    ::dk::tlog(level, format, args...);
}

void collect_influence(std::int32_t* table, std::int32_t mask, std::int32_t value) {
    for (++table; mask; ++table, mask >>= 1) {
        if ((mask & 1) && *table < value) *table = value;
    }
}

template<class T, class Next, class Previous>
void insert_head(T*& head, T* value, Next next, Previous previous) {
    if (head) std::invoke(previous, head) = value;
    std::invoke(previous, value) = nullptr;
    std::invoke(next, value) = head;
    head = value;
}

template<class T, class Next, class Previous>
void remove_link(T*& head, T* value, Next next, Previous previous) {
    auto* prev = std::invoke(previous, value);
    auto* following = std::invoke(next, value);
    if (prev) {
        std::invoke(next, prev) = following;
    } else {
        head = following;
    }
    if (following) std::invoke(previous, following) = prev;
    std::invoke(previous, value) = nullptr;
    std::invoke(next, value) = nullptr;
}

MAPGRID_CELL* cell_at(std::int32_t x, std::int32_t y, const char* file,
                      std::int32_t line, const char* format) {
    if (x >= 0 && x < map_width() && y >= 0 && y < map_height()) {
        return &mapgrid_rows()[y / 16][x / 16];
    }
    grid_log(1, file, line, format, x, y, map_width(), map_height());
    return nullptr;
}

template<class Edit>
void edit_influence_links(MAPGRID_CELL& cell, UNIT* unit, std::uint8_t team, Edit edit) {
    if (!(unit->type->flags & 0x20000U)) return;
    auto mask = unit->type->influence_mask;
    for (std::size_t i = 0; mask; ++i, mask >>= 1) {
        if (!(mask & 1)) continue;
        edit(cell.influence_unit_heads[team][i], unit,
             [i](UNIT* entry) -> UNIT*& { return entry->influence_links[i].next; },
             [i](UNIT* entry) -> UNIT*& { return entry->influence_links[i].previous; });
    }
}

template<class Edit>
void edit_building_influence(MAPGRID_CELL& cell, BUILDING* building, int team, Edit edit) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        const auto* type = building->type;
        if (!(type->flags & (1U << slot))) continue;
        auto mask = type->influence[slot].mask;
        for (std::size_t i = 0; mask; ++i, mask >>= 1) {
            if (!(mask & 1)) continue;
            auto& head = slot == 0 ? cell.influence_building_a_heads[team][i] :
                                     cell.influence_building_b_heads[team * 16 + i];
            const auto link = [slot, i](BUILDING* entry) -> BUILDING::InfluenceLinks& {
                return slot == 0 ? entry->production_influence[i] : entry->defense_influence[i];
            };
            edit(head, building,
                 [link](BUILDING* entry) -> BUILDING*& { return link(entry).next; },
                 [link](BUILDING* entry) -> BUILDING*& { return link(entry).previous; });
        }
    }
}

template<class Match>
bool scan_influence(int x, int y, int span, Match match) {
    const auto offset = static_cast<std::uint32_t>(span);
    const auto left = std::max(0, grid_sum(x, 0U - offset) / 16);
    const auto top = std::max(0, grid_sum(y, 0U - offset) / 16);
    const auto right = std::min(grid_width(), grid_sum(x, offset) / 16 + 1);
    const auto bottom = std::min(grid_height(), grid_sum(y, offset) / 16 + 1);
    for (auto row = top; row < bottom; ++row) {
        for (auto col = left; col < right; ++col) {
            if (match(mapgrid_rows()[row][col])) return true;
        }
    }
    return false;
}

bool building_influence_at(int kind, int team, int x, int y, bool second) {
    return scan_influence(x, y, building_influence()[kind], [&](const MAPGRID_CELL& cell) {
        auto* building = second ? cell.influence_building_b_heads[team * 16 + kind - 1] :
                                  cell.influence_building_a_heads[team][kind - 1];
        const auto next = [second, kind](const BUILDING* entry) {
            return (second ? entry->defense_influence : entry->production_influence)[kind - 1].next;
        };
        for (; building; building = next(building)) {
            const auto* type = building->type;
            const auto packed = type->placement;
            const auto half_x = (std::bit_cast<std::int32_t>(packed << 12U) >> 28) / 2;
            const auto half_y = (std::bit_cast<std::int32_t>(packed << 8U) >> 28) / 2;
            const auto range = type->influence[second ? 1 : 0].range;
            const auto center_x = grid_sum(building->tile_x, static_cast<std::uint32_t>(half_x));
            const auto center_y = grid_sum(building->tile_y, static_cast<std::uint32_t>(half_y));
            if (distance(x, center_x) <= range && distance(y, center_y) <= range) return true;
        }
        return false;
    });
}

bool has_influence(int kind, int team, int x, int y) {
    return Mapgrid_SpecialInfluenceUnit(kind, team, x, y) ||
           Mapgrid_SpecialInfluenceBuildingA(kind, team, x, y) ||
           Mapgrid_SpecialInfluenceBuildingB(kind, team, x, y);
}

bool mask_influence(int mask, int team, int x, int y) {
    for (int kind = 1; mask; mask >>= 1, ++kind) {
        if ((mask & 1) && has_influence(kind, team, x, y)) return true;
    }
    return false;
}

struct PixelExtent {
    int left, top, right, bottom;
};

PixelExtent overlay_extent(OVERLAY* overlay) {
    PixelExtent extent{};
    ::dk::Sortdisp_GetExtent(overlay->element, &extent.left, &extent.top,
                               &extent.right, &extent.bottom);
    return extent;
}

MAPGRID_CELL& overlay_cell(int x, int y) {
    const auto col = std::min(map_width() - 1, std::max(0, x)) / 16;
    const auto row = std::min(map_height() - 1, std::max(0, y)) / 16;
    return mapgrid_rows()[row][col];
}

} // namespace

void Mapgrid_Init() {
    grid_width() = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(map_width()) + 15U) / 16;
    grid_height() = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(map_height()) + 15U) / 16;
    mapgrid_rows() = static_cast<MAPGRID_CELL**>(dk_malloc(static_cast<std::size_t>(grid_height()) * sizeof(MAPGRID_CELL*)));
    if (!mapgrid_rows()) {
        ::dk::Debug_Assert(0x44, original_data::str_005CE494,
                                   original_data::str_005CE48C);
    }
    const auto cell_count = static_cast<std::size_t>(grid_width()) * grid_height();
    auto** rows = mapgrid_rows();
    rows[0] = static_cast<MAPGRID_CELL*>(dk_malloc(cell_count * sizeof(MAPGRID_CELL)));
    for (std::int32_t y = 1; y < grid_height(); ++y) rows[y] = rows[y - 1] + grid_width();
    std::fill_n(rows[0], cell_count, MAPGRID_CELL{});
    std::ranges::fill(grid_extents(), 0);
    std::ranges::fill(building_influence(), 0);
    std::ranges::fill(unit_influence(), 0);

    const auto type_count = &::dk::Units_UnitTypeCount;
    const auto type_ptr = &::dk::Units_GetTypePtr;
    for (std::int32_t i = 0; i < type_count(); ++i) {
        const auto* type = type_ptr(i);
        if (type->flags & 0x20000U) {
            collect_influence(unit_influence(), type->influence_mask, type->influence_range);
        }
    }

    auto count = building_type_count();
    for (int i = 0; i < count; ++i) {
        const auto& definition = building_definitions[i];
        for (unsigned slot = 0; slot < 2; ++slot) {
            if (!(definition.flags & (1U << slot))) continue;
            const auto packed = definition.placement;
            const auto a = std::bit_cast<std::int32_t>((packed & 0xFFF00000U) << 8U);
            const auto b = std::bit_cast<std::int32_t>((packed & 0xFFFF0000U) << 12U);
            const auto margin = std::max(a, b) >> 28;
            const auto& influence = definition.influence[slot];
            const auto value = grid_sum(influence.range, static_cast<std::uint32_t>(margin));
            collect_influence(building_influence(), std::bit_cast<int>(influence.mask), value);
        }
    }
}

void Mapgrid_Done() {
    if (auto** rows = mapgrid_rows()) {
        dk_free(reinterpret_cast<void**>(rows));
        dk_free(reinterpret_cast<void**>(&mapgrid_rows()));
        mapgrid_rows() = nullptr;
    }
}

std::int32_t Mapgrid_SpecialInfluenceUnit(int kind, int team, int x, int y) {
    return scan_influence(x, y, unit_influence()[kind], [&](const MAPGRID_CELL& cell) {
        auto* unit = cell.influence_unit_heads[team][kind - 1];
        for (; unit; unit = unit->influence_links[kind - 1].next) {
            const auto range = unit->type->influence_range;
            if (distance(x, unit->tile_x) <= range && distance(y, unit->tile_y) <= range) return true;
        }
        return false;
    });
}

std::int32_t Mapgrid_SpecialInfluenceBuildingA(int kind, int team, int x, int y) {
    return building_influence_at(kind, team, x, y, false);
}

std::int32_t Mapgrid_SpecialInfluenceBuildingB(int kind, int team, int x, int y) {
    return building_influence_at(kind, team, x, y, true);
}

std::int32_t Mapgrid_SpecialInfluence(int kind, int team, int x, int y) {
    return has_influence(kind, team, x, y);
}

std::int32_t Mapgrid_SpecialInfluenceMaskTeam(int mask, int team, int x, int y) {
    return mask_influence(mask, team, x, y);
}

std::int32_t Mapgrid_SpecialInfluenceMaskRelation(int mask, int team, int relation, int x, int y) {
    const auto lowest = &::dk::Team_GetLowestCommonRelation;
    for (int other = 0; other < 9; ++other) {
        if (other != team && lowest(team, other) == relation && mask_influence(mask, other, x, y)) return other;
    }
    return -1;
}

void Mapgrid_PutUnit(UNIT* unit, std::int32_t x, std::int32_t y) {
    auto* cell = cell_at(x, y, original_data::str_005CE4B8, 0x218, original_data::str_005CE4DC);
    if (!cell) return;
    const auto team = unit->team;
    insert_head(cell->unit_heads[team], unit,
                [](UNIT* entry) -> UNIT*& { return entry->grid_link.next; },
                [](UNIT* entry) -> UNIT*& { return entry->grid_link.previous; });
    ++cell->unit_counts[team];
    edit_influence_links(*cell, unit, team, [](auto& head, auto* entry, auto next, auto previous) {
        insert_head(head, entry, next, previous);
    });
}

void Mapgrid_RemoveUnit(UNIT* unit, std::int32_t x, std::int32_t y) {
    auto* cell = cell_at(x, y, original_data::str_005CE508, 0x259, original_data::str_005CE52C);
    if (!cell) return;
    const auto team = unit->team;
    remove_link(cell->unit_heads[team], unit,
                [](UNIT* entry) -> UNIT*& { return entry->grid_link.next; },
                [](UNIT* entry) -> UNIT*& { return entry->grid_link.previous; });
    --cell->unit_counts[team];
    edit_influence_links(*cell, unit, team, [](auto& head, auto* entry, auto next, auto previous) {
        remove_link(head, entry, next, previous);
    });
}

void Mapgrid_MoveUnit(UNIT* unit, std::int32_t x, std::int32_t y,
                                std::int32_t old_x, std::int32_t old_y) {
    if (x / 16 == old_x / 16 && y / 16 == old_y / 16) return;
    Mapgrid_RemoveUnit(unit, old_x, old_y);
    Mapgrid_PutUnit(unit, x, y);
}

void Mapgrid_ChangeFog(std::int32_t left, std::int32_t top, std::int32_t right,
                                 std::int32_t bottom, std::uint32_t mask) {
    const auto start_x = std::max(0, grid_sum(left, 0U - static_cast<std::uint32_t>(grid_extents()[2])) / 16);
    const auto start_y = std::max(0, grid_sum(top, 0U - static_cast<std::uint32_t>(grid_extents()[3])) / 16);
    const auto end_x = std::min(grid_width(), grid_sum(right, 15U) / 16);
    const auto end_y = std::min(grid_height(), grid_sum(bottom, 15U) / 16);
    for (auto y = start_y; y < end_y; ++y) {
        for (auto x = start_x; x < end_x; ++x) {
            mapgrid_rows()[y][x].fog_changed |= static_cast<std::uint8_t>(mask);
        }
    }
}

std::int32_t Mapgrid_GetNextFogChangedGrid(std::int32_t* x, std::int32_t* y, std::int32_t team) {
    auto& cursor = grid_extents()[4];
    const auto start = cursor;
    const auto count = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(grid_width()) * grid_height());
    const auto mask = static_cast<std::uint8_t>(1U << (static_cast<std::uint32_t>(team) & 31U));
    if (team < 0 || team >= 9) {
        ::dk::Debug_Assert(0x2D2, original_data::str_005CE578,
                                   original_data::str_005CE558);
    }
    do {
        const auto row = cursor / grid_width();
        const auto col = cursor % grid_width();
        auto& flags = mapgrid_rows()[row][col].fog_changed;
        const bool changed = (flags & mask) != 0;
        if (changed) flags &= static_cast<std::uint8_t>(~mask);
        cursor = grid_sum(count, 0U - static_cast<std::uint32_t>(cursor)) == 1 ? 0 : grid_sum(cursor, 1U);
        if (changed) {
            *x = col;
            *y = row;
            return 1;
        }
    } while (cursor != start);
    return 0;
}

void Mapgrid_PutMiniBuilding(MINI_BUILDING* building) {
    auto* cell = cell_at(building->x, building->y,
                         original_data::str_005CE59C, 0x301, original_data::str_005CE5C0);
    if (cell) insert_head(cell->mini_building_head, building,
                          &MINI_BUILDING::grid_next, &MINI_BUILDING::grid_previous);
}

void Mapgrid_RemoveMiniBuilding(MINI_BUILDING* building) {
    auto* cell = cell_at(building->x, building->y,
                         original_data::str_005CE5EC, 0x31D, original_data::str_005CE610);
    if (cell) remove_link(cell->mini_building_head, building,
                          &MINI_BUILDING::grid_next, &MINI_BUILDING::grid_previous);
}

void Mapgrid_PutBuilding(BUILDING* building, int x, int y) {
    auto* cell = cell_at(x, y, original_data::str_005CE63C, 0x33E, original_data::str_005CE660);
    if (!cell) return;
    const auto footprint = building->type->placement;
    grid_extents()[0] = std::max(grid_extents()[0], std::bit_cast<int>(footprint << 12U) >> 28);
    grid_extents()[1] = std::max(grid_extents()[1], std::bit_cast<int>(footprint << 8U) >> 28);
    const auto team = building->team;
    insert_head(cell->building_heads[team], building, &BUILDING::grid_next, &BUILDING::grid_previous);
    ++cell->building_counts[team];
    edit_building_influence(*cell, building, team, [](auto& head, auto* entry, auto next, auto previous) {
        insert_head(head, entry, next, previous);
    });
}

void Mapgrid_RemoveBuilding(BUILDING* building, int x, int y) {
    auto* cell = cell_at(x, y, original_data::str_005CE68C, 0x3A1, original_data::str_005CE6B0);
    if (!cell) return;
    const auto team = building->team;
    remove_link(cell->building_heads[team], building, &BUILDING::grid_next, &BUILDING::grid_previous);
    --cell->building_counts[team];
    edit_building_influence(*cell, building, team, [](auto& head, auto* entry, auto next, auto previous) {
        remove_link(head, entry, next, previous);
    });
}

void Mapgrid_IterateBuildingsInTileRect(MapgridBuildingVisitor visitor, void* context,
                                                  int left, int top, int right, int bottom) {
    const auto x0 = std::max(0, grid_sum(left, 0U - static_cast<std::uint32_t>(grid_extents()[0])) / 16);
    const auto y0 = std::max(0, grid_sum(top, 0U - static_cast<std::uint32_t>(grid_extents()[1])) / 16);
    const auto x1 = std::min(grid_width(), grid_sum(right, 15U) / 16);
    const auto y1 = std::min(grid_height(), grid_sum(bottom, 15U) / 16);
    for (auto row = y0; row < y1; ++row) {
        for (auto col = x0; col < x1; ++col) {
            for (int team = 0; team < 9; ++team) {
                auto* building = mapgrid_rows()[row][col].building_heads[team];
                while (building) {
                    auto* next = building->grid_next;
                    const auto x = building->tile_x;
                    const auto y = building->tile_y;
                    const auto* type = building->type;
                    const auto packed = type->placement;
                    const auto x_end = grid_sum(x, static_cast<std::uint32_t>(std::bit_cast<int>(packed << 12U) >> 28));
                    const auto y_end = grid_sum(y, static_cast<std::uint32_t>(std::bit_cast<int>(packed << 8U) >> 28));
                    if (x >= left && y >= top && x_end <= right && y_end <= bottom) {
                        visitor(building, context);
                    } else if (x < right && y < bottom && x_end > left && y_end > top) {
                        const auto* footprint = type->footprint;
                        if (!footprint) {
                            grid_log(1, original_data::str_005CE6DC, 0x44D, original_data::str_005CE700,
                                     type->base_sprite_name);
                        } else {
                            const auto pitch = footprint->width;
                            const auto* tiles = static_cast<const std::uint8_t (*)[2]>(footprint->cells);
                            bool overlap = false;
                            for (auto ty = std::max(y, top) - y; ty < std::min(y_end, bottom) - y && !overlap; ++ty) {
                                for (auto tx = std::max(x, left) - x; tx < std::min(x_end, right) - x; ++tx) {
                                    const auto tile = tiles[ty * pitch + tx][0];
                                    if (tile != 31 && tile != 4) {
                                        overlap = true;
                                        break;
                                    }
                                }
                            }
                            if (overlap) visitor(building, context);
                        }
                    }
                    building = next;
                }
            }
        }
    }
}

void Mapgrid_PutOverlay(OVERLAY* overlay) {
    const auto extent = overlay_extent(overlay);
    const auto x = extent.left / 24;
    const auto y = extent.top / 24;
    auto& cell = overlay_cell(x, y);
    grid_extents()[2] = std::max(grid_extents()[2], grid_sum(extent.right, 23U) / 24 - x);
    grid_extents()[3] = std::max(grid_extents()[3], grid_sum(extent.bottom, 23U) / 24 - y);
    overlay->grid_next = cell.overlay_head;
    overlay->grid_previous = nullptr;
    if (cell.overlay_head) cell.overlay_head->grid_previous = overlay;
    cell.overlay_head = overlay;
}

void Mapgrid_RemoveOverlay(OVERLAY* overlay) {
    const auto extent = overlay_extent(overlay);
    remove_link(overlay_cell(extent.left / 24, extent.top / 24).overlay_head, overlay,
                &OVERLAY::grid_next, &OVERLAY::grid_previous);
}

void Mapgrid_IterateOverlaysInPixelRect(MapgridOverlayVisitor visitor, void* context,
                                                  int left, int top, int right, int bottom) {
    const auto grid_begin = [](int pixel, int margin) {
        return std::max(0, grid_sum(pixel / 24, 0U - static_cast<std::uint32_t>(margin)) / 16);
    };
    const auto grid_end = [](int pixel, int limit) {
        return std::min(limit, grid_sum(grid_sum(pixel, 23U) / 24, 15U) / 16);
    };
    const auto x0 = grid_begin(left, grid_extents()[2]);
    const auto y0 = grid_begin(top, grid_extents()[3]);
    const auto x1 = grid_end(right, grid_width());
    const auto y1 = grid_end(bottom, grid_height());
    for (auto row = y0; row < y1; ++row) {
        for (auto col = x0; col < x1; ++col) {
            auto* overlay = mapgrid_rows()[row][col].overlay_head;
            while (overlay) {
                auto* next = overlay->grid_next;
                const auto extent = overlay_extent(overlay);
                if (extent.left < right && extent.top < bottom && extent.right > left && extent.bottom > top) {
                    visitor(overlay, context);
                }
                overlay = next;
            }
        }
    }
}

OVERLAY* Mapgrid_IsOvlAt(int x, int y) {
    const auto left = std::max(0, grid_sum(x, 0U - static_cast<std::uint32_t>(grid_extents()[2])) / 16);
    const auto top = std::max(0, grid_sum(y, 0U - static_cast<std::uint32_t>(grid_extents()[3])) / 16);
    const auto right = std::min(grid_width(), grid_sum(x, 16U) / 16);
    const auto bottom = std::min(grid_height(), grid_sum(y, 16U) / 16);
    for (auto row = top; row < bottom; ++row) {
        for (auto col = left; col < right; ++col) {
            for (auto* overlay = mapgrid_rows()[row][col].overlay_head; overlay;
                 overlay = overlay->grid_next) {
                if (overlay->tile_x == x && overlay->tile_y == y && overlay->owner_id != -1) return overlay;
            }
        }
    }
    return nullptr;
}

void Mapgrid_Show() {
    grid_log(0x40, original_data::str_005CE744, 0x509, original_data::str_005CE768);
    if (!mapgrid_rows()) return;
    for (int row = 0; row < grid_height(); ++row) {
        for (int col = 0; col < grid_width(); ++col) {
            const auto& cell = mapgrid_rows()[row][col];
            for (int team = 0; team < 9; ++team) {
                grid_log(0x40, original_data::str_005CE778, 0x517, original_data::str_005CE79C, row, col, team, cell.unit_counts[team]);
                int remaining = 257;
                std::uint32_t count = 0;
                for (auto* unit = cell.unit_heads[team]; unit && remaining--; unit = unit->grid_link.next) {
                    ++count;
                    grid_log(0x40, original_data::str_005CE7C8, 0x51C, original_data::str_005CE7EC, unit->id, unit);
                }
                if (remaining <= 0) grid_log(0x40, original_data::str_005CE7FC, 0x521, original_data::str_005CE820);
                if (cell.unit_counts[team] != count) {
                    grid_log(0x40, original_data::str_005CE840, 0x525, original_data::str_005CE864, count, cell.unit_counts[team]);
                }
            }
        }
    }
}

} // namespace dk
