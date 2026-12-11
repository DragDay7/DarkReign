#include "render/display.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>
#include "core/error.h"
#include "ui/igidisp.h"
#include "platform/dk_platform.h"
#include "core/dk_structs.h"
#include "render/graph.h"

#include <algorithm>
#include <cstdarg>
#include <cstring>

namespace dk {
namespace {

TILE_BITMAP& terrain_buffer() noexcept { return map_terrain_buffer; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


void error(const char* file, int line, const char* message) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(4, message);
}

void format_message(char* output, const char* format, std::va_list args) {
    (std::vsprintf)(output, format, args);
}

void add_message(const char* message) {
    ::dk::IGI_AddMessage(message);
}

} // namespace

void Display_InitGraphics() {
    if (!::dk::Graph_ScreenOpen()) error(original_data::str_005C3000, 0x22, original_data::str_005C3024);
}

void Display_ShutdownGraphics() {
    Graph_ScreenClose();
}

void Display_InitTerrainBuffer() {
    Display_ResizeTerrainBuffer(480, 480);
}

void Display_ResizeTerrainBuffer(int pixel_width, int pixel_height) {
    pixel_width = std::max(480, pixel_width);
    pixel_height = std::max(480, pixel_height);
    auto& buffer = terrain_buffer();
    if (buffer.pixels && buffer.width == pixel_width && buffer.height == pixel_height) {
        return;
    }
    if (buffer.pixels) {
        Graph_BmpDispose(&buffer);
    }
    if (!Graph_BmpCreate(&buffer, pixel_width, pixel_height, nullptr)) {
        error(original_data::str_005C3044, 0x33, original_data::str_005C3068);
    }
}

void Display_ShutdownTerrainBuffer() {
    ::dk::Graph_BmpDispose(&terrain_buffer());
}

void Display_GameMessage(const char* format, ...) {
    char message[200];
    std::memcpy(message, original_data::str_005C3088, 3);
    std::va_list args;
    va_start(args, format);
    format_message(message + 2, format, args);
    va_end(args);
    std::memcpy(message + std::strlen(message), original_data::str_005C308C, 3);
    add_message(message);
}

void Display_AddMessage(const char* format, ...) {
    char message[200];
    std::va_list args;
    va_start(args, format);
    format_message(message, format, args);
    va_end(args);
    add_message(message);
}

void Display_InitPaletteCycling() {}

void Display_UpdatePaletteCycling() {}

void Display_UseTilePalette() {
    std::uint8_t palette[256][3];
    const auto* red = palette_components.red;
    const auto* green = palette_components.green;
    const auto* blue = palette_components.blue;
    for (int i = 0; i < 256; ++i) {
        palette[i][0] = red[i];
        palette[i][1] = green[i];
        palette[i][2] = blue[i];
    }
    ::dk::Graph_PaletteSet(reinterpret_cast<const uint8_t*>(palette), 0, 256);
}

void Display_SetupRemapColours() {
    for (int group = 0; group < 9; ++group) {
        const auto offset = static_cast<unsigned>(original_data::team_palette_rows[group]) * 8U;
        for (unsigned color = 0; color < 256; ++color) {
            palette_remaps[group * 256 + color] = static_cast<std::uint8_t>(color +
                (color >= 32 && color <= 41 ? offset : 0));
        }
    }
}

} // namespace dk
