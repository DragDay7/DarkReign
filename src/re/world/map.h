#pragma once

#include "platform/dk_platform.h"

namespace dk {

void Map_SetEffects(std::int32_t x, std::int32_t y, std::uint32_t effects);
void Map_SetTileTexture(std::int32_t x, std::int32_t y, std::uint32_t texture);
void Map_RecomputeEffBitsRuns(std::int32_t x, std::int32_t y, std::uint32_t effects);
std::uint32_t Map_TileId(std::int32_t x, std::int32_t y);
std::uint32_t Map_SeenTileId(std::int32_t x, std::int32_t y);
void Map_TurnAnimationsOff();
void Map_TurnAnimationsOn();
void Map_SetTileMaskVariation(std::int32_t x, std::int32_t y, std::uint32_t variation);
void Map_SetTileTextureVariation(std::int32_t x, std::int32_t y, std::uint32_t variation);
void Map_SetTileId(std::int32_t x, std::int32_t y, std::uint32_t tile);
std::int32_t Map_ViewTileXSize();
std::int32_t Map_ViewTileYSize();
void Map_SetViewportSize(int view_w, int view_h);
int Map_ViewPixelXSize() noexcept;
int Map_ViewPixelYSize() noexcept;
std::int32_t Map_OnScreen(std::int32_t x, std::int32_t y);
void Map_ForceRedrawNextDisplay();
std::int32_t Map_GetMap(const char* filename);
std::int32_t Map_SaveMap(const char* filename);
void Map_ScrollTo(std::int32_t x, std::int32_t y);
void Map_ScrollToZoom(std::int32_t x, std::int32_t y, std::int32_t zoom);
void Map_ScrollBy(std::int32_t x, std::int32_t y);
void Map_JumpScroll(std::int32_t x, std::int32_t y);
std::int32_t Map_ReadyToDraw();
void Map_DisplayMapView();
void Map_MouseViewConvert(std::int32_t x, std::int32_t y, std::int32_t* tile_x,
                                    std::int32_t* tile_y, std::int32_t width, std::int32_t height,
                                    std::int32_t scale);
std::int32_t Map_ValidLocation(std::int32_t x, std::int32_t y);
void Map_DoneAnim(std::int32_t index);
std::uint32_t Map_DrawTile(std::int32_t x, std::int32_t y, std::int32_t column,
                                     std::int32_t row, std::uint32_t mip);
void Map_MakeMapView(int x, int y, std::uint32_t mip);
void Map_DirtyArea(std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom);
std::int32_t Map_FindBlock(void* stream, std::uint32_t tag, std::uint32_t version);
void Mapsetup_Init();
void Mapsetup_Create(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d);

} // namespace dk
