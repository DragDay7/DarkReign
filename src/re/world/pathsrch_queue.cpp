#include "world/pathsrch_queue.h"
#include "core/debug.h"
#include "render/display.h"
#include "core/tlog.h"
#include "sim/unitid.h"

#include "core/dk_globals.h"
#include "platform/dk_platform.h"
#include "world/path.h"


namespace dk {
namespace {

constexpr std::uint32_t ring_size = 1000U;
static_assert(sizeof(PATH_UNIT_QUEUE::entries) / sizeof(PATH_UNIT_REF) == ring_size);

constexpr std::uint32_t advance_ring(std::uint32_t index) {
    return index == ring_size - 1U ? 0U : index + 1U;
}

constexpr std::uint32_t rewind_ring(std::uint32_t index) {
    return index == 0U ? ring_size - 1U : index - 1U;
}

const char* native_string(const char* va) {
    return va;
}

void assert_native(bool valid, std::uint32_t line, const char* filename, const char* condition) {
    if (!valid) {
        ::dk::Debug_Assert(line, native_string(filename), native_string(condition));
    }
}

std::uint32_t matching_index(const PATH_UNIT_QUEUE* queue, const UNIT* unit, std::uint32_t end) {
    // Native scans from head to tail by index, not by count.
    for (auto i = queue->read_index; i != end; i = advance_ring(i)) {
        const auto& entry = queue->entries[i];
        if (entry.pointer == unit && entry.id == unit->id) {
            return i;
        }
    }
    return end;
}

bool contains_unit(const PATH_UNIT_QUEUE* queue, UNIT* unit) {
    assert_native(unit != nullptr, 0xDBU, original_data::str_005C37F4, original_data::str_005C37F0);
    const auto end = queue->append_index;
    return matching_index(queue, unit, end) != end;
}

bool delete_unit(PATH_UNIT_QUEUE* queue, UNIT* unit) {
    assert_native(unit != nullptr, 0xF0U, original_data::str_005C3820, original_data::str_005C381C);
    const auto end = queue->append_index;
    const auto found = matching_index(queue, unit, end);
    if (found == end) {
        return false;
    }
    const auto last = rewind_ring(end);
    queue->entries[found] = queue->entries[last];
    queue->append_index = last;
    queue->count = static_cast<std::int32_t>(static_cast<std::uint32_t>(queue->count) - 1U);
    return true;
}

void enqueue_unit(PATH_UNIT_QUEUE* queue, UNIT* unit) {
    assert_native(unit != nullptr, 0x10FU, original_data::str_005C384C, original_data::str_005C3848);
    if (queue->count < static_cast<std::int32_t>(ring_size)) {
        UnitId_Setup(&queue->entries[queue->append_index], unit);
        queue->append_index = advance_ring(queue->append_index);
        ++queue->count;
    }
}

void cancel_unit_search(UNIT* unit) {
    assert_native(unit != nullptr, 0x4CFU, original_data::str_005C3D54, original_data::str_005C3D50);
    assert_native(unit->team < 9U, 0x4D1U, original_data::str_005C3DCC, original_data::str_005C3DB4);
    auto* queue = &path_unit_queues()[unit->team];
    if (delete_unit(queue, unit) && unit->movement_order == 3) unit->movement_order = 0;
    if (unit == path_current_unit()) path_current_unit() = nullptr;
}

inline auto& clobber_row_marks() noexcept { return ::dk::path_search_state.row_marks; }

PATH_CELL& cell(std::uint32_t packed_xy) {
    return path_cell_rows()[packed_xy >> 16U][packed_xy & 0xFFFFU];
}

std::uint16_t score(std::uint32_t packed_xy) {
    // The shared lattice, not the frontier slot, owns the key. Keep the native
    // reads, including the first incoming-key load in PQ_Put before capacity.
    const volatile PATH_CELL* row = path_cell_rows()[packed_xy >> 16U];
    return row[packed_xy & 0xFFFFU].score;
}

void report_clobber() {
    if (::dk::tlog_type_on(0x40U)) {
        const auto* unit = path_current_unit();
        const auto team = static_cast<int>(unit->team);
        const auto id = unit->id;
        ::dk::Display_AddMessage(
            native_string(original_data::str_005C38D4), id, team);
    }
}

bool valid_child(const PATH_FRONTIER* frontier, std::uint32_t parent, std::uint32_t child) {
    if (child > frontier->count) {
        return true;
    }
    const auto child_xy = frontier->entries[child];
    const auto parent_xy = frontier->entries[parent];
    const auto parent_score = score(parent_xy);
    return score(child_xy) >= parent_score;
}

void shift_up(PATH_FRONTIER* frontier, std::uint32_t index, std::uint32_t value, std::uint16_t key) {
    while (index > 1U) {
        const auto parent = index / 2U;
        const auto parent_value = frontier->entries[parent];
        if (score(parent_value) <= key) {
            break;
        }
        frontier->entries[index] = parent_value;
        index = parent;
    }
    frontier->entries[index] = value;
}

void remove_open_descendant(PATH_FRONTIER* frontier, std::uint32_t packed_xy) {
    // Native searches backward and removes only the last matching slot.
    auto index = frontier->count;
    while (index >= 1U && frontier->entries[index] != packed_xy) {
        --index;
    }
    assert_native(index >= 1U, 0x235U, original_data::str_005C3940, original_data::str_005C3934);
    if (index == frontier->count) {
        --frontier->count;
        return;
    }

    const auto removed_score = score(frontier->entries[index]);
    frontier->entries[index] = frontier->entries[frontier->count];
    --frontier->count;
    const auto replacement = frontier->entries[index];
    const auto replacement_score = score(replacement);
    if (removed_score < replacement_score) {
        PQ_ShiftDown(frontier, index);
    } else if (removed_score > replacement_score) {
        shift_up(frontier, index, replacement, replacement_score);
    }
}

} // namespace

void PathsrchUnitQ_Init(PATH_UNIT_QUEUE* queue) {
    queue->append_index = 0;
    queue->read_index = 0;
    queue->count = 0;
}

std::int32_t PathsrchUnitQ_Full(const PATH_UNIT_QUEUE* queue) {
    return queue->count == static_cast<std::int32_t>(ring_size);
}

std::int32_t PathsrchUnitQ_Empty(const PATH_UNIT_QUEUE* queue) {
    return queue->count == 0;
}

std::int32_t PathsrchUnitQ_Contains(const PATH_UNIT_QUEUE* queue, UNIT* unit) {
    return contains_unit(queue, unit);
}

std::int32_t PathsrchUnitQ_Delete(PATH_UNIT_QUEUE* queue, UNIT* unit) {
    return delete_unit(queue, unit);
}

void PathsrchUnitQ_Put(PATH_UNIT_QUEUE* queue, UNIT* unit) {
    enqueue_unit(queue, unit);
}

UNIT* PathsrchUnitQ_Get(PATH_UNIT_QUEUE* queue) {
    const auto resolve = &::dk::UnitId_Ptr;
    while (queue->count > 0) {
        auto* unit = resolve(&queue->entries[queue->read_index]);
        queue->read_index = advance_ring(queue->read_index);
        --queue->count;
        if (unit) {
            return unit;
        }
    }
    return nullptr;
}

std::int32_t Pathsrch_IsQueued(UNIT* unit) {
    assert_native(unit != nullptr, 0x4B8U, original_data::str_005C3CB0, original_data::str_005C3CAC);
    assert_native(unit->team < 9U, 0x4BAU, original_data::str_005C3D28, original_data::str_005C3D10);
    const auto* queue = &path_unit_queues()[unit->team];
    return unit == path_current_unit() || contains_unit(queue, unit) || unit->path_ready != 0;
}

void Pathsrch_DeleteUnitFromQueue(UNIT* unit) {
    cancel_unit_search(unit);
}

std::uint8_t Pathsrch_PrepareLine(UNIT* unit) {
    assert_native(unit != nullptr, 0x904U, original_data::str_005C4ADC, original_data::str_005C4AD8);
    Path_Clear(&unit->path);
    unit->movement_words[3] = unit->movement_words[1];
    unit->movement_words[4] = unit->movement_words[2];
    assert_native(unit != nullptr, 0x498U, original_data::str_005C3A9C, original_data::str_005C3A98);
    assert_native(unit->team < 9U, 0x49AU, original_data::str_005C3B14, original_data::str_005C3AFC);
    const auto goal_x = unit->movement_words[3];
    const auto goal_y = unit->movement_words[4];
    assert_native(goal_x > 0, 0x49BU, original_data::str_005C3B58, original_data::str_005C3B3C);
    assert_native(goal_y > 0, 0x49CU, original_data::str_005C3B9C, original_data::str_005C3B80);
    assert_native(goal_x < map_width(), 0x49DU, original_data::str_005C3BE8, original_data::str_005C3BC4);
    assert_native(goal_y < map_height(), 0x49EU, original_data::str_005C3C34, original_data::str_005C3C10);

    auto& queue = path_unit_queues()[unit->team];
    cancel_unit_search(unit);
    if (queue.count == static_cast<std::int32_t>(ring_size)) {
        ::dk::g_trace_file = native_string(original_data::str_005C3C5C);
        ::dk::g_trace_line = 0x4A8;
        ::dk::tlog(1, native_string(original_data::str_005C3C84));
        return 0;
    }
    enqueue_unit(&queue, unit);
    unit->movement_order = 3;
    unit->path_ready = 0;
    return 0;
}

std::int32_t PQ_Put(PATH_FRONTIER* frontier, std::uint32_t packed_xy) {
    const auto incoming_score = score(packed_xy);
    if (frontier->count >= frontier->capacity) {
        const auto last = frontier->entries[frontier->count];
        if (score(last) <= incoming_score) {
            return 0;
        }
        --frontier->count;
        report_clobber();
        Pathsrch_Clobber(frontier, last);
    }

    const auto index = ++frontier->count;
    frontier->entries[index] = packed_xy;
    const auto value = frontier->entries[index];
    const auto key = score(value);
    shift_up(frontier, index, value, key);
    return 1;
}

void Pathsrch_Clobber(PATH_FRONTIER* frontier, std::uint32_t packed_xy) {
    const auto x = static_cast<std::int32_t>(packed_xy & 0xFFFFU);
    const auto y = static_cast<std::int32_t>(packed_xy >> 16U);
    cell(packed_xy).stamp = 0;

    for (std::uint32_t direction = 0; direction < 8U; ++direction) {
        const auto& offset = path_parent_steps[direction];
        const auto nx = x + offset.x;
        const auto ny = y + offset.y;
        if (nx <= 0 || nx >= map_width() || ny <= 0 || ny >= map_height()) {
            continue;
        }
        const auto& neighbor = path_cell_rows()[ny][nx];
        if (neighbor.stamp != clobber_row_marks()[ny] ||
            (neighbor.flags & 7U) != ((direction + 4U) & 7U)) {
            continue;
        }

        const auto child = (static_cast<std::uint32_t>(ny) << 16U) + static_cast<std::uint32_t>(nx);
        if ((neighbor.flags & 0x10U) == 0U) {
            remove_open_descendant(frontier, child);
        }
        Pathsrch_Clobber(frontier, child);
    }
}

void PQ_ShiftDown(PATH_FRONTIER* frontier, std::uint32_t index) {
    const auto value = frontier->entries[index];
    const auto key = score(value);
    auto child = index * 2U;
    while (child <= frontier->count) {
        auto child_key = score(frontier->entries[child]);
        if (child < frontier->count) {
            const auto right_key = score(frontier->entries[child + 1U]);
            if (right_key < child_key) {
                ++child;
                child_key = right_key;
            }
        }
        // Equal replacement scores sink; equal children choose the left slot.
        if (child_key > key) {
            break;
        }
        frontier->entries[index] = frontier->entries[child];
        index = child;
        child *= 2U;
    }
    frontier->entries[index] = value;
}

std::int32_t PQ_Valid(const PATH_FRONTIER* frontier, std::uint32_t index) {
    if (index > frontier->count) {
        return 1;
    }
    const auto left = index * 2U;
    const auto right = left + 1U;
    if (!valid_child(frontier, index, left) || !valid_child(frontier, index, right)) {
        return 0;
    }
    if (left <= frontier->count && !PQ_Valid(frontier, left)) {
        return 0;
    }
    return right > frontier->count || PQ_Valid(frontier, right) != 0;
}

} // namespace dk
