#pragma once

#include "sim/building_id_record.h"
#include "core/gll_records.h"

namespace dk {

inline constexpr int ap_unit_capacity = 200;

struct AP_MakerSlot {
    BUILD_ID primary;
    StoredData<GLL> makers;
    int priority, general_paused, primary_paused;
    StoredData<GLL> paused;
};
DK_ASSERT_SIZE(AP_MakerSlot, 0x1C);
DK_ASSERT_OFFSET(AP_MakerSlot, primary, 0);
DK_ASSERT_OFFSET(AP_MakerSlot, makers, 8);
DK_ASSERT_OFFSET(AP_MakerSlot, priority, 0xC);
DK_ASSERT_OFFSET(AP_MakerSlot, general_paused, 0x10);
DK_ASSERT_OFFSET(AP_MakerSlot, primary_paused, 0x14);
DK_ASSERT_OFFSET(AP_MakerSlot, paused, 0x18);

// The AP tail occupies the last 16 opaque actor bytes before unit_queue.
struct AP_BuildingState {
    StoredData<GLL> assistants;
    int efficiency, constructing, priority;
};
DK_ASSERT_SIZE(AP_BuildingState, 0x10);
DK_ASSERT_OFFSET(AP_BuildingState, assistants, 0);
DK_ASSERT_OFFSET(AP_BuildingState, efficiency, 4);
DK_ASSERT_OFFSET(AP_BuildingState, constructing, 8);
DK_ASSERT_OFFSET(AP_BuildingState, priority, 0xC);

} // namespace dk
