#pragma once

#include "core/dk_structs.h"
#include <span>
#include <vector>

namespace dk {

struct VORTEX_EFFECT;
class SaveWriter;
class SaveReader;

struct VortexSaveState {
    struct Entry {
        std::int32_t projectile_id, x, y, remaining;
        float rotation, maximum_scale, angle, scale;
    };
    std::int32_t position{};
    std::vector<Entry> entries;
};

bool VORTEX_WriteArchive(SaveWriter& writer);
bool VORTEX_ReadArchive(SaveReader& reader, VortexSaveState& state);
bool VORTEX_ApplyArchive(const VortexSaveState& state);
void VORTEX_ClearArchiveState();

void VORTEX_Init();
void VORTEX_Done();
void VORTEX_free(void* allocation);
int VORTEX_Create(PROJECTILE* projectile);
void VORTEX_UpdateDisplay();
struct VortexVisual {
    float x, y, scale, angle;
    int remaining, projectile_id;
};
std::size_t VORTEX_CollectVisuals(std::span<VortexVisual> output);
void VORTEX_UpdateDamage();
void VORTEX_UpdateMinimap(TILE_BITMAP* bitmap);
void VORTEX_damage(VORTEX_EFFECT* vortex);
void VORTEX_apply_effect(VORTEX_EFFECT* vortex, float rotation);

} // namespace dk

// The similarly named cdecl pixel mapper is owned by _vortex.obj.
