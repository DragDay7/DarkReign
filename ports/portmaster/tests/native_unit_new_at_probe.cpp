#include "render/anim.h"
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
#include "sim/parts.h"
#include "sim/prereq.h"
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

void require(bool valid, const char* detail) {
    if (!valid) throw std::runtime_error(detail);
}

void check(EnginePlatform& engine, bool expansion) {
    auto& memory = engine.memory();
    const auto word = [&](LegacyWord address) { return load_word(memory.resolve(address, 4)); };
    *memory.get(LegacyRef<int>{0x0074D704U}) = expansion;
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
            "Cannot load real definition dependencies");
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> file(
        Textfile_Open(expansion ? "$GAME/DEFTXTEX/UNITS.TXT" : "$GAME/DEFTXT/UNITS.TXT", 0), Textfile_Close);
    char token[64]{};
    require(file && Textfile_NextToken(file.get(), token, sizeof(token)) &&
            std::string_view(token) == "DefineUnitType" && Textfile_ParseUnitType(file.get()),
            "Cannot parse the first stock unit definition");
    auto* rig = Units_FindType("FGConstructionCrew");
    require(rig && Units_UnitTypeCount() == 1, "Incorrect stock unit definition");
    Map_LoadTerrainLayer(expansion ? "dark\\scenario\\FIXED\\FGX1\\FGX1.map" :
                                    "dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();

    constexpr int x = 15, y = 15, team = 0;
    constexpr auto base = ScenarioTeamFields::base;
    const auto* line = Line_GetElement(x, y, __FILE__, __LINE__);
    const auto* grid = memory.get(LegacyRef<MAPGRID_CELL>{word(word(0x005CE46CU))});
    const auto count = [&] { return ScenarioTeamFields::get<0x108>(team); };
    const auto owned = [&] { return ScenarioTeamFields::get<0x220>(team); };
    const auto read_state = [&] {
        return std::array{word(0x006441A8U), word(0x0070CB94U), word(0x007275E8U),
                          static_cast<LegacyWord>(owned())};
    };
    const auto initial = read_state();
    if (!expansion) {
        bool missing = false;
        try { Units_NewAt(rig, team, 100, x, y); }
        catch (const std::logic_error& error) {
            missing = std::string_view(error.what()) == "Missing native unit placement service: PREREQ_Add";
        }
        require(missing && read_state() == initial && !count() && !word(0x005E6EC8U),
                "Missing callback did not reject before allocation");
        engine.bind(0x004C2070U, &PREREQ_Add);
        engine.bind(0x004C21A0U, &PREREQ_Remove);
    }

    auto* reserved = Units_AllocateActorStorage();
    std::array<std::byte, sizeof(UNIT)> bytes{};
    std::memcpy(bytes.data(), reserved, bytes.size());
    bool fog_refused = false;
    try { Units_NewAtKeepPtr(reserved, rig, team, 100, x, y); }
    catch (const std::logic_error& error) {
        fog_refused = std::string_view(error.what()) == "Fog is not initialized";
    }
    require(fog_refused && !std::memcmp(bytes.data(), reserved, bytes.size()) && read_state() == initial &&
            !count() && !word(base + 0xE0) && !word(base + 0xF0) && !load_word(line->pad_0x00) &&
            !grid->unit_counts[team] && !word(0x0061B82CU),
            "Failed stock construction did not unwind its resource and publication state");

    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    auto* unit = Units_NewAt(rig, team, 100, x, y);
    require(unit->hp == 100 && unit->category == 3 && unit->map_level == 1 &&
            unit->pixel_x == x * 24 && (unit->flags & unit_on_map) && unit->primary_part && unit->element &&
            word(base + 0xF0) == memory.encode(unit) && !word(base + 0xE0) && count() == 1 &&
            load_word(line->pad_0x00) == memory.encode(unit) && grid->unit_heads[team].get() == unit &&
            Units_IdToUnitPtr(100, team) == unit && !Units_IdToUnitPtrOffMap(100, team) && Fog_Visible(x, y, team),
            "Stock construction did not publish genuine world state");
    const auto placed = read_state();
    bool occupied = false;
    try { Units_NewAtKeepPtr(reserved, rig, team, 200, x, y); }
    catch (const std::logic_error& error) {
        occupied = std::string_view(error.what()) == "Unit map level is already occupied";
    }
    require(occupied && read_state() == placed && count() == 1 &&
            !std::memcmp(bytes.data(), reserved, bytes.size()), "Occupied tile consumed a reservation or IDs");
    Units_NewAtKeepPtr(reserved, rig, team, 200, x - 1, y);
    require(Units_IdToUnitPtr(200, team) == reserved && count() == 2 && grid->unit_counts[team] == 2,
            "KeepPtr did not preserve caller pointer or publish the category chain");
    Units_RetirePlacedActor(unit);
    require(!Units_IdToUnitPtr(100, team) && count() == 1 && !load_word(line->pad_0x00),
            "Retirement did not remove non-head world membership");
    Units_RetirePlacedActor(reserved);
    require(!Units_IdToUnitPtr(200, team) && !count() && !grid->unit_counts[team] &&
            !grid->unit_heads[team].get() && !Fog_Visible(x, y, team) && !word(0x0061B82CU),
            "Retirement retained TEAM, Mapgrid or Fog ownership");
    Units_FlushAvailList();
    Parts_FlushAvailList();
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
    std::printf("PASS %s stock rig: NewAt, KeepPtr, real world enrollment, rollback and retirement\n",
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
    auto* sprites = engine.memory().get(LegacyRef<int>{0x0074D6A8U});
    auto* sprites_ex = engine.memory().get(LegacyRef<int>{0x0074D6ACU});
    auto* sounds = engine.memory().get(LegacyRef<int>{0x0074D6A0U});
    auto* sounds_ex = engine.memory().get(LegacyRef<int>{0x0074D6A4U});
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
