#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct BUILDING;

// The stock actor layout is pinned, but no native actor type is defined here.
inline constexpr std::size_t building_actor_size = 0x290;
inline constexpr std::size_t building_actor_id_offset = 0x4C;

struct BUILD_ID {
    portmaster::LegacyRef<BUILDING> pointer;
    std::int32_t id{-1};
};
DK_ASSERT_SIZE(BUILD_ID, 8);
DK_ASSERT_OFFSET(BUILD_ID, pointer, 0);
DK_ASSERT_OFFSET(BUILD_ID, id, 4);

} // namespace dk
