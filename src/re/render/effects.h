#pragma once

#include "core/dk_structs.h"

namespace dk {

void Effects_InitInvRelSpeedTable();
void Effects_Init();
EFFECT_TYPE* Effects_Create(const char* name, std::uint8_t passable, std::uint8_t speed);
void Effects_Set(EFFECT_TYPE* effect, int terrain, int variant, std::uint8_t passable, std::uint8_t speed);
EFFECT_TYPE* Effects_FindSymbol(const char* name);
void Effects_Shutdown();
void Effects_Free();
void Effects_FreeOvlEffects();
OVERLAY_EFFECT* Effects_AddOvlEffect(const char* name, std::int16_t width, std::int16_t height, void* cells);
OVERLAY_EFFECT* Effects_FindOvlEffect(const char* name);
void Effects_SetTerrainOffense(int terrain, int variant, std::int16_t effect, std::uint16_t strength);
int Effects_GetTerrainOffense(int terrain, int variant, unsigned* strength);
int Effects_GetEffectOffense(int effect, unsigned* strength);
void Save_GetEffecttypes();
void Effects_FreeBuildEffects();
BUILD_EFFECT* Effects_AddBuildEffects(const OVERLAY_EFFECT* source);

} // namespace dk
