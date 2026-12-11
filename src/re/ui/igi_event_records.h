#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct IGI_EventInfo {
    std::uint8_t mouse_changed;
    std::byte reserved[3];
    std::uint32_t words[24];
    std::int32_t local_month;
};
DK_ASSERT_SIZE(IGI_EventInfo, 0x68);
DK_ASSERT_OFFSET(IGI_EventInfo, mouse_changed, 0);
DK_ASSERT_OFFSET(IGI_EventInfo, words, 4);
DK_ASSERT_OFFSET(IGI_EventInfo, local_month, 0x64);

struct IGI_InitialZoneRect {
    std::uint16_t left, top, right, bottom;
};
DK_ASSERT_SIZE(IGI_InitialZoneRect, 8);

// Stored at IGI_ZONE + 0x24 for stock buttons.
struct IGI_InitialButtonData {
    std::int32_t pressed, style;
    char caption[30];
    std::byte reserved[2];
    std::int32_t enabled_image;
};
DK_ASSERT_SIZE(IGI_InitialButtonData, 0x2C);
DK_ASSERT_OFFSET(IGI_InitialButtonData, style, 4);
DK_ASSERT_OFFSET(IGI_InitialButtonData, caption, 8);
DK_ASSERT_OFFSET(IGI_InitialButtonData, enabled_image, 0x28);

} // namespace dk
