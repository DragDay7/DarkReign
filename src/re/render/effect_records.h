#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct EFFECT_TYPE {
    char name[64];
    std::uint8_t passable[18][8];
    std::uint8_t relative_speed[18][8];
    std::uint8_t minimum_passable, maximum_passable;
    std::uint8_t pad_0x162[2];
    std::int32_t index;
};
DK_ASSERT_SIZE(EFFECT_TYPE, 0x168);
DK_ASSERT_OFFSET(EFFECT_TYPE, passable, 0x40);
DK_ASSERT_OFFSET(EFFECT_TYPE, relative_speed, 0xD0);
DK_ASSERT_OFFSET(EFFECT_TYPE, minimum_passable, 0x160);
DK_ASSERT_OFFSET(EFFECT_TYPE, index, 0x164);

struct TERRAIN_OFFENSE {
    std::int16_t effect;
    std::uint16_t strength;
};
DK_ASSERT_SIZE(TERRAIN_OFFENSE, 4);
DK_ASSERT_OFFSET(TERRAIN_OFFENSE, strength, 2);

struct OVERLAY_EFFECT {
    StoredData<void> name;
    std::int16_t width, height;
    StoredData<void> cells;
};
DK_ASSERT_SIZE(OVERLAY_EFFECT, 0xC);
DK_ASSERT_OFFSET(OVERLAY_EFFECT, width, 4);
DK_ASSERT_OFFSET(OVERLAY_EFFECT, height, 6);
DK_ASSERT_OFFSET(OVERLAY_EFFECT, cells, 8);

struct BUILD_EFFECT {
    StoredData<void> bits;
    std::int32_t first_x, first_y, left, top, right, bottom, width, height;
};
DK_ASSERT_SIZE(BUILD_EFFECT, 0x24);
DK_ASSERT_OFFSET(BUILD_EFFECT, first_x, 4);
DK_ASSERT_OFFSET(BUILD_EFFECT, width, 0x1C);

} // namespace dk
