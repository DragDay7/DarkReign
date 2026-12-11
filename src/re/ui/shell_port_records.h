#pragma once

#include "platform/dk_platform.h"

namespace dk {

// The stock shell copies these debrief records to/from its startup image.
struct SHELL_TEAM_STATS {
    std::uint32_t flag;
    std::int32_t scores[9];
    char team_name[64];
};
DK_ASSERT_SIZE(SHELL_TEAM_STATS, 0x68);
DK_ASSERT_OFFSET(SHELL_TEAM_STATS, scores, 0x04);
DK_ASSERT_OFFSET(SHELL_TEAM_STATS, team_name, 0x28);

} // namespace dk
