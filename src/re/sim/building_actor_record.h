#pragma once

#include "sim/building_id_record.h"
#include "world/seemap_records.h"
#include "sim/unit_list_record.h"

namespace dk {

struct BUILDING_TYPE;
struct OVERLAY;
struct MINI_BUILDING;
struct BuildingUnitQueue;
using BuildingHeldUnits = UNIT_LIST;
struct BuildingResourceState {
    std::int32_t generation_timer, stored;
};
DK_ASSERT_SIZE(BuildingResourceState, 8);
DK_ASSERT_SIZE(BuildingHeldUnits, 0xC);
DK_ASSERT_OFFSET(BuildingHeldUnits, head, 4);
DK_ASSERT_OFFSET(BuildingHeldUnits, tail, 8);

// Known storage of the stock actor. Initializing fields does not place a building.
struct BUILDING {
    StoredData<BUILDING_TYPE> type;
    StoredData<OVERLAY> overlays[2], action_overlay, extra_overlay, indicator_overlay;
    UNIT_ID occupants[4], associated_unit;
    std::byte opaque_40[4];
    std::int32_t action_animation, action_indicator;
    std::int32_t id{-1}, team, category;
    std::int32_t action_total_ticks, action_remaining_ticks, pending_hp, pending_cost, hp, frame;
    std::int32_t tile_x, tile_y;
    std::int32_t rally_x, rally_y, alternate_rally_x, alternate_rally_y;
    std::int32_t rally_override_x, rally_override_y;
    StoredData<UNIT> builder;
    std::uint8_t sight;
    std::byte opaque_95[3];
    UNIT_ID spies[9];
    BuildingResourceState resources[5];
    std::int32_t primary, repairing, paused;
    std::uint32_t state_flags;
    BuildingHeldUnits held_units;
    SEEMAP visibility_map;
    std::byte opaque_144[0xC];
    std::uint8_t vision_current;
    std::byte opaque_151[3];
    StoredData<BUILDING> next, team_previous, team_next, grid_previous, grid_next;
    StoredData<MINI_BUILDING> minimap;
    std::byte opaque_16C[0x11C];
    StoredData<BuildingUnitQueue> unit_queue;
    std::uint8_t queue_disabled;
    std::byte opaque_28D[3];
};
DK_ASSERT_SIZE(BUILDING, building_actor_size);
DK_ASSERT_OFFSET(BUILDING, type, 0);
DK_ASSERT_OFFSET(BUILDING, overlays, 4);
DK_ASSERT_OFFSET(BUILDING, action_overlay, 0xC);
DK_ASSERT_OFFSET(BUILDING, extra_overlay, 0x10);
DK_ASSERT_OFFSET(BUILDING, indicator_overlay, 0x14);
DK_ASSERT_OFFSET(BUILDING, occupants, 0x18);
DK_ASSERT_OFFSET(BUILDING, associated_unit, 0x38);
DK_ASSERT_OFFSET(BUILDING, action_animation, 0x44);
DK_ASSERT_OFFSET(BUILDING, action_indicator, 0x48);
DK_ASSERT_OFFSET(BUILDING, id, building_actor_id_offset);
DK_ASSERT_OFFSET(BUILDING, team, 0x50);
DK_ASSERT_OFFSET(BUILDING, category, 0x54);
DK_ASSERT_OFFSET(BUILDING, action_total_ticks, 0x58);
DK_ASSERT_OFFSET(BUILDING, action_remaining_ticks, 0x5C);
DK_ASSERT_OFFSET(BUILDING, pending_hp, 0x60);
DK_ASSERT_OFFSET(BUILDING, pending_cost, 0x64);
DK_ASSERT_OFFSET(BUILDING, hp, 0x68);
DK_ASSERT_OFFSET(BUILDING, frame, 0x6C);
DK_ASSERT_OFFSET(BUILDING, tile_x, 0x70);
DK_ASSERT_OFFSET(BUILDING, tile_y, 0x74);
DK_ASSERT_OFFSET(BUILDING, rally_x, 0x78);
DK_ASSERT_OFFSET(BUILDING, rally_y, 0x7C);
DK_ASSERT_OFFSET(BUILDING, alternate_rally_x, 0x80);
DK_ASSERT_OFFSET(BUILDING, alternate_rally_y, 0x84);
DK_ASSERT_OFFSET(BUILDING, rally_override_x, 0x88);
DK_ASSERT_OFFSET(BUILDING, rally_override_y, 0x8C);
DK_ASSERT_OFFSET(BUILDING, builder, 0x90);
DK_ASSERT_OFFSET(BUILDING, sight, 0x94);
DK_ASSERT_OFFSET(BUILDING, spies, 0x98);
DK_ASSERT_OFFSET(BUILDING, resources, 0xE0);
DK_ASSERT_OFFSET(BUILDING, primary, 0x108);
DK_ASSERT_OFFSET(BUILDING, repairing, 0x10C);
DK_ASSERT_OFFSET(BUILDING, paused, 0x110);
DK_ASSERT_OFFSET(BUILDING, state_flags, 0x114);
DK_ASSERT_OFFSET(BUILDING, held_units, 0x118);
DK_ASSERT_OFFSET(BUILDING, visibility_map, 0x124);
DK_ASSERT_OFFSET(BUILDING, vision_current, 0x150);
DK_ASSERT_OFFSET(BUILDING, next, 0x154);
DK_ASSERT_OFFSET(BUILDING, team_previous, 0x158);
DK_ASSERT_OFFSET(BUILDING, team_next, 0x15C);
DK_ASSERT_OFFSET(BUILDING, grid_previous, 0x160);
DK_ASSERT_OFFSET(BUILDING, grid_next, 0x164);
DK_ASSERT_OFFSET(BUILDING, minimap, 0x168);
DK_ASSERT_OFFSET(BUILDING, unit_queue, 0x288);
DK_ASSERT_OFFSET(BUILDING, queue_disabled, 0x28C);

} // namespace dk
