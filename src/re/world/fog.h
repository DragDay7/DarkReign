#pragma once

#include "core/dk_structs.h"

#include <array>
#include <vector>

namespace dk {

class SaveWriter;
class SaveReader;
struct FogArchive {
    std::array<std::vector<std::uint16_t>, 18> grids;
};
inline constexpr int fog_archive_cell_bytes = 18 * 2;
bool Fog_WriteArchive(SaveWriter& writer);
bool Fog_ReadArchive(SaveReader& reader, FogArchive& archive);
void Fog_ApplyArchive(const FogArchive& archive);

int ALTITUDE(int x, int y);
void Fog_Display(int team);
void Fog_DisplayToBitmap(int team, TILE_BITMAP* destination);
bool Fog_OpaqueShroudCovers(int team, const GRAPH_CLIP_RECT& screen_bounds);
void Fog_BuildFogTilemap(int team);
void Fog_Init(int flags, const char* filename, int shroud, int fog);
void Fog_Done();
void Fog_DebugHide(std::uint8_t hide);
void Fog_Sweep(UNIT* unit);
void Fog_GeneralSweep(int x, int y, int radius, int altitude, SEEMAP* value, int owner);
void Fog_SweepBuilding(BUILDING* building);
void Fog_GeneralSweepBuilding(int x, int y, int radius, int altitude, SEEMAP* value, int owner,
                                        BUILDING* building);
void Fog_UnSweep(UNIT* unit);
void Fog_GeneralUnSweep(SEEMAP* value);
void Fog_UnSweepBuilding(BUILDING* building);
int Fog_Seen(int x, int y, int team);
int Fog_Visible(int x, int y, int team);
int Fog_HiVisible(int x, int y, int team);
int Fog_VisibleTileRect(int left, int top, int right, int bottom, int team);
int Fog_VisiblePixelRect(int left, int top, int right, int bottom, int team);
void Fog_DisplaySmall(TILE_BITMAP* bitmap, int shade, int team);

} // namespace dk
