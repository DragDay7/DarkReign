#pragma once

#include "core/dk_structs.h"

namespace dk {

struct PathBlock {
    PathBlock* next; // Also the free-list link when the block is pooled.
    PathBlock* previous;
    std::uint8_t steps[32];
};


void Path_CleanUp();
void Path_Init();
void Path_Shutdown();
std::uint32_t Path_New(PATH* path);
void Path_Clear(PATH* path);
std::int32_t Path_Push(PATH* path, std::int32_t x, std::int32_t y);
std::int32_t Path_PushOptimal(PATH* path, std::int32_t x, std::int32_t y);
std::int32_t Path_Pop(PATH* path, std::int32_t* x, std::int32_t* y);
std::int32_t Path_Peek(const PATH* path, std::int32_t* x, std::int32_t* y, std::uint32_t depth);
// The original at 00405EE0 is a four-byte leaf.
inline std::uint32_t Path_Count(const PATH* path) { return path->count; }
struct PathPoolSaveState {
    std::uint32_t allocated, high_water;
};
PathPoolSaveState Path_GetPoolSaveState();
void Path_ApplyPoolSaveState(PathPoolSaveState state);

} // namespace dk
