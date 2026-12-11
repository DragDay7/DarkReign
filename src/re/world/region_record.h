#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct REGION {
    std::uint32_t id, type;
    std::int32_t x, y, right_or_radius, bottom;
    std::uint8_t unknown_0x18[0x24];
};
DK_ASSERT_SIZE(REGION, 0x3C);
DK_ASSERT_OFFSET(REGION, id, 0);
DK_ASSERT_OFFSET(REGION, type, 4);
DK_ASSERT_OFFSET(REGION, x, 8);
DK_ASSERT_OFFSET(REGION, y, 0xC);
DK_ASSERT_OFFSET(REGION, right_or_radius, 0x10);
DK_ASSERT_OFFSET(REGION, bottom, 0x14);
DK_ASSERT_OFFSET(REGION, unknown_0x18, 0x18);

} // namespace dk
