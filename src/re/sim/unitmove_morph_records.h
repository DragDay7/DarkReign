#pragma once

#include "sim/unit_actor_record.h"

namespace dk {

// Four stock words copied from PART_TYPE +0x10 to PART +0x50 by the
// display service. The sprite is borrowed from the selected definition.
struct UnitMorphDisplayInfo {
    StoredData<SPRITE> sprite;
    std::int32_t base_animation, stop_animation, firing_animation;
};
DK_ASSERT_SIZE(UnitMorphDisplayInfo, 0x10);
DK_ASSERT_OFFSET(UnitMorphDisplayInfo, base_animation, 4);
DK_ASSERT_OFFSET(UnitMorphDisplayInfo, stop_animation, 8);
DK_ASSERT_OFFSET(UnitMorphDisplayInfo, firing_animation, 0xC);

struct UnitMorphFields {
    static constexpr std::size_t state = 0x100;
    static constexpr std::size_t team = 0x104;
    static constexpr std::size_t attachment = 0x108;
};
static_assert(UnitMorphFields::state >= offsetof(UNIT, unknown_0xF4));
static_assert(UnitMorphFields::attachment + 4 <= offsetof(UNIT, tile_x));

} // namespace dk
