#pragma once

#include "audio/sound_records.h"

#include <type_traits>

namespace dk {

struct ANIM;
struct EXPLOSION_TYPE;

#pragma pack(push, 4)
struct WeaponOffense {
    std::int32_t category, base, radius;
};
DK_ASSERT_SIZE(WeaponOffense, 0x0C);

struct WEAPON_TYPE {
    char name[64];
    std::int32_t kind;
    float travel_limit;
    std::int32_t max_range, min_range, field_50, field_54, field_58, alternate_damage;
    std::int32_t field_60;
    float field_64, field_68, field_6C;
    std::int32_t field_70;
    std::uint8_t use_shields, reserved_75[3];
    std::int32_t shield_penetration;
    StoredData<ANIM> animation;
    std::int32_t smoke_interval;
    StoredData<EXPLOSION_TYPE> smoke_explosion, explosion, fire_explosion;
    WeaponOffense offense;
    std::uint8_t field_9C, air, tile, ground, building, ignore_line_if_visible, human_only, nonhuman_only, field_A4;
    std::uint8_t reserved_A5[3];
    std::uint8_t persistent, reserved_A9[3];
    std::int32_t persistence_count, persistence_delay;
    WeaponOffense persistent_offense;
    std::int32_t booster_speed, booster_factor, booster_duration;
    std::uint8_t field_CC, reject_field_10C, reserved_CE[2];
    std::uint8_t field_D0, reserved_D1[3];
    std::int32_t health_low, scale_low, health_high, scale_high;
    SOUND_EFFECT launch_sound, impact_sound;
};
#pragma pack(pop)

DK_ASSERT_SIZE(WEAPON_TYPE, 0x104);
DK_ASSERT_OFFSET(WEAPON_TYPE, name, 0x00);
DK_ASSERT_OFFSET(WEAPON_TYPE, kind, 0x40);
DK_ASSERT_OFFSET(WEAPON_TYPE, travel_limit, 0x44);
DK_ASSERT_OFFSET(WEAPON_TYPE, max_range, 0x48);
DK_ASSERT_OFFSET(WEAPON_TYPE, alternate_damage, 0x5C);
DK_ASSERT_OFFSET(WEAPON_TYPE, use_shields, 0x74);
DK_ASSERT_OFFSET(WEAPON_TYPE, shield_penetration, 0x78);
DK_ASSERT_OFFSET(WEAPON_TYPE, animation, 0x7C);
DK_ASSERT_OFFSET(WEAPON_TYPE, smoke_interval, 0x80);
DK_ASSERT_OFFSET(WEAPON_TYPE, smoke_explosion, 0x84);
DK_ASSERT_OFFSET(WEAPON_TYPE, explosion, 0x88);
DK_ASSERT_OFFSET(WEAPON_TYPE, fire_explosion, 0x8C);
DK_ASSERT_OFFSET(WEAPON_TYPE, offense, 0x90);
DK_ASSERT_OFFSET(WEAPON_TYPE, air, 0x9D);
DK_ASSERT_OFFSET(WEAPON_TYPE, building, 0xA0);
DK_ASSERT_OFFSET(WEAPON_TYPE, nonhuman_only, 0xA3);
DK_ASSERT_OFFSET(WEAPON_TYPE, persistent, 0xA8);
DK_ASSERT_OFFSET(WEAPON_TYPE, persistence_delay, 0xB0);
DK_ASSERT_OFFSET(WEAPON_TYPE, persistent_offense, 0xB4);
DK_ASSERT_OFFSET(WEAPON_TYPE, booster_speed, 0xC0);
DK_ASSERT_OFFSET(WEAPON_TYPE, booster_factor, 0xC4);
DK_ASSERT_OFFSET(WEAPON_TYPE, booster_duration, 0xC8);
DK_ASSERT_OFFSET(WEAPON_TYPE, reject_field_10C, 0xCD);
DK_ASSERT_OFFSET(WEAPON_TYPE, health_low, 0xD4);
DK_ASSERT_OFFSET(WEAPON_TYPE, launch_sound, 0xE4);
DK_ASSERT_OFFSET(WEAPON_TYPE, impact_sound, 0xF4);
static_assert(std::is_trivially_copyable_v<WEAPON_TYPE>);

} // namespace dk
