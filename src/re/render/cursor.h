#pragma once

#include "platform/dk_platform.h"

namespace dk {

void Cursor_Init();
void Cursor_Done();
int Cursor_Load(const char* path);
int Cursor_NrCursors();
int Cursor_SetCursor(int index);
int Cursor_UpdateFrame();

} // namespace dk
