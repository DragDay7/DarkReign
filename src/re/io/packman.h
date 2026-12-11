#pragma once

#include "io/pack.h"

namespace dk {

struct PackManFile;

struct PackManFastFile {
    std::int32_t handle;
    PackStream* stream;
    std::int32_t offset;
    std::uint32_t size;
};

std::int32_t PackMan_Init();
std::int32_t PackMan_Done();
std::int32_t PackMan_RegisterClass(const char* name, std::int32_t* class_id);
std::int32_t PackMan_AddConfig(const char* root, const char* config);
std::int32_t PackMan_AddPackFile(const char* root, const char* name, const std::int32_t* class_id);
std::int32_t PackMan_ClearClassPacks(const std::int32_t* class_id);
std::int32_t PackMan_ParseSetupSection(const char* root, const char* config);
char* PackMan_MakeFullPath(const char* root, const char* name, char* output, std::uint32_t capacity);
std::int32_t PackMan_AddPackFileByClassname(const char* root, const char* name, const char* class_name);
PackManFile* PackMan_OpenFile(const char* path, const std::int32_t* class_id);
void PackMan_CloseFile(PackManFile* file);
std::uint32_t PackMan_ReadFile(void* dest, std::uint32_t count, PackManFile* file);
std::uint32_t PackMan_FileLen(const PackManFile* file);
const char* PackMan_GetPackFileName(const PackManFile* file);
std::int32_t PackMan_FastFindInClass(const char* path, const std::int32_t* class_id, PackManFastFile* result);
std::int32_t PackMan_FastRead(void* dest, const PackManFastFile* file);
const char* PackMan_FastGetFileName(const PackManFastFile* file);
std::int32_t PackMan_GetTerrainDir(const char* root, const char* config, const char* terrain,
                                              char* output, std::uint32_t capacity);
std::uint32_t PackMan_CRC_Class(const std::int32_t* class_id);
std::int32_t PackMan_AddPrivatePack(const char* path, std::int32_t* handle);
std::int32_t PackMan_ClosePrivatePack(std::int32_t handle);
std::uint32_t PackMan_ReadPrivateData(void* dest, std::uint32_t count, const char* name, std::int32_t handle);
PackStream* pak_open(const char* path, const char* mode);
std::int32_t pak_close(PackStream* stream);

} // namespace dk
