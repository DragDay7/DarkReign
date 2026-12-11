#pragma once

#include "core/dk_structs.h"

namespace dk {

int Pcx_LoadToBitmap(const char* root, const char* name, TILE_BITMAP* bitmap, int width, int height);
int Pcx_LoadToScreen(const char* root, const char* name);
int Pcx_LoadToNewBitmap(const char* root, const char* name, TILE_BITMAP* bitmap);

} // namespace dk
