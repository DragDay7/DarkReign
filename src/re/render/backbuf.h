#pragma once

#include "core/dk_structs.h"

namespace dk {

void Backbuf_Init();
void Backbuf_Done();
TILE_BITMAP* Backbuf_GetBackbuffer();
void Backbuf_UngetBackbuffer();
void Backbuf_SyncToVideo();

} // namespace dk
