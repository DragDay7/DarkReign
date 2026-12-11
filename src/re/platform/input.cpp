#include "platform/input.h"

namespace dk {

int Input_Init(HWND, HINSTANCE, unsigned) { return 1; }
void Input_Uninitialize(HWND) {}
void Input_Close(HWND) {}
HRESULT Input_Error() { return S_OK; }
int Input_Ok() { return 1; }

} // namespace dk
