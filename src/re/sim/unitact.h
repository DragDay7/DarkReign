#pragma once

#include "core/dk_structs.h"

namespace dk {

int Units_CapableOfGrabbing(UNIT* unit, UNIT* target);
void Units_SOrderNone(UNIT* unit);
void Units_SOrderStop(UNIT* unit);
void Units_SOrderServiceSelf(UNIT* unit, BUILDING* building, int order);
void Units_SOrderRepairSelf(UNIT* unit, BUILDING* building);
void Units_SOrderRearmSelf(UNIT* unit, BUILDING* building);
void Units_TakePotshot(UNIT* unit, TARGET* target);
void Units_SOrderAttack(UNIT* unit, TARGET* target, int first, int second, int third, int fourth);
void Units_SOrderSelfDestruct(UNIT* unit);
void Units_SOrderPhase(UNIT* unit);
void Units_SOrderUnPhase(UNIT* unit);
void Units_SOrderMorphUnit(UNIT* unit, UNIT_TYPE* type, int team);
void Units_SOrderMorphOverlay(UNIT* unit, OVERLAY_TYPE* type);
void Units_SOrderUnMorph(UNIT* unit);
void Units_SOrderMove(UNIT* unit, int x, int y);
void Units_SOrderMoveGroup(UNIT_LIST* units, int x, int y, int formation, int team);
void Units_SOrderConstruct(UNIT* unit, int type, int x, int y);
int Units_SpyEject(UNIT* unit);
void Units_SOrderSpy(int id, int team, BUILDING* building, int command, int prerequisite);
void Units_SOrderSabotageBuilding(UNIT* unit, BUILDING* building);
void Units_SOrderPowerSpike(UNIT* unit, BUILDING* building);
void Units_SOrderEmpPulse(UNIT* unit, BUILDING* building);
void Units_SOrderTerraform(UNIT* unit);
void Units_SOrderFollowLocalTrail(UNIT* unit, int value);
void Units_SOrderFollowGlobalTrail(UNIT* unit, int value, int trail_index);
void Units_SOrderRotate(UNIT* unit, int x, int y);
void Units_SOrderBoard(UNIT* unit, UNIT* carrier);
void Units_SOrderBoardBuilding(UNIT* unit, BUILDING* building);
void Units_SOrderPickUp(UNIT* unit);
void Units_SOrderAutomove(UNIT* unit, int mode);
void Units_SOrderAlternateState(UNIT* unit);
void Units_SOrderVeteran(UNIT* unit);
void Units_ProcessSOSpy(UNIT* unit);
void Units_ProcessSOTerraformRun(int y, int first_x, int last_x, int texture);
void Units_ProcessSOTerraform(UNIT* unit);
WEAPON_TYPE* Units_Weapon_Used(UNIT_TYPE* type, TARGET* target);
int Units_Tactical_Compute_Strength(UNIT_TYPE* type, UNIT* opponent);
TARGET* Units_FindValidUnitTarget(UNIT* unit, TARGET* target);
TARGET* Units_FindValidUnitTargetToBoost(UNIT* unit, TARGET* target);
TARGET* Units_FindValidUnitTargetToHeal(UNIT* unit, TARGET* target);
TARGET* Units_FindValidBuildingTarget(UNIT* unit, TARGET* target);
int Units_Nearby_Enemy(UNIT* unit, int x, int y, TARGET* target);
int Units_FindAndAttackValidTarget(UNIT* unit, int x, int y, int destination_x, int destination_y);
void Units_FinishAttackSOrder(UNIT* unit);
void Units_Tactical_Hit_Response(UNIT* unit, UNIT* attacker, int damage);
void Units_Automove_Generate(UNIT* unit);
int Units_ProcessAutoHeal(UNIT* unit);
int Units_ProcessAutoRearm(UNIT* unit);
void Units_ProcessSONone(UNIT* unit);
void Units_ProcessSOServiceSelf(UNIT* unit, int kind);
void Units_ProcessSORepairSelf(UNIT* unit);
void Units_ProcessSORearmSelf(UNIT* unit);
void Units_ProcessSOMove(UNIT* unit);
void Units_ProcessSOMorphUnit(UNIT* unit);
void Units_ProcessSOMorphOvl(UNIT* unit);
void Units_ProcessSOUnMorph(UNIT* unit);
void Units_ProcessSODummy(UNIT* unit);
void Units_ProcessSOAutomove(UNIT* unit);
void Units_ProcessSOAlternateState(UNIT* unit);
void Units_ProcessSOVeteran(UNIT* unit);
void Units_RestoreNextSOrder(UNIT* unit);
int Units_ProcessStandingOrder(UNIT* unit);
void Units_ExpandOrder(UNIT* unit);
int Units_ProcessSOConstruct(UNIT* unit);
void Units_ProcessSOAttack(UNIT* unit);
void Units_SOrderMoveOne(UNIT* unit, int x, int y, int group);
void Units_ProcessSOBoardBuilding(UNIT* unit);
void Units_ProcessSOPickUp(UNIT* unit);
void Units_ProcessSOSabotageBuilding(UNIT* unit);
void Units_ProcessSOPowerSpike(UNIT* unit);
void Units_ProcessSOEmpPulse(UNIT* unit);
int Units_ProcessStandingOrderOffMap(UNIT* unit);

} // namespace dk
