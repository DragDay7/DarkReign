#include "world/pathsrch_unit.h"
#include "sim/team.h"
#include "sim/unitid.h"
#include "sim/unitmisc.h"
#include "sim/unitmove.h"

#include "core/dk_globals.h"
#include "core/line.h"

#include <bit>

namespace dk {
namespace {

bool can_run_over(const UNIT* unit, const UNIT* other) {
    if (unit->type->crush_strength < other->type->crush_resistance) {
        return false;
    }
    return Team_GetRelation(unit->team, other->team) == 1;
}

bool can_board(const UNIT* unit, const UNIT* other) {
    return unit->current_order.kind == 10 && unit->current_order.data.unit.handle.pointer == other;
}

UNIT* occupant_at(const UNIT* unit, std::int32_t x, std::int32_t y) {
    return Units_UnitAtMapLevel(unit->map_level, x, y);
}

bool matches_unit_id(UNIT* unit, const UNIT* other) {
    auto& order = unit->current_order;
    if (order.kind != 1 || order.data.attack.target.kind != 2) {
        return false;
    }
    return UnitId_Ptr(&order.data.attack.target.unit) == other;
}

bool permits_occupied(UNIT* unit, UNIT* other) {
    return matches_unit_id(unit, other)
        || can_run_over(unit, other)
        || can_board(unit, other)
        || ::dk::Units_UnitHasMovementPriority(unit, other) != 0;
}

bool permits_occupant_at(UNIT* unit, std::int32_t x, std::int32_t y) {
    auto* other = occupant_at(unit, x, y);
    if (!other || other->movement_order == 1) return true;
    const auto group = other->movement_words[0];
    return (group != 0 && unit->movement_words[0] == group)
        || permits_occupied(unit, other);
}

bool can_occupy_unit_space(UNIT* unit, std::int32_t x, std::int32_t y) {
    auto* other = occupant_at(unit, x, y);
    return !other || other == unit || permits_occupied(unit, other);
}

using CoordinateWord = std::uint32_t;

constexpr std::int32_t signed_coordinate(CoordinateWord value) {
    return std::bit_cast<std::int32_t>(value);
}

bool radius_coordinate_valid(CoordinateWord value, std::int32_t extent) {
    const auto coordinate = signed_coordinate(value);
    return coordinate > 0 && coordinate < extent;
}

constexpr CoordinateWord distance_component(CoordinateWord delta) {
    return signed_coordinate(delta) < 0 ? 0U - delta : delta;
}

constexpr std::int32_t radius_distance(CoordinateWord x, CoordinateWord y,
                                       CoordinateWord target_x, CoordinateWord target_y) {
    return signed_coordinate(distance_component(target_y - y) + distance_component(target_x - x));
}

bool permits_terrain(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                     std::int32_t to_x, std::int32_t to_y) {
    if (!::dk::Units_CanTravel(unit, from_x, from_y, to_x, to_y)) return false;
    return Units_IsImpassible(unit->type, to_x, to_y) == 0;
}

} // namespace

bool path_can_occupy_unit_space(UNIT* unit, std::int32_t x, std::int32_t y) {
    return can_occupy_unit_space(unit, x, y);
}

std::int32_t Pathsrch_UnitCanRunOver(const UNIT* unit, const UNIT* other) {
    return can_run_over(unit, other);
}

std::int32_t Pathsrch_UnitCanBoard(const UNIT* unit, const UNIT* other) {
    return can_board(unit, other);
}

std::int32_t Pathsrch_UnitAllowedByUnit(UNIT* unit, std::int32_t x, std::int32_t y) {
    return permits_occupant_at(unit, x, y);
}

std::int32_t Pathsrch_UnitCanOccupyUnitSpace(UNIT* unit, std::int32_t x, std::int32_t y) {
    return can_occupy_unit_space(unit, x, y);
}

std::int32_t Pathsrch_UnitAllowedByTerrain(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                                   std::int32_t to_x, std::int32_t to_y) {
    return permits_terrain(unit, from_x, from_y, to_x, to_y);
}

std::int32_t Pathsrch_UnitAllowed(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                          std::int32_t to_x, std::int32_t to_y) {
    if (!permits_terrain(unit, from_x, from_y, to_x, to_y)) return 0;
    if (permits_occupant_at(unit, to_x, to_y)) return 1;
    const auto* file = original_data::str_005C3990;
    return (Line_GetElement(from_x, from_y, file, 0x39D)->height_word & 0x03E0U) == 0x00A0U;
}

std::int32_t Pathsrch_CloseEnoughRadius(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                                std::int32_t to_x, std::int32_t to_y) {
    if (can_occupy_unit_space(unit, to_x, to_y)) return 0;
    const auto* file = original_data::str_005C39B8;
    if ((Line_GetElement(from_x, from_y, file, 0x3B5)->height_word & 0x03E0U) == 0x00A0U) return 0;

    const auto x = static_cast<CoordinateWord>(to_x);
    const auto y = static_cast<CoordinateWord>(to_y);
    CoordinateWord radius = 1;
    // Native bounds on the coordinates are signed and exclude zero; loop
    // comparisons on the perimeter endpoints and total extent are unsigned.
    while (radius < static_cast<CoordinateWord>(map_width()) + static_cast<CoordinateWord>(map_height())) {
        const auto left = x - radius;
        const auto right = x + radius;
        const auto top = y - radius;
        const auto bottom = y + radius;
        const auto open = [&](CoordinateWord column, CoordinateWord row) {
            return can_occupy_unit_space(unit, signed_coordinate(column), signed_coordinate(row));
        };

        // Left, right, top, bottom. The left/top use [low, high);
        // right/bottom use [low + 1, high], retaining native corner order.
        if (radius_coordinate_valid(left, map_width())) {
            for (auto row = top; row < bottom; ++row) {
                if (radius_coordinate_valid(row, map_height()) && open(left, row)) {
                    return radius_distance(left, row, x, y);
                }
            }
        }
        if (radius_coordinate_valid(right, map_width())) {
            for (auto row = top + 1; row <= bottom; ++row) {
                if (radius_coordinate_valid(row, map_height()) && open(right, row)) {
                    return radius_distance(right, row, x, y);
                }
            }
        }
        if (radius_coordinate_valid(top, map_height())) {
            for (auto column = left; column < right; ++column) {
                if (radius_coordinate_valid(column, map_width()) && open(column, top)) {
                    return radius_distance(column, top, x, y);
                }
            }
        }
        if (radius_coordinate_valid(bottom, map_height())) {
            for (auto column = left + 1; column <= right; ++column) {
                if (radius_coordinate_valid(column, map_width()) && open(column, bottom)) {
                    return radius_distance(column, bottom, x, y);
                }
            }
        }
        ++radius;
    }
    return signed_coordinate(radius);
}

} // namespace dk
