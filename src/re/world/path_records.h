#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct PathBlock {
    portmaster::LegacyRef<PathBlock> next, previous;
    std::uint8_t steps[32];
};

struct PATH {
    portmaster::LegacyRef<PathBlock> head, tail;
    std::uint32_t count;
    std::int32_t last_x, last_y;
};

DK_ASSERT_SIZE(PathBlock, 0x28);
DK_ASSERT_OFFSET(PathBlock, next, 0);
DK_ASSERT_OFFSET(PathBlock, previous, 4);
DK_ASSERT_OFFSET(PathBlock, steps, 8);
DK_ASSERT_SIZE(PATH, 0x14);
DK_ASSERT_OFFSET(PATH, tail, 4);
DK_ASSERT_OFFSET(PATH, count, 8);
DK_ASSERT_OFFSET(PATH, last_x, 0x0C);
DK_ASSERT_OFFSET(PATH, last_y, 0x10);

} // namespace dk
