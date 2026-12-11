#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/building_minimap_record.h"
#include "sim/buildid.h"
#include "render/effects.h"
#include "world/fog.h"
#include "core/id.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "render/ovl.h"
#include "world/seemap.h"
#include "sim/team.h"
#include "io/tfovl.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

template<class Error, class Action>
void rejects(Action action, const char* message) {
    try { action(); }
    catch (const Error&) { return; }
    throw std::runtime_error(message);
}

std::array<MINI_BUILDING*, 2> visited{};
std::size_t visits{};
void visit(MINI_BUILDING* node) { visited.at(visits++) = node; }
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    const auto word = [&](LegacyWord va) { return load_word(memory.resolve(va, 4)); };
    install_build_minimap_bindings(engine);
    install_fog_bindings(engine);
    install_mapgrid_bindings(engine);
    Build_Init();
    Effects_Init();
    Team_SetDefaults();
    store_word(memory.resolve(0x0074D664U, 4), 1);
    Id_Reset();
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    require(Textfile_LoadOvlEffects("$GAME\\deftxt\\OVLEFF.TXT", 0), "load stock HQ footprint");
    auto* type = Build_NewType();
    require(type != nullptr, "reserve building type");
    std::strcpy(type->base_image, "NFHQT1L0.SPR");
    type->footprint = Effects_FindOvlEffect(type->base_image);
    require(type->footprint.get() != nullptr, "find HQ footprint");
    type->placement = (5U << 16) | (6U << 20);
    type->prerequisite_data[0] = 8;
    auto* first = Build_Alloc();
    auto* second = Build_Alloc();
    Build_InitActorFields(first, type, 1, 40, 10, 10, false);
    Build_InitActorFields(second, type, 1, 41, 9, 10, false);
    const auto add = engine.find_function<decltype(&Build_AddMiniBuilding)>(0x004CB250U);
    const auto update = engine.find_function<decltype(&Build_UpdateMiniBuilding)>(0x004CB360U);
    const auto destroy = engine.find_function<decltype(&Build_DestroyMiniBuilding)>(0x004CB420U);
    const auto enumerate = engine.find_function<decltype(&Build_IterateDisplayableMiniBuildings)>(0x004CB3F0U);
    require(add && update && destroy && enumerate, "native minimap hook signatures");
    rejects<std::logic_error>([&] { add(first); }, "minimap allocated without grid");
    require(!word(0x005FA914U) && !word(0x005FA918U), "minimap roots changed without grid");

    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    auto* rows = memory.get(LegacyRef<StoredData<MAPGRID_CELL>>{word(0x005CE46CU)});
    const auto& grid = rows[0][0];
    auto* one = add(first);
    auto* two = add(second);
    const auto one_word = memory.encode(one), two_word = memory.encode(two);
    require(word(0x005FA914U) == two_word && grid.mini_building_head.get() == two &&
            two->next.get() == one && two->grid_next.get() == one && one->previous.get() == two &&
            one->grid_previous.get() == two && one->fogged && !one->displayable &&
            one->width == 5 && one->height == 6 && one->x == 10 && one->y == 10 && one->team == 1 &&
            BuildId_Ptr(&one->identity) == first, "stock record, identity and independent double links");
    update(one);
    enumerate(&visit);
    require(!visits && one->fogged, "unseen minimap building must remain hidden");

    Seemap_Get(&first->visibility_map);
    Fog_SweepBuilding(first);
    Ovl_UpdateOverlayAndMiniBuildingVisibility();
    enumerate(&visit);
    require(visits == 2 && visited[0] == two && visited[1] == one &&
            !one->fogged && one->displayable, "real building sight reveals minimap nodes in list order");
    Fog_UnSweepBuilding(first);
    Seemap_Unget(&first->visibility_map);
    update(one);
    require(one->fogged && one->displayable, "last known building remains displayable under fog");
    destroy(one);
    require(one->remove_on_reveal && !word(0x005FA918U) && two->grid_next.get() == one,
            "destroying under fog defers removal");
    Build_Free(first);
    require(!BuildId_Ptr(&one->identity), "ghost node does not keep its actor alive");

    Seemap_Get(&second->visibility_map);
    Fog_SweepBuilding(second);
    // Dispatch is budgeted per tick, and the preceding sweep moved the grid cursor.
    const auto grid_cells = word(0x005CE470U) * word(0x005CE474U);
    for (unsigned tick = 0; tick < grid_cells && one->remove_on_reveal; ++tick)
        Ovl_UpdateOverlayAndMiniBuildingVisibility();
    require(word(0x005FA918U) == one_word && !two->next && !two->grid_next,
            "real reveal retires the non-head ghost from both lists");
    rejects<std::logic_error>([&] { destroy(one); }, "a recycled node was retired twice");
    auto* reuse = add(second);
    require(reuse == one && reuse->fogged && !reuse->remove_on_reveal && !reuse->displayable,
            "free node reused without stale fog flags");
    update(reuse);
    destroy(reuse);
    require(word(0x005FA918U) == one_word && grid.mini_building_head.get() == two,
            "visible marker is removed immediately");
    Fog_UnSweepBuilding(second);
    Seemap_Unget(&second->visibility_map);
    Build_Free(second);
    Build_Close();
    require(!word(0x005FA914U) && !word(0x005FA918U) && !grid.mini_building_head.get(),
            "building close unlinks live minimap markers and drains free list");
    rejects<std::out_of_range>([&] { memory.resolve(one_word, 1); }, "free minimap storage leaked");
    rejects<std::out_of_range>([&] { memory.resolve(two_word, 1); }, "live minimap storage leaked");
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Effects_Shutdown();
    std::puts("PASS building minimap: stock links, fog ghosts, reveal retirement, reuse and teardown");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building minimap: %s\n", error.what());
    return 1;
}
