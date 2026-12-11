#include "sim/building_actor_record.h"
#include "sim/building_type_records.h"
#include "render/effects.h"
#include "world/fog.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "world/seemap.h"
#include "sim/team.h"
#include "io/tfovl.h"
#include "sim/unit_actor_record.h"
#include "sim/unitid.h"

#include <cstdio>
#include <memory>
#include <stdexcept>

namespace {
using namespace dk;

void require(bool valid, const char* detail) {
    if (!valid) throw std::runtime_error(detail);
}

bool refused(const auto& action) {
    try { action(); }
    catch (const std::logic_error&) { return true; }
    return false;
}

std::uint64_t fingerprint(const SEEMAP& map) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const auto& slot : map.slots)
        for (auto cell : slot.map->cells) hash = (hash ^ bool(cell & slot.mask)) * 1099511628211ULL;
    return hash;
}

int notifications(int team) {
    int count = 0, x{}, y{};
    while (Mapgrid_GetNextFogChangedGrid(&x, &y, team)) ++count;
    return count;
}

void check(const char* map, const char* effects, int center, std::uint64_t expected, bool clipped) {
    auto& memory = portmaster::EnginePlatform::current().memory();
    Map_LoadTerrainLayer(map);
    Mapgrid_InitRows();
    Fog_Init(0, "dark\\graphics\\fogtile.fog", 1, 1);
    for (int team = 0; team < 8; ++team) notifications(team);
    Seemap_Init();
    Effects_Init();
    require(Textfile_LoadOvlEffects(effects, 0), "Could not load stock OVLEFF");
    Team_SetDefaults();
    Team_ForceRelation(0, 1, 4);
    Team_ForceRelation(1, 0, 4);
    *memory.get(portmaster::LegacyRef<int>{0x007611E4U + 3U * 0x274U}) = 1;

    const auto definition = memory.allocate(sizeof(BUILDING_TYPE));
    auto* type = std::construct_at(memory.get(portmaster::LegacyRef<BUILDING_TYPE>{definition.value}));
    auto* footprint = Effects_FindOvlEffect("ncbwl1l0.spr");
    require(footprint && footprint->width == 5 && footprint->height == 4, "Stock LargeWall1 footprint changed");
    type->footprint = footprint;
    type->placement = (5U << 16) | (4U << 20);
    type->bay = 1U << 8;
    BUILDING building{};
    building.type = type;
    building.tile_x = building.tile_y = center - 2;
    building.team = 0;
    // Stock LargeWall1 has sight zero. This test widens the detached
    // actor's sweep to exercise relief subtraction along the wall.
    building.sight = 19;
    for (auto& spy : building.spies) UnitId_Clear(&spy);
    const auto actor = memory.allocate(sizeof(UNIT));
    auto* unit = std::construct_at(memory.get(portmaster::LegacyRef<UNIT>{actor.value}));
    unit->id = 77;
    unit->team = 7;
    // The original tests UNIT_ID validity, not whether the associated
    // actor is on the map or whether its team matches the slot.
    UnitId_Setup(&building.spies[2], unit);
    UnitId_Setup(&building.spies[1], unit);
    UnitId_Setup(&building.spies[3], unit);
    UnitId_Setup(&building.spies[4], unit);
    UnitId_Setup(&building.associated_unit, unit);
    --building.spies[1].id;
    --building.spies[3].id;
    --building.spies[4].id;
    const auto sweep = orig_fn<decltype(&Fog_SweepBuilding)>(0x0041B6A0U);
    const auto unsweep = orig_fn<decltype(&Fog_UnSweepBuilding)>(0x0041CFB0U);
    require(refused([&] { sweep(&building); }) && building.spies[4].id == 76 &&
            !Fog_Seen(center, center, 0) && !notifications(0), "Missing Seemap mutated handles or world fog");
    Seemap_Get(&building.visibility_map);
    const auto empty = fingerprint(building.visibility_map);
    type->footprint = nullptr;
    require(refused([&] { sweep(&building); }) && fingerprint(building.visibility_map) == empty &&
            building.spies[4].id == 76 && !notifications(0), "Missing footprint changed fog or spy handles");
    type->footprint = footprint;
    const auto general = orig_fn<decltype(&Fog_GeneralSweepBuilding)>(0x0041B760U);
    require(refused([&] { general(center, center, 19, 100, &building.visibility_map, 0, &building); }) &&
            fingerprint(building.visibility_map) == empty && !building.visibility_map.teams &&
            building.spies[4].id == 76 && !notifications(0), "Rejected slope changed a staged spy handle or fog");

    auto& seen = building.visibility_map;
    sweep(&building);
    require(seen.x == center && seen.y == center && seen.radius == 19 && seen.teams == 0xF &&
            fingerprint(seen) == expected, "Stock footprint, center, or building recipient mask differs");
    require(building.spies[2].id == 77 && building.spies[1].id == 76 && building.spies[3].id == 76 &&
            !building.spies[4].pointer && building.spies[4].id == -1 &&
            building.associated_unit.id == 77, "Live, stale, or short-circuited handle semantics changed");
    require(Fog_Visible(center, center, 0) && Fog_Visible(center, center, 1) && Fog_HiVisible(center, center, 2) &&
            Fog_Visible(center, center, 3) && !Fog_Seen(center, center, 4) &&
            notifications(0) && notifications(1) && notifications(2) && notifications(3) && !notifications(4),
            "Building fog did not publish to the original teams and Mapgrid");

    if (clipped) {
        SEEMAP no_footprint{};
        Seemap_Get(&no_footprint);
        Fog_GeneralSweep(center, center, 19, ALTITUDE(center, center) + 1, &no_footprint, 0);
        require(fingerprint(no_footprint) == 0x9264A5561F7F2ACFULL &&
                fingerprint(seen) != fingerprint(no_footprint), "Stock relief did not change the clipped LOS result");
        Fog_GeneralUnSweep(&no_footprint);
        Seemap_Unget(&no_footprint);
    }
    memory.release(actor);
    Team_ForceRelation(1, 0, 1);
    *memory.get(portmaster::LegacyRef<int>{0x007611E4U + 3U * 0x274U}) = 0;
    building.tile_x += 10;
    unsweep(&building);
    require(!seen.teams && !seen.radius && seen.x == center && seen.y == center && fingerprint(seen) == empty &&
            Fog_Seen(center, center, 2) && !Fog_HiVisible(center, center, 2) &&
            Fog_Seen(center, center, 3) && !Fog_Visible(center, center, 3) && notifications(2),
            "Unsweep lost exploration or ignored the saved recipients and center");
    Seemap_Unget(&seen);
    memory.release(definition);
    Effects_Shutdown();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    std::printf("%s: stock LargeWall1 footprint and building fog lifecycle verified\n", map);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_mapgrid_bindings(platform);
    dk::install_fog_bindings(platform);
    check("dark\\scenario\\FIXED\\M01F\\M01F.map", "dark\\deftxt\\OVLEFF.TXT", 15, 0xB9AC0323F8FE4AA7ULL, false);
    check("dark\\scenario\\FIXED\\FGX1\\FGX1.map", "dark\\deftxtex\\Ovleff.txt", 1, 0x3DA1D540BAE58835ULL, true);
    std::puts("PASS native building fog footprint, spy visibility, and retirement");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
