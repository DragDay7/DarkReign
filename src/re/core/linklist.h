#pragma once

#include <cstdint>

#define DK_LINKLIST_HOOKS(DK_HOOK) \
    DK_HOOK(0x00415940U, c_list_cell_new, "Linklist.obj") \
    DK_HOOK(0x00415980U, C_Linked_List_Init, "Linklist.obj") \
    DK_HOOK(0x004159C0U, C_Linked_List_New, "Linklist.obj") \
    DK_HOOK(0x00415A20U, C_Linked_List_Empty, "Linklist.obj") \
    DK_HOOK(0x00415A90U, C_Linked_List_Delete, "Linklist.obj") \
    DK_HOOK(0x00415B20U, C_Linked_List_Add_Data, "Linklist.obj") \
    DK_HOOK(0x00415BB0U, C_Linked_List_Append_Data, "Linklist.obj") \
    DK_HOOK(0x00415C40U, C_Linked_List_Remove_Cell, "Linklist.obj") \
    DK_HOOK(0x00415CF0U, C_Linked_List_Remove_Data, "Linklist.obj") \
    DK_HOOK(0x00415D50U, C_Linked_List_Remove_Data_Multiple, "Linklist.obj") \
    DK_HOOK(0x00415DB0U, C_Linked_List_Return_Data_By_Number, "Linklist.obj") \
    DK_HOOK(0x00415E70U, C_Linked_List_Already_In_List, "Linklist.obj") \
    DK_HOOK(0x00415ED0U, C_Linked_List_Return_Cell_By_Number, "Linklist.obj") \
    DK_HOOK(0x00415F50U, C_Linked_List_Return_Index_Of_Data, "Linklist.obj")

namespace dk {

struct C_LIST_CELL;
struct C_LINKED_LIST;

C_LIST_CELL* c_list_cell_new();
void C_Linked_List_Init(C_LINKED_LIST* list);
C_LINKED_LIST* C_Linked_List_New();
void C_Linked_List_Empty(C_LINKED_LIST* list);
void C_Linked_List_Delete(C_LINKED_LIST* list);
C_LIST_CELL* C_Linked_List_Add_Data(C_LINKED_LIST* list, void* data);
C_LIST_CELL* C_Linked_List_Append_Data(C_LINKED_LIST* list, void* data);
void C_Linked_List_Remove_Cell(C_LINKED_LIST* list, C_LIST_CELL* cell);
void C_Linked_List_Remove_Data(C_LINKED_LIST* list, void* data);
std::int32_t C_Linked_List_Remove_Data_Multiple(C_LINKED_LIST* list, void* data);
void* C_Linked_List_Return_Data_By_Number(C_LINKED_LIST* list, std::int32_t number);
std::int32_t C_Linked_List_Already_In_List(C_LINKED_LIST* list, void* data);
C_LIST_CELL* C_Linked_List_Return_Cell_By_Number(C_LINKED_LIST* list, std::int32_t number);
std::int32_t C_Linked_List_Return_Index_Of_Data(C_LINKED_LIST* list, void* data);

} // namespace dk
