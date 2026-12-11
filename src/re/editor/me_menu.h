#pragma once

#include "editor/me_controls.h"

namespace dk { struct ME_EDITOR_PREFIX; }

namespace dk::me {
int UpdateTeamMenu(Object*, int, Mouse*);
Layer* UpdateMenuLayer(const char*, int);
int UpdateFileMenu(Object*, int, Mouse*);
int UpdateTerrainMenu(Object*, int, Mouse*);
int UpdateAddUnitMenu(Object*, int, Mouse*);
int UpdateAddBuildingMenu(Object*, int, Mouse*);
int UpdateAddObjectMenu(Object*, int, Mouse*);
int UpdatePathsMenu(Object*, int, Mouse*);
int UpdateOrdersMenu(Object*, int, Mouse*);
int UpdateCommsMenu(Object*, int, Mouse*);
int UpdateEndConditionMenu(Object*, int, Mouse*);
int UpdateStatsMenu(Object*, int, Mouse*);
int UpdatePlayerMenu(Object*, int, Mouse*);
void InitializeMainMenu(ME_EDITOR_PREFIX*, void*);
void InitializeTeamMenu(ME_EDITOR_PREFIX*, void*);
NativePoint* AddMenuPoint(NativePoint*, void*, NativePoint*, const NativePoint*);
}
