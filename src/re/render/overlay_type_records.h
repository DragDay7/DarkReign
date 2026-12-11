#pragma once

#include "render/explosion_records.h"
#include "render/graph_records.h"
#include "render/hlthexpl.h"
#include "render/sprite_records.h"

namespace dk {

struct OVERLAY_TYPE {
    char name[0x104];
    char lookup_name[0x40];
    TILE_BITMAP menu_image;
    StoredData<ANIM> animation, secondary_animation;
    StoredData<SPRITE> sprite;
    StoredData<HEALTH_EXPLOSION> health_explosions;
    std::int32_t index, x_extent, y_extent, display_layer, initial_health, instances;
    std::uint32_t flags;
};
DK_ASSERT_SIZE(OVERLAY_TYPE, 0x180);
DK_ASSERT_OFFSET(OVERLAY_TYPE, lookup_name, 0x104);
DK_ASSERT_OFFSET(OVERLAY_TYPE, menu_image, 0x144);
DK_ASSERT_OFFSET(OVERLAY_TYPE, animation, 0x154);
DK_ASSERT_OFFSET(OVERLAY_TYPE, secondary_animation, 0x158);
DK_ASSERT_OFFSET(OVERLAY_TYPE, sprite, 0x15C);
DK_ASSERT_OFFSET(OVERLAY_TYPE, health_explosions, 0x160);
DK_ASSERT_OFFSET(OVERLAY_TYPE, index, 0x164);
DK_ASSERT_OFFSET(OVERLAY_TYPE, x_extent, 0x168);
DK_ASSERT_OFFSET(OVERLAY_TYPE, y_extent, 0x16C);
DK_ASSERT_OFFSET(OVERLAY_TYPE, display_layer, 0x170);
DK_ASSERT_OFFSET(OVERLAY_TYPE, initial_health, 0x174);
DK_ASSERT_OFFSET(OVERLAY_TYPE, instances, 0x178);
DK_ASSERT_OFFSET(OVERLAY_TYPE, flags, 0x17C);

} // namespace dk
