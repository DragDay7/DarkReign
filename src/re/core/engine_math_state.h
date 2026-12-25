#pragma once

#include "platform/dk_platform.h"


namespace dk {
DK_GLOBAL(std::int32_t, next_id, 0x006441A8U)
DK_GLOBAL(std::uint32_t, random_non_sync_seed, 0x0070CB90U)
DK_GLOBAL(std::uint32_t, random_sync_seed, 0x0070CB94U)
DK_GLOBAL(volatile std::uint32_t, timer_cycles, 0x007275BCU)
DK_GLOBAL_ARRAY(float, geom_cosines, 1024, 0x005DA270U)
} // namespace dk
