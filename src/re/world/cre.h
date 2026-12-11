#pragma once

#include "core/dk_structs.h"

namespace dk {

CRE_MAP* CRE_Compress_Map(const std::uint16_t* const* rows, int height, int width);
std::uint16_t CRE_Get_Value_For_X_Y(const CRE_MAP* map, int x, int y);
std::uint16_t CRE_Get_Region_For_X_Y(int mobility, int x, int y);
void CRE_Generate_Effects_Connected_Regions();
int CRE_X_Y_Valid_For_Mobility(int mobility, int x, int y);
void CRE_Delete_Effects_Connected_Regions();
void CRE_Save(const char* filename);
void CRE_Init();
void CRE_Shutdown();
void CRE_Recalc();

} // namespace dk
