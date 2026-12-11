#pragma once

#include "core/dk_structs.h"

namespace dk {

SORTLIST* Sortlist_New(std::int32_t capacity);
void Sortlist_Delete(SORTLIST* list);
int Sortlist_Add_Data(SORTLIST* list, void* data, double key);
std::int32_t Sortlist_Trash_Data(SORTLIST* list, std::int32_t index);
void* Sortlist_Return_Data_By_Number(const SORTLIST* list, std::int32_t index);

} // namespace dk
