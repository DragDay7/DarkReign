#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct UNIT;
struct UNIT_TYPE;
struct BUILDING;
struct OVERLAY;
struct MINI_BUILDING;
struct DISPLAY_ELEMENT;

// Entity layouts belong to their owning modules. Mapgrid stores their
// addresses as four-byte references, not native pointers.
template<class T>
struct MapgridLink {
    StoredData<void> address;
    T* get() const { return static_cast<T*>(static_cast<void*>(address)); }
    MapgridLink& operator=(T* value) { address = value; return *this; }
};

struct MAPGRID_CELL {
    std::uint32_t unit_counts[9];
    std::uint32_t building_counts[9];
    MapgridLink<UNIT> unit_heads[9];
    MapgridLink<BUILDING> building_heads[9];
    MapgridLink<OVERLAY> overlay_head;
    MapgridLink<MINI_BUILDING> mini_building_head;
    std::uint8_t fog_changed;
    std::uint8_t pad_0x99[7];
    MapgridLink<UNIT> influence_unit_heads[9][16];
    MapgridLink<BUILDING> influence_building_a_heads[9][16];
    MapgridLink<BUILDING> influence_building_b_heads[9 * 16 - 1];
};

struct MAPGRID_UNIT_LINK {
    MapgridLink<UNIT> next;
    MapgridLink<UNIT> previous;
};

DK_ASSERT_SIZE(MAPGRID_CELL, 0x75C);
DK_ASSERT_OFFSET(MAPGRID_CELL, unit_counts, 0);
DK_ASSERT_OFFSET(MAPGRID_CELL, building_counts, 0x24);
DK_ASSERT_OFFSET(MAPGRID_CELL, unit_heads, 0x48);
DK_ASSERT_OFFSET(MAPGRID_CELL, building_heads, 0x6C);
DK_ASSERT_OFFSET(MAPGRID_CELL, overlay_head, 0x90);
DK_ASSERT_OFFSET(MAPGRID_CELL, mini_building_head, 0x94);
DK_ASSERT_OFFSET(MAPGRID_CELL, fog_changed, 0x98);
DK_ASSERT_OFFSET(MAPGRID_CELL, influence_unit_heads, 0xA0);
DK_ASSERT_OFFSET(MAPGRID_CELL, influence_building_a_heads, 0x2E0);
DK_ASSERT_OFFSET(MAPGRID_CELL, influence_building_b_heads, 0x520);
DK_ASSERT_SIZE(MAPGRID_UNIT_LINK, 8);
DK_ASSERT_OFFSET(MAPGRID_UNIT_LINK, next, 0);
DK_ASSERT_OFFSET(MAPGRID_UNIT_LINK, previous, 4);

} // namespace dk
