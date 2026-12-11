#pragma once

#include "render/hlthexpl.h"
#include "audio/sound_records.h"

namespace dk {

struct SPRITE;
struct BUILD_EFFECT;
struct OVERLAY_EFFECT;
struct UNIT_TYPE;
struct EXPLOSION_TYPE;
struct GAME_MSG;

struct BuildingActivePart {
    std::int32_t x, y;
    StoredData<UNIT_TYPE> type;
};
DK_ASSERT_SIZE(BuildingActivePart, 0xC);
DK_ASSERT_OFFSET(BuildingActivePart, type, 8);

struct BuildingResource {
    std::int32_t rate, initial, capacity, sale_amount, sale_price, required, supplied, supply_rate;
};
DK_ASSERT_SIZE(BuildingResource, 0x20);
DK_ASSERT_OFFSET(BuildingResource, supplied, 0x18);

struct BUILDING_TYPE {
    std::int32_t index;
    StoredData<BUILD_EFFECT> build_effect;
    StoredData<OVERLAY_EFFECT> footprint;
    char base_image[13], idle_image[13], shadow_image[13], damaged_image[13];
    // Base, idle, and shadow each own a sprite reference. Action sprite borrows idle.
    StoredData<SPRITE> overlay_sprites[3];
    StoredData<SPRITE> damaged_sprite;
    std::int32_t action_indicators[5];
    StoredData<SPRITE> action_sprite;
    std::int32_t animation_sections[8];
    char symbol[64], display_name[64];
    BuildingActivePart active_parts[4];
    StoredData<UNIT_TYPE> associated_unit;
    std::uint16_t defense, damage_scale;
    std::int32_t cpu_load, cpu_gain_percent, cost, build_time;
    std::int32_t sell_value, sell_rate, steal_time, pack_time, unpack_time;
    StoredData<UNIT_TYPE> transport_unit;
    std::int32_t off_time, on_time, teleport_delay;
    std::int32_t field_174, hitpoints, repair_cost, repair_rate;
    BuildingResource resources[5];
    std::uint32_t placement, pixel_size, bay;
    std::int32_t equivalence_index;
    std::uint8_t prerequisite_data[0x28];
    std::uint8_t hp_efficiency[4];
    std::int32_t hp_efficiency_slope, hp_efficiency_base;
    std::uint8_t resource_efficiency[4];
    std::int32_t resource_efficiency_slope, resource_efficiency_base;
    std::uint8_t hold_count, hold_size, reserved_276[2];
    std::int32_t spy_type;
    std::uint32_t flags;
    std::int32_t forbidden_range, groups[2][2];
    StoredData<BUILDING_TYPE> decoy, decoy_of, upgrade_of, upgrade;
    StoredData<HEALTH_EXPLOSION> health_explosions;
    SOUND_EFFECT death_sound;
    StoredData<EXPLOSION_TYPE> teleport_explosion;
    StoredData<GAME_MSG> constructed_message, charged_message;
    std::int32_t interface_first, interface_second;
};

DK_ASSERT_SIZE(BUILDING_TYPE, 0x2CC);
DK_ASSERT_OFFSET(BUILDING_TYPE, index, 0);
DK_ASSERT_OFFSET(BUILDING_TYPE, build_effect, 4);
DK_ASSERT_OFFSET(BUILDING_TYPE, footprint, 8);
DK_ASSERT_OFFSET(BUILDING_TYPE, base_image, 0xC);
DK_ASSERT_OFFSET(BUILDING_TYPE, idle_image, 0x19);
DK_ASSERT_OFFSET(BUILDING_TYPE, shadow_image, 0x26);
DK_ASSERT_OFFSET(BUILDING_TYPE, damaged_image, 0x33);
DK_ASSERT_OFFSET(BUILDING_TYPE, overlay_sprites, 0x40);
DK_ASSERT_OFFSET(BUILDING_TYPE, damaged_sprite, 0x4C);
DK_ASSERT_OFFSET(BUILDING_TYPE, action_indicators, 0x50);
DK_ASSERT_OFFSET(BUILDING_TYPE, action_sprite, 0x64);
DK_ASSERT_OFFSET(BUILDING_TYPE, animation_sections, 0x68);
DK_ASSERT_OFFSET(BUILDING_TYPE, symbol, 0x88);
DK_ASSERT_OFFSET(BUILDING_TYPE, display_name, 0xC8);
DK_ASSERT_OFFSET(BUILDING_TYPE, active_parts, 0x108);
DK_ASSERT_OFFSET(BUILDING_TYPE, associated_unit, 0x138);
DK_ASSERT_OFFSET(BUILDING_TYPE, cpu_load, 0x140);
DK_ASSERT_OFFSET(BUILDING_TYPE, transport_unit, 0x164);
DK_ASSERT_OFFSET(BUILDING_TYPE, resources, 0x184);
DK_ASSERT_OFFSET(BUILDING_TYPE, placement, 0x224);
DK_ASSERT_OFFSET(BUILDING_TYPE, pixel_size, 0x228);
DK_ASSERT_OFFSET(BUILDING_TYPE, bay, 0x22C);
DK_ASSERT_OFFSET(BUILDING_TYPE, equivalence_index, 0x230);
DK_ASSERT_OFFSET(BUILDING_TYPE, hp_efficiency, 0x25C);
DK_ASSERT_OFFSET(BUILDING_TYPE, flags, 0x27C);
DK_ASSERT_OFFSET(BUILDING_TYPE, groups, 0x284);
DK_ASSERT_OFFSET(BUILDING_TYPE, decoy, 0x294);
DK_ASSERT_OFFSET(BUILDING_TYPE, decoy_of, 0x298);
DK_ASSERT_OFFSET(BUILDING_TYPE, upgrade_of, 0x29C);
DK_ASSERT_OFFSET(BUILDING_TYPE, upgrade, 0x2A0);
DK_ASSERT_OFFSET(BUILDING_TYPE, health_explosions, 0x2A4);
DK_ASSERT_OFFSET(BUILDING_TYPE, death_sound, 0x2A8);
DK_ASSERT_OFFSET(BUILDING_TYPE, teleport_explosion, 0x2B8);
DK_ASSERT_OFFSET(BUILDING_TYPE, constructed_message, 0x2BC);
DK_ASSERT_OFFSET(BUILDING_TYPE, charged_message, 0x2C0);
DK_ASSERT_OFFSET(BUILDING_TYPE, interface_first, 0x2C4);

} // namespace dk
