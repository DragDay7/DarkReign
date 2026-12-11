#pragma once

#include "core/dk_structs.h"

namespace dk {

int Units_GetVectorDir(int x, int y, int to_x, int to_y);
void Units_AddVectorDir(int direction, int x, int y, int* out_x, int* out_y);
void Units_SubtractVectorDir(int direction, int x, int y, int* out_x, int* out_y);
float Units_ComputeInverseRelativeSpeed(UNIT* unit, int x, int y, int to_x, int to_y);
int Units_ComputeSpeed(UNIT* unit, int x, int y, int to_x, int to_y, int* terrain_speed);
int Units_TargetInSubRange(UNIT* unit, TARGET* target, int allowance);
int Units_TargetInRange(UNIT* unit, TARGET* target);
int Units_WeaponRange(UNIT* unit, TARGET* target);
int Units_CanAttackTarget(UNIT* unit, TARGET* target);
int Units_UnitOnBuildingBayOrExit(UNIT* unit);
int Units_UnitHasMovementPriority(UNIT* unit, UNIT* other);
int Units_CanTravel(UNIT* unit, int x, int y, int to_x, int to_y);
int Units_ChangeMoveMode(UNIT* unit, int mode);
void Units_DoWaitForObstacle(UNIT* unit);
int Units_AbleToPhase(UNIT* unit);
int Units_CanMorphUnit(UNIT* unit, UNIT_TYPE* type);
int Units_CanMorphOverlay(UNIT* unit, OVERLAY_TYPE* type);
void Units_DoMorphUnit(UNIT* unit, UNIT_TYPE* type, int team);
void Units_DoMorphOverlay(UNIT* unit, OVERLAY_TYPE* type);
void Units_DoUnMorph(UNIT* unit);
void Units_OrderMove(UNIT* unit, int x, int y, int group);
void Units_DoUNSMove(UNIT* unit, int x, int y, int group);
void Units_OrderWaitForObstacle(UNIT* unit);
void Units_OrderRotate(UNIT* unit, int angle);
void Units_OrderFire(UNIT* unit, TARGET* target);
void Units_OrderFireOnce(UNIT* unit, TARGET* target);
void Units_SelfDestruct(UNIT* unit);
void Units_OrderPhase(UNIT* unit);
void Units_OrderUnPhase(UNIT* unit);
void Units_OrderWait(UNIT* unit, int duration);
void Units_OrderStop(UNIT* unit);
int Units_NoOrders(UNIT* unit);
void Units_ProcessOrderState(UNIT* unit);
void Units_UpdateUnitPosition(UNIT* unit);
int Units_SetupRotation(UNIT* unit);
void Units_StopAtTile(UNIT* unit);
int Units_InitiateMove(UNIT* unit);
void Units_AvoidObstacle(UNIT* unit, int x, int y);
std::uint8_t Units_TileBoundaryActions(UNIT* unit, int x, int y);
int Units_DoUnPhase(UNIT* unit);
void Units_DoUNS(UNIT* unit);
void Save_GetPixeldata();

// The indexed 0x4418DE is a two-byte alignment NOP after CanTravel's RET.

} // namespace dk
