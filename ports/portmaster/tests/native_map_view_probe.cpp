#include "render/anim.h"
#include "ai/ai.h"
#include "ai/ai_match.h"
#include "ai/ai_team.h"
#include "ai/aibuild.h"
#include "render/backbuf.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "world/cre.h"
#include "sim/damage.h"
#include "render/display.h"
#include "render/effects.h"
#include "core/engine_math_state.h"
#include "sim/endcond.h"
#include "render/expl.h"
#include "engine_platform.h"
#include "world/fog.h"
#include "audio/gamemsg.h"
#include "core/genllist.h"
#include "ui/igidisp.h"
#include "core/id.h"
#include "render/graph.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "render/ovl.h"
#include "world/path.h"
#include "world/pathsrch.h"
#include "sim/parts.h"
#include "sim/prereq.h"
#include "world/region.h"
#include "world/region_record.h"
#include "core/random.h"
#include "sim/scenario_team_fields.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "sim/special_forces_record.h"
#include "world/stratmap.h"
#include "shell_session.h"
#include "tactics_setup.h"
#include "world/terrain.h"
#include "io/tfgen.h"
#include "io/tfendcnd.h"
#include "io/tfparse.h"
#include "io/tfscen.h"
#include "world/tile.h"
#include "render/trail.h"
#include "render/video.h"
#include "sim/unit_actor_record.h"
#include "sim/unitact.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"
#include "sim/weapon.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <functional>
#include <numeric>
#include <string>
#include <unordered_set>
#include <vector>

namespace {
using namespace dk;
constexpr int width = 448, height = 448, top = 32;
constexpr std::uint8_t sentinel = 255;
std::string loaded_definition;

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

int load_general(const char* path, int packed) {
    const auto loaded = Textfile_LoadGeneral(path, packed);
    if (loaded) loaded_definition = path;
    return loaded;
}

std::vector<std::uint8_t> draw() {
    auto* frame = Backbuf_GetBackbuffer();
    auto* pixels = frame->pixels.get();
    std::fill_n(pixels, frame->width * frame->height, sentinel);
    for (int attempt = 0; attempt < 12; ++attempt) {
        Map_DisplayMapView();
        if (Map_ReadyToDraw()) break;
    }
    require(Map_ReadyToDraw(), "Stock draw budget did not fill the map view");
    std::vector<std::uint8_t> view(width * height);
    for (int y = 0; y < top + height; ++y) {
        const auto* row = pixels + y * frame->width;
        if (y >= top) std::copy_n(row, width, view.data() + (y - top) * width);
        require(std::all_of(row + (y < top ? 0 : width), row + frame->width,
                            [](auto value) { return value == sentinel; }),
                "Map ring copy escaped the stock viewport");
    }
    const auto [low, high] = std::minmax_element(view.begin(), view.end());
    require(*low != *high && *high != sentinel, "Terrain view is uniform or contains unwritten pixels");
    const auto before = Video_PresentedFrames();
    Graph_PageUpdate();
    require(Video_PresentedFrames() > before, "Terrain frame did not reach a GL swap");
    return view;
}

void check_map_effect_run() {
    constexpr int y = 8;
    int x = 8;
    const auto cell = [y](int col) { return Line_GetElement(col, y, __FILE__, __LINE__); };
    while (x + 1 < map_width() && (cell(x)->tile_variants & 15U) == 0) ++x;
    require(x + 1 < map_width(), "No stock nonzero texture for the effect-run test");
    require((cell(x)->height_word & 0x3E0U) == 0x3E0U, "Expected a stock tile with no overlay effect");
    const auto before = cell(x)->height_word;
    std::array<std::uint8_t, 10> runs{};
    for (int i = 0; i < 10; ++i) runs[i] = cell(x - 8 + i)->effect_run;
    const auto set_effects = orig_fn<decltype(&Map_SetEffects)>(0x0043C450U);
    set_effects(x, y, 5);
    require(cell(x)->height_word == ((before & ~0x3E0U) | (5U << 5)), "Map effect changed the altitude bits");
    for (int i = 0; i < 10; ++i) {
        const unsigned change = i >= 1 && i <= 8 ? 1U << (8 - i) : 0U;
        require(cell(x - 8 + i)->effect_run == (runs[i] | change), "Stock effect-run update differs");
    }
    set_effects(x, y, 31);
    require(cell(x)->height_word == before, "Clearing map effects did not restore the tile");
    for (int i = 0; i < 10; ++i)
        require(cell(x - 8 + i)->effect_run == runs[i], "Clearing map effects did not restore the run");
}

void check_stock_overlay_placement(TextfileParser* parser, bool expansion, bool solo) {
    Id_Reset();
    char token[64]{};
    while (Textfile_NextToken(parser, token, sizeof(token)) && std::string_view(token) != "AddThingAt") {}
    require(std::string_view(token) == "AddThingAt", "First stock AddThingAt was not found");
    const auto command = *parser;
    auto& memory = portmaster::EnginePlatform::current().memory();
    const auto& head = *memory.get(portmaster::LegacyRef<portmaster::LegacyRef<OVERLAY>>{0x005E8158U});
    const auto effect_state = [] {
        std::vector<unsigned> state;
        for (int y = 0; y < map_height(); ++y)
            for (int x = 0; x < map_width(); ++x) {
                const auto& cell = *Line_GetElement(x, y, __FILE__, __LINE__);
                state.push_back(cell.height_word | (static_cast<unsigned>(cell.effect_run) << 16));
            }
        return state;
    };
    const auto before = effect_state();
    const auto reject = [&](std::string_view reason) {
        bool rejected = false;
        try {
            Textfile_ParseAddThingAt(parser, 1);
        } catch (const std::logic_error& error) {
            rejected = std::string_view(error.what()).find(reason) != std::string_view::npos;
        }
        *parser = command;
        require(rejected && !head && next_id() == 0 && effect_state() == before,
                "Stock overlay placement failure leaked IDs, actor state, or terrain effects");
    };
    reject("Display layers");
    Sortdisp_Init();
    struct Cleanup {
        ~Cleanup() { Ovl_DeleteAllOverlays(); Sortdisp_FreeLists(); }
    } cleanup;
    auto& live_buildings = *memory.get(portmaster::LegacyRef<int>{0x00717920U});
    live_buildings = 1;
    try {
        reject("Invalid live building count");
    } catch (...) {
        live_buildings = 0;
        throw;
    }
    live_buildings = 0;

    Fog_Done();
    Fog_InitTerrainState("$GAME/graphics/fogtile.fog", 0, 1);
    require(Textfile_ParseAddThingAt(parser, 1), "Stock AddThingAt did not retry");
    const auto* actor = memory.get(head);
    require(actor && actor->element && actor->owner_id == (solo ? 537 : expansion ? 6792 : 3144) &&
            actor->type == Ovl_FindType(solo ? "tree5" : expansion ? "tree3" : "tree4") &&
            actor->tile_x == (solo ? 75 : expansion ? 21 : 32) && actor->tile_y == (solo ? 2 : expansion ? 74 : 30),
            "First stock AddThingAt did not publish its original overlay actor");
    auto* primary = memory.get(actor->element);
    auto* shadow = memory.get(actor->secondary_element);
    require(actor->hidden && !Sortdisp_CheckOn(primary) && shadow && !Sortdisp_CheckOn(shadow),
            "The stock no-shroud fog state must start with the overlay hidden");
    Ovl_MakeAllOverlaysVisible();
    require(Sortdisp_CheckOn(primary) && Sortdisp_CheckOn(shadow) &&
            !Fog_Visible(actor->tile_x, actor->tile_y, 0), "Overlay reveal changed global fog or omitted a layer");
    Fog_Done();
    Fog_InitTerrainState("$GAME/graphics/fogtile.fog", 0, 0);
    Map_JumpScroll(actor->tile_x * 24 - 220, actor->tile_y * 24 - 220);
    draw();
    auto* frame = Backbuf_GetBackbuffer();
    auto* pixels = frame->pixels.get();
    auto* const end = pixels + frame->width * frame->height;
    std::vector<std::uint8_t> pass(pixels, end);
    const auto count_changes = [&](unsigned layer) {
        Map_DrawSortedActorLayer(layer);
        const auto changed = std::inner_product(pass.begin(), pass.end(), pixels, 0U, std::plus<>(), std::not_equal_to<>());
        std::copy(pixels, end, pass.begin());
        return changed;
    };
    const auto layer = static_cast<unsigned>(Ovl_TypeAt(actor->type)->display_layer);
    const auto low = count_changes(std::min(1U, layer));
    const auto high = layer == 1 ? 0 : count_changes(std::max(1U, layer));
    require(low > 0 && (layer == 1 || high > 0), "A stock overlay layer did not change map-view pixels");
    const auto presented = Video_PresentedFrames();
    Graph_PageUpdate();
    require(Video_PresentedFrames() > presented, "Stock overlay frame did not reach a GL swap");
    std::printf("Stock SCN overlay %d changed %u and %u indexed pixels in stock layer order\n", actor->owner_id, low, high);
}

void check_map(const char* name, const char* terrain, const char* filename, bool expansion, bool solo = false) {
    Tactics_ApplyScenarioEdition(expansion);
    Tactics_SetTerrainName(terrain);
    Tactics_SetScenarioDir(solo ? 2 : 0);
    Tactics_SetScenarioName(name);
    Tactics_LoadPackConfigFiles();
    char localized[256]{};
    if (expansion)
        require(MLString_KeyLookup("MSG_LITTLETIMELEFT", localized, sizeof(localized), 0),
                "Expansion localization was not loaded");
    if (!expansion && !solo) {
        Tactics_SetScenarioName("BADOVL");
        bool syntax_error = false;
        try {
            Tactics_LoadScenarioEffectDefinitions(nullptr);
        } catch (const std::runtime_error& error) {
            const std::string_view message(error.what());
            if (message.find("BADOVL") == std::string_view::npos ||
                (message.find(".add:") == std::string_view::npos &&
                 message.find(".ADD:") == std::string_view::npos)) throw;
            syntax_error = true;
        }
        require(syntax_error && !Effects_FindSymbol("Wheel") && !Effects_FindOvlEffect("nocbs1l0.spr"),
                "Malformed stock OVLEFF patch did not unwind the effect stage");
        unsigned strength = 1;
        require(Effects_GetTerrainOffense(0, 0, &strength) == -1 && strength == 0,
                "Malformed OVLEFF rollback left terrain offense rules live");
        Tactics_SetScenarioName("EMPTYOVL");
        bool empty_refused = false;
        try {
            Tactics_LoadScenarioEffectDefinitions(nullptr);
        } catch (const std::runtime_error& error) {
            empty_refused = std::string_view(error.what()).starts_with("Empty stock scenario definition ");
        }
        require(empty_refused && !Effects_FindSymbol("Wheel"),
                "A comment-only required effect definition did not fail and roll back");
        Tactics_SetScenarioName("NOTYPES");
        bool no_types = false;
        try {
            Tactics_LoadScenarioEffectDefinitions(nullptr);
        } catch (const std::runtime_error& error) {
            no_types = std::string_view(error.what()) == "TRNEFF supplied no movement effect types";
        }
        require(no_types && Effects_GetTerrainOffense(0, 0, &strength) == -1 && strength == 0,
                "A TRNEFF with only offenses did not fail and roll back");
        Tactics_SetScenarioName(name);
    }
    *reinterpret_cast<int*>(va_to_addr(0x0074F294U)) = solo;
    Tactics_PrepareScenarioTeams(0, solo ? -1 : expansion ? 3 : 0);
    *reinterpret_cast<std::uint8_t*>(va_to_addr(0x0074F172U)) = 1;
    *reinterpret_cast<std::uint8_t*>(va_to_addr(0x0074F173U)) = 1;
    const auto scenario = Textfile_LoadScenarioMap(nullptr);
    struct RulesCleanup { ~RulesCleanup() { Tactics_CloseScenarioDefinitions(); } } rules;
    struct Cleanup {
        ~Cleanup() {
            Display_ShutdownTerrainBuffer();
            Map_ReleaseLoadedMap();
            Tile_Done();
        }
    } cleanup;
    require(Fog_IsInitialized() && line_initialized() && std::string_view(scenario.terrain) == terrain,
            "The stock SCN startup did not reach map and fog initialization");
    bool active_refused = false;
    try {
        Textfile_LoadScenarioMap(nullptr);
    } catch (const std::logic_error& error) {
        active_refused = std::string_view(error.what()) == "Close the active scenario before loading a map";
    }
    require(active_refused && Fog_IsInitialized() && GameMsg_HasState(),
            "Rejecting a second load must preserve the current scenario");
    const auto tech = *reinterpret_cast<const int*>(va_to_addr(0x0074F284U));
    require(tech == (solo ? 100 : expansion ? 60 : 0), "Stock SCN tech level differs");
    Textfile_ResetScenarioTeams();
    require(Textfile_ReadScenarioTeams(scenario.parser.get()), "Stock scenario TEAM blocks failed");
    using Team = ScenarioTeamFields;
    if (solo) {
        for (int team = 0; team < Team::count; ++team)
            require(Team::get<Team::group>(team) == team && Team::get<Team::credits>(team) == 15000 &&
                    Team::get<Team::cpu>(team) == 0, "Stock solo team rules differ");
        char token[64]{};
        require(Team::get<Team::start_x>(0) == 569 && Team::get<Team::start_y>(0) == 201 &&
                Team::get<Team::start_x>(1) == 1697 && Team::get<Team::start_y>(1) == 2122 &&
                Textfile_ParseSetDefaultTeam(scenario.parser.get(), 0) &&
                Textfile_PeekNextToken(scenario.parser.get(), token, sizeof(token)) &&
                std::string_view(token) == "PutUnitAt", "Solo setup did not reach stock actor placement");
    } else {
        const auto& ends = *portmaster::EnginePlatform::current().memory().get(
            portmaster::LegacyRef<StoredData<char>[9]>{0x00717A90U});
        require(ends[0] && std::string_view(ends[0].get()) == (expansion ? "Fgx1p.end" : "M01fp.end") &&
                Team::get<Team::side>(0) == (expansion ? 3 : 0) &&
                Team::get<Team::side>(1) == (expansion ? 5 : 1) &&
                Team::get<Team::side>(5) == (expansion ? 4 : 2) &&
                AI_FSMGetName(1, 0) &&
                std::string_view(AI_FSMGetName(1, 0)) == (expansion ? "Fgx1sh.fsm" : "M01f.fsm"),
                "Stock campaign sides, preserved human faction, or script names differ");
    }
    {
        char token[64]{};
        while (Textfile_NextToken(scenario.parser.get(), token, sizeof(token))) {
            const std::string_view command(token);
            if (command == "PutUnitAt") break;
            if (command == "SetDefaultTeam")
                require(Textfile_ParseSetDefaultTeam(scenario.parser.get(), 1), "Stock unit team did not parse");
        }
        require(std::string_view(token) == "PutUnitAt", "Stock unit placement directive not found");
        Trail_Init();
        Seemap_Init();
        Sortdisp_Init();
        struct ActorCleanup {
            UNIT* actor{};
            ~ActorCleanup() {
                if (actor) Units_RetirePlacedActor(actor);
                Units_FlushAvailList();
                Parts_FlushAvailList();
                Sortdisp_FreeLists();
                Trail_Close();
            }
        } actor_cleanup;
        const int id = solo ? 14 : expansion ? 4485 : 105;
        const int team = solo || expansion ? 0 : 1;
        const int x = solo ? 26 : expansion ? 111 : 15;
        const int y = solo ? 8 : expansion ? 107 : 3;
        require(Textfile_ParsePutUnitAt(scenario.parser.get(), 1, 0), "Stock PutUnitAt did not parse");
        auto* actor = actor_cleanup.actor = Units_IdToUnitPtr(id, team);
        require(actor && actor->primary_part && actor->tile_x == x && actor->tile_y == y &&
                Units_UnitAtMapLevel(actor->map_level, x, y) == actor, "Stock PutUnitAt did not enroll the expected actor");
        const auto level = actor->map_level;
        Units_RetirePlacedActor(actor);
        actor_cleanup.actor = nullptr;
        require(!Units_IdToUnitPtr(id, team) && !Units_UnitAtMapLevel(level, x, y),
                "Stock SCN unit retirement left TEAM or tile state");
        std::printf("Stock PutUnitAt %d enrolled and retired at (%d,%d)\n", id, x, y);
    }
    auto building_parser = *scenario.parser;
    char building_token[64]{};
    while (Textfile_NextToken(&building_parser, building_token, sizeof(building_token))) {
        const std::string_view command_name(building_token);
        if (command_name == "AddBuildingAt") break;
        if (command_name == "SetDefaultTeam")
            require(Textfile_ParseSetDefaultTeam(&building_parser, 1), "Stock building team did not parse");
    }
    require(std::string_view(building_token) == "AddBuildingAt", "Stock building placement directive not found");
    const auto before_building = next_id();
    bool missing_building = false;
    try {
        Textfile_ParseAddBuildingAt(&building_parser, 1, 0);
    } catch (const std::logic_error& error) {
        missing_building = std::string_view(error.what()) == "AddBuildingAt: native Build_NewAtCompleted is not bound";
    }
    require(missing_building && next_id() == before_building,
            "Stock building placement did not stop before the unported constructor");
    require(GameMsg_SymToData("MSG_SEISMICDETECT") && !!GameMsg_SymToData("MSG_FLAGMAP") == expansion,
            "Stock message definitions chose the wrong edition");
    if (expansion) {
        const auto* warning = GameMsg_SymToData("MSG_LITTLETIMELEFT");
        require(warning && std::string_view(warning->text) == localized &&
                std::string_view(localized) == "We've been detected! Satalite Arrays are powering up.",
                "The stock Expansion mission message was not localized");
    }
    const auto* retained = GameMsg_SymToData("MSG_SEISMICDETECT");
    bool fresh_only = false;
    try {
        Tactics_LoadScenarioMessageDefinitions();
    } catch (const std::logic_error&) {
        fresh_only = true;
    }
    require(fresh_only && GameMsg_SymToData("MSG_SEISMICDETECT") == retained,
            "A second message load must refuse before mutating existing records");
    require(Effects_FindSymbol("Wheel") && Effects_FindOvlEffect("NOCBS1L0.SPR") &&
            !!Effects_FindOvlEffect("n0hal1l0.spr") == expansion,
            "Stock scenario effect staging chose the wrong edition");
    unsigned strength{};
    require(Effects_GetTerrainOffense(0, 0, &strength) == 250 && strength == 10,
            "Stock terrain offenses were not restored");
    if (expansion) {
        const auto* footprint = Effects_FindOvlEffect("n0rad1l0.spr");
        require(footprint && footprint->width == 4 && footprint->height == 5,
                "FGX1 scenario-local OVLEFF footprint did not take precedence");
    }
    require(Anim_AnimTypeCount() == (expansion ? 257 : 244) && Expl_FindType("bridge2_explosion"),
            "Stock scenario ANIMATE staging did not complete");
    const auto* offense_count = reinterpret_cast<const int*>(va_to_addr(0x0072FF10U));
    const auto* defense_count = reinterpret_cast<const int*>(va_to_addr(0x00730330U));
    require(*offense_count == (expansion ? 29 : 27) && *defense_count == (expansion ? 12 : 11),
            "Stock scenario damage staging chose the wrong edition");
    const auto* railgun = Weapon_FindType("RailGun");
    const auto* weapon_count = reinterpret_cast<const int*>(va_to_addr(0x005D9624U));
    require(*weapon_count == (expansion ? 52 : 42) && railgun &&
            railgun->offense.category == Damage_GetOffensiveClass(Damage_StringToOffense("E1")) &&
            railgun->offense.base == 11 && railgun->offense.radius == 8 &&
            railgun->animation.get() == Anim_FindType("eorgnpr5_animation") &&
            railgun->animation && railgun->animation->sprite &&
            railgun->explosion.get() == Expl_FindType("eorgnex2_explosion") &&
            railgun->launch_sound.asset && railgun->launch_sound.volume == 127,
            "Stock RailGun definition, references, or weapon count differ");
    const auto* mercenary = Units_SymToTypePtr("FGMercenary");
    require(Units_UnitTypeCount() == (expansion ? 175 : 112) && mercenary &&
            mercenary->part_count > 0 && mercenary->part_types[0] &&
            mercenary->part_types[0]->weapon_count > 0 &&
            mercenary->part_types[0]->weapons[0].type.get() == railgun,
            "Stock FGMercenary definition or RailGun part relation differs");
    require(Ovl_NrTypes() == 48 && Ovl_FindType("watercrater") >= 0, "Stock overlay definitions did not complete");
    const auto* fpd = Build_FindType("fpd");
    const auto* building_count = reinterpret_cast<const int*>(va_to_addr(0x0071791CU));
    require(*building_count == (expansion ? 178 : 120) && fpd, "Stock building definition count differs");
    if (expansion)
        require(fpd->hitpoints == 2000 && fpd->footprint &&
                fpd->footprint->width == 4 && fpd->footprint->height == 5,
                "FGX1 duplicate fpd did not replace the earlier definition");
    const int fg_factory = Build_TypeIndex("fu2"), imp_factory = Build_TypeIndex("iu2");
    require(fg_factory >= 0 && imp_factory >= 0 &&
            MP_Teams_Get_Equivalent_Building_Type(fg_factory, 1) == imp_factory,
            "Building equivalence did not resolve to stock faction slot 1");
    auto& memory = portmaster::EnginePlatform::current().memory();
    auto* rule = memory.resolve(0x00717924U, 4);
    portmaster::store_word(rule, 0xabcdef12U);
    bool refused = false;
    try {
        Tactics_DoTextFile("GENERAL.TXT", 0, +[](const char*, int) { return 0; });
    } catch (const std::runtime_error& error) {
        refused = std::string_view(error.what()).starts_with("Cannot parse stock scenario definition");
    }
    require(refused && portmaster::load_word(rule) == 0xabcdef12U,
            "A present but rejected definition was treated as missing");
    loaded_definition.clear();
    Tactics_DoTextFile("GENERAL.TXT", 0, &load_general);
    std::ranges::replace(loaded_definition, '\\', '/');
    const auto expected = std::string_view(expansion ? "deftxtex" : "deftxt");
    auto selected = std::filesystem::path(loaded_definition).parent_path().filename().string();
    for (auto& ch : selected) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    if (portmaster::load_word(rule) != 100 || selected != expected)
        throw std::runtime_error("Definition lookup selected unexpected GENERAL.TXT path: " + loaded_definition);
    const auto phase_building = portmaster::load_word(reinterpret_cast<const std::byte*>(mercenary) + 0xF50);
    const auto* ft1 = Build_FindType("ft1");
    require(ft1 && phase_building == memory.encode(ft1), "Stock FGMercenary phase-building link differs");
    Display_InitTerrainBuffer();
    Map_TurnAnimationsOff();
    Display_UseTilePalette();
    Map_JumpScroll(475, 475);
    const auto first = draw();
    constexpr int dx = 17, dy = 29;
    Map_ScrollBy(dx, dy);
    const auto second = draw();
    require(first != second, "Map panning did not change the view");
    for (int y = 0; y < height - dy; ++y)
        require(std::equal(second.data() + y * width, second.data() + y * width + width - dx,
                           first.data() + (y + dy) * width + dx),
                "Scrolled stock map is not aligned across ring-buffer wrap");
    check_map_effect_run();
    constexpr auto* footprint = "NOCBS1L0.SPR";
    require(Ovl_CanBuildHere(footprint, 10, 10, nullptr, 0),
            "Stock overlay footprint must be placeable on an unoccupied test patch");
    Ovl_GetEffects(footprint, 10, 10);
    require(!Ovl_CanBuildHere(footprint, 10, 10, nullptr, 0),
            "Stock footprint effects must block overlapping placement");
    Ovl_ReplaceEffects(footprint, 10, 10);
    require(Ovl_CanBuildHere(footprint, 10, 10, nullptr, 0),
            "Removing stock effects must allow placement again");
    check_stock_overlay_placement(scenario.parser.get(), expansion, solo);
    Map_ReleaseLoadedMap();
    Map_InitializeTerrain(Map_LoadTerrainLayer(filename));
    Mapgrid_InitRows();
    bool rejected = false;
    try {
        Map_DisplayMapView();
    } catch (const std::logic_error&) {
        rejected = true;
    }
    require(rejected && !Map_ReadyToDraw(), "A pre-fog draw must fail before touching view state");
    std::printf("%s (%s): stock SCN startup through Map_GetMap; 448x448 terrain view and GL submission%s\n",
                name, terrain, solo ? "; nine TEAM blocks parsed" : "");
}

void check_failed_map_retry() {
    Tactics_ApplyScenarioEdition(false);
    Tactics_SetScenarioDir(0);
    Tactics_SetScenarioName("BADMAP");
    bool rejected = false;
    try {
        Textfile_LoadScenarioMap(nullptr);
    } catch (const std::runtime_error& error) {
        rejected = std::string_view(error.what()).find("MAP") != std::string_view::npos;
    }
    require(rejected && !line_initialized() && !Fog_IsInitialized() && !GameMsg_HasState() &&
            !Units_UnitTypeCount() && !Build_FindType("ft1") && !Effects_TypeCount(),
            "A truncated MAP kept published scenario state");
}

void check_failed_world_retry() {
    Tactics_ApplyScenarioEdition(false);
    Tactics_SetScenarioDir(0);
    Tactics_SetScenarioName("M01F");
    auto& memory = portmaster::EnginePlatform::current().memory();
    auto& tech = *memory.get(portmaster::LegacyRef<int>{0x0074F284U});
    auto& override_tech = *memory.get(portmaster::LegacyRef<int>{0x0074F288U});
    for (int attempt = 0; attempt < 2; ++attempt) {
        Tactics_PrepareScenarioTeams(0, 0);
        const auto old_id = next_id(), old_tech = tech, old_override = override_tech;
        bool refused = false;
        try {
            Textfile_LoadInitialScenario(nullptr);
        } catch (const std::logic_error& error) {
            refused = std::string_view(error.what()) == "PutUnitAt: native Units_NewAt is not bound";
        }
        require(refused && !line_initialized() && !Fog_IsInitialized() && !GameMsg_HasState() &&
                !AI_FSMGetName(1, 0) && !Units_UnitTypeCount() && next_id() == old_id &&
                tech == old_tech && override_tech == old_override, "Early placement refusal did not unwind the world");
    }
}

unsigned placed_by_interpreter{};
unsigned attached_by_interpreter{};
unsigned buildings_by_interpreter{};
unsigned building_limit{};
bool verify_m01f_buildings{};

UNIT* place_stock_unit(UNIT_TYPE* type, int team, int id, int x, int y) {
    auto* actor = Units_NewAt(type, team, id, x, y);
    require(actor && actor->type.get() == type && Units_IdToUnitPtr(id, team) == actor &&
            Units_UnitAtMapLevel(actor->map_level, x, y) == actor, "SCN prefix placement did not publish the unit");
    ++placed_by_interpreter;
    return actor;
}

void attach_stock_trail(UNIT* actor, int direction) {
    Units_SOrderFollowLocalTrail(actor, direction);
    ++attached_by_interpreter;
}

BUILDING* place_stock_building(BUILDING_TYPE* type, int team, int id, int x, int y) {
    if (buildings_by_interpreter == building_limit) throw std::logic_error("Probe reached its stock building limit");
    constexpr int ids[]{152, 149, 146};
    constexpr int xs[]{12, 4, 5};
    constexpr int ys[]{44, 53, 39};
    const auto index = buildings_by_interpreter;
    if (verify_m01f_buildings && index < std::size(ids))
        require(id == ids[index] && x == xs[index] && y == ys[index], "Unexpected M01F building directive");
    BUILDING* building{};
    try {
        building = Build_NewAtCompleted(type, team, id, x, y);
    } catch (const std::logic_error& error) {
        throw std::logic_error("Stock building " + std::to_string(id) + " (" + type->symbol + "): " + error.what());
    }
    require(building && building->id == id &&
            building->tile_x == x && building->tile_y == y && building->minimap &&
            building->type.get() == type, "A stock building did not complete");
    ++buildings_by_interpreter;
    return building;
}

void check_placed_world_retry(const char* scenario, bool expansion, bool solo, unsigned expected_units,
                              std::string_view stop, unsigned expected_trails = 0, unsigned expected_buildings = 0) {
    Tactics_ApplyScenarioEdition(expansion);
    Tactics_SetScenarioDir(solo ? 2 : 0);
    Tactics_SetScenarioName(scenario);
    verify_m01f_buildings = std::string_view(scenario) == "M01F";
    auto& memory = portmaster::EnginePlatform::current().memory();
    const auto word = [&](unsigned address) { return portmaster::load_word(memory.resolve(address, 4)); };
    for (int attempt = 0; attempt < 2; ++attempt) {
        Tactics_PrepareScenarioTeams(0, solo ? -1 : expansion ? 3 : 0);
        const auto old_id = next_id();
        const auto old_random = random_sync_seed(), old_health = word(0x007275E8U);
        placed_by_interpreter = 0;
        attached_by_interpreter = 0;
        buildings_by_interpreter = 0;
        building_limit = expected_buildings;
        bool refused = false;
        try {
            Textfile_LoadInitialScenario(nullptr);
        } catch (const std::logic_error& error) {
            if (!std::string_view(error.what()).ends_with(stop)) throw;
            refused = true;
        }
        require(refused && placed_by_interpreter == expected_units &&
                attached_by_interpreter == expected_trails && buildings_by_interpreter == expected_buildings &&
                !line_initialized() && !word(0x0071792CU) && !word(0x005FA914U) && !word(0x005FA918U) &&
                !word(0x00730334U) &&
                !Fog_IsInitialized() && !word(0x005CE46CU) && !word(0x0061B82CU) &&
                !word(0x005DB548U) && !word(0x0070A368U) &&
                next_id() == old_id && random_sync_seed() == old_random && word(0x007275E8U) == old_health,
                "Stock SCN unit prefix did not fully unwind");
        for (int team = 0; team < ScenarioTeamFields::count; ++team) {
            const auto base = ScenarioTeamFields::base + ScenarioTeamFields::stride * static_cast<unsigned>(team);
            for (unsigned offset = 0xE0; offset < 0xF8; offset += 4)
                require(!word(base + offset), "SCN retry left a live TEAM unit chain");
            require(!ScenarioTeamFields::get<0x108>(team), "SCN retry left a TEAM unit count");
            require(!word(base + 0xF8) && !ScenarioTeamFields::get<0x224>(team),
                    "SCN retry left a TEAM building or construction statistic");
        }
    }
    std::printf("%s ordered SCN prefix: %u units, %u trail orders and %u buildings unwound twice\n",
                scenario, expected_units, expected_trails, expected_buildings);
}

void check_loaded_scripts(bool solo, bool expansion) {
    const auto state_count = [](int team, bool ai) {
        const auto* tree = Endcond_GetTree(team, ai);
        if (!tree) return 0;
        require(tree->current == 1 && tree->states, "Loaded condition tree did not retain its initial state index");
        return tree->states->count;
    };
    for (int team = 0; team < ScenarioTeamFields::count; ++team) {
        const auto type = ScenarioTeamFields::get<ScenarioTeamFields::type>(team);
        const bool fsm_expected = AI_FSMGetSetVariationName(team) || type == 1 || type == 2;
        require((state_count(team, true) > 0) == fsm_expected, "Selected stock FSM bank differs");
        const auto end_count = solo ? 0 : team == 0 ? (expansion ? 1 : 2) : expansion && team == 1 ? 6 : 0;
        require(state_count(team, false) == end_count, "Stock END state count differs");
    }
    if (!solo) {
        require(state_count(1, true) == (expansion ? 1 : 4), "Stock opening-mission FSM state count differs");
        if (expansion) require(state_count(5, true) == 4, "FGX1 Gbehave FSM state count differs");
    }
}

void check_opening_end_tick(bool expansion) {
    auto* tree = Endcond_GetTree(0, false);
    require(tree && tree->states && tree->current == 1 && !tree->unknown_0x08,
            "Opening END tree was already advanced");
    auto* states = tree->states.get();
    GLL_First(states);
    auto* first = static_cast<END_STATE*>(GLL_Get(states));
    const auto enter = orig_fn<decltype(&Endcond_EnterState)>(0x0047F840U);
    const auto snapshot = orig_fn<decltype(&Endcond_GrabCurrentState)>(0x004802E0U);
    const auto tick = orig_fn<decltype(&Endcond_CheckEndCond)>(0x00480210U);
    if (!expansion) {
        const auto initial_position = states->position;
        bool refused = false;
        try {
            orig_fn<decltype(&Endcond_InitStates)>(0x00480390U)();
        } catch (const std::logic_error& error) {
            refused = std::string_view(error.what()) == "Native condition runtime cannot start or switch AIP";
        }
        require(refused && states->position == initial_position && !tree->unknown_0x08,
                "Unavailable opening AIP did not preflight before entering campaign states");
    }
    auto& arena = portmaster::EnginePlatform::current().memory();
    auto& cursor = *arena.get(portmaster::LegacyRef<int>{0x005EA3A8U});
    auto& phase = *arena.get(portmaster::LegacyRef<int>{0x005EA3ACU});
    const auto before_cursor = cursor, before_phase = phase;
    cursor = 0;
    phase = 2;
    snapshot();
    enter(first, 0, 0);
    int selected = -1;
    require(tick(&selected) == 0 && selected == 0 && !tree->unknown_0x08 && phase == 3,
            "Opening END tree advanced on a non-dispatch tick");
    require(tick(&selected) == 0 && selected == 0 && phase == 4 && cursor == 0 &&
            tree->current == 1 && tree->unknown_0x08 == 36,
            "Opening END tree advanced a state or returned a result before objective completion");
    cursor = before_cursor;
    phase = before_phase;
}

void check_loaded_aip_profiles(std::size_t expected) {
    auto& memory = portmaster::EnginePlatform::current().memory();
    orig_fn<decltype(&AI_AIPInit)>(0x0048AFD0U)();
    orig_fn<decltype(&Endcond_LoadAIPs)>(0x00480440U)();
    std::vector<portmaster::LegacyWord> attachments;
    for (int team = 0; team < ScenarioTeamFields::count; ++team) {
        const auto type = ScenarioTeamFields::get<ScenarioTeamFields::type>(team);
        const auto* tree = Endcond_GetTree(team, true);
        if (!tree || !tree->states) continue;
        for (auto* node = tree->states->head.get(); node; node = node->next.get()) {
            const auto* state = memory.get(portmaster::LegacyRef<END_STATE>{node->data_word});
            const auto profile = portmaster::load_word(state->unknown_0x24 + 0x10);
            const bool authored = (type == 1 || type == 2) && state->unknown_0x24[0];
            require(static_cast<bool>(profile) == authored, "FSM state did not receive its selected AIP");
            if (profile) {
                require(std::find(attachments.begin(), attachments.end(), profile) == attachments.end(),
                        "Distinct FSM states shared an AIP record");
                attachments.push_back(profile);
            }
        }
    }
    const auto count = portmaster::load_word(memory.resolve(0x00718AB8U, 4));
    require(attachments.size() == expected && count == expected, "Stock FSM preload registry count differs");
    std::printf("Stock FSM preload: %zu independent authored AIPs\n", attachments.size());
}

void check_stock_team_assignment() {
    auto& memory = portmaster::EnginePlatform::current().memory();
    auto& map_root = *memory.get(portmaster::LegacyRef<StoredData<STRATEGY_MAP>>{0x005EB7E8U});
    require(!map_root, "AI strategy map should be cold before the team assignment fixture");
    const auto* tree = Endcond_GetTree(1, true);
    const auto* first = memory.get(portmaster::LegacyRef<END_STATE>{tree->states->head->data_word});
    const auto ref = portmaster::load_word(first->unknown_0x24 + 0x10);
    auto* profile = memory.get(portmaster::LegacyRef<AIP>{ref});
    require(profile != nullptr, "M01F authored opening AIP was not preloaded");
    AI_AIPSwitch(0, profile); // Stock solo human teams never receive an AI profile.
    bool refused = false;
    try { AI_AIPSwitch(1, profile); }
    catch (const std::logic_error& error) {
        refused = std::string_view(error.what()) == "AIP switch requires initialized mission AI";
    }
    require(refused && !map_root, "Cold computer AIP switch entered AI before initialization");

    AI_Match_Init();
    struct CloseMatch { ~CloseMatch() { AI_Match_Close(); } } close_match;
    map_root = Strategy_Map_New(8, 8, 8);
    {
        struct CloseStrategy {
            StoredData<STRATEGY_MAP>& root;
            ~CloseStrategy() { Strategy_Map_Delete(root.get()); root = nullptr; }
        } close_strategy{map_root};
        auto* team = AI_Team_New(map_root.get(), 1, 1);
        map_root->teams[1] = team;
        AI_Team_Assign_AIP(team, profile);
        require(team->profile.get() == profile && team->construction.has_budget && team->construction.program,
                "Stock team did not borrow the authored AIP and install its construction program");
    }
    require(!map_root && memory.allocation_size({ref}) == sizeof(AIP), "AI team retired its borrowed profile");
    std::puts("M01F stock team assignment: actual profile, strength, borrowed program and teardown");
}

void check_stock_frame() {
    const auto* headquarters = Build_ID2Pointer(152);
    require(headquarters && headquarters->overlays[0] && headquarters->overlays[0]->element,
            "Stock HQ has no published display element");
    auto& memory = portmaster::EnginePlatform::current().memory();
    auto* element = memory.get(headquarters->overlays[0]->element);
    require(Sortdisp_CheckOn(element), "Stock HQ is not visible in the opening world");
    Display_InitTerrainBuffer();
    struct CloseTerrain { ~CloseTerrain() { Display_ShutdownTerrainBuffer(); } } close_terrain;
    Map_TurnAnimationsOff();
    Display_UseTilePalette();
    Map_JumpScroll(headquarters->tile_x * 24 - 224, headquarters->tile_y * 24 - 224);
    draw();
    auto* frame = Backbuf_GetBackbuffer();
    auto* pixels = frame->pixels.get();
    const auto length = frame->width * frame->height;
    const auto layer = Sortdisp_GetLayer(element);
    const std::vector<std::uint8_t> terrain(pixels, pixels + length);
    Sortdisp_TurnOff(element);
    Map_DrawSortedActorLayer(layer);
    const std::vector<std::uint8_t> without_hq(pixels, pixels + length);
    std::copy(terrain.begin(), terrain.end(), pixels);
    Sortdisp_TurnOn(element);
    Map_DrawSortedActorLayer(layer);
    const auto changed = std::inner_product(without_hq.begin(), without_hq.end(), pixels, 0U,
                                            std::plus<>(), std::not_equal_to<>());
    require(changed, "Stock HQ did not contribute pixels to its actor layer");

    orig_fn<decltype(&IGI_InitDisp)>(0x00432280U)();
    struct CloseHUD { ~CloseHUD() { IGI_CloseDisp(); } } close_hud;
    orig_fn<decltype(&IGI_UpdateStaticScreenRegions)>(0x004311A0U)();
    const auto check = [&](unsigned index, int dx, int dy, int sx, int w, int h) {
        const auto* bitmap = memory.get(portmaster::LegacyRef<TILE_BITMAP>{
            0x0073F4B0U + index * static_cast<unsigned>(sizeof(TILE_BITMAP))});
        const auto* art = bitmap->pixels.get();
        for (int y = 0; y < h; ++y)
            require(std::equal(art + y * bitmap->width + sx, art + y * bitmap->width + sx + w,
                               pixels + (dy + y) * frame->width + dx), "Stock HUD backdrop pixel differs");
    };
    check(2, 0, 0, 0, 6, 32);
    check(2, 441, 0, 147, 7, 32);
    check(4, 448, 342, 0, 140, 138);
    const auto before = Video_PresentedFrames();
    Graph_PageUpdate();
    require(Video_PresentedFrames() > before, "Stock actor and HUD frame did not reach GL swap");
    std::printf("M01F stock frame probe: HQ changed %u indexed pixels, three stock HUD backdrop regions\n", changed);
}

void check_stock_fsm_poll() {
    auto& platform = portmaster::EnginePlatform::current();
    auto& arena = platform.memory();
    auto& cursor = *arena.get(portmaster::LegacyRef<int>{0x005EA3A8U});
    auto& phase = *arena.get(portmaster::LegacyRef<int>{0x005EA3ACU});
    auto& all_teams = *arena.get(portmaster::LegacyRef<int>{0x0074D714U});
    const auto old_all = all_teams;
    const auto old_cycles = timer_cycles();
    require(!cursor && !phase, "M01F FSM poll must start at reset scheduler cursors");
    all_teams = 1;
    timer_cycles() = 1500;
    auto* tree = Endcond_GetTree(1, true);
    int selected = -1;
    for (int i = 0; i < 5; ++i) Endcond_CheckEndCond(&selected);
    require(cursor == 1 && phase == 5 && !tree->unknown_0x08, "M01F opening FSM was polled before its slot");
    require(!Endcond_CheckEndCond(&selected) && selected == 1 && phase == 6 && cursor == 2 &&
            tree->current == 1 && tree->unknown_0x08 == 36,
            "M01F FSM could not wait at the authored timer threshold");
    // Replay the same dispatch slot with the game timer just beyond its threshold.
    cursor = 1;
    phase = 5;
    timer_cycles() = 1501;
    const auto states_before = *tree->states;
    const auto seed_before = random_sync_seed();
    const auto* force = AI_IdToSpecialForces(500);
    require(force && force->units.count == 1, "Missing authored M01F force 500");
    const auto force_before = *force;
    bool refused = false;
    try { Endcond_CheckEndCond(&selected); }
    catch (const std::logic_error& error) {
        refused = std::string_view(error.what()) == "Special-forces trigger requires native move orders";
    }
    require(refused && cursor == 1 && phase == 5 && tree->current == 1 && tree->unknown_0x08 == 36 &&
            !std::memcmp(&states_before, tree->states.get(), sizeof(states_before)) &&
            random_sync_seed() == seed_before && !std::memcmp(&force_before, force, sizeof(force_before)),
            "Unavailable M01F special-force transition mutated scheduler or tree state");

    platform.bind(0x004A1430U, &Units_SOrderMove);
    platform.bind(0x004A1430U, &Units_PreflightSOrderMove);
    const auto* region = Region_FindRegionID(1242);
    auto* actor = Units_IdToUnitPtr(1239, 1);
    require(region && actor, "Missing authored M01F trigger region or actor");
    const auto old_x = actor->tile_x, old_y = actor->tile_y;
    const auto left = region->x / 24, top = region->y / 24;
    const auto width = region->right_or_radius / 24 - left + 1;
    const auto height = region->bottom / 24 - top + 1;
    const auto seed_x = Random_Rand(seed_before), seed_y = Random_Rand(seed_x);
    const auto x = std::clamp(left + static_cast<int>(seed_x % width), 1, map_width() - 1);
    const auto y = std::clamp(top + static_cast<int>(seed_y % height), 1, map_height() - 1);
    require(!Endcond_CheckEndCond(&selected) && selected == 1 && phase == 6 && cursor == 2 &&
            tree->current == 2 && tree->unknown_0x08 == 72 && force->state == width &&
            force->arguments[0] == height && force->arguments[1] == left && force->arguments[2] == top &&
            random_sync_seed() == seed_y && actor->path_target_x == x && actor->path_target_y == y &&
            Pathsrch_IsQueued(actor) && actor->tile_x == old_x && actor->tile_y == old_y,
            "M01F special-force transition did not submit the stock synchronized move");
    all_teams = old_all;
    timer_cycles() = old_cycles;
    cursor = phase = 0;
    std::puts("M01F opening FSM: safe refusal, then stock trigger queued a real move at cycle 1501");
    const UNIT before_search = *actor;
    Pathsrch_ProcessQueue();
    require(!Pathsrch_IsSearchReady() && Pathsrch_IsQueued(actor) && !std::memcmp(actor, &before_search, sizeof(UNIT)),
            "M01F authored route must retain its frontier without publishing a partial slice");
    const auto* path = reinterpret_cast<const PATH*>(actor->empty_path);
    int calls = 1;
    for (; calls < 5 && !Pathsrch_IsSearchReady(); ++calls) Pathsrch_ProcessQueue();
    require(Pathsrch_IsSearchReady() && Pathsrch_IsQueued(actor) && path->count &&
            actor->tile_x == old_x && actor->tile_y == old_y,
            "M01F authored route did not retire the frontier and publish a path without moving the actor");
    std::printf("M01F special-force route (%d,%d) to (%d,%d) published %u steps after %d dispatches\n",
                old_x, old_y, x, y, path->count, calls);
}

void check_state_message_preflight() {
    auto* message = GameMsg_CreateNew("PROBE_HUD_REFUSAL");
    require(message, "Cannot create the condition message preflight fixture");
    std::strcpy(message->text, "Display admission fixture");
    Textfile_EndLoadTeam(8, "dark/scenario/FIXED/BADMAP/MESSAGE.END");
    auto* states = Endcond_GetTree(8, false)->states.get();
    GLL_First(states);
    auto* state = static_cast<END_STATE*>(GLL_Get(states));
    auto* conditions = state->conditions.get();
    GLL_First(conditions);
    auto* criterion = static_cast<END_CONDITION*>(GLL_Get(conditions))->criteria.get();
    auto& memory = portmaster::EnginePlatform::current().memory();
    const auto flags = *memory.get(portmaster::LegacyRef<std::array<std::uint8_t, 8>>{0x00719258U});
    const auto before = *criterion;
    const auto prior_cursor = *conditions;
    bool refused = false;
    try { Endcond_EnterState(state, 8, 0); }
    catch (const std::logic_error& error) {
        refused = std::string_view(error.what()) == "Game message requires native Display_GameMessage";
    }
    require(refused && !std::memcmp(&before, criterion, sizeof(before)) &&
            !std::memcmp(&prior_cursor, conditions, sizeof(prior_cursor)) &&
            flags == *memory.get(portmaster::LegacyRef<std::array<std::uint8_t, 8>>{0x00719258U}),
            "Unavailable HUD message changed condition timers, cursor, or mission flags");
    message->type = 2;
    message->type_time = 10;
    message->last_trigger = 100;
    Endcond_EnterStateAt(state, 8, 109);
    require(message->last_trigger == 109, "Cooling state message did not reuse its admitted clock sample");
    refused = false;
    try { Endcond_EnterStateAt(state, 8, 119); }
    catch (const std::logic_error& error) {
        refused = std::string_view(error.what()) == "Game message requires native Display_GameMessage";
    }
    require(refused && message->last_trigger == 109, "Message deadline did not fail before committing output");
}

void check_stock_ai_startup(const char* scenario, std::size_t profiles, bool enter_states) {
    auto& platform = portmaster::EnginePlatform::current();
    auto& memory = platform.memory();
    if (enter_states) orig_fn<decltype(&Endcond_GrabCurrentState)>(0x004802E0U)();
    orig_fn<decltype(&AI_Init)>(0x00488220U)();
    {
        struct CloseAI { ~CloseAI() { AI_Close(); } } close_ai;
        auto* map = AI_GetMap();
        require(map && map->field_0x24 == static_cast<unsigned>((map_height() + 7) / 8) &&
                map->field_0x28 == static_cast<unsigned>((map_width() + 7) / 8),
                "AI startup used the wrong partition dimensions");
        bool refused_close = false;
        try { Textfile_CloseInitialScenario(); }
        catch (const std::logic_error& error) {
            refused_close = std::string_view(error.what()) == "Close mission AI before retiring the scenario";
        }
        require(refused_close && line_initialized() && Endcond_GetTree(1, true) && AI_GetMap() == map,
                "Cold scenario close modified the world while AI still borrowed it");
        int teams = 0;
        for (int index = 0; index < ScenarioTeamFields::count; ++index) {
            auto* team = map->teams[index].get();
            const bool computer = ScenarioTeamFields::get<ScenarioTeamFields::type>(index) == 2;
            require((team != nullptr) == computer, "M01F AI startup published the wrong teams");
            if (!team) continue;
            require(team->index == index && AI_EnableTeam(index) == 1 && AI_EnableTeam(index) == 0,
                    "M01F AI team enable did not follow stock idempotence");
            ++teams;
        }
        if (enter_states) {
            check_loaded_aip_profiles(profiles);
            orig_fn<decltype(&Endcond_InitStates)>(0x00480390U)();
            unsigned switched = 0;
            for (int index = 0; index < ScenarioTeamFields::count; ++index) {
                const auto* team = map->teams[index].get();
                if (!team) continue;
                const auto* tree = Endcond_GetTree(index, true);
                if (!tree || !tree->states) continue;
                const auto* first = memory.get(portmaster::LegacyRef<END_STATE>{tree->states->head->data_word});
                const auto expected = portmaster::load_word(first->unknown_0x24 + 0x10);
                require(portmaster::load_word(&team->profile) == expected &&
                        (!expected || team->construction.program), "First-state entry did not install its authored profile");
                switched += expected != 0;
            }
            std::printf("%s first-state entry: %d stock computer teams, %u opening profiles installed\n",
                        scenario, teams, switched);
            if (std::string_view(scenario) == "M01F") {
                check_stock_fsm_poll();
                check_state_message_preflight();
                check_stock_frame();
            }
        } else {
            const auto* tree = Endcond_GetTree(1, true);
            const auto* first = memory.get(portmaster::LegacyRef<END_STATE>{tree->states->head->data_word});
            auto* profile = memory.get(portmaster::LegacyRef<AIP>{portmaster::load_word(first->unknown_0x24 + 0x10)});
            orig_fn<decltype(&AI_AIPSwitch)>(0x0048B160U)(1, profile);
            require(map->teams[1]->profile.get() == profile && map->teams[1]->construction.program,
                    "M01F initialized AI did not install its authored profile");
            const auto tweak = orig_fn<decltype(&AI_RegionTweak)>(0x0048AE60U);
            tweak(1, 31, -5, 9, -8, 8, 8, 15);
            const auto* rows = map->teams[1]->targets.get();
            require(rows[1][0]->field_38 == 31 && rows[1][1]->field_3c == -5 &&
                    rows[1][1]->field_40 == 9 && !rows[0][1]->field_38 && !rows[1][2]->field_38,
                    "AI region priority did not apply the stock clipped rectangle");
        }
    }
    require(!AI_GetMap() && !*memory.get(portmaster::LegacyRef<int>{0x005EB7E4U}),
            "M01F AI close retained a live strategy map");
}

void check_initial_actor_criteria() {
    auto& arena = portmaster::EnginePlatform::current().memory();
    auto* unit = Units_IdToUnitPtr(105, 1);
    require(unit != nullptr, "M01F scout is missing for condition checks");
    const auto check = [&](std::uint16_t kind, auto evaluate, std::initializer_list<int> ids,
                           const REGION* region = nullptr) {
        END_CRITERIA criterion{};
        criterion.kind = kind;
        const auto free_list = [](GLL* list) { GLL_Destroy(list, nullptr); };
        const std::unique_ptr<GLL, decltype(free_list)> list(GLL_Create(), free_list);
        for (const auto id : ids) require(!GLL_AddInteger(list.get(), id), "Cannot allocate criterion IDs");
        const auto list_word = arena.encode(list.get());
        std::memcpy(reinterpret_cast<std::byte*>(&criterion) + 0xC, &list_word, sizeof(list_word));
        if (region) {
            const auto word = arena.encode(region);
            std::memcpy(reinterpret_cast<std::byte*>(&criterion) + 8, &word, sizeof(word));
        }
        return evaluate(1, &criterion);
    };
    const auto check_unit = orig_fn<decltype(&Endcond_CheckDestroyUnit)>(0x0047E640U);
    const auto check_building = orig_fn<decltype(&Endcond_CheckDestroyBuilding)>(0x0047E380U);
    const auto check_capture = orig_fn<decltype(&Endcond_CheckCaptureUnit)>(0x0047E7C0U);
    const auto check_move = orig_fn<decltype(&Endcond_CheckMoveUnitsToRegion)>(0x0047E2C0U);
    require(!check(9, check_unit, {105}) && check(9, check_unit, {1000000000}) &&
            !check(9, check_unit, {1000000000, 1000000001}) &&
            !check(8, check_building, {152}) && check(8, check_building, {1000000000}),
            "Stock actor death checks or numeric removal order differs");
    const auto flags = unit->flags;
    unit->flags |= 1U;
    const bool captured = check(10, check_capture, {105});
    unit->flags = flags;
    const REGION tile{0, 0, unit->tile_x * 24, unit->tile_y * 24, unit->tile_x * 24, unit->tile_y * 24, {}};
    auto* region = Region_Add(&tile);
    require(region != nullptr, "Cannot allocate actor criterion region");
    const bool arrived = check(7, check_move, {105}, region);
    Region_Delete(region);
    require(captured && arrived, "Stock capture or region-arrival criterion differs");

    const auto* hq = Build_ID2Pointer(152);
    require(hq && hq->type, "M01F HQ is missing for construction checks");
    END_CRITERIA built{};
    built.kind = 5;
    const auto symbol = arena.encode(hq->type->symbol);
    std::memcpy(reinterpret_cast<std::byte*>(&built) + 0xC, &symbol, sizeof(symbol));
    const auto set_count = [&](int count) {
        std::memcpy(reinterpret_cast<std::byte*>(&built) + 0x14, &count, sizeof(count));
    };
    PREREQ_Init();
    struct ClosePrereqs { ~ClosePrereqs() { PREREQ_Done(); } };
    const ClosePrereqs close_prereqs;
    const auto build = orig_fn<decltype(&Endcond_CheckBuildBuilding)>(0x0047DF70U);
    const auto begin = orig_fn<decltype(&Endcond_CheckBeginBuildBuilding)>(0x0047E0B0U);
    set_count(1);
    require(build(hq->team, &built) && begin(hq->team, &built), "Stock completed HQ did not satisfy construction");
    set_count(999);
    require(!build(hq->team, &built) && !begin(hq->team, &built), "Stock construction count exceeded live buildings");
    const auto test_elimination = [&](unsigned kind, const char* name, int team) {
        auto* criterion = static_cast<END_CRITERIA*>(dk_calloc(1, sizeof(END_CRITERIA)));
        std::unique_ptr<END_CRITERIA, decltype(&Endcond_FreeCriteria)> owned(criterion, Endcond_FreeCriteria);
        criterion->kind = static_cast<std::uint16_t>(kind);
        auto* bytes = reinterpret_cast<std::byte*>(criterion);
        portmaster::store_word(bytes + 0xC, arena.encode(dk_strdup(name)));
        portmaster::store_word(bytes + 0x18, static_cast<unsigned>(team));
        const auto result = Endcond_CheckCriteria(0, criterion, 0);
        return std::pair{result, portmaster::load_word(bytes + 0x10)};
    };
    for (unsigned kind : {19U, 30U}) {
        const auto* name = kind == 19 ? hq->type->symbol : unit->type->name;
        const auto owner = kind == 19 ? hq->team : unit->team;
        const auto id = PREREQ_WhatIs(name);
        require(id && PREREQ_HowMany(id, owner), "M01F elimination fixture needs a live prerequisite count");
        int empty_team = 0;
        while (empty_team < ScenarioTeamFields::count && PREREQ_HowMany(id, static_cast<std::uint8_t>(empty_team))) ++empty_team;
        require(empty_team < ScenarioTeamFields::count, "M01F elimination fixture needs an empty opposing count");
        const auto present = test_elimination(kind, name, owner);
        const auto absent = test_elimination(kind, name, empty_team);
        const auto unknown = test_elimination(kind, "MissingProbeDefinition", owner);
        require(present.first == 0 && present.second == id && absent.first == 1 && absent.second == id &&
                unknown.first == 0 && unknown.second == UINT32_MAX, "Stock building elimination or cache differs");
    }
}

void check_complete_initial_startup(bool solo, bool expansion = false, bool scripts = false) {
    const char* scenario = solo ? "2bah" : expansion ? "FGX1" : "M01F";
    Tactics_ApplyScenarioEdition(expansion);
    Tactics_SetScenarioDir(solo ? 2 : 0);
    Tactics_SetScenarioName(scenario);
    verify_m01f_buildings = !solo && !expansion;
    building_limit = solo ? 8 : expansion ? 82 : 52;
    const unsigned units = solo ? 6 : expansion ? 83 : 12;
    const unsigned expected_overlays = solo ? 460 : expansion ? 547 : 856;
    auto& memory = portmaster::EnginePlatform::current().memory();
    const auto word = [&](unsigned address) { return portmaster::load_word(memory.resolve(address, 4)); };
    for (int attempt = 0; attempt < 2; ++attempt) {
        struct ClosePaths {
            bool pool{}, search{};
            ~ClosePaths() {
                if (search) Pathsrch_Shutdown();
                if (pool) Path_Shutdown();
            }
        } paths;
        Tactics_PrepareScenarioTeams(0, solo ? -1 : expansion ? 3 : 0);
        placed_by_interpreter = buildings_by_interpreter = attached_by_interpreter = 0;
        if (scripts && !solo && !expansion && attempt == 1) {
            Path_Init();
            paths.pool = true;
            require(!Pathsrch_Init(50, 50, 200), "Cannot initialize stock path frontier for the special-force trigger");
            paths.search = true;
        }
        if (scripts) {
            auto& flag = *memory.get(portmaster::LegacyRef<std::uint8_t>{0x00719258U});
            flag = 0xFF;
            orig_fn<decltype(&Endcond_Init)>(0x0047D430U)();
            require(!flag && !word(0x005EA3A8U) && !word(0x005EA3ACU), "Condition init retained flags or cursors");
            Textfile_ScenarioLoad(nullptr);
        }
        else Textfile_LoadInitialScenario(nullptr);
        struct Close { ~Close() { Textfile_CloseInitialScenario(); } };
        {
            const Close close;
            require(line_initialized() && Fog_IsInitialized() && placed_by_interpreter == units &&
                    buildings_by_interpreter == building_limit &&
                    attached_by_interpreter == (expansion ? 40U : 0U) &&
                    Units_IdToUnitPtr(solo ? 14 : expansion ? 4485 : 105, solo || expansion ? 0 : 1) &&
                    Build_ID2Pointer(solo ? 0 : expansion ? 2505 : 152), "Stock loader did not publish the expected world");
            if (!scripts) CRE_Init();
            std::uint64_t region_hash = 14695981039346656037ULL;
            for (int mobility = 0; mobility < 10; ++mobility)
                for (int y = 0; y < map_height(); ++y)
                    for (int x = 0; x < map_width(); ++x)
                        region_hash = (region_hash ^ CRE_Get_Region_For_X_Y(mobility, x, y)) * 1099511628211ULL;
            require(region_hash == (solo ? 0x6f718f42752a56f3ULL : expansion ? 0x4fafd26931e46055ULL :
                                    0x76ac3b8309c98f2fULL), "Stock connected-region fingerprint differs");
            if (!solo && !expansion && scripts) {
                auto& path = *memory.get(portmaster::LegacyRef<std::array<char, 0x104>>{0x0074EA24U});
                const auto saved_path = path;
                const auto root_words = [&] {
                    std::array<unsigned, 16> result{};
                    for (unsigned i = 0; i < result.size(); ++i) result[i] = word(0x007627C0U + 4 * i);
                    return result;
                };
                const auto roots = root_words();
                const auto sample = CRE_Get_Region_For_X_Y(0, 15, 15);
                const auto reject = [&](const char* filename, std::string_view expected) {
                    std::strcpy(path.data(), filename);
                    bool malformed = false;
                    try {
                        CRE_Init();
                    } catch (const std::runtime_error& error) {
                        malformed = std::string_view(error.what()) == expected;
                    }
                    path = saved_path;
                    require(malformed && root_words() == roots && CRE_Get_Region_For_X_Y(0, 15, 15) == sample,
                            "Bad connected-region input replaced the active maps");
                };
                reject("dark/scenario/FIXED/BADMAP/BADCRE.MAP", "Invalid connected-region block length");
                reject("dark/scenario/FIXED/BADMAP/NOBANK.MAP", "MAP lacks a required connected-region mobility bank");
            }
            if (!solo) {
                const bool forces_ready = expansion
                    ? AI_IdToSpecialForces(2222) && AI_IdToSpecialForces(1111) && AI_IdToSpecialForces(4444)
                    : AI_IdToSpecialForces(500) && AI_IdToSpecialForces(501);
                require(forces_ready, "Stock scenario did not publish special forces");
                auto* group = AI_IdToSpecialForces(expansion ? 2222 : 500);
                require(static_cast<bool>(group->units.head), "Stock special forces have no listed member");
                auto* member = Units_IdToUnitPtr(static_cast<int>(memory.get(group->units.head)->data), group->team);
                const auto lookup = orig_fn<decltype(&AI_IsSpecialForcePtr)>(0x0048A5F0U);
                require(member && lookup(member) == group, "AI enrollment could not resolve stock special-forces membership");
                if (attempt == 0) {
                    orig_fn<decltype(&AI_PartIntoTeam)>(0x00487E70U)(member);
                    require(!member->tenacity && member->autonomy == 2 && !member->self_preservation &&
                            !member->initial_tenacity && member->initial_autonomy == 2 && !member->initial_self_preservation,
                            "Stock special-forces enrollment did not set current and saved preferences");
                }
            }
            if (scripts) {
                check_loaded_scripts(solo, expansion);
                orig_fn<decltype(&Tactics_PostScenarioLoadProcessing)>(0x00410680U)();
                const auto head = *memory.get(portmaster::LegacyRef<portmaster::LegacyRef<BUILDING>>{0x0071792CU});
                std::unordered_set<int> builders;
                for (auto* building = memory.get(head); building; building = building->next.get())
                    if (auto* builder = building->builder.get())
                        require(builder->team == building->team && !(builder->flags & unit_on_map) &&
                                builders.insert(builder->id).second,
                                "Scenario post-load builder is not a distinct off-map TEAM actor");
                if (!solo && !expansion) {
                    const auto* headquarters = Build_ID2Pointer(152);
                    const auto construction_crew = PREREQ_WhatIs("FGConstructionCrew");
                    require(headquarters->builder && construction_crew &&
                            headquarters->builder->type.get() == PREREQ_UnitTypePtr(construction_crew),
                            "M01F headquarters did not retain its base definition's construction crew");
                }
                require(builders.size() == (solo ? 0U : expansion ? 26U : 4U),
                        "Stock post-load builder count differs");
                std::printf("Stock post-load: %zu off-map builders\n", builders.size());
                {
                    orig_fn<decltype(&AIBuild_Init)>(0x0044F080U)();
                    struct CloseResources { ~CloseResources() { AIBuild_Close(); } } close_resources;
                    require(word(0x0061ACB0U) + word(0x0061ACC4U) > 0,
                            "Stock AI resource index has no producer buildings");
                    for (unsigned list : {0x0061ACA8U, 0x0061ACBCU}) {
                        unsigned count = 0;
                        for (auto cell = word(list + 0xC); cell; cell = word(cell + 4)) {
                            const auto producer = word(cell);
                            require(producer && Build_ID2Pointer(static_cast<int>(word(producer + 8))),
                                    "AI resource index does not reference a stock producer actor");
                            require(++count <= word(list + 8), "AI resource index has a cyclic producer list");
                        }
                        require(count == word(list + 8), "AI resource producer count differs");
                    }
                }
                require(!word(0x0061ACB0U) && !word(0x0061ACC4U), "AI resource lists survived close");
                const auto reset_timing = orig_fn<decltype(&Tactics_TimingReset)>(0x004110B0U);
                reset_timing(1);
                require(word(0x005C54D4U) == word(0x0074F28CU) &&
                        word(0x0074D6C4U) == 1000 / word(0x0074F28CU) && word(0x0074D6CCU) == 10 &&
                        !word(0x0074D6D4U) && !word(0x0074D6D8U) && word(0x0074D6DCU) == 1 &&
                        word(0x0074D6E0U) == 1 && word(0x0074D6E4U) == 1 && !word(0x0074D6E8U),
                        "Scenario timing did not reset frame interval, budget, and counters");
                if (!solo && attempt == 0) check_opening_end_tick(expansion);
                if (!solo && !expansion && attempt == 0) {
                    Textfile_EndLoadTeam(8, "dark/scenario/FIXED/BADMAP/WATCH.END");
                    auto* states = Endcond_GetTree(8, false)->states.get();
                    GLL_First(states);
                    auto* state = static_cast<END_STATE*>(GLL_Get(states));
                    Endcond_EnterState(state, 8, 0);
                    Endcond_MarkInitialStateDeadItems(state);
                    require(Build_ID2Pointer(152)->state_flags & 8U, "Real END state did not mark the completed building");
                }
                const auto profile_count = solo ? 9U : expansion ? 8U : 13U;
                if (attempt == 1) check_stock_ai_startup(scenario, profile_count, true);
                else {
                    check_loaded_aip_profiles(profile_count);
                    if (!solo && !expansion) {
                        check_stock_team_assignment();
                        check_stock_ai_startup(scenario, profile_count, false);
                    }
                }
            }
            else if (!solo) {
                if (!expansion) check_initial_actor_criteria();
                char script_path[0x104]{};
                const auto previous_team = word(0x00717A88U);
                require(Textfile_EndMakeFilename(script_path, expansion ? "Fgx1p.end" : "M01fp.end"),
                        "Stock END path did not resolve");
                bool parser_unavailable = false;
                try {
                    Textfile_EndLoadTeam(0, script_path);
                } catch (const std::logic_error& error) {
                    parser_unavailable = std::string_view(error.what()) == "Native scenario condition-tree parser is not bound";
                }
                require(parser_unavailable && word(0x00717A88U) == previous_team,
                        "Unbound END parser changed the scenario team");
                require(Textfile_EndMakeFilename(script_path, AI_FSMGetSetVariationName(1)),
                        "Selected stock FSM path did not resolve");
                parser_unavailable = false;
                try {
                    Textfile_FSMLoadTeam(1, script_path);
                } catch (const std::logic_error& error) {
                    parser_unavailable = std::string_view(error.what()) == "Native scenario condition-tree parser is not bound";
                }
                require(parser_unavailable && word(0x00717A88U) == previous_team,
                        "Unbound FSM parser changed the scenario team");
                require(Textfile_EndMakeFilename(script_path, "Def_00_1.FSM") &&
                        std::string_view(script_path).starts_with(reinterpret_cast<const char*>(va_to_addr(0x0074DFF4U))),
                        "Stock default FSM did not resolve through the AIP directory");
                bool missing_refused = false;
                try {
                    Textfile_EndLoadTeam(0, "dark/scenario/missing-probe.end");
                } catch (const std::runtime_error& error) {
                    missing_refused = std::string_view(error.what()).starts_with("Cannot open scenario condition tree:");
                }
                require(missing_refused && word(0x00717A88U) == previous_team,
                        "Missing END file did not refuse without changing the scenario team");
            }
            const auto& head = *memory.get(portmaster::LegacyRef<portmaster::LegacyRef<OVERLAY>>{0x005E8158U});
            unsigned overlays = 0;
            for (auto* actor = memory.get(head); actor; actor = memory.get(actor->next))
                if (actor->type >= 0) ++overlays;
            require(overlays == expected_overlays, "Stock scenario overlay count differs");
        }
        require(!line_initialized() && !Fog_IsInitialized() && !word(0x005CE46CU) && !word(0x0071792CU) &&
                !word(0x005FA914U) && !word(0x005E8158U) && !word(0x0061B82CU) && !word(0x007627C0U),
                "Stock scenario close leaked initial world state");
        for (int team = 0; team < ScenarioTeamFields::count; ++team)
            require(!Endcond_GetTree(team, false) && !Endcond_GetTree(team, true), "Scenario close leaked a script tree");
        require(!word(0x00718AB8U) && !word(0x005EB7F8U) && !word(0x00717A78U) && !word(0x007275E8U),
                "Scenario close retained AIPs, prerequisite records or accumulated unit health");
    }
    std::printf("%s complete cold SCN startup %s scripts: %u explicit units, %u buildings and %u overlays, twice\n",
                scenario, scripts ? "with" : "without", units, building_limit, expected_overlays);
}

void select_truncated_fgx1_fsm(const char* progress) {
    if (progress != reinterpret_cast<const char*>(va_to_addr(0x005F70D4U))) return;
    require(Endcond_GetTree(0, false) && Endcond_GetTree(1, false), "ENDs must load before FSM files");
    AI_FSMAdd(5, AI_FSMVariationGet(5), "probe-truncated.fsm");
}

void check_script_world_rollback() {
    Tactics_ApplyScenarioEdition(true);
    Tactics_SetScenarioDir(0);
    Tactics_SetScenarioName("FGX1");
    Tactics_PrepareScenarioTeams(0, 3);
    AI_FSMVariationSet(5, 1);
    const auto cumulative_statistics = [] {
        std::array<std::array<int, 2>, ScenarioTeamFields::count> result{};
        for (int team = 0; team < ScenarioTeamFields::count; ++team)
            result[team] = {ScenarioTeamFields::get<0x220>(team), ScenarioTeamFields::get<0x224>(team)};
        return result;
    };
    const auto before = cumulative_statistics();
    verify_m01f_buildings = false;
    building_limit = 82;
    placed_by_interpreter = buildings_by_interpreter = attached_by_interpreter = 0;
    bool refused = false;
    try {
        Textfile_ScenarioLoad(&select_truncated_fgx1_fsm);
    } catch (const std::runtime_error& error) {
        refused = std::string_view(error.what()).find("probe-truncated.fsm:") != std::string_view::npos;
        if (!refused) throw;
    }
    require(refused && !line_initialized() && !Fog_IsInitialized() && AI_FSMVariationGet(5) == 1,
            "Malformed late FSM did not unwind the world or preserve its chosen variation");
    require(cumulative_statistics() == before, "Malformed late FSM leaked cumulative TEAM accounting");
    for (int team = 0; team < ScenarioTeamFields::count; ++team)
        require(!Endcond_GetTree(team, false) && !Endcond_GetTree(team, true), "Failed script load leaked a tree");
    std::puts("FGX1 late truncated FSM: stage order, tree/world rollback and selected variation verified");
    check_complete_initial_startup(false, true, true);
}

void check_post_load_rollback() {
    Tactics_ApplyScenarioEdition(false);
    Tactics_SetScenarioDir(0);
    Tactics_SetScenarioName("M01F");
    Tactics_PrepareScenarioTeams(0, 0);
    building_limit = 52;
    placed_by_interpreter = buildings_by_interpreter = attached_by_interpreter = 0;
    auto& memory = portmaster::EnginePlatform::current().memory();
    const auto word = [&](unsigned address) -> unsigned& {
        return *memory.get(portmaster::LegacyRef<unsigned>{address});
    };
    word(0x007275E8U) = 123;
    ScenarioTeamFields::get<0x220>(0) = 9;
    ScenarioTeamFields::get<0x224>(0) = 4;
    const auto old_id = next_id();
    const auto old_random = random_sync_seed();
    const auto old_variation = AI_FSMVariationGet(1);
    const ScenarioStartupCheckpoint checkpoint;
    bool refused = false;
    try {
        Textfile_ScenarioLoad(nullptr);
        Tactics_PostScenarioLoadProcessing();
        const auto* headquarters = Build_ID2Pointer(152);
        require(headquarters && headquarters->builder && word(0x007275E8U) > 123,
                "The startup rollback did not reach live builder creation");
        auto* tree = Endcond_GetTree(1, true);
        require(tree && tree->states && tree->states->head, "Missing M01F AI state for late rollback");
        auto* first = memory.get(portmaster::LegacyRef<END_STATE>{tree->states->head->data_word});
        std::strcpy(reinterpret_cast<char*>(first->unknown_0x24), "absent.aip");
        AI_AIPInit();
        Endcond_LoadAIPs();
    } catch (const std::exception& error) {
        if (line_initialized()) Textfile_CloseInitialScenario();
        checkpoint.restore();
        if (std::string_view(error.what()) != "Missing condition AIP: absent.aip") throw;
        refused = true;
    }
    if (!refused) Textfile_CloseInitialScenario();
    require(refused && !line_initialized() && !word(0x00718AB8U) && !word(0x007627C0U) &&
            !word(0x0071792CU) && !word(0x00717A78U) && next_id() == old_id && random_sync_seed() == old_random &&
            word(0x007275E8U) == 123 && ScenarioTeamFields::get<0x220>(0) == 9 &&
            ScenarioTeamFields::get<0x224>(0) == 4 && AI_FSMVariationGet(1) == old_variation,
            "Late AIP refusal did not restore the scenario startup checkpoint");
    word(0x007275E8U) = 0;
    std::puts("M01F late AIP failure: world closed and checkpoint restored before retry");
}
}

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::portmaster::ShellSession session;
    session.open();
    bool scripts_unavailable = false;
    try {
        Textfile_ScenarioLoad(nullptr);
    } catch (const std::logic_error& error) {
        scripts_unavailable = std::string_view(error.what()) == "Native scenario condition-tree parser is not bound";
    }
    require(scripts_unavailable && !line_initialized() && !Endcond_GetTree(0, false),
            "Full startup entered the world without a native tree parser");
    bool refused = false;
    try {
        dk::Map_GetMap("$GAME/scenario/fixed/M01F/M01F.map");
    } catch (const std::logic_error& error) {
        refused = std::string_view(error.what()).find("definition tables") != std::string_view::npos;
    }
    require(refused && !dk::line_initialized(), "Full map load must fail before mutation without definitions");
    check_failed_map_retry();
    check_failed_world_retry();
    platform.bind(0x004730C0U, &place_stock_unit);
    const auto* shell_localization = MLString_KeyLookupPtr("MSG_LITTLETIMELEFT", 0);
    check_map("M01F", "Snow", "$GAME/scenario/fixed/M01F/M01F.map", false);
    check_map("FGX1", "Alien", "$GAME/scenario/fixed/FGX1/FGX1.map", true);
    require(MLString_KeyLookupPtr("MSG_LITTLETIMELEFT", 0) != shell_localization,
            "Expansion did not install a scenario localization override");
    check_map("2bah", "Snow", "$GAME/scenario/multi/2bah/2bah.map", false, true);
    require(MLString_KeyLookupPtr("MSG_LITTLETIMELEFT", 0) == shell_localization,
            "A scenario localization override survived a switch to Original");
    check_placed_world_retry("M01F", false, false, 12, "AddBuildingAt: native Build_NewAtCompleted is not bound");
    check_placed_world_retry("FGX1", true, false, 39, "SetSOrderTrail: native order is not bound");
    check_placed_world_retry("2bah", false, true, 6, "AddBuildingAt: native Build_NewAtCompleted is not bound");
    platform.bind(0x004A1E00U, &attach_stock_trail);
    platform.bind(0x004A1FF0U, &Units_SOrderAutomove);
    check_placed_world_retry("FGX1", true, false, 83, "AddBuildingAt: native Build_NewAtCompleted is not bound", 40);
    platform.bind(0x004C5480U, &place_stock_building);
    check_placed_world_retry("M01F", false, false, 12, "Probe reached its stock building limit", 0, 3);
    check_complete_initial_startup(false);
    check_complete_initial_startup(true);
    check_complete_initial_startup(false, true);
    platform.bind(0x0049C750U, &Textfile_ParseDefineCondTree);
    check_post_load_rollback();
    check_complete_initial_startup(false, false, true);
    check_complete_initial_startup(true, false, true);
    check_script_world_rollback();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
