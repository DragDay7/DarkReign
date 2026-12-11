#include "editor/me_font.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>

#include "render/backbuf.h"
#include "render/font.h"
#include "core/utils.h"

#include <cstdarg>
#include <cstring>
#include <string>

namespace dk::me_font {
namespace {


void print(const mm_instant::InterfaceFont& font, const TI_REMAP& remap, int x, int y,
           const mm_instant::NativeRect* bounds, const char* text) {
    GRAPH_CLIP_RECT clip{};
    if (bounds) {
        const auto& rect = bounds->coordinates;
        clip = {rect.x, rect.y, rect.width, rect.height};
    }
    const auto* colors = reinterpret_cast<const std::uint8_t*>(
        reinterpret_cast<std::uintptr_t>(remap.base) + remap.offset);
    Font_XPrint(x, y, text, 0, font.index, colors, bounds ? &clip : nullptr, Backbuf_GetBackbuffer());
}

const char* format_text(const char* format, std::va_list arguments) {
    static char text[256]{};
    (std::vsprintf)(text, format, arguments);
    return text;
}

} // namespace

void InitColour(mm_instant::InterfaceFont* font, void*, int index, std::uint8_t color) {
    font->index = index;
    Font_SetColour(index, color);
}

void InitFile(mm_instant::InterfaceFont* font, void*, int index, const char* name) {
    font->index = index;
    const auto* directory = ::dk::desktop_assets;
    char path[0x104];
    Utils_MakeFN(path, ::dk::tactics_save_state.interface_directory, directory, name,
                 original_data::str_00612BC0, original_data::str_00612BBC);
    Font_Open(path, font->index);
}

void Print(mm_instant::InterfaceFont* font, void*, int x, int y,
                      const mm_instant::NativeRect* bounds, const char* text) {
    print(*font, {font->remap, font->remap_offset}, x, y, bounds, text);
}

void PrintRemap(mm_instant::InterfaceFont* font, void*, int x, int y,
                           const TI_REMAP* remap, const mm_instant::NativeRect* bounds,
                           const char* text) {
    print(*font, *remap, x, y, bounds, text);
}

void PrintFormat(mm_instant::InterfaceFont* font, int x, int y,
                         const mm_instant::NativeRect* bounds, const char* format, ...) {
    std::va_list arguments;
    va_start(arguments, format);
    const auto* text = format_text(format, arguments);
    va_end(arguments);
    Print(font, nullptr, x, y, bounds, text);
}

void PrintFormatUnclipped(mm_instant::InterfaceFont* font, int x, int y, const char* format, ...) {
    std::va_list arguments;
    va_start(arguments, format);
    const auto* text = format_text(format, arguments);
    va_end(arguments);
    Print(font, nullptr, x, y, nullptr, text);
}

void PrintRemapFormat(mm_instant::InterfaceFont* font, int x, int y, const TI_REMAP* remap,
                              const mm_instant::NativeRect* bounds, const char* format, ...) {
    std::va_list arguments;
    va_start(arguments, format);
    const auto* text = format_text(format, arguments);
    va_end(arguments);
    PrintRemap(font, nullptr, x, y, remap, bounds, text);
}

void PrintRemapFormatUnclipped(mm_instant::InterfaceFont* font, int x, int y,
                                       const TI_REMAP* remap, const char* format, ...) {
    std::va_list arguments;
    va_start(arguments, format);
    const auto* text = format_text(format, arguments);
    va_end(arguments);
    PrintRemap(font, nullptr, x, y, remap, nullptr, text);
}

mm_instant::String* Wrap(mm_instant::InterfaceFont* font, void*, mm_instant::String* result,
                                     mm_instant::String* line, int limit, const mm_instant::String* delimiters) {
    using namespace mm_instant;
    String source{}, assigned{};
    AssignStringObject(&source, nullptr, &assigned, line);
    DestroyString(&assigned);

    // Keep the original byte-width lookup, including its signed Japanese index.
    const auto character_width = [font](char character) {
        const bool latin = ::dk::g_latin_fonts != 0;
        const int index = latin ? static_cast<unsigned char>(character) : static_cast<signed char>(character);
        if (latin) return ::dk::font_width_bytes(font->index)[index];
        if (index >= 0) return ::dk::japanese_font_state.widths[index];
        return ::dk::japanese_font_state.left[std::size(::dk::japanese_font_state.left) + index];
    };
    const auto* end = source.data;
    const char* separator = nullptr;
    int pixels = 0;
    while (*end && pixels + character_width(*end) <= limit) {
        if (std::strchr(delimiters->data, static_cast<signed char>(*end))) separator = end;
        pixels += character_width(*end++);
    }
    const char* remainder = end;
    if (separator && pixels + character_width(*end) > limit) {
        end = separator;
        remainder = separator + 1;
    }

    const std::string prefix(source.data, static_cast<std::size_t>(end - source.data));
    AssignString(line, nullptr, &assigned, prefix.c_str());
    DestroyString(&assigned);
    ConstructString(result, nullptr, remainder);
    DestroyString(&source);
    return result;
}

} // namespace dk::me_font
