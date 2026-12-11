#include "ai/ai.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/buildid.h"
#include "render/effects.h"
#include "core/engine_math_state.h"
#include "world/fog.h"
#include "core/id.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "sim/prereq.h"
#include "sim/scenario_team_fields.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfovl.h"
#include "sim/unitmisc.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;
constexpr int team = 1;
void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

auto resource_totals() {
    return std::array{ScenarioTeamFields::get<0xAC>(team), ScenarioTeamFields::get<0xB0>(team),
                      ScenarioTeamFields::get<0xB4>(team)};
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    const auto word = [&](LegacyWord va) { return load_word(memory.resolve(va, 4)); };
    install_mapgrid_bindings(engine);
    install_fog_bindings(engine);
    install_build_minimap_bindings(engine);
    install_unit_construct_queue_bindings(engine);
    engine.bind(0x0047CCF0U, &Sortdisp_GetExtent);
    engine.bind(0x004C65F0U, &Build_MaybeUnFogAll);
    engine.bind(0x004754E0U, &Ovl_SetRenderType);
    engine.bind(0x00475500U, &Ovl_SetFrame);
    engine.bind(0x004898B0U, &AI_BuildingRemoveUnderConstruction);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "initialize packs");
    auto* base = memory.get(LegacyRef<int>{0x0074D6A8U});
    auto* expansion = memory.get(LegacyRef<int>{0x0074D6ACU});
    require(PackMan_RegisterClass("sprites", base) && PackMan_RegisterClass("spritesEx", expansion) &&
            PackMan_AddPackFile("$GAME\\graphics", "sprites.ftg", base) &&
            PackMan_AddPackFile("$GAME\\graphics\\barren", "sprites.ftg", base), "register stock art");
    Sprite_Init();
    Sprite_SetPackClass(base, expansion);
    Effects_Init();
    Build_Init();
    Team_SetDefaults();
    Team_ForceRelation(0, team, 4);
    Id_Reset();
    Units_InitConstructQueues();
    Seemap_Init();
    Sortdisp_Init();
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    require(Textfile_LoadOvlEffects("$GAME\\deftxt\\OVLEFF.TXT", 0), "load stock footprints");
    require(!word(0x005EB7E4U) && !word(0x005FA66CU), "cold stock scenario AI/prerequisite stage");

    auto* type = Build_NewType();
    require(type != nullptr, "allocate definition");
    // FH1 stock artwork and footprint, with controlled completion fields.
    std::strcpy(type->base_image, "NFHQT1L0.SPR");
    type->footprint = Effects_FindOvlEffect(type->base_image);
    type->overlay_sprites[0] = Sprite_Load("nfhqt1l0.spr", 0, 0);
    type->overlay_sprites[1] = Sprite_Load("tfhqt1l0.spr", 0, 0);
    type->overlay_sprites[2] = Sprite_Load("bfhqtsh0.spr", 0, 0);
    require(type->footprint && type->overlay_sprites[0] && type->overlay_sprites[1] &&
            type->overlay_sprites[2], "load real FH1 art and footprint");
    type->placement = (5U << 16) | (6U << 20);
    type->pixel_size = 120U | (144U << 12);
    type->hitpoints = 1200;
    type->prerequisite_data[0] = 8;
    type->prerequisite_data[4] = 0x11;
    type->prerequisite_data[5] = 0x27;
    type->flags = 0x840;
    type->resources[1] = {1, 150, 500, 0, 0, 0, 2, 50};
    type->resources[2].required = 100;

    type->animation_sections[1] = 1;
    bool refused = false;
    try { Build_NewAtCompleted(type, team, -1, 10, 10); }
    catch (const std::logic_error&) { refused = true; }
    require(refused && !next_id() && !word(0x005FA904U) && !word(0x0071792CU) &&
            !word(0x005E8158U) && !word(0x0061B82CU), "unsupported completion mutated world");
    type->animation_sections[1] = -1;
    const auto initial_resources = resource_totals();
    const auto minimap_before = ScenarioTeamFields::get<0x1C>(team);
    const auto constructed_before = ScenarioTeamFields::get<0x224>(team);
    auto* first = Build_NewAtCompleted(type, team, 50, 10, 10);
    BUILD_ID first_id;
    BuildId_Setup(&first_id, first);
    require(first->state_flags == 1 && first->category == 0 && first->hp == 1200 && !first->pending_hp &&
            first->resources[1].generation_timer == -1 && first->resources[1].stored == 150 &&
            first->primary && first->extra_overlay->frame == 1 &&
            first->overlays[0]->frame == 1 && first->overlays[1]->frame == 1 &&
            resource_totals() == std::array{75, 100, 75} &&
            ScenarioTeamFields::get<0x1C>(team) == minimap_before + 1 &&
            ScenarioTeamFields::get<0x224>(team) == constructed_before + 1,
            "stock completion fields, overlays, economy or statistics");
    PREREQ_Init();
    constexpr PrereqId prereq = 1; // The only definition in this probe.
    require(PREREQ_MapPrereqIdToBuildingId(prereq) == 0 && PREREQ_HowMany(prereq, team) == 1,
            "prerequisites did not seed the completed building");
    int other_x = 20, other_y = 10;
    while (!Build_CanBuildHere(type, other_x, other_y, nullptr, nullptr)) {
        if (++other_y + 6 >= map_height()) throw std::runtime_error("no second valid stock site");
    }
    auto* second = Build_NewAtCompleted(type, team, 60, other_x, other_y);
    require(!first->primary && second->primary && resource_totals() == std::array{150, 200, 75} &&
            PREREQ_HowMany(prereq, team) == 2,
            "stock primary selection did not clear existing maker");
    Build_RetireCompletedActor(first);
    require(!BuildId_Ptr(&first_id) && !Build_ID2Pointer(50) && Build_ID2Pointer(60) == second &&
            resource_totals() == std::array{75, 100, 75} && PREREQ_HowMany(prereq, team) == 1,
            "retire completed non-head building");
    Build_RetireCompletedActor(second);
    require(resource_totals() == initial_resources && ScenarioTeamFields::get<0x1C>(team) == minimap_before &&
            ScenarioTeamFields::get<0x224>(team) == constructed_before + 2 &&
            !word(0x0071792CU) && !word(0x0061B82CU) && PREREQ_HowMany(prereq, team) == 0,
            "retirement did not restore live accounting");
    PREREQ_Done();
    auto& ap_enabled = *memory.get(LegacyRef<std::uint8_t>{0x0074F161U});
    auto& ap_initialized = *memory.get(LegacyRef<int>{0x005D26BCU});
    ap_enabled = 1;
    auto* cold = Build_NewAtCompleted(type, team, 70, 10, 10);
    require(cold && !cold->primary && ap_enabled == 1, "Cold enabled AP applied non-AP primary selection");
    Build_RetireCompletedActor(cold);
    ap_initialized = 1;
    refused = false;
    try { Build_NewAtCompleted(type, team, 80, 10, 10); }
    catch (const std::logic_error&) { refused = true; }
    require(refused && !Build_ID2Pointer(80), "Live AP completion did not refuse before publication");
    ap_initialized = 0;
    ap_enabled = 0;
    Ovl_Close();
    Build_Close();
    Sortdisp_FreeLists();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Effects_Shutdown();
    Sprite_Done();
    PackMan_Done();
    std::puts("PASS closed ARM building completion, factory selection, and retirement on stock M01F");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building completion: %s\n", error.what());
    return 1;
}
