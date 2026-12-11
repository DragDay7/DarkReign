#pragma once

#include "core/dk_structs.h"

namespace dk {

void PartId_Clear(PART_ID* handle);
void PartId_Setup(PART_ID* handle, PART* part);
int PartId_Valid(PART_ID* handle);
PART* PartId_Ptr(PART_ID* handle);
int PartId_Id(PART_ID* handle);

} // namespace dk
