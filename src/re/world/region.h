#pragma once

#include "core/dk_structs.h"
#include <memory>

namespace dk {

class SaveWriter;
class SaveReader;
struct RegionListDeleter {
    void operator()(GLL* list) const noexcept;
};
using RegionList = std::unique_ptr<GLL, RegionListDeleter>;

bool Region_WriteArchive(SaveWriter& writer, const GLL& list);
RegionList Region_ReadArchive(SaveReader& reader);

using RegionVisit = int (*)(REGION*, void*);

void Region_Init();
REGION* Region_Add(const REGION* source);
void Region_Free();
void Region_Shutdown();
int Region_ApplyToAll(RegionVisit visit, void* context);
REGION* Region_FindRegionAt(int x, int y);
int Region_IsTileXYInRegion(const REGION* region, int x, int y);
REGION* Region_FindRegionID(std::uint32_t id);
void Region_Delete(REGION* region);
REGION* Region_Iterate(int first);

} // namespace dk
