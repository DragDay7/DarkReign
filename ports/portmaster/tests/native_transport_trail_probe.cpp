#include "render/anim.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/buildid.h"
#include "sim/damage.h"
#include "render/effects.h"
#include "render/expl.h"
#include "world/fog.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "io/packman.h"
#include "sim/part_actor_record.h"
#include "sim/parts.h"
#include "sim/prereq.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfovl.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "render/trail.h"
#include "sim/unitact.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"
#include "sim/weapon.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using portmaster::LegacyRef;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool refused(const auto& operation, std::string_view service) {
    try { operation(); }
    catch (const std::logic_error& error) { return std::string_view(error.what()).find(service) != std::string_view::npos; }
    return false;
}

void check(portmaster::EnginePlatform& platform) {
    auto& memory = platform.memory();
    auto* type = Units_FindType("FGGroundTransporter");
    auto* rig_type = Units_FindType("FGConstructionCrew");
    require(type && rig_type, "Stock transporter and rig definitions missing");
    auto* unit = Units_NewAt(type, 0, 91, 15, 15);
    auto* trail = unit->local_trail.get();
    auto* source = Build_Alloc();
    auto* destination = Build_Alloc();
    source->id = 701;
    destination->id = 702;
    std::array<BUILDING_TYPE*, 7> definitions{};
    for (auto& definition : definitions) {
        definition = Build_NewType();
        require(definition, "Cannot allocate footprint-free fixture building types");
    }
    source->type = definitions[0];
    destination->type = definitions[1];
    source->tile_x = 10; source->tile_y = 11;
    destination->tile_x = 22; destination->tile_y = 23;
    definitions[0]->bay = 0x21;
    definitions[1]->bay = 0x32;
    BuildId_Setup(&unit->building_handle_168, source);
    require(BuildId_Ptr(&unit->building_handle_168) == source, "Stock association handle does not resolve");

    const auto setup = orig_fn<decltype(&Units_SetupTransportTrail)>(0x0046EEF0U);
    const auto reuse = orig_fn<decltype(&Units_SetupReusedTransportTrail)>(0x0046EF90U);
    const auto direct = orig_fn<decltype(&Units_SetupBuildingTrail)>(0x0046EDB0U);
    const auto word = [&](unsigned offset) {
        return portmaster::load_word(reinterpret_cast<const std::byte*>(unit) + offset);
    };
    auto* authored = reinterpret_cast<std::byte*>(type);
    require(portmaster::load_word(authored + 0x1B4) == 6 &&
            std::string_view(reinterpret_cast<const char*>(authored + 0x1B8)) == "impww" &&
            std::string_view(reinterpret_cast<const char*>(authored + 0x1F8)) == "fglp",
            "Stock transporter source/destination table changed");
    auto* prior = Trail_AddWaypoint(trail, 0, 7, 8, 19);
    require(refused([&] { setup(unit, source); }, "resolve stock definition links") &&
            trail->head.get() == prior && !word(0x58), "Unresolved route mutated the local order");
    // The runtime owns rule linking. Populate only the resolved route words
    // in this fixture; no world lookup or gameplay callbacks are substituted.
    constexpr int route_symbols[][2]{{0, 1}, {0, 2}, {0, 3}, {4, 5}, {4, 6}, {4, 3}};
    for (int i = 0; i < 6; ++i) {
        portmaster::store_word(authored + 0x238 + 0x8C * i, memory.encode(definitions[route_symbols[i][0]]));
        portmaster::store_word(authored + 0x23C + 0x8C * i, memory.encode(definitions[route_symbols[i][1]]));
    }
    auto* rig = Units_NewAt(rig_type, 0, 92, 16, 15);
    require(!setup(rig, source) && rig->local_trail && !rig->local_trail->head,
            "No-route stock rig unexpectedly received waypoints");
    require(refused([&] { setup(unit, source); }, "Build_FindNearestSuitableOneOfType") &&
            refused([&] { reuse(unit, source); }, "Build_BuildingWithBayAt") &&
            trail->head.get() == prior && prior->delay == 19 && !word(0x58), "Missing world lookup mutated the trail");

    direct(unit, source, destination);
    auto* from = trail->head.get();
    auto* to = trail->tail.get();
    require(unit->local_trail.get() == trail && from && to && from->next.get() == to && to->previous.get() == from &&
            from->x == 11 && from->y == 13 && to->x == 24 && to->y == 26 &&
            !from->action && !from->delay && !to->action && !to->delay &&
            word(0x58) == 9 && word(0x68) == 1 && word(0x6C) == memory.encode(trail) && word(0x70) == memory.encode(from) &&
            Trail_FindWaypoint(trail, 7, 8) == nullptr && BuildId_Ptr(&unit->building_handle_168) == source,
            "Known endpoints did not publish two stock Move waypoints, the order, and the unchanged association");
    auto* actor = reinterpret_cast<std::byte*>(unit);
    portmaster::store_word(actor + 0x188, 1); // In-flight lower movement defers stock stop.
    direct(unit, destination, source);
    require(unit->local_trail.get() == trail && trail->head->x == 24 && trail->head->y == 26 &&
            trail->tail->x == 11 && trail->tail->y == 13 && trail->head->next.get() == trail->tail.get() &&
            trail->tail->previous.get() == trail->head.get() && word(0x58) == 9 &&
            word(0x70) == memory.encode(trail->head.get()) && word(0x188) == 1 && word(0x18C) == 1,
            "Live replacement did not rebuild the trail and defer stop until the in-flight step finishes");
    portmaster::store_word(actor + 0x188, 0);
    portmaster::store_word(actor + 0x18C, 0);
    BuildId_Clear(&unit->building_handle_168);
    Units_RetirePlacedActor(rig);
    Units_RetirePlacedActor(unit);
    require(!unit->local_trail && !word(0x70), "Retirement left a borrowed trail reference");
    Trail_Close();
    Units_FlushAvailList();
    Parts_FlushAvailList();
    Build_Free(source);
    Build_Free(destination);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform platform(argv[1]);
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    require(PackMan_Init(), "PackMan initialization failed");
    Sprite_Init();
    MLString_Init();
    require(Sound_Init(0, 0) && MLString_Open("$GAME/local/MLSTRING.CFG", 0, 1), "Stock strings or sound unavailable");
    auto& memory = platform.memory();
    auto* sprites = memory.get(LegacyRef<int>{0x0074D6A8U});
    auto* sounds = memory.get(LegacyRef<int>{0x0074D6A0U});
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("sounds", sounds), "Pack classes missing");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    Sprite_SetPackClass(sprites, sprites);
    Sound_SetPackClass(sounds, sounds);
    Sound_SetMaxCache(1024 * 1024);
    platform.bind(0x00433030U, &Sound_InitEffect);
    platform.bind(0x004C2070U, &PREREQ_Add);
    platform.bind(0x004C21A0U, &PREREQ_Remove);
    platform.bind(0x004A1E00U, &Units_SOrderFollowLocalTrail);
    install_unit_transport_trail_bindings(platform);
    install_unit_occupancy_binding(platform);
    install_fog_bindings(platform);
    install_mapgrid_bindings(platform);
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    Weapon_Init();
    MP_Teams_Init();
    Sortdisp_Init();
    Team_SetDefaults();
    Seemap_Init();
    Trail_Init();
    Build_Init();
    require(Textfile_LoadEffectTypes("$GAME/deftxt/TRNEFF.TXT", 0) &&
            Textfile_LoadDamageFile("$GAME/deftxt/DAMAGE.TXT", 0) &&
            Textfile_LoadAnimationFile("$GAME/deftxt/ANIMATE.TXT", 0) &&
            Textfile_LoadWeaponFile("$GAME/deftxt/WEAPON.TXT", 0) &&
            Textfile_LoadUnitTypes("$GAME/deftxt/UNITS.TXT", 0), "Stock unit rules unavailable");
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    check(platform);
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Build_Close();
    Sortdisp_FreeLists();
    MP_Teams_Delete();
    Units_ResetTypeRegistry();
    Parts_ResetTypeRegistry();
    Weapon_Close();
    Expl_Init();
    Anim_Init();
    Damage_Close();
    Effects_Shutdown();
    Sound_Close();
    MLString_Shutdown();
    Sprite_Done();
    PackMan_Done();
    std::puts("PASS stock transport trail creation, refusal, in-flight replacement and cleanup");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
