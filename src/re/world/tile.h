#pragma once

#include "core/dk_structs.h"

namespace dk {

void Tile_SetPackClass(const std::int32_t* pack_class);
void Tile_TextureMipmap(std::uint8_t* output, const std::uint8_t* input, unsigned level);
void Tile_MaskMipmap(std::uint8_t* output, const std::uint8_t* input, unsigned level);
void Tile_SetupMipmaps();
std::int32_t Tile_Init(const char* filename);
void Tile_Done();
std::uint32_t Tile_Pixmap(TILE_BITMAP* bitmap, std::uint32_t mip, std::uint32_t id);
std::uint32_t Tile_AvgColor(std::uint32_t id);
std::int32_t Tile_AnimationDelay();
std::int32_t Tile_AnimationsOnScreen();
std::int32_t Tile_NrTiles();
std::int32_t Tile_Get(std::int32_t id);
std::int32_t Tile_Id(std::int32_t tile);
const std::uint8_t* Tile_MaskPixmap(std::int32_t level);

} // namespace dk
