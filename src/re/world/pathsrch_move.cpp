#include "world/pathsrch_move.h"
#include "sim/unitmisc.h"
#include "sim/unitmove.h"

#include "core/dk_globals.h"
#include "world/path.h"

#include <bit>

namespace dk {
namespace {

using Int = std::int32_t;
using Word = std::uint32_t;

inline auto& direction_order() noexcept { return reinterpret_cast<Int&>(::dk::path_direction_order); }


Int add(Int left, Int right) {
    return std::bit_cast<Int>(static_cast<Word>(left) + static_cast<Word>(right));
}

} // namespace

std::int32_t Pathsrch_TellNextUnitToMove(UNIT* unit, Int depth) {
    if (unit->movement_order || depth > 6) return 0;

    const auto level = unit->map_level;
    const auto& directions = original_data::path_neighbor_order[direction_order()];
    UNIT* candidates[8]{};
    for (std::size_t i = 0; i < 8; ++i) {
        const auto x = unit->tile_x;
        const auto y = unit->tile_y;
        const auto next_x = add(x, directions[i].dx);
        const auto next_y = add(y, directions[i].dy);
        if (next_x <= 0 || next_x >= map_width() || next_y <= 0 || next_y >= map_height()) continue;
        // Keep the game's native terrain selection, including selector 31.
        if (!::dk::Units_CanTravel(unit, x, y, next_x, next_y)) continue;

        auto* occupant = ::dk::Units_UnitAtMapLevel(level, next_x, next_y);
        if (!occupant) {
            const auto group = ::dk::Units_AllocGroupId();
            ::dk::Units_OrderMove(unit, next_x, next_y, group);
            return 1;
        }
        if (!occupant->movement_order && occupant->team == unit->team) {
            candidates[i] = occupant;
        }
    }
    if (depth == 6) return 0;

    ::dk::Units_DoWaitForObstacle(unit);
    for (std::size_t i = 0; i < 8; ++i) {
        auto* occupant = candidates[i];
        if (!occupant) continue;
        const auto next_x = add(unit->tile_x, directions[i].dx);
        const auto next_y = add(unit->tile_y, directions[i].dy);
        ::dk::Units_DoWaitForObstacle(unit);
        direction_order() = add(direction_order(), 1) % 2;
        if (Pathsrch_TellNextUnitToMove(occupant, add(depth, 1))) {
            auto* path = &unit->path;
            Path_Clear(path);
            Path_Push(path, next_x, next_y);
            unit->movement_words[1] = next_x;
            unit->movement_words[2] = next_y;
            return 1;
        }
    }
    // Native leaves the wait timestamp intact on failure.
    unit->movement_order = 0;
    return 0;
}

} // namespace dk
