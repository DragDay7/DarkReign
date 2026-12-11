#pragma once

#include "core/dk_structs.h"

namespace dk {

void count_owned_unit(int team);
void count_completed_building(int team);
void count_resource_visibility(int team, int other);

int Team_GetLowestCommonRelation(int first, int second);
int Team_GetRelation(int first, int second);
bool Team_AgreedRelation(int first, int second, int relation);
void Team_ForceRelation(int first, int second, int relation);
void Team_SetRelation(int first, int second, int relation);
void Team_SetCredits(int team, int credits);
void Team_ChangeCredits(int team, int delta);
void Team_Stats_BuildingKill(int killer, int victim);
void Team_Stats_UnitKill(int killer, int victim, int x, int y);
void Team_DecSeeResource(int team, int resource);
void Team_SetTacticalAiDefaults(int team, int tenacity, int self_preservation, int autonomy);
void Team_SetDefaultTenacity(int team, int value);
void Team_SetDefaultSelfPres(int team, int value);
void Team_SetDefaultAutonomy(int team, int value);
void Team_SetSide(int team, int side);
void Team_SetColour(int team, int colour);
void Team_SetDefaults();
void Team_InitTeamData();
void Team_SetGroup(int team, int group);
const char* Team_GetPlayerNameString(int team);

} // namespace dk
