#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_layers.h"

namespace dk::me_font {

void InitColour(mm_instant::InterfaceFont*, void*, int index, std::uint8_t color);
void InitFile(mm_instant::InterfaceFont*, void*, int index, const char* name);
void Print(mm_instant::InterfaceFont*, void*, int x, int y,
                      const mm_instant::NativeRect*, const char* text);
void PrintRemap(mm_instant::InterfaceFont*, void*, int x, int y,
                           const TI_REMAP*, const mm_instant::NativeRect*, const char* text);
void PrintFormat(mm_instant::InterfaceFont*, int x, int y,
                         const mm_instant::NativeRect*, const char* format, ...);
void PrintFormatUnclipped(mm_instant::InterfaceFont*, int x, int y, const char* format, ...);
void PrintRemapFormat(mm_instant::InterfaceFont*, int x, int y, const TI_REMAP*,
                              const mm_instant::NativeRect*, const char* format, ...);
void PrintRemapFormatUnclipped(mm_instant::InterfaceFont*, int x, int y,
                                       const TI_REMAP*, const char* format, ...);
mm_instant::String* Wrap(mm_instant::InterfaceFont*, void*, mm_instant::String* result,
                                     mm_instant::String* line, int limit, const mm_instant::String* delimiters);

} // namespace dk::me_font
