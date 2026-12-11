#pragma once

#include "platform/dk_platform.h"

namespace dk {
struct VECTOR2 {
    float x;
    float y;
};
DK_ASSERT_SIZE(VECTOR2, 8);
DK_ASSERT_OFFSET(VECTOR2, x, 0);
DK_ASSERT_OFFSET(VECTOR2, y, 4);
} // namespace dk
