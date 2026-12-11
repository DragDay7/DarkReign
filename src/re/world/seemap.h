#pragma once

#include "core/dk_structs.h"
#include <memory>

namespace dk {

class SaveWriter;
class SaveReader;
struct BytemapListDeleter {
    void operator()(BYTEMAP* head) const noexcept;
};
struct BytemapSaveState {
    std::unique_ptr<BYTEMAP, BytemapListDeleter> head;
    std::uint32_t count{}, next_id{};
};
bool Seemap_WriteArchive(SaveWriter& writer);
bool Seemap_ReadArchive(SaveReader& reader, BytemapSaveState& state);
void Seemap_SwapArchive(BytemapSaveState& state);

void Seemap_Init();
SEEMAP* Seemap_Get(SEEMAP* result);
void Seemap_Unget(SEEMAP* map);
std::uint8_t* Seemap_Bytemap(BYTEMAP* map);
void Save_GetBytemaps();

} // namespace dk
