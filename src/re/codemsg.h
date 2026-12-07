#pragma once

namespace dk {

void CodeMsg_SetMessages();
void CodeMsg_Close();
void CodeMsg_Init();

// Wave 8: CodeMsg_Init (0x00490980) is a bare JMP to CodeMsg_Close.

} // namespace dk
