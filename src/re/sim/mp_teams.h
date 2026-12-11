#pragma once

#include "core/dk_structs.h"

namespace dk {

struct UNIT_TYPE;
struct BUILDING_TYPE;

void MP_Teams_Init();
void MP_Teams_Add_Starting_Unit_Type(int side, UNIT_TYPE* type, int count);
void MP_Teams_Place_Unit(int team, UNIT_TYPE* type);
int MP_Teams_Place_Starting_Units(int team);
void MP_Teams_Place_All_Teams_Default_Starting_Units();
void MP_Teams_Add_Equivalent_Units(const UNIT_TYPE* type, const char (*names)[64], int count);
void MP_Teams_Remove_Equivalent_Units(const UNIT_TYPE* type);
void MP_Teams_Convert_Equivalents_To_Unittypeptrs();
UNIT_TYPE* MP_Teams_Get_Equivalent_Unit_Type(const UNIT_TYPE* type, int side);
void MP_Teams_Add_Equivalent_Buildings(const BUILDING_TYPE* type, const char (*names)[64], int count);
void MP_Teams_Convert_Equivalents_To_Buildingtypeptrs();
int MP_Teams_Get_Equivalent_Building_Type(int type_index, int side);
void MP_Teams_Delete();

} // namespace dk
