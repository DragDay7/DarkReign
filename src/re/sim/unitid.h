#pragma once

#include "core/dk_structs.h"

namespace dk {

void UnitId_Clear(UNIT_ID* handle);
void UnitId_Setup(UNIT_ID* handle, UNIT* unit);
int UnitId_Valid(UNIT_ID* handle);
UNIT* UnitId_Ptr(UNIT_ID* handle);
int UnitId_Id(UNIT_ID* handle);

} // namespace dk
