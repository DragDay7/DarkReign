#include "ai/ai.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "render/effects.h"
#include "world/fog.h"
#include "core/id.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfovl.h"
#include "sim/unitmisc.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;
void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    install_mapgrid_bindings(engine);
    install_fog_bindings(engine);
    install_build_minimap_bindings(engine);
    install_unit_construct_queue_bindings(engine);
    engine.bind(0x0047CCF0U, &Sortdisp_GetExtent);
    engine.bind(0x004C65F0U, &Build_MaybeUnFogAll);
    engine.bind(0x004754E0U, &Ovl_SetRenderType);
    engine.bind(0x00475500U, &Ovl_SetFrame);
    engine.bind(0x004898B0U, &AI_BuildingRemoveUnderConstruction);
    engine.bind(0x004C91E0U, &Build_FindNearestSuitableOneOfType);
    engine.bind(0x004CADC0U, &Build_BuildingWithBayAt);
    const auto find = engine.find_function<decltype(&Build_FindNearestSuitableOneOfType)>(0x004C91E0U);
    const auto bay = engine.find_function<decltype(&Build_BuildingWithBayAt)>(0x004CADC0U);
    require(find && bay && !bay(12, 13), "typed hooks and empty global list");
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    auto* pack = memory.get(LegacyRef<int>{0x0074D6A8U});
    require(PackMan_Init() && PackMan_RegisterClass("sprites", pack) &&
            PackMan_AddPackFile("$GAME\\graphics", "sprites.ftg", pack) &&
            PackMan_AddPackFile("$GAME\\graphics\\barren", "sprites.ftg", pack), "stock art");
    Sprite_Init();
    Sprite_SetPackClass(pack, pack);
    Build_Init();
    Effects_Init();
    Team_SetDefaults();
    Id_Reset();
    Units_InitConstructQueues();
    Seemap_Init();
    Sortdisp_Init();
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    Fog_DebugHide(1);
    require(Textfile_LoadOvlEffects("$GAME\\deftxt\\OVLEFF.TXT", 0), "stock footprints");

    auto* type = Build_NewType();
    auto* other_type = Build_NewType();
    require(type && other_type, "register fixture definitions");
    // Use the stock FH1 footprint, bay and art; exercise transport resource
    // branches with controlled capacity and sale metadata on the definition.
    std::strcpy(type->base_image, "NFHQT1L0.SPR");
    type->footprint = Effects_FindOvlEffect(type->base_image);
    type->overlay_sprites[0] = Sprite_Load("nfhqt1l0.spr", 0, 0);
    type->overlay_sprites[1] = Sprite_Load("tfhqt1l0.spr", 0, 0);
    require(type->footprint && type->overlay_sprites[0] && type->overlay_sprites[1], "load stock FH1 geometry");
    type->placement = (5U << 16) | (6U << 20);
    type->pixel_size = 120U | (144U << 12);
    type->hitpoints = 1200;
    type->bay = 0x32;
    type->prerequisite_data[0] = 8;
    type->resources[0].capacity = 100;
    *other_type = *type;
    other_type->index = other_type->equivalence_index = 1;
    other_type->bay = 0x3F;
    other_type->overlay_sprites[0] = Sprite_Load("nfhqt1l0.spr", 0, 0);
    other_type->overlay_sprites[1] = Sprite_Load("tfhqt1l0.spr", 0, 0);
    int y = 10;
    while (!(Build_CanBuildHere(type, 10, y, nullptr, nullptr) &&
             Build_CanBuildHere(type, 20, y, nullptr, nullptr) &&
             Build_CanBuildHere(type, 34, y, nullptr, nullptr) &&
             Build_CanBuildHere(other_type, 40, y, nullptr, nullptr))) {
        if (++y + 6 >= map_height()) throw std::runtime_error("no four legal stock sites on one row");
    }
    auto* first = Build_NewAtCompleted(type, 1, 50, 10, y);
    auto* second = Build_NewAtCompleted(type, 1, 60, 20, y);
    auto* neutral = Build_NewAtCompleted(type, 8, 70, 34, y);
    auto* ignored = Build_NewAtCompleted(other_type, 1, 80, 40, y);

    require(Line_GetHyps(5, 0, __FILE__, __LINE__) == 500 &&
            find(type, 1, 0, 0, 13, y - 3) == second &&
            find(type, 1, 0, 0, 12, y - 3) == first &&
            find(other_type, 1, 0, 0, 12, y - 3) == ignored,
            "stock packed-offset distance, strict TEAM-list tie break and exact type");
    second->category = 2;
    require(find(type, 1, 0, 0, 13, y - 3) == first, "construction category must not match");
    second->category = 7;
    require(find(type, 1, 0, 0, 13, y - 3) == second, "upgrade category should match");
    second->category = 0;
    second->resources[0].stored = 100;
    type->resources[0].sale_price = 1;
    require(find(type, 1, 0, 0, 13, y - 3) == first, "full building requires a nonzero sale amount");
    type->resources[0].sale_amount = 1;
    require(find(type, 1, 0, 0, 13, y - 3) == second, "sellable full store was excluded");
    neutral->category = 2;
    require(find(type, 1, 1, -1, 13, y - 3) == neutral && !find(type, 2, 0, 0, 13, y - 3),
            "neutral search must use only team 8 and bypass category/resource filters");
    neutral->category = 0;
    Fog_DebugHide(0);
    require(!Fog_VisibleTileRect(34, y, 39, y + 6, 2) && !find(type, 2, 1, 0, 13, y - 3),
            "neutral search ignored the querying team's fog");
    Fog_DebugHide(1);
    require(bay(12, y + 3) == first && bay(22, y + 3) == second && bay(36, y + 3) == neutral &&
            !bay(39, y + 3) && !bay(10, y), "global bay lookup or negative offset rule");
    // Coincident bays from different actors return the first global-list match.
    other_type->bay = 0x30;
    type->bay = 0x36;
    require(bay(40, y + 3) == ignored, "bay tie did not use newest global-list actor");
    type->bay = 0x32;
    other_type->bay = 0x3F;
    Build_RetireCompletedActor(second);
    require(!bay(22, y + 3) && find(type, 1, 0, 0, 13, y - 3) == first, "lookup retained retired actor");
    for (auto* building : {ignored, neutral, first}) Build_RetireCompletedActor(building);
    Ovl_Close();
    Build_Close();
    Sortdisp_FreeLists();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Effects_Shutdown();
    Sprite_Done();
    PackMan_Done();
    std::puts("PASS stock building transport TEAM choice, fog, resource filters, Line ties and global bays");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building transport lookup: %s\n", error.what());
    return 1;
}
