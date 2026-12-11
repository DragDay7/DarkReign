#include "core/line.h"
#include "world/map.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"
#include "sim/unitid.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
using Word = portmaster::LegacyWord;
auto& memory() { return portmaster::EnginePlatform::current().memory(); }

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Word word(Word address) { return portmaster::load_word(memory().resolve(address, 4)); }

void check(const char* path) {
    Map_LoadTerrainLayer(path);
    struct Rows { ~Rows() { Line_Closedown(); } } rows;
    const auto lookup = orig_fn<decltype(&Units_UnitAtMapLevel)>(0x0046CC50U);
    auto* cell = Line_GetElement(10, 10, __FILE__, __LINE__);
    require(!lookup(1, 10, 10) && word(0x005E6EC8U) == 0, "Initial stock tile or pool not empty");

    auto* low = Units_AllocateActorStorage();
    auto* ground = Units_AllocateActorStorage();
    auto* air = Units_AllocateActorStorage();
    const auto low_ref = memory().reference(low), ground_ref = memory().reference(ground), air_ref = memory().reference(air);
    require(memory().allocation_size({ground_ref.value}) == 0x2E8 && word(0x005E6EC8U) == 3 &&
            !ground->type && !ground->primary_part && !ground->tile_next && ground->id == 0,
            "Pool allocation did not reserve zeroed legacy-sized raw storage");
    // Populate only actor IDs, levels, and the real Line chain in the fixture;
    // the probe does not construct units or register any stand-in unit type.
    low->id = 41;
    ground->id = 42;
    air->id = 43;
    ground->map_level = 1;
    air->map_level = 2;
    for (auto* actor : {low, ground, air}) actor->tile_x = actor->tile_y = 10;
    low->category = 4;
    ground->category = 2;
    air->category = 0;
    const auto altitude = orig_fn<decltype(&Units_GetAltitude)>(0x0046FC90U);
    require(altitude(low) == 0 && altitude(ground) == ((cell->height_word & 31) + 1) && altitude(air) == 16,
            "Stock unit altitude did not distinguish ground, air and subterranean categories");
    low->flags = ground->flags = air->flags = unit_on_map;
    low->tile_next = ground_ref;
    ground->tile_next = air_ref;
    ground->tile_previous = low_ref;
    air->tile_previous = ground_ref;
    portmaster::store_word(cell->pad_0x00, low_ref.value);
    require(lookup(0, 10, 10) == low && lookup(1, 10, 10) == ground && lookup(2, 10, 10) == air &&
            !lookup(1, 11, 10), "Line occupancy did not use the inline map level and tile-next link");
    ground->flags = 0;
    require(!lookup(1, 10, 10) && lookup(2, 10, 10) == air, "Off-map actor was returned");
    ground->flags = unit_on_map;
    bool refused = false;
    try { Units_RecycleDetachedActor(ground); }
    catch (const std::logic_error&) { refused = true; }
    require(refused, "Recycling accepted a tile-linked actor");

    portmaster::store_word(cell->pad_0x00, 0);
    require(!lookup(1, 10, 10), "Clearing the Line head did not remove occupancy");
    for (auto* actor : {low, ground, air}) {
        actor->flags = 0;
        actor->tile_next = actor->tile_previous = {};
    }
    const auto team_slot = [](Word offset) {
        return memory().resolve(ScenarioTeamFields::base + ScenarioTeamFields::stride + offset, 4);
    };
    Team_SetDefaults();
    low->team = ground->team = air->team = 1;
    ground->next = air_ref;
    air->previous = ground_ref;
    portmaster::store_word(team_slot(0xE0U), low_ref.value);
    portmaster::store_word(team_slot(0xE8U), ground_ref.value);
    const auto by_id = orig_fn<decltype(&Units_IdToUnitPtr)>(0x0046CBA0U);
    const auto offmap_by_id = orig_fn<decltype(&Units_IdToUnitPtrOffMap)>(0x0046CBF0U);
    require(by_id(42, 1) == ground && by_id(43, -1) == air && !by_id(41, 1) &&
            !by_id(42, 0) && offmap_by_id(41, 1) == low && !offmap_by_id(42, -1),
            "Unit IDs did not distinguish the category, off-map and unrelated TEAM chains");
    portmaster::store_word(team_slot(0xE0U), 0);
    portmaster::store_word(team_slot(0xE8U), 0);
    ground->next = air->previous = {};
    UNIT_ID identity{};
    UnitId_Setup(&identity, ground);
    require(UnitId_Ptr(&identity) == ground, "Actor pool is incompatible with UnitId");
    Units_RecycleDetachedActor(low);
    ground->hp = 99;
    Units_RecycleDetachedActor(ground);
    require(word(0x005E6EC4U) == ground_ref.value && ground->next == low_ref &&
            !UnitId_Valid(&identity), "Recycle did not invalidate handles and push onto the legacy free list");
    auto* reused = Units_AllocateActorStorage();
    require(reused == ground && !reused->hp && !reused->next && reused->id == 0 &&
            word(0x005E6EC8U) == 3, "Pool did not reuse and clear its LIFO slot");
    Units_FlushAvailList();
    require(word(0x005E6EC4U) == 0 && word(0x005E6EC8U) == 2 && memory().get(air_ref) == air,
            "Pool flush retired reserved actors or left recycled actors on the chain");
    for (auto* actor : {reused, air}) Units_RecycleDetachedActor(actor);
    Units_FlushAvailList();
    require(word(0x005E6EC8U) == 0, "Final recycle and pool flush left actor allocations");
    std::printf("%s: Line occupancy and unit actor pool verified\n", path);
}
}

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_unit_occupancy_binding(platform);
    check("dark\\scenario\\FIXED\\M01F\\M01F.map");
    check("dark\\scenario\\FIXED\\FGX1\\FGX1.map");
    std::puts("PASS native unit allocation, recycling, and read-only tile occupancy");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
