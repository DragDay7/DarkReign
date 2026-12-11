#pragma once

#include "core/dk_structs.h"

namespace dk {

void Units_UpdatePickUp(UNIT* unit);
void Units_UpdateSpecialGroupLOSUser(UNIT* unit);
void Units_StopAlliesFromAttacking(UNIT* unit);
int Units_UpdateSpecialGroupControlThiefRelation(UNIT* unit, int mask, int relation);
void Units_UpdateSpecialGroupControlThief(UNIT* unit);
void Units_UpdateSpecialGroupControlWander(UNIT* unit);
void Units_UpdateSpecialGroupControlUser(UNIT* unit);
void Units_UpdateSpecialGroupAggressionUser(UNIT* unit);
void Units_PreProcessArtillery();
int Units_UnitMaxWeaponRange(UNIT* unit);
void Units_PostProcessArtillery();
void Units_ProcessAll();
void Units_UpdateSeen(UNIT* unit);
void Units_UpdateShredder(UNIT* unit);
void Units_UpdateBoost(UNIT* unit);
void Units_UpdateConvert(UNIT* unit);
void Units_ProcessTerrainDamage(UNIT* unit);

} // namespace dk
