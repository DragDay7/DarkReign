#pragma once

namespace dk {

struct AI_TEAM;
struct UNIT;
struct UNIT_TYPE;
class SaveReader;
class SaveWriter;

struct AiMatchSaveState {
    float damage_rates[200];
    float base_strengths[200];
    float weighted_rates[9][200];
    float weighted_bases[9][200];
};

void AI_Match_Get_Weapon_Details(const UNIT_TYPE* type, int* damage, int* period);
float AI_Match_Get_Unit_Type_Per_Hitpoint_Strength(const UNIT_TYPE* type);
float AI_Match_Get_Unit_Type_Basic_Strength(const UNIT_TYPE* type);
void AI_Match_Team_Unit_Strength_Recalculate(AI_TEAM* team);
void AI_Match_Init();
void AI_Match_Close();
void AI_Match_Team_Init(AI_TEAM* team);
void AI_Match_Team_Close(AI_TEAM* team);
int AI_Match_Get_Unit_Strength(const UNIT* unit, const AI_TEAM* team);
void AI_WriteMatchState(SaveWriter& writer);
bool AI_ReadMatchState(SaveReader& reader, AiMatchSaveState& state);
void AI_ApplyMatchState(const AiMatchSaveState& state);

} // namespace dk
