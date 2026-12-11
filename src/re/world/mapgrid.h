#pragma once

#include "core/dk_structs.h"

namespace dk {

void Mapgrid_Init();
void Mapgrid_Done();
std::int32_t Mapgrid_SpecialInfluenceUnit(int kind, int team, int x, int y);
std::int32_t Mapgrid_SpecialInfluenceBuildingA(int kind, int team, int x, int y);
std::int32_t Mapgrid_SpecialInfluenceBuildingB(int kind, int team, int x, int y);
std::int32_t Mapgrid_SpecialInfluence(int kind, int team, int x, int y);
std::int32_t Mapgrid_SpecialInfluenceMaskTeam(int mask, int team, int x, int y);
std::int32_t Mapgrid_SpecialInfluenceMaskRelation(int mask, int team, int relation, int x, int y);
void Mapgrid_PutUnit(UNIT* unit, std::int32_t x, std::int32_t y);
void Mapgrid_RemoveUnit(UNIT* unit, std::int32_t x, std::int32_t y);
void Mapgrid_MoveUnit(UNIT* unit, std::int32_t x, std::int32_t y,
                                std::int32_t old_x, std::int32_t old_y);
void Mapgrid_ChangeFog(std::int32_t left, std::int32_t top, std::int32_t right,
                                 std::int32_t bottom, std::uint32_t mask);
std::int32_t Mapgrid_GetNextFogChangedGrid(std::int32_t* x, std::int32_t* y, std::int32_t team);
void Mapgrid_PutMiniBuilding(MINI_BUILDING* building);
void Mapgrid_RemoveMiniBuilding(MINI_BUILDING* building);
void Mapgrid_PutBuilding(BUILDING* building, int x, int y);
void Mapgrid_RemoveBuilding(BUILDING* building, int x, int y);
using MapgridBuildingVisitor = void (*)(BUILDING*, void*);
void Mapgrid_IterateBuildingsInTileRect(MapgridBuildingVisitor visitor, void* context,
                                                  int left, int top, int right, int bottom);
void Mapgrid_PutOverlay(OVERLAY* overlay);
void Mapgrid_RemoveOverlay(OVERLAY* overlay);
using MapgridOverlayVisitor = void (*)(OVERLAY*, void*);
void Mapgrid_IterateOverlaysInPixelRect(MapgridOverlayVisitor visitor, void* context,
                                                  int left, int top, int right, int bottom);
OVERLAY* Mapgrid_IsOvlAt(int x, int y);
void Mapgrid_Show();

} // namespace dk
