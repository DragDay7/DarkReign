#pragma once

#include "platform/dk_platform.h"

namespace dk {

void PalStuff_SetPackClass(const std::int32_t* class_id);
void Palstuff_SetupPhongShade();
void Palstuff_ComputeGrey();
void Palstuff_SetupRadarTbl();
int Palstuff_IsValid(const char* filename);
int Palstuff_Init(const char* filename);
void Palstuff_Save(const char* filename);

} // namespace dk
