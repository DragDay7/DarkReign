#include "world/pathsrch.h"
#include "sim/schedule.h"
#include "core/dk_data.h"
#include "render/backbuf.h"
#include "core/debug.h"
#include "render/display.h"
#include "render/graph.h"
#include "ui/igidisp.h"
#include "ui/igievnt.h"
#include "platform/key.h"
#include "world/map.h"
#include "world/pathsrch_move.h"
#include "core/tactics.h"
#include "core/tlog.h"
#include "sim/unitmove.h"

#include "core/dk_globals.h"
#include "core/dk_numeric.h"
#include "core/line.h"
#include "world/path.h"
#include "world/pathsrch_queue.h"
#include "world/pathsrch_unit.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <exception>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {
namespace {

inline auto& search_counter() noexcept { return ::dk::path_direction_order; }
inline auto& row_marks() noexcept { return ::dk::path_search_state.row_marks; }
inline auto& search_budget() noexcept { return ::dk::path_search_state.base_budget; }
inline auto& search_budget_triple() noexcept { return ::dk::path_search_state.triple_budget; }
inline auto& search_budget_remaining() noexcept { return ::dk::path_search_state.remaining_budget; }
inline auto& search_team_index() noexcept { return ::dk::g_path_team; }
inline auto& search_start() noexcept { return ::dk::path_search_state.start; }
inline auto& search_popped_point() noexcept { return ::dk::path_search_state.popped; }
inline auto& search_goal() noexcept { return ::dk::path_search_state.goal; }
inline auto& search_algorithm() noexcept { return ::dk::path_search_state.algorithm; }
inline PATH_POINT& view_tile_origin() noexcept { return ::dk::view_tile_coordinates; }
inline PATH_POINT& view_pixel_offset() noexcept { return ::dk::view_subtile_offset; }
inline auto& debug_clip() noexcept { return ::dk::map_clip_rectangle; }
const PATH_POINT* debug_arrow_storage{};
inline auto& debug_arrow() noexcept { return debug_arrow_storage; }
inline auto& search_trace_count() noexcept { return ::dk::path_max_cost; }
inline auto& search_trace_limit() noexcept { return ::dk::path_min_cost; }
inline auto& search_astar_count() noexcept { return ::dk::path_max_score; }
inline auto& search_astar_limit() noexcept { return ::dk::path_min_score; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }


std::uint32_t wrapped_distance(std::int32_t first, std::int32_t second) {
    const auto delta = static_cast<std::uint32_t>(first) - static_cast<std::uint32_t>(second);
    return std::bit_cast<std::int32_t>(delta) < 0 ? 0U - delta : delta;
}

std::int32_t wrapped_add(std::int32_t first, std::int32_t second) {
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(first) + static_cast<std::uint32_t>(second));
}

void allocation_assert(int line, const char* file, const char* message) {
    ::dk::Debug_Assert(line, file, message);
}

void close_cells() {
    if (auto*& rows = path_cell_rows(); rows) {
        dk_free(reinterpret_cast<void**>(&rows[0]));
        dk_free(reinterpret_cast<void**>(&rows));
        rows = nullptr;
    }
    if (auto*& marks = row_marks(); marks) {
        dk_free(reinterpret_cast<void**>(&marks));
        marks = nullptr;
    }
    log_file() = original_data::str_005C3798;
    log_line() = 0x78;
    ::dk::tlog(
        0x40, original_data::str_005C37C0, search_trace_limit(), search_trace_count(), search_astar_limit(), search_astar_count());
}

std::uint32_t cell_bytes() {
    return static_cast<std::uint32_t>(map_width()) * static_cast<std::uint32_t>(map_height()) * sizeof(PATH_CELL);
}


int palette_color(std::size_t index) {
    return rgb555_palette_indices[index];
}

int debug_cell_color(const PATH_CELL& cell, const PATH_POINT& point) {
    if (search_algorithm() == 1) {
        const auto left = static_cast<std::uint8_t>(cell.cost);
        const auto right = static_cast<std::uint8_t>(cell.cost >> 8);
        if (left & 0x20) return palette_color(0x7C00);
        if (right & 0x20) return palette_color(0x1F);
        if ((left & right) & 0x10) return palette_color(0x3C0F);
        if (left & 0x10) return palette_color(0x3C00);
        if (!(right & 0x10)) return palette_color(0x7C00);
    } else {
        if (search_algorithm() == 0 && (cell.flags & 0x10)) return palette_color(0x3C00);
        if (point.x == search_goal().x && point.y == search_goal().y) {
            return palette_color(0x3E0);
        }
        if (search_algorithm() == 0 && path_frontier()->count != 0) {
            const auto packed = path_frontier()->entries[1];
            if (packed - (static_cast<std::uint32_t>(point.y) << 16) == static_cast<std::uint32_t>(point.x)) {
                return palette_color(0x1E0);
            }
        }
    }
    return palette_color(0x0F);
}

int select_debug_arrow(const PATH_CELL& cell) {
    auto flags = cell.flags;
    if (search_algorithm() != 0) {
        const auto left = static_cast<std::uint8_t>(cell.cost);
        const auto right = static_cast<std::uint8_t>(cell.cost >> 8);
        if (((left | right) & 0x20) || !((left | right) & 0x10)) {
            debug_arrow() = original_data::path_debug_arrows[8];
            return palette_color(0x7FE0);
        }
        flags = (left & 0x10) ? left : right;
    }
    debug_arrow() = original_data::path_debug_arrows[flags & 7U];
    return palette_color((flags & 8) ? 0x7FFF : 0x3DEF);
}

} // namespace

std::int32_t TRACEDEBUG_WAITFORSPACE() {
    const auto key_pressed = &::dk::Key_Pressed;
    const auto pump = &::dk::Tactics_ProcessWinMessages;
    const auto process_events = &::dk::IGI_ProcessEvents;
    const auto update_display = &::dk::IGI_UpdateDisplay;
    while (!key_pressed(0x39)) {
        pump();
        process_events();
        update_display();
    }
    while (key_pressed(0x39)) pump();
    return 0;
}

std::int32_t Pathsrch_Distance(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                         std::int32_t to_x, std::int32_t to_y, float* inverse_speed) {
    const volatile float base = ::dk::Units_ComputeInverseRelativeSpeed(unit, from_x, from_y, to_x, to_y);
    *inverse_speed = base;
    constexpr double diagonal_scale = 0x1.199999999999ap+0;
    const double cost = from_x != to_x && from_y != to_y ? base * diagonal_scale : base;
    return ftol_low_word(cost);
}

std::int32_t Pathsrch_Heuristic(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                          std::int32_t to_x, std::int32_t to_y, std::uint32_t) {
    const auto dx = std::bit_cast<std::int32_t>(wrapped_distance(to_x, from_x));
    const auto dy = std::bit_cast<std::int32_t>(wrapped_distance(to_y, from_y));
    const auto distance = static_cast<std::uint32_t>(Line_GetHyps(dx, dy, original_data::str_005C3968, 702));
    const auto speed_index = unit->type->movement_effects->maximum_passable;
    constexpr float hundredth = 0x1.47ae14p-7f;
    volatile float cost = static_cast<float>(
        static_cast<double>(distance) * inverse_speed_rows[0][speed_index] * hundredth);

    const auto team = unit->team;
    if (teams()[team].type == 2) {
        const auto* context = strategy_map();
        const auto divisor = context->field_0x2C;
        if (!divisor) {
#ifdef _WIN32
            RaiseException(EXCEPTION_INT_DIVIDE_BY_ZERO, EXCEPTION_NONCONTINUABLE, 0, nullptr);
#else
            dk_integer_divide_fault();
#endif
            std::terminate();
        }
        const auto y = static_cast<std::uint32_t>(to_y) / divisor;
        const auto x = static_cast<std::uint32_t>(to_x) / divisor;
        const auto* cell = context->teams[team]->targets[y][x];
        const auto weight = std::bit_cast<std::uint32_t>(cell->death_differential);
        if (weight > 0x80000000U) cost = -(std::bit_cast<float>(weight) * cost);
    }
    return ftol_low_word(cost);
}

std::uint32_t Pathsrch_DistanceBetween(const PATH_POINT* first, const PATH_POINT* second) {
    return wrapped_distance(first->x, second->x) + wrapped_distance(first->y, second->y);
}

std::int32_t Pathsrch_SideOfTraceLine(const PATH_POINT* point) {
    const auto dx = static_cast<std::uint32_t>(point->x) - static_cast<std::uint32_t>(path_trace_origin.x);
    const auto dy = static_cast<std::uint32_t>(point->y) - static_cast<std::uint32_t>(path_trace_origin.y);
    const auto dot = dx * static_cast<std::uint32_t>(path_trace_normal.x) +
                     dy * static_cast<std::uint32_t>(path_trace_normal.y);
    const auto side = std::bit_cast<std::int32_t>(dot);
    return (side > 0) - (side < 0);
}

void Pathsrch_CloseCells() {
    close_cells();
}

void Pathsrch_InitCells() {
    close_cells();
    auto*& rows = path_cell_rows();
    rows = static_cast<PATH_CELL**>(dk_malloc(static_cast<std::uint32_t>(map_height()) * sizeof(*rows)));
    if (!rows) allocation_assert(0x417, original_data::str_005C39F4, original_data::str_005C39E0);
    auto* cells = static_cast<PATH_CELL*>(dk_malloc(cell_bytes()));
    rows[0] = cells;
    if (!cells) allocation_assert(0x419, original_data::str_005C3A34, original_data::str_005C3A1C);
    for (int y = 1; y < map_height(); ++y) rows[y] = rows[y - 1] + map_width();
    std::fill_n(cells, cell_bytes() / sizeof(*cells), PATH_CELL{});

    auto*& marks = row_marks();
    marks = static_cast<std::uint8_t*>(dk_malloc(static_cast<std::uint32_t>(map_height())));
    if (!marks) allocation_assert(0x421, original_data::str_005C3A70, original_data::str_005C3A5C);
    std::uint8_t mark = 1;
    for (int y = 0; y < map_height(); ++y) {
        marks[y] = mark;
        mark = mark == 255 ? 1 : static_cast<std::uint8_t>(mark + 1);
    }
    search_trace_count() = 0;
    search_trace_limit() = UINT32_MAX;
    search_astar_count() = 0;
    search_astar_limit() = UINT32_MAX;
}

void Pathsrch_AdvanceRowMarks() {
    for (int y = 0; y < map_height(); ++y) {
        auto& mark = row_marks()[y];
        if (++mark != 0) continue;
        mark = 1;
        auto* row = path_cell_rows()[y];
        for (int x = 0; x < map_width(); ++x) row[x].stamp = 0;
    }
}

std::uint32_t Pathsrch_Init(std::int32_t capacity, std::uint32_t, std::uint32_t budget) {
    search_counter() = 0;
    const auto slots = static_cast<std::uint32_t>(std::max(capacity, 0x4000));
    auto* frontier = static_cast<PATH_FRONTIER*>(dk_malloc(sizeof(PATH_FRONTIER)));
    if (!frontier) allocation_assert(0x1A6, original_data::str_005C3878, original_data::str_005C3874);
    frontier->count = 0;
    frontier->capacity = slots;
    frontier->entries = static_cast<std::uint32_t*>(dk_malloc((slots + 1) * sizeof(*frontier->entries)));
    if (!frontier->entries) allocation_assert(0x1AD, original_data::str_005C38AC, original_data::str_005C38A0);
    path_frontier() = frontier;
    path_cell_rows() = nullptr;
    row_marks() = nullptr;
    search_budget() = budget;
    path_current_unit() = nullptr;
    search_budget_triple() = budget * 3;
    search_budget_remaining() = budget * 3;
    path_cached_mobility = nullptr;
    return Path_New(&path_search_result());
}

void Pathsrch_Shutdown() {
    if (auto* frontier = path_frontier()) {
        dk_free(reinterpret_cast<void**>(&frontier->entries));
        // The original frees a local copy and does not clear the published pointer.
        dk_free(reinterpret_cast<void**>(&frontier));
    }
    close_cells();
    Path_Clear(&path_search_result());
}

void Pathsrch_Reset() {
    for (auto& queue : path_unit_queues()) {
        queue.append_index = 0;
        queue.read_index = 0;
        queue.count = 0;
        queue.work = 0;
    }
    search_team_index() = 0;
    Pathsrch_InitCells();
    path_cached_mobility = nullptr;
}

std::int32_t Pathsrch_IsSearchReady() {
    return path_current_unit() == nullptr;
}

std::int32_t Pathsrch_UnitsInTheWayOfFoundAStarPath() {
    auto* const unit = path_current_unit();
    if (!unit) allocation_assert(0x61D, original_data::str_005C422C, original_data::str_005C4224);
    if (search_popped_point().x <= 0) allocation_assert(0x620, original_data::str_005C426C, original_data::str_005C4254);
    if (search_popped_point().x >= map_width()) allocation_assert(0x621, original_data::str_005C42B4, original_data::str_005C4294);
    if (search_popped_point().y <= 0) allocation_assert(0x622, original_data::str_005C42F4, original_data::str_005C42DC);
    if (search_popped_point().y >= map_height()) allocation_assert(0x623, original_data::str_005C433C, original_data::str_005C431C);

    auto point = search_popped_point();
    auto* cell = &path_cell_rows()[point.y][point.x];
    std::uint32_t steps = 0;
    for (;;) {
        if (point.x == search_start().x && point.y == search_start().y) return 1;
        const auto& offset = path_parent_steps[cell->flags & 7U];
        const PATH_POINT parent{wrapped_add(point.x, offset.x), wrapped_add(point.y, offset.y)};
        auto* const parent_cell = &path_cell_rows()[parent.y][parent.x];
        if (path_can_occupy_unit_space(unit, point.x, point.y)) return 0;
        if (parent.x <= 0 || parent.x >= map_width() || parent.y <= 0 || parent.y >= map_height()) return 1;
        const auto area = static_cast<std::uint32_t>(map_width()) * static_cast<std::uint32_t>(map_height());
        if (area < steps++) return 1;
        point = parent;
        cell = parent_cell;
    }
}

std::int32_t Pathsrch_TellUnitToMove(UNIT* unit, std::int32_t depth) {
    const auto next = std::bit_cast<std::int32_t>(search_counter() + 1U);
    search_counter() = static_cast<std::uint32_t>(next % 2);
    return ::dk::Pathsrch_TellNextUnitToMove(unit, depth);
}

void Pathsrch_DebugShow() {
    auto* backbuffer = ::dk::Backbuf_GetBackbuffer();
    const auto view_width = &::dk::Map_ViewTileXSize;
    const auto view_height = &::dk::Map_ViewTileYSize;
    const auto fill = &::dk::Graph_BmpFilledBox;
    const auto line = &::dk::Graph_BmpLine;
    for (int y = 0; y < view_height(); ++y) {
        for (int x = 0; x < view_width(); ++x) {
            const PATH_POINT point{wrapped_add(view_tile_origin().x, x), wrapped_add(view_tile_origin().y, y)};
            if (point.x < 0 || point.x >= map_width() || point.y < 0 || point.y >= map_height()) continue;
            const auto& cell = path_cell_rows()[point.y][point.x];
            if (cell.stamp != row_marks()[point.y]) continue;
            const int left = x * 24 - view_pixel_offset().x;
            const int top = y * 24 - view_pixel_offset().y + 32;
            const auto* clip = static_cast<const GRAPH_CLIP_RECT*>(debug_clip());
            fill(backbuffer, clip, nullptr, left, top, 24, 24, debug_cell_color(cell, point));
            if (point.x == search_start().x && point.y == search_start().y) continue;
            const int color = select_debug_arrow(cell);
            for (int arm : {0, 2, 3}) {
                const auto* arrow = debug_arrow();
                line(backbuffer, clip, nullptr, left + 12 + arrow[arm].x, top + 12 + arrow[arm].y,
                     left + 12 + arrow[1].x, top + 12 + arrow[1].y, color);
            }
        }
    }
    if (!PQ_Valid(path_frontier(), 1)) {
        ::dk::Display_AddMessage(original_data::str_005C4C20);
    }
}

} // namespace dk
