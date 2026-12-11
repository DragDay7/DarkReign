#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct IGI_BitmapDefinition {
    StoredData<const char> name;
    std::uint16_t width, height;
    std::int32_t other;
};
DK_ASSERT_SIZE(IGI_BitmapDefinition, 0xC);
DK_ASSERT_OFFSET(IGI_BitmapDefinition, name, 0);
DK_ASSERT_OFFSET(IGI_BitmapDefinition, width, 4);
DK_ASSERT_OFFSET(IGI_BitmapDefinition, height, 6);
DK_ASSERT_OFFSET(IGI_BitmapDefinition, other, 8);

} // namespace dk
