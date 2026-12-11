#pragma once

#include "core/dk_structs.h"

namespace dk {

HEALTH_EXPLOSION* Healthexpl_FindFirstCrossing(int previous, int current, HEALTH_EXPLOSION* node);
HEALTH_EXPLOSION* Healthexpl_FindNextCrossing(int previous, int current, HEALTH_EXPLOSION* node);
int Healthexpl_Add(HEALTH_EXPLOSION** head, int threshold, int flags, EXPLOSION_TYPE* type);
void Healthexpl_FreeList(HEALTH_EXPLOSION** head);

} // namespace dk
