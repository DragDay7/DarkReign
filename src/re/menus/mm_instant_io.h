#pragma once

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#ifdef _WIN32
#include <io.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk::mm_instant {

std::FILE* OpenDesktopConfig(const char* path, const char* mode);
void CloseDesktopConfig(std::FILE* file);
char* ReadDesktopConfigLine(char* line, int count, std::FILE* file);
int FormatDesktopText(char* output, const char* format, std::va_list arguments);
std::intptr_t FindMapDirectory(const char* pattern, _finddata_t* entry);
int NextMapDirectory(std::intptr_t search, _finddata_t* entry);
void CloseMapDirectory(std::intptr_t search);
void LowercaseMapDirectory(char* name);
void CopyScenarioName(char* output, const char* name, std::size_t count);
std::uint32_t ChatMediaTicks();

} // namespace dk::mm_instant
