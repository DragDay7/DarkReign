#pragma once

#include "core/dk_structs.h"

namespace dk {

void Damage_Init();
int Damage_AddOffensiveClass(int category);
int Damage_AddDefensiveClass(char* name, int scale, int variation, int immunity);
int Damage_GetOffensiveClass(int category);
void Damage_AddDefenseToOffenseCat(int defense, int category, int scale, int variation, int immunity);
void Damage_AddDefenseToOffense(int defense, int category, int scale, int variation, int immunity);
void Damage_Close();
int Damage_ComputeDamage(int offense, int defense, int base, int scale, int radius, int distance, int* immune);
int Damage_StringToOffense(const char* name);
int Damage_StringToDefense(char* name);

} // namespace dk
