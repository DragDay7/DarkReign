#pragma once

#include "core/dk_structs.h"

namespace dk {

PART_TYPE* Parts_NewPartType();
int Parts_IsValidType(const PART_TYPE* type);
int Parts_CanTypeSelfDestruct(const PART_TYPE* type);
int Parts_CanTypeHeal(const PART_TYPE* type);
void Parts_FlushAvailList();
int Parts_GetDisplayFrame(const PART* part);
int Parts_GetDisplayOrientation(const PART* part);
int Parts_GetDisplayTeam(const PART* part);
void Parts_GetDisplayPos(const PART* part, int* xy);
SPRITE* Parts_GetDisplaySprite(const PART* part);
void Parts_DisplayShow(PART* part);
void Parts_DisplayHide(PART* part);
void Parts_DisplaySetRenderType(PART* part, unsigned type);
void Parts_DisplaySetRemap(PART* part, unsigned remap);
void Parts_DisplaySetTeam(PART* part, int team);
void Parts_DisplaySetUnitLayer(UNIT* unit, unsigned layer);
void Parts_UpdateDisplayPos(PART* part);
void Parts_UpdateDisplayRotation(PART* part);
void Parts_UpdateDisplayAll(PART* part);
void Parts_SetDisplayInfo(PART* part, const PartDisplayInfo& info);
void Parts_RestoreDisplayInfo(PART* part);
PART* Parts_New(PART_TYPE* type, UNIT* owner, PART* previous, unsigned orientation, int team);
void Parts_Delete(PART* part);
void Parts_Init();
void Parts_Close();
int Parts_CanAttackTarget(const PART* part, TARGET* target);
int Parts_TargetInRange(const PART* part, TARGET* target, int allowance);
int Parts_WeaponRange(const PART* part, TARGET* target);
int Parts_CanTypeFireIndirect(const PART_TYPE* type);
void Parts_AddAmmo(PART* part, int percent);
void Parts_OrderRotate(PART* part, unsigned orientation);
void Parts_OrderFire(PART* part, TARGET* target);
int Parts_SetupFireState(PartState* state, PART* part, TARGET* target, int once);
void Parts_OrderFireOnce(PART* part, TARGET* target);
void Parts_OrderStop(PART* part);
void Parts_OrderMoveAndRotate(PART* part, unsigned orientation);
void Parts_SetAnimation(PART* part, int animation, int rate, int mode);
void Parts_StopAnimation(PART* part);
int Parts_AnimationDone(const PART* part);
void Parts_Process(PART* part);
int Parts_RotateTowards(PART* part, unsigned target);
void Parts_RotateBy(PART* part, unsigned delta);
void Parts_ProcessFiringState(PART* part);
void Parts_UpdateAnimation(PART* part);
void Parts_SetOrientation(PART* part, unsigned orientation);
void Parts_ClearHealthExplosions(PART* part);
void Parts_TriggerHealthExplosions(PART* part, int previous, int current);
int Parts_AvailablePart(const PART* part);
int Parts_RotationDone(const PART* part);
int Parts_AmmoMax(const PART* part);
int Parts_AmmoLeft(const PART* part);
int Parts_RotatingIsLarks(const PART* part);
int Parts_SelfDestruct(PART* part);
void Parts_ReloadPartSprites(void (* progress)(const char*));
void Save_GetParts();
int Parts_PartTypeCount();

} // namespace dk
