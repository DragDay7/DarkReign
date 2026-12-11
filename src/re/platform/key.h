#pragma once

#include "core/dk_structs.h"

namespace dk {

void Key_SetupXlate();
std::uint8_t mlscancode(int scan, std::uint8_t fallback);
std::uint8_t mlsscancode(int scan, std::uint8_t fallback);
int KeyboardQ_IsEmpty(const KEY_QUEUE* queue);
int KeyboardQ_IsFull(const KEY_QUEUE* queue);
void KeyboardQ_Init(KEY_QUEUE* queue);
int KeyboardQ_Put(KEY_QUEUE* queue, const DK_KEY_EVENT* event);
int KeyboardQ_Get(KEY_QUEUE* queue, DK_KEY_EVENT* event);
int KeyboardQ_Peek(const KEY_QUEUE* queue, DK_KEY_EVENT* event);
void KeyboardQ_Flush(KEY_QUEUE* queue);
void Key_Clear();
long Key_Init();
void Key_Done();
void Key_Acquire();
void Key_Unacquire();
int Key_ReadState();
int Key_Pressed(int scan);
int Key_CustomKeyState();
void Key_UpdateEvents();
void Key_HandleScan(std::uint8_t scan, bool down);
void Key_FlushBuffer();
int Key_GetBufferedKey(DK_KEY_EVENT* event);
int Key_PeekBufferedKey(DK_KEY_EVENT* event);

} // namespace dk
