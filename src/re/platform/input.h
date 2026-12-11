#pragma once

#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

int Input_Init(HWND window, HINSTANCE instance, unsigned cooperative_mode);
void Input_Uninitialize(HWND window);
void Input_Close(HWND window);
HRESULT Input_Error();
int Input_Ok();

} // namespace dk
