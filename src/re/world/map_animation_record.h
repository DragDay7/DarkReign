#pragma once

#include "platform/dk_platform.h"

namespace dk {
struct MAP_ANIMATION {
    std::int32_t tile;
    std::uint8_t frame;
    std::uint8_t countdown;
    std::uint8_t pad_0x06[2];
};

DK_ASSERT_SIZE(MAP_ANIMATION, 8);
DK_ASSERT_OFFSET(MAP_ANIMATION, tile, 0);
DK_ASSERT_OFFSET(MAP_ANIMATION, frame, 4);
DK_ASSERT_OFFSET(MAP_ANIMATION, countdown, 5);
} // namespace dk
