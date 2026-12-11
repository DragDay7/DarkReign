#pragma once

#include "platform/dk_platform.h"
#include "save/save_walk_layout.h"

namespace dk {

struct WAYPOINT {
    std::int32_t action, x, y, delay;
    StoredData<WAYPOINT> next, previous;
};
DK_ASSERT_SIZE(WAYPOINT, save_walk_layout::waypoint_bytes);
DK_ASSERT_OFFSET(WAYPOINT, action, 0x00);
DK_ASSERT_OFFSET(WAYPOINT, x, 0x04);
DK_ASSERT_OFFSET(WAYPOINT, y, 0x08);
DK_ASSERT_OFFSET(WAYPOINT, delay, 0x0C);
DK_ASSERT_OFFSET(WAYPOINT, next, save_walk_layout::waypoint_next);
DK_ASSERT_OFFSET(WAYPOINT, previous, save_walk_layout::waypoint_previous);

struct TRAIL {
    StoredData<WAYPOINT> head, tail;
};
DK_ASSERT_SIZE(TRAIL, save_walk_layout::trail_bytes);
DK_ASSERT_OFFSET(TRAIL, head, 0);
DK_ASSERT_OFFSET(TRAIL, tail, save_walk_layout::reference_bytes);

} // namespace dk
