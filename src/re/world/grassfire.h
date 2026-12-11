#pragma once

#include "platform/dk_platform.h"

namespace dk {

void Grassfire_Init(int rows, int columns);
int Grassfire_Xform(const int* const* input, int** output, int value, int invert,
                              unsigned border, int connectivity, int rows, int columns);
void Grassfire_Trash();

// The original object name omits the second s in Grassfire.

} // namespace dk
