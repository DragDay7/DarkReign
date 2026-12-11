#pragma once

#include "platform/dk_platform.h"

namespace dk {
#pragma pack(push, 1)
struct CURSOR {
    std::int32_t x, y, frame_count;
    StoredData<std::int32_t> frames;
};
#pragma pack(pop)
DK_ASSERT_SIZE(CURSOR, 0x10);
DK_ASSERT_OFFSET(CURSOR, x, 0x00);
DK_ASSERT_OFFSET(CURSOR, y, 0x04);
DK_ASSERT_OFFSET(CURSOR, frame_count, 0x08);
DK_ASSERT_OFFSET(CURSOR, frames, 0x0C);
} // namespace dk
