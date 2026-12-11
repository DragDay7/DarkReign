#pragma once

#include "core/dk_structs.h"
#include <vector>

namespace dk {

struct SHOCK_WAVE;
class SaveWriter;
class SaveReader;

struct SHOCK_WAVE_NODE {
    std::uint32_t x, y;
    std::uint16_t frame;
    std::int16_t lane;
};

struct ShockWaveSaveState {
    struct Wave {
        std::int32_t projectile_id;
        double angle;
        std::uint32_t speed, x, y;
        std::int32_t remaining;
        std::uint32_t dx, dy;
        std::int16_t spacing;
        std::uint8_t active_nodes;
        std::vector<SHOCK_WAVE_NODE> nodes;
    };
    std::vector<Wave> waves;
};

bool Swaves_WriteArchive(SaveWriter& writer);
bool Swaves_ReadArchive(SaveReader& reader, ShockWaveSaveState& state);
bool Swaves_ApplyArchive(const ShockWaveSaveState& state);
void Swaves_ClearArchiveState();

void Swave_LoadPcx(TILE_BITMAP* bitmap, int width, int height, const char* name);
void Swave_Construct(PROJECTILE* projectile);
void Swaves_Init();
void Swaves_Shutdown();
void Swaves_Update();
int swavenode_isactive(SHOCK_WAVE* wave, const SHOCK_WAVE_NODE* node, int check_fog);
void Swaves_DrawMini(TILE_BITMAP* bitmap);
void Swaves_Draw();

} // namespace dk
