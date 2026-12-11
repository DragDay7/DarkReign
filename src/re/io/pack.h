#pragma once

#include <cstdint>

#ifdef _WIN32
struct _iobuf;
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

using PackStream = ::_iobuf; // Owned by the executable's CRT, not the replacement DLL.

struct PackEntry {
    char name[0x1C];
    std::int32_t offset;
    std::uint32_t size;
};

struct PackFileMatch {
    char name[0x1C];
    PackStream* stream;
    std::int32_t offset;
    std::uint32_t size;
};

std::int32_t Pack_Init();
std::int32_t Pack_Done();
std::int32_t Pack_Open(const char* path);
void Pack_Close(std::int32_t handle);
std::int32_t Pack_Find(const char* name, PackFileMatch* result);
std::int32_t Pack_FindInPackfile(std::int32_t handle, const char* name, PackFileMatch* result);
const char* Pack_GetFileName(std::int32_t handle);
PackEntry* Pack_FindEntry(std::int32_t handle, std::int32_t offset, std::uint32_t size);

} // namespace dk
