#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct BYTEMAP {
    StoredData<BYTEMAP> next, previous;
    std::uint32_t id, used;
    std::uint8_t cells[39 * 39];
    std::uint8_t padding[3];
};
DK_ASSERT_SIZE(BYTEMAP, 0x604);
DK_ASSERT_OFFSET(BYTEMAP, next, 0);
DK_ASSERT_OFFSET(BYTEMAP, previous, 4);
DK_ASSERT_OFFSET(BYTEMAP, id, 8);
DK_ASSERT_OFFSET(BYTEMAP, used, 0xC);
DK_ASSERT_OFFSET(BYTEMAP, cells, 0x10);

struct SEEMAP_SLOT {
    StoredData<BYTEMAP> map;
    std::uint8_t mask;
    std::uint8_t padding[3];
};
DK_ASSERT_SIZE(SEEMAP_SLOT, 8);
DK_ASSERT_OFFSET(SEEMAP_SLOT, map, 0);
DK_ASSERT_OFFSET(SEEMAP_SLOT, mask, 4);

struct SEEMAP {
    SEEMAP_SLOT slots[2];
    std::int32_t teams, x, y, radius;
};
DK_ASSERT_SIZE(SEEMAP, 0x20);
DK_ASSERT_OFFSET(SEEMAP, slots, 0);
DK_ASSERT_OFFSET(SEEMAP, teams, 0x10);
DK_ASSERT_OFFSET(SEEMAP, x, 0x14);
DK_ASSERT_OFFSET(SEEMAP, y, 0x18);
DK_ASSERT_OFFSET(SEEMAP, radius, 0x1C);

} // namespace dk
