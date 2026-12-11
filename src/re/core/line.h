#pragma once

#include "core/dk_structs.h"

namespace dk {

void Line_Init();
void Line_Closedown();
int Line_Seen(int x, int y, int z, int target_x, int target_y, int target_z);
void Line_OnMap(int* x, int* y);
MAPCELL* Line_GetElement(int x, int y, const char* file, int line);
int Line_GetHyps(int x, int y, const char* file, int line);

} // namespace dk
