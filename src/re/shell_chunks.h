#pragma once

#include <cstdint>

namespace dk {

struct SHELL_CHUNK_FILE;
struct SHELL_CHUNK_INDEX;
using ShellDirectoryCallback = void (*)(const char* name, void* context, int directory, std::uintptr_t argument);

void chunkFileClose(SHELL_CHUNK_FILE* file);
int chunkFileOpen(SHELL_CHUNK_FILE* file, const char* filename);
void chunkStartup(const char* filename);
void chunkShutdown();
// Interior pin 0x0058C0DE; full body starts at 0x0058C0D0.
const SHELL_CHUNK_INDEX* chunkFindIndex(const char* name, std::uint32_t type);
int chunkLziiiDecompress(const std::uint8_t* source, std::uint32_t length, std::uint8_t* destination);
void* chunkLoad(const char* name, std::uint32_t type, void* destination);
const void* chunkFind(const void* container, std::uint32_t type);
void chunkEnumDirectory(ShellDirectoryCallback callback, const char* pattern, void* context, std::uintptr_t argument);

} // namespace dk
