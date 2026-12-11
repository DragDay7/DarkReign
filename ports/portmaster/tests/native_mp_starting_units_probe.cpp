#include "render/anim.h"
#include "world/cre.h"
#include "sim/damage.h"
#include "render/effect_records.h"
#include "render/effects.h"
#include "core/engine_math_state.h"
#include "render/expl.h"
#include "world/fog.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "io/packman.h"
#include "sim/parts.h"
#include "sim/prereq.h"
#include "core/random.h"
#include "sim/scenario_team_fields.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "render/trail.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool result, const char* detail) {
    if (!result) throw std::runtime_error(detail);
}

template<class T>
T& global(EnginePlatform& engine, LegacyWord word) { return *engine.memory().get(LegacyRef<T>{word}); }

void set_start(EnginePlatform& engine, int team, int side, int x, int y) {
    global<int>(engine, 0x00731600U + team * 4) = side;
    ScenarioTeamFields::get<ScenarioTeamFields::start_x>(team) = x * 24;
    ScenarioTeamFields::get<ScenarioTeamFields::start_y>(team) = y * 24;
}

int draw_axis(std::uint32_t& seed, int center, int extent) {
    int value;
    do {
        seed = Random_Rand(seed);
        value = center + static_cast<int>(seed % 10) - 5;
    } while (value <= 0 || value >= extent);
    return value;
}

void check(EnginePlatform& engine, bool expansion) {
    global<int>(engine, 0x0074D704U) = expansion;
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    MP_Teams_Init();
    Trail_Init();
    Seemap_Init();
    Sortdisp_Init();
    Team_SetDefaults();
    require(Textfile_LoadDamageFile(expansion ? "$GAME/DEFTXTEX/DAMAGE.TXT" : "$GAME/DEFTXT/DAMAGE.TXT", 0) &&
            Textfile_LoadEffectTypes(expansion ? "$GAME/DEFTXTEX/TRNEFF.TXT" : "$GAME/DEFTXT/TRNEFF.TXT", 0) &&
            Textfile_LoadAnimationFile(expansion ? "$GAME/DEFTXTEX/ANIMATE.TXT" : "$GAME/DEFTXT/ANIMATE.TXT", 0),
            "Stock definition dependencies did not load");
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> file(
        Textfile_Open(expansion ? "$GAME/DEFTXTEX/UNITS.TXT" : "$GAME/DEFTXT/UNITS.TXT", 0), Textfile_Close);
    char token[64]{};
    require(file && Textfile_NextToken(file.get(), token, sizeof(token)) &&
            std::string_view(token) == "DefineUnitType" && Textfile_ParseUnitType(file.get()),
            "Stock construction rig definition did not load");
    auto* rig = Units_FindType("FGConstructionCrew");
    require(rig != nullptr, "Missing stock construction rig");
    const auto effect_word = load_word(reinterpret_cast<const std::byte*>(rig) + 0xEC);
    const auto mobility = global<EFFECT_TYPE>(engine, effect_word).index;
    const auto* map = expansion ? "dark\\scenario\\FIXED\\FGX1\\FGX1.map" : "dark\\scenario\\FIXED\\M01F\\M01F.map";
    Map_LoadTerrainLayer(map);
    std::strcpy(reinterpret_cast<char*>(engine.memory().resolve(0x0074EA24U, std::strlen(map) + 1)), map);
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    for (int team = 0; team < ScenarioTeamFields::count; ++team) set_start(engine, team, -1, 0, 0);
    set_start(engine, 0, 5, 15, 15);
    require(MP_Teams_Place_Starting_Units(0) == -1, "Absent starting list did not return -1");
    MP_Teams_Add_Starting_Unit_Type(5, rig, 2);
    require(MP_Teams_GetStartingUnitCount(5, rig) == 2, "Fixture starting list differs");

    auto& enabled = global<std::uint8_t>(engine, 0x0074F177U);
    auto& skirmish = global<int>(engine, 0x0074F294U);
    auto& multiplayer = global<int>(engine, 0x0060F4F4U);
    auto& team_type = ScenarioTeamFields::get<ScenarioTeamFields::type>(0);
    const auto count = [] { return ScenarioTeamFields::get<0x108>(0); };
    std::uint32_t seed = 0x12345678U;
    Random_SyncInit(seed);
    const int initial_id = next_id();
    enabled = skirmish = multiplayer = team_type = 0;
    MP_Teams_Place_All_Teams_Default_Starting_Units();
    require(!count() && random_sync_seed() == seed, "Disabled stock campaign gate consumed RNG or placed units");
    enabled = skirmish = 1;
    MP_Teams_Place_All_Teams_Default_Starting_Units();
    skirmish = 0;
    multiplayer = 1;
    MP_Teams_Place_All_Teams_Default_Starting_Units();
    require(!count() && random_sync_seed() == seed, "Multiplayer or skirmish did not filter disabled team");
    multiplayer = 0;
    bool refused = false;
    if (!expansion) {
        try { MP_Teams_Place_Starting_Units(0); }
        catch (const std::logic_error& error) { refused = std::string_view(error.what()).ends_with("PREREQ_Add"); }
        require(refused && !count() && random_sync_seed() == seed && next_id() == initial_id,
                "Unbound placement service was not rejected before RNG or actor changes");
        engine.bind(0x004C2070U, &PREREQ_Add);
        engine.bind(0x004C21A0U, &PREREQ_Remove);
    }
    refused = false;
    try { MP_Teams_Place_Starting_Units(0); } catch (const std::out_of_range&) { refused = true; }
    require(refused && !count() && random_sync_seed() == seed && next_id() == initial_id,
            "Missing CRE was not rejected before RNG or actor changes");
    CRE_Init();
    set_start(engine, 1, 5, map_width() + 6, 15);
    refused = false;
    try { MP_Teams_Place_All_Teams_Default_Starting_Units(); } catch (const std::out_of_range&) { refused = true; }
    require(refused && !count() && random_sync_seed() == seed && next_id() == initial_id,
            "Impossible later team changed RNG or earlier actor placement");
    set_start(engine, 1, -1, 0, 0);

    struct Point { int x{}, y{}; };
    std::array<Point, 2> positions{};
    // The reference sampler uses stock RNG arithmetic without altering live RNG.
    for (int actor = 0; actor < 2; ++actor) {
        const auto previous = actor ? positions[actor - 1] : Point{};
        for (int attempt = 0; attempt < 100; ++attempt) {
            const auto x = draw_axis(seed, 15, map_width());
            const auto y = draw_axis(seed, 15, map_height());
            if ((x != previous.x || y != previous.y) && CRE_X_Y_Valid_For_Mobility(mobility, x, y)) {
                positions[actor] = {x, y};
                break;
            }
        }
        require(positions[actor].x >= 1 && positions[actor].y >= 1, "Stock map window has no suitable tile");
        if (rig->flags & 0x40000000U) seed = Random_Rand(seed);
    }
    MP_Teams_Place_All_Teams_Default_Starting_Units();
    auto* first = Units_IdToUnitPtr(initial_id, 0);
    auto* second = Units_IdToUnitPtr(initial_id + rig->part_count + 1, 0);
    require(first && second && count() == 2 && next_id() == initial_id + 2 * (rig->part_count + 1) &&
                random_sync_seed() == seed && first->tile_x == positions[0].x && first->tile_y == positions[0].y &&
                second->tile_x == positions[1].x && second->tile_y == positions[1].y &&
                Units_UnitAtMapLevel(rig->map_level, first->tile_x, first->tile_y) == first &&
                Fog_Visible(second->tile_x, second->tile_y, 0),
            "Default starting placement did not match stock RNG/CRE and world enrollment");
    Units_RetirePlacedActor(second);
    Units_RetirePlacedActor(first);

    auto* blocker = Units_NewAt(rig, 0, -1, 1, 1);
    set_start(engine, 0, 5, -3, -3); // Only tile (1, 1) can pass both axis bounds.
    const int exhausted_id = next_id();
    seed = random_sync_seed();
    for (int attempt = 0; attempt < 100; ++attempt) {
        require(draw_axis(seed, -3, map_width()) == 1 && draw_axis(seed, -3, map_height()) == 1,
                "Edge rejection sampler found an impossible tile");
    }
    MP_Teams_Place_Unit(0, rig);
    require(count() == 1 && next_id() == exhausted_id && random_sync_seed() == seed,
            "Occupied attempt budget or stock per-axis resampling differs");
    Units_RetirePlacedActor(blocker);
    set_start(engine, 0, 5, 15, 15);
    require(MP_Teams_Place_Starting_Units(0) == 0 && count() == 2, "Direct starting list did not return 0");
    for (int i = 0; i < 2; ++i)
        Units_RetirePlacedActor(Units_IdToUnitPtr(exhausted_id + i * (rig->part_count + 1), 0));

    Units_FlushAvailList();
    Parts_FlushAvailList();
    CRE_Shutdown();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Sortdisp_FreeLists();
    Trail_Close();
    MP_Teams_Delete();
    Units_ResetTypeRegistry();
    Parts_ResetTypeRegistry();
    Expl_Init();
    Anim_Init();
    Effects_Shutdown();
    Damage_Close();
    Sound_ClearInitialisedEffects();
    std::printf("PASS %s stock starting units: CRE, synced placement, filters and attempt budget\n",
                expansion ? "Expansion" : "Original");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init() && Sound_Init(0, 0), "Cannot initialize stock asset services");
    Sprite_Init();
    MLString_Init();
    require(MLString_Open("$GAME/LOCAL/MLSTRING.CFG", 0, 1), "Cannot load stock localization");
    auto* sprites = &global<int>(engine, 0x0074D6A8U);
    auto* sprites_ex = &global<int>(engine, 0x0074D6ACU);
    auto* sounds = &global<int>(engine, 0x0074D6A0U);
    auto* sounds_ex = &global<int>(engine, 0x0074D6A4U);
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("spritesEx", sprites_ex) &&
            PackMan_RegisterClass("sounds", sounds) && PackMan_RegisterClass("soundsEx", sounds_ex),
            "Cannot register archive classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    set_packman_edition(true);
    PackMan_AddConfig("$GAME", "PackmnEx.cfg");
    Sprite_SetPackClass(sprites, sprites_ex);
    Sound_SetPackClass(sounds, sounds_ex);
    Sound_SetMaxCache(1024 * 1024);
    engine.bind(0x00433030U, &Sound_InitEffect);
    install_fog_bindings(engine);
    install_mapgrid_bindings(engine);
    install_unit_occupancy_binding(engine);
    check(engine, false);
    check(engine, true);
    MLString_Shutdown();
    Sprite_Done();
    Sound_Close();
    PackMan_Done();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
