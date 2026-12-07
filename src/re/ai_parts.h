#pragma once

namespace dk {

struct AI_SQUAD;
struct BUILDING;
struct C_LIST_CELL;
struct UNIT;

void AI_Parts_AddBuildingToTeam(BUILDING* building);
void AI_Parts_SubtractBuildingFromTeam(BUILDING* building);
C_LIST_CELL* AI_Parts_AddUnitToTeam(UNIT* unit);
void AI_Parts_SubtractUnitFromTeam(UNIT* unit);
AI_SQUAD* AI_Parts_ReturnPartsSquad(const UNIT* unit);
void AI_Parts_AddPartToSquad(UNIT* unit, AI_SQUAD* squad);
void AI_Parts_SubtractPartFromSquad(UNIT* unit);

} // namespace dk
