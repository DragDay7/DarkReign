#pragma once

#include "core/dk_structs.h"

namespace dk {

void Trail_Init();
void Trail_Close();
void Trail_InitTrail(TRAIL* trail);
void Trail_InitTrailPtr(TRAIL** trail);
void Trail_ClearTrail(TRAIL* trail);
WAYPOINT* Trail_PeekFirst(const TRAIL* trail, int* action, int* x, int* y, int* delay);
WAYPOINT* Trail_PeekLast(const TRAIL* trail, int* action, int* x, int* y, int* delay);
WAYPOINT* Trail_AddWaypoint(TRAIL* trail, int action, int x, int y, int delay);
WAYPOINT* Trail_InsertWaypoint(TRAIL* trail, WAYPOINT* after, int action, int x, int y, int delay);
WAYPOINT* Trail_RemoveWaypoint(TRAIL* trail, WAYPOINT* waypoint);
WAYPOINT* Trail_RemoveMoveAndFire(TRAIL* trail, WAYPOINT* waypoint);
int Trail_RemoveFirst(TRAIL* trail, int* action, int* x, int* y, int* delay);
void Trail_Copy(TRAIL* dest, const TRAIL* source);
WAYPOINT* Trail_ClosestWaypoint(const TRAIL* trail, int x, int y);
WAYPOINT* Trail_NextWaypoint(const TRAIL* trail, const WAYPOINT* current, int mode, int* direction);
WAYPOINT* Trail_FindWaypoint(const TRAIL* trail, int x, int y);

} // namespace dk
