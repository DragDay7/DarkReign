#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct IGI_CommsRow {
    std::int32_t active, team, checked;
};
DK_ASSERT_SIZE(IGI_CommsRow, 0xC);
DK_ASSERT_OFFSET(IGI_CommsRow, active, 0);
DK_ASSERT_OFFSET(IGI_CommsRow, team, 4);
DK_ASSERT_OFFSET(IGI_CommsRow, checked, 8);

} // namespace dk
