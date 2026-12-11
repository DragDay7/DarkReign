#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct MLSTRING_KEY {
    std::uint32_t line;
    std::uint32_t crc;
    const char* text;
};

struct MLSTRING_TABLE {
    std::int32_t keep_on_close_addons;
    std::int32_t count;
    void* text_storage;
    void* keys;
    MLSTRING_TABLE* next;
};


void MLString_SetPackClass(const std::int32_t* pack_class);
void MLString_Init();
void MLString_Shutdown();
MLSTRING_TABLE* MLString_Open(const char* filename, std::int32_t packed, std::int32_t keep);
// The stack argument is present in the native ABI but is not read by the body.
std::uint32_t MLString_ReadKeys(MLSTRING_TABLE* table, char* text, std::uint32_t size);
std::int32_t MLString_CompareKeys(const void* left, const void* right);
void MLString_Close(MLSTRING_TABLE* table);
void MLString_CloseAddons();
std::int32_t MLString_KeyLookup(const char* key, char* output, std::uint32_t capacity, std::int32_t log_missing);
const char* MLString_KeyLookupPtr(const char* key, std::int32_t log_missing);
const char* MLString_KeyLookupPtrDef(const char* key, std::int32_t log_missing, const char* fallback);

} // namespace dk
