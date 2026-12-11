#pragma once

#include "core/dk_structs.h"

namespace dk {

struct AI_SQUAD;
struct SCHEDULE_MATCH;

int Squad_Check_Squad_List_Valid_Body(C_LINKED_LIST* list, const char* file, int line);
AI_SQUAD* Squad_New(AI_TEAM* team);
void Squad_Matching_Delete(SCHEDULE_MATCH* match);
void Squad_Delete(AI_SQUAD* squad);
void Squad_Set_Goal(AI_SQUAD* squad, SCHEDULE_GOAL* goal);
void Squad_Compute_Location(AI_SQUAD* squad);
void Squad_Send_Units_To_Specified_TilePos(const STRATEGY_MAP* map, AI_SQUAD* squad, int x, int y);
void Squad_Send_Units_To_Specified_Mapgrid(const STRATEGY_MAP* map, AI_SQUAD* squad, SCHEDULE_GOAL* goal);
void Squad_Send_Units(const STRATEGY_MAP* map, AI_SQUAD* squad);
void Squad_Add_Unit(AI_SQUAD* squad, UNIT* unit, AI_TEAM* team);
void Squad_Remove_Unit(AI_SQUAD* squad, UNIT* unit, AI_TEAM* team);
void Squad_Add_Unit_With_Data(AI_SQUAD* squad, UNIT* unit, int strength, int air, int ground);
void Squad_Remove_Unit_With_Data(AI_SQUAD* squad, UNIT* unit, int strength, int air, int ground);
int Squad_Transfer_N_Strength_Points(AI_TEAM* team, AI_SQUAD* source, AI_SQUAD* destination,
    int amount, int* transferred);
int Squad_Unit_Is_Appropriate(UNIT* unit, SCHEDULE_GOAL* goal, int& air, int& ground);
int Squad_Transfer_N_Appropriate_Strength_Points(AI_TEAM* team, AI_SQUAD* source, AI_SQUAD* destination,
    int amount, int* transferred, SCHEDULE_GOAL* goal, int* air_strength, int* other_strength);

#define DK_SQUAD_HOOKS(DK_HOOK) \
    DK_HOOK(0x00403420U, Squad_Check_Squad_List_Valid_Body, "squad.obj") \
    DK_HOOK(0x004034E0U, Squad_New, "squad.obj") \
    DK_HOOK(0x00403530U, Squad_Matching_Delete, "squad.obj") \
    DK_HOOK(0x00403590U, Squad_Delete, "squad.obj") \
    DK_HOOK(0x00403600U, Squad_Set_Goal, "squad.obj") \
    DK_HOOK(0x00403620U, Squad_Compute_Location, "squad.obj") \
    DK_HOOK(0x00403690U, Squad_Send_Units_To_Specified_TilePos, "squad.obj") \
    DK_HOOK(0x00403840U, Squad_Send_Units_To_Specified_Mapgrid, "squad.obj") \
    DK_HOOK(0x00403B00U, Squad_Send_Units, "squad.obj") \
    DK_HOOK(0x00403B40U, Squad_Add_Unit, "squad.obj") \
    DK_HOOK(0x00403BB0U, Squad_Remove_Unit, "squad.obj") \
    DK_HOOK(0x00403C30U, Squad_Add_Unit_With_Data, "squad.obj") \
    DK_HOOK(0x00403C6EU, Squad_Remove_Unit_With_Data, "squad.obj") \
    DK_HOOK(0x00403CC0U, Squad_Transfer_N_Strength_Points, "squad.obj") \
    DK_HOOK(0x00403DE0U, Squad_Unit_Is_Appropriate, "squad.obj") \
    DK_HOOK(0x00403F30U, Squad_Transfer_N_Appropriate_Strength_Points, "squad.obj")

} // namespace dk
