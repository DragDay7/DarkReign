#pragma once

#include "core/dk_structs.h"

namespace dk {

struct PHASE_EFFECT;

void PhaseEff_Init();
std::uint8_t* PhaseEff_InitLens(int large);
void PhaseEff_DrawNode(const PHASE_EFFECT* effect);
void PhaseEff_Shutdown();
void PhaseEff_Draw();
void PhaseEff_Add(const UNIT* unit);
void PhaseEff_Delete(std::uint32_t id);
void PhaseEff_LoadPcx(TILE_BITMAP* bitmap, int width, int height, const char* name);

} // namespace dk
