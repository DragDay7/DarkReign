#pragma once

#include "core/dk_structs.h"

namespace dk {

void Pixmap_Init(PIXMAP* pixmap);
int Pixmap_LoadBmp(PIXMAP* pixmap, const char* filename, int palette);
int Pixmap_SaveBmp(const PIXMAP* pixmap, const char* filename, int palette);
void Pixmap_Free(PIXMAP* pixmap);

} // namespace dk
