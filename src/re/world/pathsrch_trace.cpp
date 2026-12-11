#include "world/pathsrch_trace.h"
#include "core/debug.h"
#include "render/display.h"
#include "ui/igidisp.h"
#include "ui/igievnt.h"
#include "platform/key.h"
#include "core/tactics.h"
#include "sim/team.h"
#include "core/tlog.h"
#include "sim/unitid.h"
#include "sim/unitmisc.h"
#include "sim/unitmove.h"

#include "core/dk_globals.h"
#include "core/line.h"
#include "world/path.h"


#include <bit>
#include <cstring>

namespace dk {
namespace {

using Int = std::int32_t;
using Word = std::uint32_t;

constexpr Word direction_mask = 7U;
constexpr std::uint8_t trace_backtracked = 0x08U;
constexpr std::uint8_t trace_has_parent = 0x10U;
constexpr std::uint8_t trace_bad_parent = 0x20U;

inline auto& selected_walker() noexcept { return ::dk::path_search_state.selected_walker; }
inline auto& team_index() noexcept { return ::dk::g_path_team; }
inline auto& total_work() noexcept { return ::dk::path_search_state.call_work; }
inline auto& trace_work() noexcept { return ::dk::path_search_state.unit_work; }
inline auto& search_budget() noexcept { return ::dk::path_search_state.base_budget; }
inline auto& trace_budget() noexcept { return ::dk::path_search_state.triple_budget; }
inline auto& row_marks() noexcept { return ::dk::path_search_state.row_marks; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline Int& log_line() noexcept { return ::dk::g_trace_line; }


void assertion(Int line, const char* file, const char* condition) {
    ::dk::Debug_Assert(line, file, condition);
}

constexpr Word word(Int value) {
    return static_cast<Word>(value);
}

constexpr Int signed_word(Word value) {
    return std::bit_cast<Int>(value);
}

PATH_POINT step(PATH_POINT point, Word direction) {
    const auto& delta = path_parent_steps[direction & direction_mask];
    return {signed_word(word(point.x) + word(delta.x)), signed_word(word(point.y) + word(delta.y))};
}

bool same(PATH_POINT a, PATH_POINT b) {
    return a.x == b.x && a.y == b.y;
}

Int absolute_delta(Int left, Int right) {
    const Word delta = word(left) - word(right);
    return signed_word(signed_word(delta) < 0 ? 0U - delta : delta);
}

Int side_of_line(PATH_POINT point) {
    const auto result = signed_word((word(point.x) - word(path_trace_origin.x)) * word(path_trace_normal.x) +
                                    (word(point.y) - word(path_trace_origin.y)) * word(path_trace_normal.y));
    return (result > 0) - (result < 0);
}

PATH_CELL* cell_at(PATH_POINT point) {
    return &path_cell_rows()[point.y][point.x];
}

std::uint8_t trace_flags(const PATH_CELL* cell, Word walker) {
    // Trace and A* share the search lattice. Trace keeps two walker bytes
    // in the native little-endian cost word.
    return static_cast<std::uint8_t>(cell->cost >> (walker * 8));
}

void set_trace_flags(PATH_CELL* cell, Word walker, std::uint8_t flags) {
    const auto shift = walker * 8;
    cell->cost = static_cast<std::uint16_t>((cell->cost & ~(0xFFU << shift)) | (static_cast<Word>(flags) << shift));
}

bool is_current(const PATH_CELL* cell, Int y) {
    return cell->stamp == row_marks()[y];
}

void reset_trace_byte(PATH_CELL* cell, Word walker) {
    constexpr auto stale_bits = trace_has_parent | trace_bad_parent | trace_backtracked;
    set_trace_flags(cell, walker, static_cast<std::uint8_t>(trace_flags(cell, walker) & ~stale_bits));
}

void mark_parent(PATH_POINT point, Word walker, Word direction) {
    auto* cell = cell_at(point);
    if (!is_current(cell, point.y)) {
        reset_trace_byte(cell, walker);
        reset_trace_byte(cell, 1U - walker);
        cell->stamp = row_marks()[point.y];
    }
    const auto flags = trace_flags(cell, walker);
    if (!(flags & trace_has_parent)) {
        const auto parent = (direction + 4U) & direction_mask;
        set_trace_flags(cell, walker, static_cast<std::uint8_t>((flags & ~direction_mask) | parent | trace_has_parent));
    }
}

bool allowed(UNIT* unit, PATH_POINT from, PATH_POINT to) {
    // Keep both native terrain routines. Selector 31 reads a stale native
    // callee stack slot; translated caller frames do not preserve those bits.
    if (!::dk::Units_CanTravel(unit, from.x, from.y, to.x, to.y)) return false;
    auto* definition = unit->type;
    if (::dk::Units_IsImpassible(definition, to.x, to.y)) return false;

    const auto level = unit->map_level;
    auto* target = ::dk::Units_UnitAtMapLevel(level, to.x, to.y);
    if (!target || target->movement_order == 1) return true;
    const auto group = target->movement_words[0];
    if (group && group == unit->movement_words[0]) return true;

    auto& order = unit->current_order;
    if (order.kind == 1 && order.data.attack.target.kind == 2) {
        // UnitId_Ptr may invalidate this in-place ID.
        if (UnitId_Ptr(&order.data.attack.target.unit) == target) return true;
    }
    if (unit->type->crush_strength >= target->type->crush_resistance &&
        Team_GetRelation(unit->team, target->team) == 1) {
        return true;
    }
    if (order.kind == 10 && order.data.unit.handle.pointer == target) return true;
    if (::dk::Units_UnitHasMovementPriority(unit, target)) return true;

    // Only an occupancy rejection can be overridden by the source tile.
    return (Line_GetElement(from.x, from.y, original_data::str_005C3990, 0x39D)->height_word & 0x03E0U) == 0x00A0U;
}

bool advance_walker(UNIT* unit, Word index) {
    auto& walker = path_trace_cursors[index];
    if (walker.stopped) return false;

    const auto from = walker.position;
    Word direction = (walker.direction + (index == 0 ? 6U : 2U)) & direction_mask;
    for (Word turn = 0; turn < 8U; ++turn) {
        const auto next = step(from, direction);
        if (!allowed(unit, from, next)) {
            direction = (direction + (index == 0 ? 1U : 7U)) & direction_mask;
            continue;
        }
        walker.position = next;
        mark_parent(next, index, direction);
        if (same(next, path_trace_origin)) {
            const auto visits = word(walker.origin_visits) + 1U;
            walker.origin_visits = signed_word(visits);
            if (walker.origin_visits >= 4) walker.stopped = 1;
            return false;
        }

        // The bounds use unsigned compares even though the point members are signed.
        const auto x = word(next.x);
        const auto y = word(next.y);
        const auto& box = path_trace_bounds;
        if (x >= word(box.min.x) && x <= word(box.max.x) &&
            y >= word(box.min.y) && y <= word(box.max.y)) {
            const auto line_start = path_trace_origin;
            // An adjacent point still reachable directly from the origin is not an exit.
            if ((absolute_delta(next.x, line_start.x) > 1 || absolute_delta(next.y, line_start.y) > 1 ||
                 !allowed(unit, line_start, next)) &&
                side_of_line(from) != side_of_line(next)) {
                return true;
            }
        }
        walker.direction = direction;
        return false;
    }
    walker.stopped = 1;
    return false;
}

void count_round() {
    ++total_work();
    ++path_unit_queues()[team_index()].work;
    ++trace_work();
}

void check_reconstruction_point(PATH_POINT point, bool initial) {
    if (initial) {
        if (point.x <= 0) assertion(0x868, original_data::str_005C472C, original_data::str_005C4720);
        if (point.x >= map_width()) assertion(0x869, original_data::str_005C4768, original_data::str_005C4754);
        if (point.y <= 0) assertion(0x86A, original_data::str_005C479C, original_data::str_005C4790);
        if (point.y >= map_height()) assertion(0x86B, original_data::str_005C47D8, original_data::str_005C47C4);
    } else {
        if (point.x <= 0) assertion(0x886, original_data::str_005C480C, original_data::str_005C4800);
        if (point.x >= map_width()) assertion(0x887, original_data::str_005C4848, original_data::str_005C4834);
        if (point.y <= 0) assertion(0x888, original_data::str_005C487C, original_data::str_005C4870);
        if (point.y >= map_height()) assertion(0x889, original_data::str_005C48B8, original_data::str_005C48A4);
    }
}

void wait_for_space() {
    const auto key_pressed = &::dk::Key_Pressed;
    const auto pump = &::dk::Tactics_ProcessWinMessages;
    while (!key_pressed(0x39)) {
        pump();
        ::dk::IGI_ProcessEvents();
        ::dk::IGI_UpdateDisplay();
    }
    while (key_pressed(0x39)) pump();
}

void report_bad_parent(bool circular) {
    const auto* active = path_current_unit();
    const auto id = active->id;
    const auto team = active->team;
    log_file() = circular ? original_data::str_005C4968 : original_data::str_005C48E0;
    log_line() = circular ? 0x8A2 : 0x88D;
    ::dk::tlog(0x40, circular ? original_data::str_005C4990 : original_data::str_005C4908, id, team);
    if (::dk::tlog_type_on(0x40)) {
        active = path_current_unit();
        ::dk::Display_AddMessage(circular ? original_data::str_005C49C4 : original_data::str_005C4938,
            active->id, active->team);
    }
}

void report_too_long() {
    const auto* active = path_current_unit();
    log_file() = original_data::str_005C49F8;
    log_line() = 0x8B7;
    ::dk::tlog(0x40, original_data::str_005C4A20, 3000,
        active->id, active->team);
    active = path_current_unit();
    ::dk::Display_AddMessage(original_data::str_005C4A50, 3000,
        active->id, active->team);
}

Int reconstruct(UNIT* unit, PATH* path, Word index) {
    selected_walker() = index;
    auto point = path_trace_cursors[index].position;
    check_reconstruction_point(point, true);
    auto* cell = cell_at(point);
    path_cached_mobility = nullptr;
    Path_Clear(path);

    Word length = 0;
    if (!same(point, path_trace_origin)) {
        for (;;) {
            const auto next = step(point, trace_flags(cell, index));
            cell = cell_at(next);
            Path_Push(path, point.x, point.y);
            if (same(next, path_trace_origin)) break;
            check_reconstruction_point(next, false);

            const bool off_path = !is_current(cell, next.y);
            const bool circular = !off_path && (trace_flags(cell, index) & trace_backtracked) != 0;
            if (off_path || circular) {
                report_bad_parent(circular);
                Path_Clear(path);
                path_current_unit() = nullptr;
                if (off_path) {
                    cell->stamp = row_marks()[next.y];
                    set_trace_flags(cell, 1U - index, trace_flags(cell, 1U - index) | trace_has_parent);
                }
                set_trace_flags(cell, index, trace_flags(cell, index) | trace_bad_parent);
                wait_for_space();
                return 0;
            }
            set_trace_flags(cell, index, trace_flags(cell, index) | trace_backtracked);
            if (length++ > 3000U) {
                report_too_long();
                Path_Clear(path);
                path_current_unit() = nullptr;
                return 0;
            }
            point = next;
        }
    }

    PATH_POINT moved{};
    while (Path_Pop(&path_search_result(), &moved.x, &moved.y)) {
        PATH_POINT last{};
        if (!Path_Peek(path, &last.x, &last.y, 0) || !same(last, moved)) {
            Path_Push(path, moved.x, moved.y);
        }
    }
    if (unit->current_order.kind == 2) {
        auto& remaining = unit->current_order.data.words[3];
        if (std::bit_cast<int>(remaining) > 0) --remaining;
    }
    path_current_unit() = nullptr;
    return 3;
}

} // namespace

std::int32_t Pathsrch_ContinueTraceSearch() {
    auto* unit = path_current_unit();
    if (!unit) assertion(0x7AB, original_data::str_005C46F8, original_data::str_005C46F0);
    auto* path = &unit->path;

    for (;;) {
        for (Word index = 0; index < 2U; ++index) {
            if (advance_walker(unit, index)) {
                count_round();
                return reconstruct(unit, path, index);
            }
        }
        count_round();
        if (path_trace_cursors[0].stopped && path_trace_cursors[1].stopped) break;
        if (search_budget() * 2U <= total_work()) return 2;
        if (trace_budget() * 2U <= trace_work()) break;
    }
    path_current_unit() = nullptr;
    return 0;
}

} // namespace dk
