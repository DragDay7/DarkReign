#pragma once

#include "core/dk_structs.h"

namespace dk {

void Priqueue_ShiftUp(PRIQUEUE* queue, std::int32_t index);
PRIQUEUE* Priqueue_Create(std::int32_t capacity);
void Priqueue_Destroy(PRIQUEUE* queue);
void Priqueue_Clear(PRIQUEUE* queue);
void Priqueue_Push(PRIQUEUE* queue, const PRIQUEUE_ITEM* item);
int Priqueue_Pop(PRIQUEUE* queue, PRIQUEUE_ITEM* result);
void Priqueue_ChangePri(PRIQUEUE* queue, const PRIQUEUE_ITEM* item);

} // namespace dk
