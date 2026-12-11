#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "render/effects.h"
#include "core/id.h"
#include "core/line.h"
#include "world/map.h"
#include "io/packman.h"
#include "sim/parts.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfovl.h"
#include "render/trail.h"
#include "sim/unitid.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace {
using namespace dk;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

MAPCELL& cell(int x, int y) {
    return *Line_GetElement(x, y, __FILE__, __LINE__);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    Effects_Init();
    Build_Init();
    auto* type = Build_NewType();
    require(type != nullptr, "register test building definition");
    std::strcpy(type->base_image, "NFHQT1L0.SPR");
    type->placement = (5U << 16) | (6U << 20);
    require(Textfile_LoadOvlEffects("$GAME\\deftxt\\OVLEFF.TXT", 0), "load stock footprint rules");
    auto* footprint = Effects_FindOvlEffect(type->base_image);
    require(footprint && footprint->width == 5 && footprint->height == 6, "stock HQ footprint");
    bool refused = false;
    try { Build_CanBuildHere(type, 10, 10, nullptr, nullptr); }
    catch (const std::logic_error&) { refused = true; }
    require(refused, "site check must refuse unloaded Line rows");

    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    constexpr int left = 10, top = 10, width = 5, height = 6;
    std::array<std::uint8_t, width * height> status{};
    const auto test = [&](int x = left, int y = top, BUILDING* existing = nullptr) {
        return Build_CanBuildHere(type, x, y, status.data(), existing);
    };
    for (int y = top; y < top + height; ++y)
        for (int x = left; x < left + width; ++x) {
            cell(x, y).tile_variants |= 1;
            Map_SetEffects(x, y, 31);
        }
    require(test() && status[0] == 0 && status[10] == 1 && status[20] == 1 && status[25] == 0,
            "named OVLEFF cells, independent of cached footprint pointer");
    require(!test(0) && status[0] == 0 && status[10] == 2 && status[25] == 0 &&
            !test(std::numeric_limits<int>::max()) && status[20] == 2,
            "outside latch, transparent cells, and extreme coordinates");
    type->placement ^= 1U << 16;
    status.fill(0xFF);
    require(!test() && std::ranges::all_of(status, [](auto value) { return value == 0xFF; }),
            "mismatched footprint geometry must not touch status");
    type->placement ^= 1U << 16;

    cell(left, top + 2).tile_variants &= ~0xFU;
    cell(left, top + 4).tile_variants &= ~0xFU;
    require(!test() && status[10] == 6 && status[20] == 1, "water rejects ordinary cells but allows terrain 2");
    type->flags |= 0x100;
    require(test() && status[10] == 1, "bridge flag skips water test");
    type->flags &= ~0x100U;
    cell(left, top + 2).tile_variants |= 1;
    Map_SetEffects(left, top + 2, 3);
    Map_SetEffects(left, top + 4, 3);
    require(!test() && status[10] == 8 && status[20] == 8 &&
            !Build_CanBuildHere(type, left, top, nullptr, nullptr),
            "existing effects block even permissive terrain");
    Map_SetEffects(left, top + 2, 31);
    Map_SetEffects(left, top + 4, 31);

    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "initialize sprite assets");
    auto* base = memory.get(portmaster::LegacyRef<int>{0x0074D6A8U});
    auto* expansion = memory.get(portmaster::LegacyRef<int>{0x0074D6ACU});
    require(PackMan_RegisterClass("sprites", base) && PackMan_RegisterClass("spritesEx", expansion) &&
            PackMan_AddPackFile("$GAME\\graphics", "sprites.ftg", base), "register stock sprite pack");
    Sprite_Init();
    Sprite_SetPackClass(base, expansion);
    Team_SetDefaults();
    Trail_Init();
    Seemap_Init();
    Sortdisp_Init();
    Id_Reset();
    auto* part = Parts_NewPartType();
    auto* definition = Units_NewType();
    require(part && definition, "register occupancy definitions");
    part->sprite = Sprite_Load("ucfcnst0.spr", 0, 0);
    require(static_cast<bool>(part->sprite), "load actual construction rig sprite");
    definition->map_level = 3; // stock movement category for a ground construction rig
    definition->part_count = 1;
    definition->part_types[0] = part;
    auto* ground = Units_New(definition, 1, -1);
    auto* existing = Build_Alloc();
    // Route the actual actor through the checked Line occupancy reader; full
    // world placement is not under test and the TEAM chain stays off-map.
    const auto occupancy = [&](int row, bool attached) {
        ground->tile_x = attached ? left : -1;
        ground->tile_y = attached ? row : -1;
        if (attached) ground->flags |= unit_on_map;
        else ground->flags &= ~unit_on_map;
        portmaster::store_word(cell(left, row).pad_0x00, attached ? memory.encode(ground) : 0);
    };
    occupancy(top + 2, true);
    require(Units_UnitAtMapLevel(1, left, top + 2) == ground && !test() && status[10] == 6,
            "actual ground unit blocks an ordinary footprint cell");
    UnitId_Setup(&existing->associated_unit, ground);
    require(test(left, top, existing), "existing building's associated unit is exempt");
    UnitId_Clear(&existing->associated_unit);
    UnitId_Setup(&existing->occupants[2], ground);
    require(test(left, top, existing), "existing building's active unit is exempt");
    ++existing->occupants[2].id;
    require(!test(left, top, existing) && !existing->occupants[2].pointer, "stale active ID is not exempt");
    occupancy(top + 2, false);
    occupancy(top + 4, true);
    require(test() && status[20] == 1, "permissive cell allows a ground unit");
    occupancy(top + 4, false);
    Build_Free(existing);
    Units_RetireOffMapActor(ground);
    Units_FlushAvailList();
    Units_ResetTypeRegistry();
    Parts_Close();
    Sortdisp_FreeLists();
    Trail_Close();
    Sprite_Done();
    PackMan_Done();
    Line_Closedown();
    Build_Close();
    Effects_Shutdown();
    std::puts("PASS stock building footprint dimensions, edge, terrain, effects and live unit collision");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building site: %s\n", error.what());
    return 1;
}
