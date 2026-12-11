#pragma once

#include "core/dk_structs.h"

namespace dk {

void** SavePtr_First();
void** SavePtr_Next();
void SavePtr_Init();
void SavePtr_Shutdown();
void SavePtr_Add(void* const* field);
void SavePtr_Stats();

} // namespace dk
