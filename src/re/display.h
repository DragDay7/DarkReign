#pragma once

namespace dk {

void Display_InitGraphics();
void Display_ShutdownGraphics();
void Display_InitTerrainBuffer();
void Display_ResizeTerrainBuffer(int pixel_width, int pixel_height);
void Display_ShutdownTerrainBuffer();
void Display_GameMessage(const char* format, ...);
void Display_AddMessage(const char* format, ...);
void Display_UseTilePalette();
void Display_InitPaletteCycling();
void Display_UpdatePaletteCycling();
void Display_SetupRemapColours();

} // namespace dk
