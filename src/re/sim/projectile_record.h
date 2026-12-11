#pragma once

#include "render/anim_records.h"
#include "sim/target.h"
#include "sim/unit_id_record.h"
#include "sim/weapon_definition.h"

namespace dk {

struct DISPLAY_ELEMENT;

struct PROJECTILE {
    int id;
    StoredData<WEAPON_TYPE> type;
    UNIT_ID owner;
    TARGET target;
    int team;
    float distance, impact_x, impact_y, velocity_x, velocity_y, unit_x, unit_y;
    float x, y, speed;
    int orientation;
    StoredData<DISPLAY_ELEMENT> element;
    ANIM_ITERATOR animation;
    int smoke_time, persistent_count, persistent_time;
    WeaponOffense offense;
    StoredData<PROJECTILE> next, previous;
};
DK_ASSERT_SIZE(PROJECTILE, 0x98);
DK_ASSERT_OFFSET(PROJECTILE, owner, 0x08);
DK_ASSERT_OFFSET(PROJECTILE, target, 0x10);
DK_ASSERT_OFFSET(PROJECTILE, team, 0x24);
DK_ASSERT_OFFSET(PROJECTILE, impact_x, 0x2C);
DK_ASSERT_OFFSET(PROJECTILE, unit_x, 0x3C);
DK_ASSERT_OFFSET(PROJECTILE, x, 0x44);
DK_ASSERT_OFFSET(PROJECTILE, speed, 0x4C);
DK_ASSERT_OFFSET(PROJECTILE, element, 0x54);
DK_ASSERT_OFFSET(PROJECTILE, animation, 0x58);
DK_ASSERT_OFFSET(PROJECTILE, smoke_time, 0x78);
DK_ASSERT_OFFSET(PROJECTILE, persistent_time, 0x80);
DK_ASSERT_OFFSET(PROJECTILE, offense, 0x84);
DK_ASSERT_OFFSET(PROJECTILE, next, 0x90);
DK_ASSERT_OFFSET(PROJECTILE, previous, 0x94);

} // namespace dk
