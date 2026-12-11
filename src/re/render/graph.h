#pragma once

#include "core/dk_structs.h"

namespace dk {

void Graph_PaletteSet(const std::uint8_t* colors, int first, int count);
void Graph_PaletteGet(std::uint8_t* colors, int first, int count);
void Graph_PaletteFade(std::uint8_t* dest, const std::uint8_t* source, int first,
                                  int count, int red, int green, int blue);
void Graph_PageUpdate();
void Graph_BmpFill(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip,
                             GRAPH_DIRTY_GRID* dirty, int color);
void Graph_BmpFilledBox(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip,
                                  GRAPH_DIRTY_GRID* dirty, int x, int y, int width, int height, int color);
void Graph_BmpHollowBox(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip,
                                  GRAPH_DIRTY_GRID* dirty, int x, int y, int width, int height, int color);
void Graph_BmpLine_Horizontal(TILE_BITMAP* bitmap, int unused_edx, int unused_stack,
                                         int x1, int x2, int y, int color);
void Graph_BmpLine_Vertical(TILE_BITMAP* bitmap, int unused_edx, int unused_stack,
                                       int x, int y1, int y2, int color);
void Graph_BmpPoint(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip,
                              GRAPH_DIRTY_GRID* dirty, int x, int y, int color);
void Graph_PointAreaCode(int left, int top, int right, int bottom,
                                    int x, int y, int* x_code, int* y_code);
void Graph_BmpLine_ShallowX(TILE_BITMAP* bitmap, int unused_edx, int unused_stack,
                                       int x1, int y1, int x2, int y2, int color);
void Graph_BmpLine_ShallowY(TILE_BITMAP* bitmap, int unused_edx, int unused_stack,
                                       int x1, int y1, int x2, int y2, int color);
void Graph_BmpRemap(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                               int x, int y, int width, int height, const std::uint8_t* colors);
int Graph_BmpLineClip(int* x1, int* y1, int* x2, int* y2,
                                  int left, int top, int right, int bottom);
void Graph_BmpLine(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                             int x1, int y1, int x2, int y2, int color);
void Graph_BmpCopy(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                             int x, int y, const TILE_BITMAP* source, int sx, int sy, int width, int height);
void Graph_BmpCopyXlate(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                                  int x, int y, const TILE_BITMAP* source, int sx, int sy,
                                  int width, int height, const std::uint8_t* colors);
void Graph_BmpOverlay(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                                int x, int y, const TILE_BITMAP* source, int sx, int sy, int width, int height);
void Graph_BmpOverlayXlate(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                                     int x, int y, const TILE_BITMAP* source, int sx, int sy,
                                     int width, int height, const std::uint8_t* colors);
void Graph_BmpFogBuffer(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                                  int x, int y, int width, int height, const std::uint8_t* fog);
void Graph_BmpOverlayFog(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                                   int x, int y, int width, int height, const std::uint8_t* fog,
                                   int fog_pitch, const std::uint8_t* colors);
void Graph_SetupRadar(TILE_BITMAP* bitmap);
void Graph_BmpRadar(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                               int x, int y, const TILE_BITMAP* source, int width, int height, int sweep);
void Graph_BmpCircleBresenham(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip,
                                         GRAPH_DIRTY_GRID* dirty, int x, int y, int radius, int color);
void Graph_BmpCircle(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip,
                                GRAPH_DIRTY_GRID* dirty, int x, int y, int radius, int color);
void Graph_BmpCircleOld(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip,
                                   GRAPH_DIRTY_GRID* dirty, int x, int y, int radius, int color);
void Graph_BmpRemapTriangle(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip,
                                       GRAPH_DIRTY_GRID* dirty, int x, int y, int width, int height,
                                       const std::uint8_t* colors);
void Graph_BmpRemapClock(TILE_BITMAP* unused, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                                    int x, int y, int width, int height, int percent, const std::uint8_t* colors);
void FracAdd(std::uint32_t* integer, std::uint32_t* fraction,
                         std::uint32_t add_integer, std::uint32_t add_fraction);
void FracDiv(std::uint32_t* integer, std::uint32_t* fraction, int numerator, std::uint32_t denominator);
void Graph_BmpScaledCopy(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                                    int x, int y, int width, int height, const TILE_BITMAP* source,
                                    int sx, int sy, int source_width, int source_height);
void Graph_BmpRleSpriteRender(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
                                         int x, int y, const std::uint8_t* source, int width, int height,
                                         const std::uint8_t* colors, int encoding, int effect);
int Graph_BmpCreate(TILE_BITMAP* bitmap, int width, int height, std::uint8_t* pixels);
void Graph_BmpDispose(TILE_BITMAP* bitmap);
int Graph_DirtyGridCreate(GRAPH_DIRTY_GRID* grid, int width, int height, std::uint8_t* cells);
void Graph_DirtyGridDispose(GRAPH_DIRTY_GRID* grid);
bool Graph_DirtyGridResize(GRAPH_DIRTY_GRID* grid, int width, int height);
void Graph_DirtyGridFill(GRAPH_DIRTY_GRID* grid, int x, int y, int width, int height, int value);
int Graph_LoadPCXSize(const char* path, int* width, int* height);
int Graph_LoadPCXPalette(const char* path, std::uint8_t* palette);
int Graph_LoadPCXBitmap(const char* path, TILE_BITMAP* bitmap);
void* Graph_SavePCX_Header(const char* path, const TILE_BITMAP* bitmap);
int Graph_SavePCX_Bitmap(void* file, const TILE_BITMAP* bitmap);
int Graph_SavePCX_Palette(void* file, const std::uint8_t* palette);
int Graph_SavePCX(const char* path, const TILE_BITMAP* bitmap, const std::uint8_t* palette);
void Graph_ScreenClear();
int Graph_ScreenOpen();
int Graph_ScreenPCXSave(const char* filename);
void Graph_ScreenClose();

} // namespace dk
