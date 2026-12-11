#include "world/fog.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "world/seemap.h"
#include "sim/team.h"
#include "sim/unit_actor_record.h"
#include "sim/unitmisc.h"

#include <array>
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace {
using namespace dk;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool refused(const auto& call) {
    try { call(); }
    catch (const std::logic_error&) { return true; }
    return false;
}

std::uint64_t fingerprint(const SEEMAP& map) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const auto& slot : map.slots)
        for (const auto cell : slot.map->cells) hash = (hash ^ bool(cell & slot.mask)) * 1099511628211ULL;
    return hash;
}

std::uint16_t counter(int level, int team, int x, int y) {
    using Word = portmaster::LegacyWord;
    auto& memory = portmaster::EnginePlatform::current().memory();
    const auto table = *memory.get(portmaster::LegacyRef<Word>{(level ? 0x007425E4U : 0x007425C0U) + team * 4U});
    const auto row = *memory.get(portmaster::LegacyRef<Word>{table + y * 4U});
    return *memory.get(portmaster::LegacyRef<std::uint16_t>{row + x * 2U});
}

int notifications(int team) {
    int count = 0, x{}, y{};
    while (Mapgrid_GetNextFogChangedGrid(&x, &y, team)) {
        require(x >= 0 && y >= 0 && x < (map_width() + 15) / 16 && y < (map_height() + 15) / 16,
                "Fog notified a cell outside Mapgrid");
        ++count;
    }
    return count;
}

void check(portmaster::EnginePlatform& platform, bool first, const char* map,
           std::uint64_t expected_center, std::uint64_t expected_edge) {
    constexpr const char* fog = "dark\\graphics\\fogtile.fog";
    Map_LoadTerrainLayer(map);
    Team_SetDefaults();
    Team_ForceRelation(0, 1, 4);
    Team_ForceRelation(1, 0, 4);
    auto& memory = platform.memory();
    // Team 3 receives Team 0's LOS through the independent sharing entry.
    *memory.get(portmaster::LegacyRef<int>{0x007611E4U + 3U * 0x274U}) = 1;
    Seemap_Init();
    SEEMAP other{};
    Seemap_Get(&other);
    const auto empty = fingerprint(other);
    if (first) {
        Fog_InitTerrainState(fog, 1, 1);
        require(refused([&] { Fog_GeneralSweep(15, 15, 19, 7, &other, 0); }), "Missing Mapgrid accepted");
    }
    Mapgrid_InitRows();
    if (first) {
        require(refused([&] { Fog_GeneralSweep(15, 15, 19, 7, &other, 0); }) && fingerprint(other) == empty &&
                !other.teams && !counter(0, 0, 15, 15) && !notifications(0), "Missing binding mutated fog or Mapgrid");
        install_mapgrid_bindings(platform);
    } else {
        Fog_Init(0, fog, 1, 1);
        for (int team = 0; team < 8; ++team) notifications(team);
    }

    const auto definition = memory.allocate(sizeof(UNIT_TYPE));
    auto* type = std::construct_at(memory.get(portmaster::LegacyRef<UNIT_TYPE>{definition.value}));
    type->sight = 19;
    UNIT unit{};
    unit.type = type;
    unit.team = 0;
    unit.category = 3;
    unit.tile_x = unit.tile_y = 15;
    Seemap_Get(&unit.visibility_map);
    require(unit.visibility_map.slots[0].map.get() == other.slots[0].map.get(),
            "Overlap test did not share a packed byte map");
    const auto sweep = orig_fn<decltype(&Fog_Sweep)>(0x0041A1A0U);
    const auto unsweep = orig_fn<decltype(&Fog_UnSweep)>(0x0041CDB0U);
    sweep(&unit);
    require(fingerprint(unit.visibility_map) == empty && !notifications(0), "No-LOS actor published fog");
    unit.flags = 0x40;
    if (first) {
        require(refused([&] { sweep(&unit); }) && fingerprint(unit.visibility_map) == empty && !notifications(0),
                "Missing typed altitude mutated fog or Mapgrid");
        install_unit_occupancy_binding(platform);
    }

    auto& seen = unit.visibility_map;
    const int altitude = Units_GetAltitude(&unit);
    require(refused([&] { Fog_GeneralSweep(15, 15, 20, altitude, &other, 0); }) &&
            refused([&] { Fog_GeneralSweep(15, 15, 19, 100, &other, 0); }) &&
            fingerprint(other) == empty && !notifications(0), "Invalid radius or altitude mutated state");
    sweep(&unit);
    require(seen.radius == 19 && seen.teams == 0xB && seen.x == 15 && seen.y == 15 &&
            fingerprint(seen) == expected_center && fingerprint(other) == empty,
            "Stock light/high ray result or recipient mask differs");
    require(Fog_Visible(15, 15, 0) && Fog_HiVisible(15, 15, 1) && Fog_Visible(15, 15, 3) &&
            !Fog_Visible(15, 15, 4) && !Fog_Visible(34, 15, 0) && notifications(0) == 9 &&
            notifications(1) == 9 && notifications(3) == 9 && !notifications(4),
            "Fog count, strict radius or real Mapgrid notifications differ");
    require(refused([&] { sweep(&unit); }) && counter(0, 0, 15, 15) == 0x8001U &&
            !notifications(0), "Repeated sweep mutated an active footprint");

    const auto general = orig_fn<decltype(&Fog_GeneralSweep)>(0x0041A1E0U);
    const auto ungeneral = orig_fn<decltype(&Fog_GeneralUnSweep)>(0x0041CDC0U);
    general(15, 15, 19, altitude, &other, 0);
    require(counter(0, 0, 15, 15) == 0x8002 && counter(1, 1, 15, 15) == 0x8002 &&
            fingerprint(seen) == expected_center && fingerprint(other) == expected_center, "Overlap did not accumulate independently");
    notifications(0);
    Team_ForceRelation(1, 0, 1);
    unit.tile_x = unit.tile_y = 1;
    unsweep(&unit);
    require(seen.radius == 0 && !seen.teams && seen.x == 15 && seen.y == 15 &&
            counter(0, 1, 15, 15) == 0x8001 && fingerprint(seen) == empty &&
            fingerprint(other) == expected_center && notifications(0) == 9,
            "Unsweep used new coordinates/relations or cleared another plane");
    ungeneral(&other);
    require(counter(0, 0, 15, 15) == 0x8000 && counter(1, 3, 15, 15) == 0x8000 &&
            Fog_Seen(15, 15, 0) && !Fog_Visible(15, 15, 0) && !Fog_HiVisible(15, 15, 3) &&
            !other.teams && fingerprint(other) == empty, "Last unsweep lost exploration or left visibility");

    sweep(&unit);
    require(seen.teams == 0x9 && fingerprint(seen) == expected_edge, "Stock edge rays did not clip to Line rows");
    unsweep(&unit);
    general(1, 1, -1, Units_GetAltitude(&unit), &other, 0);
    require(other.radius == 0 && (other.slots[0].map->cells[0x2F8] & other.slots[0].mask) &&
            Fog_Visible(1, 1, 0) && !Fog_Visible(2, 1, 0), "Radius zero did not reveal the center only");
    ungeneral(&other);
    Seemap_Unget(&unit.visibility_map);
    Seemap_Unget(&other);
    memory.release(definition);
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    std::printf("%s: stock LOS center and clipped edge, packed overlap and Mapgrid verified\n", map);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_fog_bindings(platform);
    check(platform, true, "dark\\scenario\\FIXED\\M01F\\M01F.map", 0xB9AC0323F8FE4AA7ULL, 0xE8124E30C877F396ULL);
    check(platform, false, "dark\\scenario\\FIXED\\FGX1\\FGX1.map", 0x25BA3A3C4EE4EE32ULL, 0x9264A5561F7F2ACFULL);
    std::puts("PASS native stock unit Fog sweep and unsweep");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
