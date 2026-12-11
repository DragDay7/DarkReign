#pragma once

#include "core/dk_structs.h"

namespace dk {

int Font_LeftLockChar(std::uint8_t lead, std::uint8_t trail);
int Font_RightLockChar(const std::uint8_t* string);
void Font_LoadDigi(const char* path);
void Font_FreeDigi();
void Font_PrintDigi(int x, int y, const char* string);
std::uint16_t Font_MakeShiftJIS_Double(std::uint8_t lead, std::uint8_t trail);
std::uint16_t Font_MakeShiftJIS_Single(std::uint8_t byte);
std::uint16_t Font_GetShiftJIS(const std::uint8_t** string);
void Font_MakeRowWidth(int unused, const std::uint8_t** source, std::uint8_t* row,
                                  int capacity, int maximum_width, int* width);
void Font_SpaceFNJ(JAPANESE_FONT* font, std::uint16_t glyph);
int Font_LoadFNJ(JAPANESE_FONT* font, const char* path);
int Font_OpenJ(const char* path);
int Font_WidthChar(int unused, std::uint8_t lead, std::uint8_t trail);
int Font_JWidthN(const char* string, int index, int count);
int Font_JWidth(const char* string, int index);
void _Cgraph_bmptranslatebits(std::uint8_t* dest, std::uint32_t dest_pitch,
                                        const std::uint8_t* source, std::uint32_t source_pitch,
                                        std::uint32_t height, std::uint32_t left,
                                        std::uint32_t width, std::uint8_t color);
void Font_JXPrint(int x, int y, const char* string, int width_limit, int index,
                             const std::uint8_t* colors, const GRAPH_CLIP_RECT* clip, TILE_BITMAP* dest);
void Font_LockCharacterInit(int index, const char* key);
void Font_SetColour(int index, std::uint8_t color);
int Font_JInit();
void Font_ModuleInit();
void Font_ModuleShutdown();
void Font_DisableJapaneseFontPalette();
int Font_Init(std::uint32_t bytes);
void Font_Shutdown();
int Font_Open(const char* path, int index);
void Font_Close(int index);
int Font_Width(const char* string, int index);
int Font_WidthN(const char* string, int index, int count);
void Font_XPrint(int x, int y, const char* string, int width_limit, int index,
                            const std::uint8_t* colors, const GRAPH_CLIP_RECT* clip, TILE_BITMAP* dest);
int Font_Height(int index);
int Font_SetClip(int x, int y, int width, int height);

} // namespace dk
