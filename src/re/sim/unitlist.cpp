#include "sim/unitlist.h"
#include "core/debug.h"
#include "core/error.h"
#include "core/timer.h"
#include "core/tlog.h"
#include "sim/unitmisc.h"

#include "core/dk_globals.h"
#include "sim/unitid.h"

namespace dk {
namespace {

inline const char*& list_log_file() noexcept { return ::dk::g_trace_file; }
inline int& list_log_line() noexcept { return ::dk::g_trace_line; }
inline const char*& list_error_file() noexcept { return ::dk::g_error_file; }
inline int& list_error_line() noexcept { return ::dk::g_error_line; }


template<class... Args>
void log(int line, const char* file, const char* format, Args... args) {
    list_log_file() = file;
    list_log_line() = line;
    ::dk::tlog(4, format, args...);
}

UNIT* find_unit(int id, int team) {
    return ::dk::Units_IdToUnitPtr(id, team);
}

UNIT_LIST_NODE* allocate_node() {
    auto* node = unit_list_free();
    if (node) {
        unit_list_free() = node->next;
        return node;
    }
    node = static_cast<UNIT_LIST_NODE*>(dk_malloc(sizeof(UNIT_LIST_NODE)));
    if (!node) {
        list_error_file() = original_data::str_005D9E4C;
        list_error_line() = 0x1F;
        ::dk::_error(3, original_data::str_005D9E74);
    }
    ++unit_list_allocated_count();
    return node;
}

void recycle_node(UNIT_LIST_NODE* node) {
    UnitId_Clear(&node->handle);
    node->next = unit_list_free();
    unit_list_free() = node;
}

void append(UNIT_LIST& list, UNIT* unit, int id) {
    auto* node = allocate_node();
    if (!node) return;
    *node = {{unit, id}, nullptr};
    if (list.tail) list.tail->next = node;
    else list.head = node;
    list.tail = node;
    ++list.count;
}

void remove(UNIT_LIST& list, UNIT_LIST_NODE* node, UNIT_LIST_NODE* previous) {
    if (previous) previous->next = node->next;
    else list.head = node->next;
    if (list.tail == node) list.tail = previous;
    recycle_node(node);
    --list.count;
}

void clear(UNIT_LIST& list) {
    auto* node = list.head;
    while (node) {
        auto* next = node->next;
        recycle_node(node);
        node = next;
    }
    list = {};
}

template<class Filter>
void validate(UNIT_LIST& list, Filter keep) {
    UNIT_LIST_NODE* previous = nullptr;
    auto* node = list.head;
    while (node) {
        auto* next = node->next;
        if (UnitId_Valid(&node->handle) && keep(*node->handle.pointer)) previous = node;
        else remove(list, node, previous);
        node = next;
    }
}

} // namespace

void Units_FlushUnitIdAvailList() {
    auto* node = unit_list_free();
    while (node) {
        auto* next = node->next;
        void* allocation = node;
        dk_free(&allocation);
        --unit_list_allocated_count();
        node = next;
    }
    unit_list_free() = nullptr;
    if (unit_list_allocated_count()) log(0x42, original_data::str_005D9E84, original_data::str_005D9EAC, unit_list_allocated_count());
}

void Units_ListInit(UNIT_LIST* list) {
    *list = {};
}

void Units_ListClose(UNIT_LIST* list) {
    clear(*list);
}

void Units_ListAdd(UNIT_LIST* list, UNIT* unit, int id, int team) {
    if (!unit && !(unit = find_unit(id, team))) return;
    auto* node = allocate_node();
    *node = {{unit, id}, list->head};
    list->head = node;
    if (!list->tail) list->tail = node;
    ++list->count;
}

void Units_ListDelete(UNIT_LIST* list, int id) {
    UNIT_LIST_NODE* previous = nullptr;
    for (auto* node = list->head; node; node = node->next) {
        if (node->handle.id == id) {
            remove(*list, node, previous);
            break;
        }
        previous = node;
    }
}

int Units_ListRemoveFirst(UNIT_LIST* list, UNIT** unit, int* id) {
    auto* node = list->head;
    if (!node) return 0;
    *id = node->handle.id;
    *unit = node->handle.pointer;
    list->head = node->next;
    if (!list->head) list->tail = nullptr;
    node->next = nullptr;
    recycle_node(node);
    --list->count;
    return 1;
}

int Units_ListEmpty(const UNIT_LIST* list) {
    return list->count == 0;
}

void Units_ListAppend(UNIT_LIST* list, UNIT* unit, int id) {
    append(*list, unit, id);
}

int Units_ListSize(const UNIT_LIST* list) {
    return list->count;
}

int Units_ListAppendList(UNIT_LIST* target, const UNIT_LIST* source) {
    const auto assert_native = &::dk::Debug_Assert;
    if (!target) assert_native(0xDF, original_data::str_005D9EC8, original_data::str_005D9EC0);
    if (!source) assert_native(0xE0, original_data::str_005D9EF8, original_data::str_005D9EF0);
    for (auto* node = source->head; node; node = node->next) {
        append(*target, node->handle.pointer, node->handle.id);
    }
    return source->count;
}

void Units_ListValidate(UNIT_LIST* list) {
    validate(*list, [](const UNIT&) { return true; });
}

void Units_ListValidateTeam(UNIT_LIST* list, int team) {
    validate(*list, [team](const UNIT& unit) { return unit.team == team; });
}

void Units_ListValidateTeamOnMap(UNIT_LIST* list, int team) {
    validate(*list, [team](const UNIT& unit) { return unit.team == team && (unit.flags & 2U); });
}

UNIT_LIST_NODE* Units_ListFind(const UNIT_LIST* list, int id) {
    for (auto* node = list->head; node; node = node->next) {
        if (UnitId_Id(&node->handle) == id) return node;
    }
    return nullptr;
}

void Units_ListClear(UNIT_LIST* list) {
    clear(*list);
}

int Units_ListAreSame(const UNIT_LIST* first, const UNIT_LIST* second) {
    auto* a = first->head;
    auto* b = second->head;
    while (a && b && a->handle.id == b->handle.id) {
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}

void Units_ListDump(const UNIT_LIST* list) {
    int index = 0;
    for (auto* node = list->head; node; node = node->next, ++index) {
        const auto handle = node->handle;
        if (!handle.pointer) {
            log(0x1AE, original_data::str_005D9F20, original_data::str_005D9F48, index, node->handle.id);
        } else if (!UnitId_Valid(&node->handle)) {
            // UnitId_Valid clears the handle on failure; keep the IDs for this diagnostic.
            log(0x1B4, original_data::str_005D9F64, original_data::str_005D9F8C, index, handle.id, handle.pointer->id);
        } else {
            const auto& unit = *node->handle.pointer;
            const auto cycles = ::dk::Timer_GetCycles();
            log(0x1C4, original_data::str_005D9FB0, original_data::str_005D9FD8, index, cycles, unit.id, unit.tile_x, unit.tile_y,
                unit.hp, unit.type->description);
        }
    }
}

UNIT* Units_ListGetFirst(const UNIT_LIST* list) {
    return list->head ? UnitId_Ptr(&list->head->handle) : nullptr;
}

void Units_ListUpdatePtrs(UNIT_LIST* list, int team) {
    for (auto* node = list->head; node; node = node->next) {
        UnitId_Setup(&node->handle, find_unit(node->handle.id, team));
    }
}

} // namespace dk
