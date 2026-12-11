#pragma once

#include <cstddef>

namespace dk::save_walk_layout {

// Audited legacy array strides, block widths and field offsets. Keep these
// independent of host pointer width; saveget.cpp checks them on Win32.
inline constexpr std::size_t reference_bytes = 4;
inline constexpr std::size_t unit_id_bytes = 8, build_id_bytes = 8, id_offset = 4;
inline constexpr std::size_t building_id_offset = 0x4c;
inline constexpr std::size_t part_bytes = 0xc0, unit_bytes = 0x2e8, building_bytes = 0x290;
inline constexpr std::size_t unit_list_node_bytes = 0xc, trail_bytes = 8;
inline constexpr std::size_t waypoint_bytes = 0x18, waypoint_next = 0x10, waypoint_previous = 0x14;
inline constexpr std::size_t team_bytes = 0x274, team_head = 0xe0, team_categories = 0xe4;
inline constexpr std::size_t team_building = 0xf8, team_unit_list = 0xfc, team_trails = 0x120;
inline constexpr std::size_t strategy_teams = 0, aip_arrays = 0x90, ai_team_grid = 0x1020;

} // namespace dk::save_walk_layout
