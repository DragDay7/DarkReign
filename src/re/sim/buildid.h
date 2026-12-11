#pragma once

#include "core/dk_structs.h"

namespace dk {

void BuildId_Clear(BUILD_ID* handle);
void BuildId_Setup(BUILD_ID* handle, BUILDING* building);
int BuildId_Valid(BUILD_ID* handle);
BUILDING* BuildId_Ptr(BUILD_ID* handle);
int BuildId_Id(BUILD_ID* handle);

} // namespace dk
