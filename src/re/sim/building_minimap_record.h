#pragma once

#include "sim/building_id_record.h"

namespace dk {

struct MINI_BUILDING {
    StoredData<MINI_BUILDING> previous, next;
    StoredData<MINI_BUILDING> grid_previous, grid_next;
    BUILD_ID identity;
    std::int32_t x, y, width, height;
    std::uint8_t team, fogged, remove_on_reveal, displayable;
};
DK_ASSERT_SIZE(MINI_BUILDING, 0x2C);
DK_ASSERT_OFFSET(MINI_BUILDING, previous, 0);
DK_ASSERT_OFFSET(MINI_BUILDING, next, 4);
DK_ASSERT_OFFSET(MINI_BUILDING, grid_previous, 8);
DK_ASSERT_OFFSET(MINI_BUILDING, grid_next, 0xC);
DK_ASSERT_OFFSET(MINI_BUILDING, identity, 0x10);
DK_ASSERT_OFFSET(MINI_BUILDING, x, 0x18);
DK_ASSERT_OFFSET(MINI_BUILDING, y, 0x1C);
DK_ASSERT_OFFSET(MINI_BUILDING, width, 0x20);
DK_ASSERT_OFFSET(MINI_BUILDING, height, 0x24);
DK_ASSERT_OFFSET(MINI_BUILDING, team, 0x28);
DK_ASSERT_OFFSET(MINI_BUILDING, fogged, 0x29);
DK_ASSERT_OFFSET(MINI_BUILDING, remove_on_reveal, 0x2A);
DK_ASSERT_OFFSET(MINI_BUILDING, displayable, 0x2B);

} // namespace dk
