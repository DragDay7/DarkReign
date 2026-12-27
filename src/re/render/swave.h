#pragma once

#include "core/dk_structs.h"
#include <array>
#include <cstddef>
#include <cstdint>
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

struct ShockWaveVisual {
    static constexpr std::size_t node_capacity = 32;
    struct Node {
        float x, y;
        std::uint8_t index; // Native node slot, stable even when other nodes leave land.
        std::int16_t lane; // Signed position across the expanding front.
    };
    std::int32_t id{}, remaining{};
    float center_x{}, center_y{};
    float direction_x{1.f}, direction_y{};
    std::array<Node, node_capacity> nodes{};
    std::size_t node_count{};
};

std::size_t Swaves_CollectVisuals(ShockWaveVisual* output, std::size_t capacity);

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
