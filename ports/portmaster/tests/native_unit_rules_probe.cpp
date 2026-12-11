#include "render/anim.h"
#include "sim/damage.h"
#include "render/effects.h"
#include "render/expl.h"
#include "world/fog.h"
#include "render/hlthexpl.h"
#include "core/mlstring.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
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
#include "io/textfile.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "render/trail.h"
#include "sim/unitid.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"
#include "sim/weapon.h"

#include <cstdio>
#include <array>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

void check_constructor_boundary(portmaster::EnginePlatform& engine, UNIT_TYPE* type, bool expansion) {
    constexpr int team = 2;
    Team_ForceRelation(team, team, 4);
    ScenarioTeamFields::get<0x258>(team) = 2;
    ScenarioTeamFields::get<0x25C>(team) = 1;
    ScenarioTeamFields::get<0x254>(team) = 0;
    auto& memory = engine.memory();
    const auto word = [&](unsigned address) { return portmaster::load_word(memory.resolve(address, 4)); };
    const auto* team_bytes = memory.resolve(ScenarioTeamFields::base + team * ScenarioTeamFields::stride,
                                            ScenarioTeamFields::stride);
    std::array<std::byte, ScenarioTeamFields::stride> team_before{};
    std::memcpy(team_before.data(), team_bytes, team_before.size());
    const auto id_before = word(0x006441A8U), hp_before = word(0x007275E8U);
    const auto staged = Units_PreviewActorDefaults(type, team);
    require(staged.type.get() == type && staged.id == -1 && staged.category == 3 &&
            staged.map_level == 1 && staged.team == team && staged.hp == 100 &&
            staged.tenacity == 2 && staged.initial_tenacity == 2 &&
            staged.self_preservation == 1 && staged.initial_self_preservation == 1 &&
            staged.autonomy == 0 && staged.initial_autonomy == 0,
            "stock construction rig did not inherit definition and team defaults");
    require(staged.tile_x == -1 && staged.pixel_y == -1 && staged.path_target_x == -1 &&
            staged.destination_y == -1 && staged.building_target.id == -1 &&
            staged.unit_handle_178.id == -1 && staged.initial_state_2c8 == 9 &&
            !staged.local_trail && !staged.primary_part && !staged.element && !staged.next,
            "detached initialization populated unintended owned state");
    for (auto value : staged.initial_team_by_view)
        require(value == team, "initial team visibility byte differs");

    auto* raw = Units_AllocateActorStorage();
    std::array<std::byte, sizeof(UNIT)> raw_before{};
    std::memcpy(raw_before.data(), raw, raw_before.size());
    require(type->part_count == 1 && !type->part_types[1], "stock rig should have exactly one part");
    bool rejected = false;
    type->part_count = 2; // Exercise unwind after the first real part has been created.
    try { Units_NewInit(raw, type, team, static_cast<int>(id_before + 100)); }
    catch (const std::out_of_range& error) {
        rejected = std::string_view(error.what()) == "Part definition is not registered";
    }
    type->part_count = 1;
    const auto bucket_head = [&](unsigned layer) {
        const auto address = word(0x0070A368U + layer * 4);
        return word(address + 187 * 4);
    };
    require(rejected && std::memcmp(raw_before.data(), raw, raw_before.size()) == 0 &&
            word(0x006441A8U) == id_before && word(0x007275E8U) == hp_before &&
            std::memcmp(team_before.data(), team_bytes, team_before.size()) == 0,
            "failed initialization changed storage, IDs, team publication, or aggregate health");
    for (unsigned layer = 0; layer < 34; ++layer)
        require(!bucket_head(layer), "failed actor retained a display element");

    const int explicit_id = static_cast<int>(id_before + 100);
    Units_NewInit(raw, type, team, explicit_id);
    auto* head = Units_New(type, team, -1);
    auto* part = raw->primary_part.get();
    require(raw->id == explicit_id && part && part->owner == memory.reference(raw) && part->id == explicit_id + 1 &&
            part->sprite.get() == type->part_types[0]->sprite.get() && raw->element &&
            Sortdisp_GetSprite(raw->element.get()) == type->second_sprite.get() &&
            Sortdisp_GetRenderType(raw->element.get()) == 2 && Sortdisp_GetTeam(raw->element.get()) == 0x30,
            "stock part or shadow publication differs");
    require(raw->local_trail && !raw->local_trail->head && raw->visibility_map.slots[0].map &&
            raw->visibility_map.slots[1].map && raw->visibility_map.slots[0].mask != raw->visibility_map.slots[1].mask &&
            head->id == explicit_id + 2 && head->next == memory.reference(raw) &&
            raw->previous == memory.reference(head) && ScenarioTeamFields::get<0x108>(team) == 2 &&
            word(0x007275E8U) == hp_before + 200 && Units_IdToUnitPtrOffMap(raw->id, team) == raw &&
            !Units_IdToUnitPtr(raw->id, team) && !(raw->flags & unit_on_map) && raw->tile_x == -1,
            "TEAM off-map ownership or constructor counters differ");

    auto* display = memory.get(part->element);
    auto& skip_render = *memory.get(portmaster::LegacyRef<std::uint8_t>{0x0074F170U});
    const auto old_skip = skip_render;
    skip_render = 0;
    Sortdisp_UpdateLayer(display, 5);
    Units_UpdateDisplayLayer(raw);
    Units_UpdateRenderInfo(raw);
    require(Sortdisp_GetLayer(display) == 2 && Sortdisp_GetRenderType(display) == 7 &&
            Sortdisp_GetTeam(display) == static_cast<unsigned>(ScenarioTeamFields::get<0x114>(team)),
            "Stock ground unit layer or off-map render state differs");
    skip_render = 1;
    Sortdisp_UpdateRenderType(display, 0);
    Units_UpdateRenderInfo(raw);
    require(Sortdisp_GetRenderType(display) == 0, "Render override did not preserve the display type");
    skip_render = old_skip;

    Map_LoadTerrainLayer(expansion ? "dark\\scenario\\FIXED\\FGX1\\FGX1.map" :
                                    "dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    struct TerrainCleanup { ~TerrainCleanup() { Fog_Done(); Mapgrid_Done(); Line_Closedown(); } } terrain_cleanup;
    constexpr int x = 15, y = 15;
    Units_SetUnitPosition(raw, x, y);
    int part_xy[2]{}, shadow_x{}, shadow_y{};
    Sortdisp_GetXY(memory.get(part->element), &part_xy[0], &part_xy[1]);
    Sortdisp_GetXY(raw->element.get(), &shadow_x, &shadow_y);
    require(raw->tile_x == x && raw->destination_y == y && raw->pixel_x == x * 24 &&
            part_xy[0] == x * 24 && part_xy[1] == y * 24 &&
            shadow_x == part_xy[0] + 2 && shadow_y == part_xy[1] + 1,
            "stock rig position or shadow offset differs");
    auto* cell = Line_GetElement(x, y, __FILE__, __LINE__);
    const auto row = word(0x005CE46CU);
    const auto grid = memory.get(portmaster::LegacyRef<MAPGRID_CELL>{word(row)});
    Units_AddToMap(raw);
    require(Units_IdToUnitPtr(raw->id, team) == raw && !Units_IdToUnitPtrOffMap(raw->id, team) &&
            Units_UnitAtMapLevel(1, x, y) == raw && grid->unit_counts[team] == 1 &&
            Fog_Visible(x, y, team), "Stock rig did not transfer from off-map to its TEAM category and world");
    Units_RemoveFromMap(raw);
    require(Units_IdToUnitPtrOffMap(raw->id, team) == raw && !Units_IdToUnitPtr(raw->id, team) &&
            !portmaster::load_word(cell->pad_0x00) && !grid->unit_counts[team] &&
            !Fog_Visible(x, y, team), "Stock rig world removal did not restore off-map ownership");
    Units_SetUnitPosition(raw, x, y);
    Units_ClaimTile(raw);
    require(portmaster::load_word(cell->pad_0x00) == memory.encode(raw) &&
            grid->unit_counts[team] == 1 && grid->unit_heads[team].get() == raw &&
            Fog_Visible(x, y, team) && raw->visibility_map.teams && !(raw->flags & unit_on_map),
            "real claim did not publish Line and fog while leaving TEAM category unchanged");
    Units_SetUnitPosition(head, x, y);
    bool occupied = false;
    try { Units_ClaimTile(head); } catch (const std::logic_error&) { occupied = true; }
    require(occupied && portmaster::load_word(cell->pad_0x00) == memory.encode(raw) &&
            !head->visibility_map.teams, "occupied level changed Line or fog ownership");
    Units_UnClaimTile(raw);
    require(!portmaster::load_word(cell->pad_0x00) && !Fog_Visible(x, y, team) &&
            !grid->unit_counts[team] && !grid->unit_heads[team].get() &&
            !raw->visibility_map.teams && !raw->grid_next && !raw->grid_previous,
            "unclaim left world state");

    const auto trail_address = memory.encode(raw->local_trail.get());
    const auto shadow_address = memory.encode(raw->element.get());
    const auto bytemap_address = memory.encode(raw->visibility_map.slots[0].map.get());
    UNIT_ID handle{};
    UnitId_Setup(&handle, raw);
    Units_RetireOffMapActor(raw);
    require(!UnitId_Valid(&handle) && !head->next && ScenarioTeamFields::get<0x108>(team) == 1,
            "retirement did not unlink a non-head actor");
    Units_RetireOffMapActor(head);
    require(!Units_IdToUnitPtrOffMap(explicit_id + 2, team) && !ScenarioTeamFields::get<0x108>(team),
            "retirement did not restore empty TEAM ownership");
    for (const auto address : {trail_address, shadow_address, bytemap_address}) {
        bool released = false;
        try { memory.resolve(address, 1); } catch (const std::out_of_range&) { released = true; }
        require(released, "actor resource still resolves after retirement");
    }
    Units_FlushAvailList();
    Parts_FlushAvailList();
    std::puts("Stock rig: off-map and TEAM category transfer, position, Line/Mapgrid/Fog enrollment and removal");
}

void check(portmaster::EnginePlatform& engine, bool expansion) {
    const auto count_at = [&] {
        return portmaster::load_word(engine.memory().resolve(0x00618A4CU, 4));
    };
    *reinterpret_cast<int*>(va_to_addr(0x0074D704U)) = expansion;
    if (expansion)
        require(MLString_Open("$GAME/LOCAL/MlstrnEx.cfg", 0, 0), "cannot load Expansion localization");
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    Weapon_Init();
    MP_Teams_Init();
    Trail_Init();
    Seemap_Init();
    Sortdisp_Init();
    struct Cleanup {
        ~Cleanup() {
            Sortdisp_FreeLists();
            Trail_Close();
            MP_Teams_Delete();
            Units_ResetTypeRegistry();
            Parts_ResetTypeRegistry();
            Weapon_Close();
            Expl_Init();
            Anim_Init();
            Damage_Close();
            Effects_Shutdown();
            Sound_ClearInitialisedEffects();
        }
    } cleanup;
    require(Textfile_LoadDamageFile(expansion ? "$GAME/DEFTXTEX/DAMAGE.TXT" : "$GAME/DEFTXT/DAMAGE.TXT", 0) &&
            Textfile_LoadEffectTypes(expansion ? "$GAME/DEFTXTEX/TRNEFF.TXT" : "$GAME/DEFTXT/TRNEFF.TXT", 0) &&
            Effects_FindSymbol("Foot") &&
            Textfile_LoadAnimationFile(expansion ? "$GAME/DEFTXTEX/ANIMATE.TXT" : "$GAME/DEFTXT/ANIMATE.TXT", 0) &&
            Textfile_LoadWeaponFile(expansion ? "$GAME/DEFTXTEX/WEAPON.TXT" : "$GAME/DEFTXT/WEAPON.TXT", 0),
            "cannot load real dependencies for unit parts");
    const auto sound_base = count_at();
    auto* icon = Sprite_Load("ucfcnmn0.spr", 0, 0);
    auto* shadow = Sprite_Load("ucfcnsh0.spr", 0, 0);
    require(icon && shadow && icon->references == 1 && shadow->references == 1, "stock menu/shadow sprites unavailable");
    char translated[64]{};
    require(MLString_KeyLookup("Construction_Rig", translated, sizeof(translated), 1) && *translated,
            "stock unit localization unavailable");
    const auto* rules_path = expansion ? "$GAME/DEFTXTEX/UNITS.TXT" : "$GAME/DEFTXT/UNITS.TXT";
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> source(Textfile_Open(rules_path, 0), Textfile_Close);
    require(source != nullptr, "cannot open stock requirements");
    char token[64]{};
    bool found = false;
    while (Textfile_NextToken(source.get(), token, sizeof(token))) {
        if (std::string_view(token) != "SetRequirements") continue;
        std::uint16_t id{}, makers[8]{}, prereqs[8]{}, equivalence{};
        std::uint8_t tech{};
        found = Textfile_ParseSetRequirements(source.get(), 1, &id, makers, prereqs, &equivalence, &tech) &&
                id == 11 && prereqs[0] == 10001 && prereqs[1] == 0 && makers[0] == 10001 &&
                makers[1] == 10002 && makers[2] == 10003 && makers[3] == 0 &&
                equivalence == 1 && tech == (expansion ? 40 : 0);
        break;
    }
    require(found, "stock construction crew requirements differ");
    bool found_part = false;
    while (Textfile_NextToken(source.get(), token, sizeof(token))) {
        if (std::string_view(token) != "AddPart") continue;
        // The first stock part has no weapon/decoy dependency; parse its
        // actual block separately so its owned records can be inspected.
        UNIT_TYPE unit{};
        auto* part = Textfile_ParsePartType(source.get(), &unit);
        auto* explosion = Expl_FindType("splatd_explosion");
        require(part && Parts_PartTypeCount() == 1 && Parts_IsValidType(part) &&
                engine.memory().encode(part) == part_type_table_va &&
                std::string_view(part->name) == "ucfcnst0.spr" && part->sprite && part->scan_delay == 500 &&
                part->base_animation == 0 && part->stop_animation == 1 && part->firing_animation == 1 &&
                part->weapon_count == 0 && part->health_explosions && explosion &&
                part->health_explosions->threshold == 0 && part->health_explosions->flags == 0 &&
                part->health_explosions->type.get() == explosion && !part->health_explosions->next,
                "first stock part defaults, sprite or health-explosion record differ");
        const auto health = engine.memory().encode(part->health_explosions.get());
        const auto sprite = engine.memory().encode(part->sprite.get());
        Parts_ResetTypeRegistry();
        const auto retired = [&](portmaster::LegacyWord address) {
            try { engine.memory().resolve(address, 1); }
            catch (const std::out_of_range&) { return true; }
            return false;
        };
        require(retired(health) && retired(sprite) && !Parts_PartTypeCount() && !part->sprite, "part ownership not retired");
        found_part = true;
        break;
    }
    require(found_part, "could not reach first stock part");
    int loaded = 0;
    try {
        loaded = Textfile_LoadUnitTypes(rules_path, 0);
    } catch (...) {
        std::fprintf(stderr, "%s: %d units and %d parts before failure\n",
                     expansion ? "Expansion" : "Original", Units_UnitTypeCount(), Parts_PartTypeCount());
        throw;
    }
    std::printf("%s: %d units and %d parts (load result %d)\n", expansion ? "Expansion" : "Original",
                Units_UnitTypeCount(), Parts_PartTypeCount(), loaded);
    require(loaded && Units_UnitTypeCount() == (expansion ? 175 : 112) &&
            Parts_PartTypeCount() == (expansion ? 210 : 132) && count_at() >= sound_base + 7,
            "stock unit or part count differs");
    auto* fg = Units_FindType("FGConstructionCrew");
    auto* imp = Units_FindType("IMPConstructionCrew");
    auto* tog = Units_FindType("TConstructionCrew");
    require(fg && imp && tog && fg->side == 0 && imp->side == 1 &&
            MP_Teams_GetStartingUnitCount(0, fg) == 3 && MP_Teams_GetStartingUnitCount(tog->side, tog) == 3 &&
            MP_Teams_GetStartingUnitCount(1, fg) == 0 && !MP_Teams_Get_Equivalent_Unit_Type(fg, 1),
            "stock starting registrations or pending equivalents differ");
    check_constructor_boundary(engine, fg, expansion);
    if (expansion) {
        auto* fgx = Units_FindType("FGXConstructionCrew");
        require(fgx && MP_Teams_GetStartingUnitCount(fgx->side, fgx) == 3,
                "stock Expansion starting unit missing");
    }
    const char missing[][64]{"NoSuchStockEquivalent"};
    require(MP_Teams_RegisterUnitDefinition(fg, 1, 2, missing, 1) == fg &&
            !MP_Teams_GetStartingUnitCount(0, fg) && MP_Teams_GetStartingUnitCount(1, fg) == 2,
            "replacement did not retire the previous starting entry");
    bool unresolved = false;
    try {
        MP_Teams_Convert_Equivalents_To_Unittypeptrs();
    } catch (const std::runtime_error& error) {
        unresolved = std::string_view(error.what()) == "Unknown equivalent unit: NoSuchStockEquivalent";
    }
    require(unresolved && !MP_Teams_Get_Equivalent_Unit_Type(fg, 1),
            "unresolved name converted or partially published");
    const char names[][64]{"IMPConstructionCrew"};
    MP_Teams_Remove_Equivalent_Units(fg);
    require(MP_Teams_RegisterUnitDefinition(fg, fg->side, 3, names, 1) == fg &&
            MP_Teams_GetStartingUnitCount(0, fg) == 3 && !MP_Teams_GetStartingUnitCount(1, fg),
            "failed conversion prevented correct replacement");
    MP_Teams_Convert_Equivalents_To_Unittypeptrs();
    MP_Teams_Convert_Equivalents_To_Unittypeptrs();
    require(MP_Teams_Get_Equivalent_Unit_Type(fg, 1) == imp &&
            !MP_Teams_Get_Equivalent_Unit_Type(fg, 4) && !MP_Teams_Get_Equivalent_Unit_Type(fg, 6),
            "equivalent unit did not resolve to faction slot 1");
    MP_Teams_Delete();
    require(!MP_Teams_GetStartingUnitCount(0, fg) && !MP_Teams_Get_Equivalent_Unit_Type(fg, 1),
            "team definition teardown retained registrations");
    Sprite_Free(shadow);
    Sprite_Free(icon);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform engine(argv[1]);
    install_fog_bindings(engine);
    install_mapgrid_bindings(engine);
    install_unit_occupancy_binding(engine);
    engine.bind(0x004C2070U, &PREREQ_Add);
    engine.bind(0x004C21A0U, &PREREQ_Remove);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "cannot initialize PackMan");
    Sprite_Init();
    MLString_Init();
    require(Sound_Init(0, 0), "cannot initialize stock sound records without playback");
    struct Cleanup { ~Cleanup() { Sound_Close(); MLString_Shutdown(); Sprite_Done(); PackMan_Done(); } } cleanup;
    require(MLString_Open("$GAME/LOCAL/MLSTRING.CFG", 0, 1), "cannot load real MLSTRING.CFG");
    auto* sprites = reinterpret_cast<int*>(va_to_addr(0x0074D6A8U));
    auto* sprites_ex = reinterpret_cast<int*>(va_to_addr(0x0074D6ACU));
    auto* sounds = reinterpret_cast<int*>(va_to_addr(0x0074D6A0U));
    auto* sounds_ex = reinterpret_cast<int*>(va_to_addr(0x0074D6A4U));
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("spritesEx", sprites_ex) &&
            PackMan_RegisterClass("sounds", sounds) && PackMan_RegisterClass("soundsEx", sounds_ex),
            "cannot register sprite and sound pack classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    set_packman_edition(true);
    PackMan_AddConfig("$GAME", "PackmnEx.cfg");
    Sprite_SetPackClass(sprites, sprites_ex);
    Sound_SetPackClass(sounds, sounds_ex);
    Sound_SetMaxCache(1024 * 1024);
    engine.bind(0x00433030U, &Sound_InitEffect);
    check(engine, false);
    check(engine, true);
    require(!Textfile_LoadUnitTypes("$GAME/DEFTXT/no-such-units.txt", 0), "missing file reported success");
    std::puts("PASS stock unit definitions, starting units and faction equivalents");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
