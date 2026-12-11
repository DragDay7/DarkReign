#pragma once

#include "core/dk_structs.h"

namespace dk {

using GLL_DestroyCallback = void (*)(void* data);
using GLL_CompareCallback = std::int32_t (*)(const void* left, const void* right);
using GLL_VisitCallback = std::int32_t (*)(void* data, std::int32_t position);

GLL* GLL_Create();
// nullptr leaves payloads alone; the native -1 callback sentinel frees them.
void GLL_Destroy(GLL* gll, GLL_DestroyCallback destroy);
std::int32_t GLL_Insert(GLL* gll, void* data);
std::int32_t GLL_Add(GLL* gll, void* data);
std::int32_t GLL_OrderedInsert(GLL* gll, void* data, GLL_CompareCallback compare);
void* GLL_Remove(GLL* gll);
void* GLL_CircRemove(GLL* gll);
void* GLL_Replace(GLL* gll, void* data);
void* GLL_Get(GLL* gll);
void GLL_First(GLL* gll);
void GLL_Last(GLL* gll);
void GLL_Next(GLL* gll);
void GLL_Prev(GLL* gll);
void GLL_Goto(GLL* gll, std::int32_t position);
std::int32_t GLL_Traverse(GLL* gll, GLL_VisitCallback visit);
std::int32_t GLL_Find(GLL* gll, GLL_CompareCallback compare, void* key);

} // namespace dk
