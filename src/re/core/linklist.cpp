#include "core/linklist.h"
#include "core/dk_data.h"
#include "core/debug.h"

#include "platform/dk_platform.h"
#include "core/dk_structs.h"

#include <cstdlib>

namespace dk {
namespace {

constexpr std::int32_t invalid_index = -999;

void debug_assert(std::uint32_t line, const char* filename_va, const char* condition_va) {
    ::dk::Debug_Assert(line, filename_va,
                                    condition_va);
}

// These helpers model native inlined bodies without recording a hook hit.
C_LIST_CELL* allocate_cell() {
    auto* cell = static_cast<C_LIST_CELL*>(dk_malloc(sizeof(C_LIST_CELL)));
    if (!cell) {
        debug_assert(0x27U, original_data::str_005C8E1C, original_data::str_005C8E10);
    }
    cell->data = nullptr;
    cell->next = nullptr;
    cell->previous = nullptr;
    return cell;
}

void release(void* allocation) {
    dk_free(&allocation);
}

void empty_list(C_LINKED_LIST* list) {
    if (!list) {
        debug_assert(0x85U, original_data::str_005C8EB8, original_data::str_005C8EAC);
    }
    for (std::int32_t i = 0; i < list->count; ++i) {
        if (auto* cell = list->head) {
            list->head = cell->next;
            release(cell);
        }
    }
    list->count = 0;
    list->head = nullptr;
    list->tail = nullptr;
    list->cached_cell = nullptr;
    list->modified = invalid_index;
}

} // namespace

C_LIST_CELL* c_list_cell_new() {
    return allocate_cell();
}

void C_Linked_List_Init(C_LINKED_LIST* list) {
    if (!list) {
        debug_assert(0x44U, original_data::str_005C8E50, original_data::str_005C8E44);
    }
    list->modified = invalid_index;
    list->count = 0;
    list->head = nullptr;
    list->tail = nullptr;
    list->cached_cell = nullptr;
}

C_LINKED_LIST* C_Linked_List_New() {
    auto* list = static_cast<C_LINKED_LIST*>(dk_malloc(sizeof(C_LINKED_LIST)));
    if (!list) {
        debug_assert(0x67U, original_data::str_005C8E84, original_data::str_005C8E78);
        debug_assert(0x44U, original_data::str_005C8E50, original_data::str_005C8E44);
    }
    list->count = 0;
    list->head = nullptr;
    list->tail = nullptr;
    list->cached_cell = nullptr;
    list->modified = invalid_index;
    return list;
}

void C_Linked_List_Empty(C_LINKED_LIST* list) {
    empty_list(list);
}

void C_Linked_List_Delete(C_LINKED_LIST* list) {
    if (!list) {
        debug_assert(0xAFU, original_data::str_005C8EEC, original_data::str_005C8EE0);
    }
    empty_list(list);
    release(list);
}

C_LIST_CELL* C_Linked_List_Add_Data(C_LINKED_LIST* list, void* data) {
    if (!list) {
        debug_assert(0xCEU, original_data::str_005C8F20, original_data::str_005C8F14);
    }
    auto* cell = allocate_cell();
    cell->data = data;
    cell->previous = nullptr;
    cell->next = list->head;
    list->head = cell;
    if (!list->tail) {
        list->tail = cell;
    }
    list->modified = invalid_index;
    if (cell->next) {
        cell->next->previous = cell;
    }
    list->count = static_cast<std::int32_t>(static_cast<std::uint32_t>(list->count) + 1U);
    return cell;
}

C_LIST_CELL* C_Linked_List_Append_Data(C_LINKED_LIST* list, void* data) {
    if (!list) {
        debug_assert(0x105U, original_data::str_005C8F54, original_data::str_005C8F48);
    }
    auto* cell = allocate_cell();
    cell->data = data;
    cell->previous = list->tail;
    cell->next = nullptr;
    list->tail = cell;
    if (!list->head) {
        list->head = cell;
    }
    list->modified = invalid_index;
    if (cell->previous) {
        cell->previous->next = cell;
    }
    list->count = static_cast<std::int32_t>(static_cast<std::uint32_t>(list->count) + 1U);
    return cell;
}

void C_Linked_List_Remove_Cell(C_LINKED_LIST* list, C_LIST_CELL* cell) {
    if (!list) {
        debug_assert(0x137U, original_data::str_005C8F88, original_data::str_005C8F7C);
    }
    list->modified = invalid_index;
    list->cached_cell = nullptr;
    if (list->head == cell) {
        if (list->tail == cell) {
            list->tail = nullptr;
        }
        list->head = cell->next;
        if (list->head) {
            list->head->previous = nullptr;
        }
    } else if (list->tail == cell) {
        list->tail = cell->previous;
        if (list->tail) {
            list->tail->next = nullptr;
        }
    } else {
        cell->previous->next = cell->next;
        if (cell->next) {
            cell->next->previous = cell->previous;
        }
    }
    release(cell);
    list->count = static_cast<std::int32_t>(static_cast<std::uint32_t>(list->count) - 1U);
}

void C_Linked_List_Remove_Data(C_LINKED_LIST* list, void* data) {
    if (!list) {
        debug_assert(0x179U, original_data::str_005C8FBC, original_data::str_005C8FB0);
    }
    auto* cell = list->head;
    list->modified = invalid_index;
    list->cached_cell = nullptr;
    while (cell && cell->data != data) {
        cell = cell->next;
    }
    if (cell) {
        C_Linked_List_Remove_Cell(list, cell);
    }
}

std::int32_t C_Linked_List_Remove_Data_Multiple(C_LINKED_LIST* list, void* data) {
    if (!list) {
        debug_assert(0x1ADU, original_data::str_005C8FF0, original_data::str_005C8FE4);
    }
    std::uint32_t removed = 0;
    auto* cell = list->head;
    list->modified = invalid_index;
    list->cached_cell = nullptr;
    while (cell) {
        auto* next = cell->next;
        if (cell->data == data) {
            ++removed;
            C_Linked_List_Remove_Cell(list, cell);
        }
        cell = next;
    }
    return static_cast<std::int32_t>(removed);
}

void* C_Linked_List_Return_Data_By_Number(C_LINKED_LIST* list, std::int32_t number) {
    if (!list) {
        debug_assert(0x1DFU, original_data::str_005C9024, original_data::str_005C9018);
    }
    if (number < 0 || number >= list->count) {
        return nullptr;
    }
    const auto offset = static_cast<std::uint32_t>(list->modified) - static_cast<std::uint32_t>(number);
    C_LIST_CELL* cell;
    if (offset == 1U) {
        cell = list->cached_cell->previous;
    } else if (offset == UINT32_MAX) {
        cell = list->cached_cell->next;
    } else {
        // Unlike the cell lookup, this searches from the head on an exact cache hit.
        cell = list->head;
        if (!cell) {
            debug_assert(0x1F0U, original_data::str_005C905C, original_data::str_005C904C);
        }
        for (std::int32_t i = 0; i < number; ++i) {
            cell = cell->next;
            if (!cell) {
                debug_assert(0x1F5U, original_data::str_005C9094, original_data::str_005C9084);
            }
        }
    }
    list->cached_cell = cell;
    list->modified = number;
    return cell->data;
}

std::int32_t C_Linked_List_Already_In_List(C_LINKED_LIST* list, void* data) {
    if (!list) {
        debug_assert(0x219U, original_data::str_005C90C8, original_data::str_005C90BC);
    }
    const auto count = list->count;
    if (count == 0) {
        return 0;
    }
    auto* cell = list->head;
    for (std::int32_t i = 0; i < count; ++i) {
        if (cell->data == data) {
            return 1;
        }
        cell = cell->next;
    }
    return 0;
}

C_LIST_CELL* C_Linked_List_Return_Cell_By_Number(C_LINKED_LIST* list, std::int32_t number) {
    if (!list) {
        debug_assert(0x242U, original_data::str_005C90FC, original_data::str_005C90F0);
    }
    if (number < 0 || number >= list->count) {
        return nullptr;
    }
    const auto offset = static_cast<std::uint32_t>(list->modified) - static_cast<std::uint32_t>(number);
    C_LIST_CELL* cell;
    if (offset == 1U) {
        cell = list->cached_cell->previous;
    } else if (offset == UINT32_MAX) {
        cell = list->cached_cell->next;
    } else if (offset == 0U) {
        cell = list->cached_cell;
    } else {
        cell = list->head;
        for (std::int32_t i = 0; i < number; ++i) {
            cell = cell->next;
        }
    }
    list->modified = number;
    list->cached_cell = cell;
    return cell;
}

std::int32_t C_Linked_List_Return_Index_Of_Data(C_LINKED_LIST* list, void* data) {
    std::uint32_t index = 0;
    for (auto* cell = list->head; cell; cell = cell->next, ++index) {
        if (cell->data == data) {
            return static_cast<std::int32_t>(index);
        }
    }
    return -1;
}

} // namespace dk
