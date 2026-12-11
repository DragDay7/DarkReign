#pragma once

#include "core/dk_structs.h"

namespace dk {

struct AiTeamResource;

void AITeam_TargetsNew(AI_TEAM* team, int width, int height);
void AITeam_TargetsDelete(AI_TEAM* team);
void AI_Team_Initialize_Regions_Of_Control(AI_TEAM* team, int width, int height);
void AI_Team_Trash_Regions_Of_Control(AI_TEAM* team);
AI_TEAM* AI_Team_New(STRATEGY_MAP* map, int index, int argument);
void AI_Team_Delete(AI_TEAM* team);
void AI_Team_Assign_AIP(AI_TEAM* team, AIP* aip);
void AI_Team_Find_Units(STRATEGY_MAP* map, UNIT* unit, AI_TEAM* team, int* count, int* peak);
void AI_Team_Zero_Priorities(AI_TEAM* team);
int AI_Team_Compute_Enemy_Units(AI_TEAM* team, STRATEGY_MAP* map);
void AI_Team_Find_Houses(STRATEGY_MAP* map, BUILDING* building, AI_TEAM* team, int* count, int* peak);
int AI_Team_Compute_Houses(AI_TEAM* team, STRATEGY_MAP* map);
void AI_Team_Compute_Threats(AI_TEAM* team, STRATEGY_MAP* map);
void AI_Team_Relax_Two_Cells(AI_TEAM* team, SCHEDULE_GOAL* cell, int row, int column, float divisor);
void AI_Team_Relax_Threats(AI_TEAM* team);
void AI_Team_Compute_Risky_Areas(AI_TEAM* team);
void AI_Team_Compute_Explored_Areas(AI_TEAM* team);
void AI_Team_Compute_Mapgrid(STRATEGY_MAP* map, AI_TEAM* team);
void AI_Team_Update_Scouted(AI_TEAM* team, int x, int y, int radius);
void AI_Team_Update_Squads(STRATEGY_MAP* map, AI_TEAM* team);
void AI_Team_Init_Team_Strategy(STRATEGY_MAP* map, int index);
void AI_Team_Rapid_Tactical_Response(int index, UNIT* attacker, int radius);
void AI_Team_Smash_Spy(int index, UNIT* spy);
void AI_Team_Calculate_Resource_Situation(STRATEGY_MAP* map, AI_TEAM* team, AiTeamResource* resource);
void AI_Team_Update_Resources(STRATEGY_MAP* map, AI_TEAM* team);
void AI_Team_Update_Team_Strategy(STRATEGY_MAP* map, int index);
void AI_Team_GridCell_Debug(AI_TEAM* team, int x, int y);
void AI_Team_Print_Debug_Map(AI_TEAM* team, const char* mode);
void AI_Team_Debug_Display_AIP(AI_TEAM* team);
void AI_Team_Debug_Change_AIP_Param(AI_TEAM* team, const char* name, int value);
void AI_Team_Adjust_Mapgrid_Death_Differential(int index, int amount, int x, int y, int world_coordinates);
void AI_Team_Recruit_Single_Neighbor(AI_TEAM* team, SCHEDULE_GOAL* cell, int dx, int dy,
                                              int mask, int reverse_mask, int x, int y);
void AI_Team_Recruit_Neighbors(AI_TEAM* team, SCHEDULE_GOAL* cell, int x, int y);
void AI_Team_UnRecruit_Single_Neighbor(AI_TEAM* team, SCHEDULE_GOAL* cell, int dx, int dy, int mask);
void AI_Team_UnRecruit_Neighbors(AI_TEAM* team, SCHEDULE_GOAL* cell);
void AI_Team_End_Rapid_Base_Defense(int index, int x, int y, int world_coordinates);
void AI_Team_Trigger_Rapid_Base_Defense(int index, int x, int y, int world_coordinates, int attack_x, int attack_y);
void AI_Team_Update_Rapid_Defenses(AI_TEAM* team);

} // namespace dk

// Compute_Threats matches at 0x00478534; its full entry is 0x00478520.
// Rapid_Tactical_Response includes its hotpatch NOP at 0x0047913E.
