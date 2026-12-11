#include "ai/ai.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/buildid.h"
#include "render/effects.h"
#include "core/engine_math_state.h"
#include "world/fog.h"
#include "audio/gamemsg_records.h"
#include "core/id.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "sim/parts.h"
#include "sim/prereq.h"
#include "sim/scenario_team_fields.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfbuild.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "render/trail.h"
#include "sim/unitact.h"
#include "sim/unitid.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;
void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

void load_stock_unit_relation(BUILDING_TYPE* type, std::string_view building_name, bool associated) {
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> input(
        Textfile_Open("$GAME\\deftxt\\BUILD.TXT", 0), Textfile_Close);
    require(input != nullptr, "open original BUILD.TXT");
    char token[64]{};
    bool selected = false;
    while (Textfile_NextToken(input.get(), token, sizeof(token))) {
        if (std::string_view(token) == "DefineBuildingType") {
            require(Textfile_GetArgumentBegin(input.get()) &&
                Textfile_GetString(input.get(), token, sizeof(token)) && Textfile_GetArgumentEnd(input.get()),
                "read stock building name");
            selected = std::string_view(token) == building_name;
        } else if (selected && std::string_view(token) == (associated ? "AssociatedUnit" : "ActivePart")) {
            require(associated ? Textfile_ParseAssociatedUnit(type, input.get(), 1, "AssociatedUnit")
                               : Textfile_ParseActivePart(type, input.get(), 1, "ActivePart"),
                    "parse stock building unit relation");
            return;
        }
    }
    throw std::runtime_error("stock building unit relation not found");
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
    install_unit_occupancy_binding(engine);
    install_unit_location_bindings(engine);
    install_unit_transport_trail_bindings(engine);
    engine.bind(0x004C91E0U, &Build_FindNearestSuitableOneOfType);
    engine.bind(0x004CADC0U, &Build_BuildingWithBayAt);
    engine.bind(0x004A1E00U, &Units_SOrderFollowLocalTrail);
    engine.bind(0x004A1FA0U, &Units_SOrderPickUp);
    engine.bind(0x0047CCF0U, &Sortdisp_GetExtent);
    engine.bind(0x004C65F0U, &Build_MaybeUnFogAll);
    engine.bind(0x004754E0U, &Ovl_SetRenderType);
    engine.bind(0x00475500U, &Ovl_SetFrame);
    engine.bind(0x004898B0U, &AI_BuildingRemoveUnderConstruction);
    engine.bind(0x004C2070U, &PREREQ_Add);
    engine.bind(0x004C21A0U, &PREREQ_Remove);
    engine.bind(0x00473630U, &Units_SymToTypePtr);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "initialize sprite packs");
    auto* base = memory.get(LegacyRef<int>{0x0074D6A8U});
    auto* expansion = memory.get(LegacyRef<int>{0x0074D6ACU});
    require(PackMan_RegisterClass("sprites", base) && PackMan_RegisterClass("spritesEx", expansion) &&
            PackMan_AddPackFile("$GAME\\graphics", "sprites.ftg", base) &&
            PackMan_AddPackFile("$GAME\\graphics\\barren", "sprites.ftg", base), "register stock sprite packs");
    Sprite_Init();
    Sprite_SetPackClass(base, expansion);
    Build_Init();
    Effects_Init();
    Team_SetDefaults();
    Units_InitConstructQueues();
    Seemap_Init();
    Sortdisp_Init();
    Trail_Init();
    Id_Reset();
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    require(Textfile_LoadOvlEffects("$GAME\\deftxt\\OVLEFF.TXT", 0), "load stock footprints");

    // The stock fg / FGGuardTower geometry and artwork, with controlled
    // scenario definitions to isolate ownership and failure paths.
    auto* type = Build_NewType();
    auto* unit_type = Units_NewType();
    auto* invalid = Units_NewType();
    auto* part = Parts_NewPartType();
    require(type && unit_type && invalid && part, "reserve definitions");
    part->sprite = Sprite_Load("bfgdtsp0.spr", 0, 0);
    std::strcpy(unit_type->name, "FGGuardTower");
    unit_type->part_count = 1;
    unit_type->part_types[0] = part;
    unit_type->max_hp = 300;
    unit_type->sight = 9;
    const int fixed = 3;
    std::memcpy(reinterpret_cast<std::byte*>(unit_type) + 0xF0, &fixed, sizeof(fixed));
    std::memcpy(reinterpret_cast<std::byte*>(invalid) + 0xF0, &fixed, sizeof(fixed));
    std::strcpy(type->base_image, "NFGDT1L0.SPR");
    type->footprint = Effects_FindOvlEffect(type->base_image);
    type->overlay_sprites[0] = Sprite_Load("nfgdt1l0.spr", 0, 0);
    type->overlay_sprites[1] = Sprite_Load("tfgdt1l0.spr", 0, 0);
    type->overlay_sprites[2] = Sprite_Load("bfgdtsh0.spr", 0, 0);
    require(type->footprint && type->overlay_sprites[0] && type->overlay_sprites[1] &&
            type->overlay_sprites[2] && part->sprite, "load real turret art");
    const auto width = static_cast<unsigned>(Sprite_XSize(type->overlay_sprites[0]));
    const auto height = static_cast<unsigned>(Sprite_YSize(type->overlay_sprites[0]));
    type->placement = ((width / 24) << 16) | ((height / 24) << 20);
    type->pixel_size = width | (height << 12);
    type->hitpoints = 400;
    type->bay = 0x11;
    type->prerequisite_data[0] = 8;
    load_stock_unit_relation(type, "fg", false);
    require(type->active_parts[0].type.get() == unit_type, "stock active slot resolves the unit definition");
    constexpr int team = 1, x = 10, y = 10;
    const auto word = [&](LegacyWord va) { return load_word(memory.resolve(va, 4)); };
    const auto* tile = Line_GetElement(x + 1, y, __FILE__, __LINE__);
    const auto original_height = tile->height_word;
    const auto original_hp = word(0x007275E8U);
    const auto original_built = ScenarioTeamFields::get<0x220>(team);
    const auto original_seed = random_sync_seed();
    type->active_parts[1] = {1, 25, invalid}; // Construction fails after slot zero has succeeded.
    bool refused = false;
    try { Build_NewAtCompleted(type, team, 60, x, y); }
    catch (const std::invalid_argument&) { refused = true; }
    catch (const std::exception& error) {
        throw std::runtime_error(std::string("unexpected rollback-test failure: ") + error.what());
    }
    require(refused && !Build_ID2Pointer(60) && !word(0x00717920U) && !word(0x005E8158U) &&
            !word(0x005FA914U) && !word(0x0061B82CU) && !Units_UnitAtMapLevel(1, x + 1, y) &&
            !ScenarioTeamFields::get<0x108>(team) && ScenarioTeamFields::get<0x220>(team) == original_built &&
            word(0x007275E8U) == original_hp && !next_id() && random_sync_seed() == original_seed &&
            tile->height_word == original_height, "second active unit failure did not unwind prior unit and building");
    type->active_parts[1] = {25, 13, unit_type}; // Already occupied after slot zero; stock skips it.
    auto* building = Build_NewAtCompleted(type, team, 60, x, y);
    auto* active = UnitId_Ptr(&building->occupants[0]);
    require(active && active->id == 61 && active->tile_x == x + 1 && active->tile_y == y &&
            active->pixel_x == x * 24 + 13 && active->pixel_y == y * 24 + 1 &&
            BuildId_Ptr(&active->building_handle_170) == building &&
            !UnitId_Ptr(&building->occupants[1]) && Units_UnitAtMapLevel(1, x + 1, y) == active,
            "stock active unit placement, overlap skip, exact pixels and reciprocal handles");
    auto weak = building->occupants[0];
    Build_RetireCompletedActor(building);
    require(!UnitId_Ptr(&weak) && !Units_UnitAtMapLevel(1, x + 1, y) &&
            !ScenarioTeamFields::get<0x108>(team), "active actor did not retire with its building");

    type->active_parts[0] = type->active_parts[1] = {};
    type->associated_unit = unit_type;
    type->flags |= 0x400U;
    building = Build_NewAtCompleted(type, team, 80, x, y);
    auto* associated = UnitId_Ptr(&building->associated_unit);
    require(associated && associated->id == 81 && associated->tile_x == x + 1 && associated->tile_y == y + 1 &&
            BuildId_Ptr(&associated->building_handle_168) == building, "direct stock bay and associated backlink");
    weak = building->associated_unit;
    Build_RetireCompletedActor(building);
    require(!UnitId_Ptr(&weak) && !Units_UnitAtMapLevel(1, x + 1, y + 1), "owned associated actor was not retired");
    type->flags &= ~0x400U;
    building = Build_NewAtCompleted(type, team, 90, x, y);
    associated = UnitId_Ptr(&building->associated_unit);
    Build_RetireCompletedActor(building);
    require(Units_UnitAtMapLevel(1, x + 1, y + 1) == associated && !BuildId_Ptr(&associated->building_handle_168),
            "stock non-owning associated actor survives building retirement");
    // Leave a non-owned unit on the desired fallback bay just outside the
    // footprint, so the building site remains legal.
    Units_RemoveFromMap(associated);
    Units_SetUnitPosition(associated, x, y + 6);
    Units_AddToMap(associated);
    type->bay = 0x60;
    type->flags |= 0x400U;
    building = Build_NewAtCompleted(type, team, 100, x, y);
    auto* fallback = UnitId_Ptr(&building->associated_unit);
    require(fallback && fallback->id == 101 && fallback->tile_x == x + 1 && fallback->tile_y == y + 6 &&
            BuildId_Ptr(&fallback->building_handle_168) == building &&
            Units_UnitAtMapLevel(1, x, y + 6) == associated, "stock occupied-bay fallback starts on the east candidate");
    Build_RetireCompletedActor(building);
    const auto blocked_effect = memory.allocate(sizeof(EFFECT_TYPE));
    auto* unit_bytes = reinterpret_cast<std::byte*>(unit_type);
    store_word(unit_bytes + 0xEC, blocked_effect.value);
    building = Build_NewAtCompleted(type, team, 105, x, y);
    auto* offmap = UnitId_Ptr(&building->associated_unit);
    require(offmap && !(offmap->flags & unit_on_map) && Units_IdToUnitPtrOffMap(106, team) == offmap &&
            BuildId_Ptr(&offmap->building_handle_168) == building, "stock exhausted search retains its off-map unit");
    Build_RetireCompletedActor(building);
    require(!Units_IdToUnitPtrOffMap(106, team), "owned off-map unit did not retire");
    store_word(unit_bytes + 0xEC, 0);
    memory.release(blocked_effect);
    Units_RetirePlacedActor(associated);

    type->bay = 0x11;
    unit_type->flags |= 0x1000U;
    building = Build_NewAtCompleted(type, team, 110, x, y);
    auto* pickup = UnitId_Ptr(&building->associated_unit);
    require(pickup && load_word(reinterpret_cast<const std::byte*>(pickup) + 0x58) == 12 &&
            BuildId_Ptr(&pickup->building_handle_168) == building, "stock pickup order uses the reciprocal handle");
    Build_RetireCompletedActor(building);
    unit_type->flags &= ~0x1000U;
    const auto message = memory.allocate(sizeof(GAME_MSG));
    store_word(unit_bytes + 0x190, message.value);
    store_word(memory.resolve(0x0074D664U, 4), team);
    const auto before_message = next_id();
    refused = false;
    try { Build_NewAtCompleted(type, team, 115, x, y); }
    catch (const std::logic_error& error) {
        refused = std::string_view(error.what()).find("GameMsg_TriggerStdXY") != std::string_view::npos;
    }
    require(refused && next_id() == before_message && !Build_ID2Pointer(115), "local configured message must refuse before publication");
    store_word(memory.resolve(0x0074D664U, 4), 0);
    store_word(unit_bytes + 0x190, 0);
    memory.release(message);

    // Parse the actual fglp association and use its stock artwork/footprint.
    // The unit definition and its one resolved route are controlled here;
    // this probe does not claim to qualify the full UNITS.TXT route loader.
    auto* pad = Build_NewType();
    require(pad != nullptr, "register launch pad");
    std::strcpy(unit_type->name, "FGGroundTransporter");
    load_stock_unit_relation(pad, "fglp", true);
    require(pad->associated_unit.get() == unit_type && !(pad->flags & 0x400U), "stock fglp non-owning association");
    std::strcpy(pad->base_image, "NCLNC1L0.SPR");
    pad->footprint = Effects_FindOvlEffect(pad->base_image);
    pad->overlay_sprites[0] = Sprite_Load("nclnc1l0.spr", 0, 0);
    pad->overlay_sprites[1] = Sprite_Load("tclnc1l0.spr", 0, 0);
    require(pad->footprint && pad->overlay_sprites[0] && pad->overlay_sprites[1], "stock launch pad art");
    const auto pw = static_cast<unsigned>(Sprite_XSize(pad->overlay_sprites[0]));
    const auto ph = static_cast<unsigned>(Sprite_YSize(pad->overlay_sprites[0]));
    pad->placement = ((pw / 24) << 16) | ((ph / 24) << 20);
    pad->pixel_size = pw | (ph << 12);
    pad->hitpoints = 1300;
    pad->bay = 0x23;
    pad->prerequisite_data[0] = 8;
    type->associated_unit = nullptr;
    type->resources[0].capacity = 100;
    auto* destination = Build_NewAtCompleted(type, team, 120, x, y);
    auto* bytes = reinterpret_cast<std::byte*>(unit_type);
    store_word(bytes + 0x1B4, 1);
    store_word(bytes + 0x238, memory.encode(pad));
    store_word(bytes + 0x23C, memory.encode(type));
    store_word(bytes + 0x240, 0);
    Fog_DebugHide(1);
    int pad_x = 21, pad_y = 10;
    while (!Build_CanBuildHere(pad, pad_x, pad_y, nullptr, nullptr)) {
        if (++pad_y + 7 >= map_height()) throw std::runtime_error("no stock launch pad site");
    }
    building = Build_NewAtCompleted(pad, team, 130, pad_x, pad_y);
    auto* carrier = UnitId_Ptr(&building->associated_unit);
    const auto* trail = carrier ? carrier->local_trail.get() : nullptr;
    const auto* start = trail ? trail->head.get() : nullptr;
    const auto* end = trail ? trail->tail.get() : nullptr;
    require(carrier && load_word(reinterpret_cast<const std::byte*>(carrier) + 0x58) == 9 &&
            start && end && start->next.get() == end && start->x == pad_x + 3 &&
            start->y == pad_y + 2 && end->x == x + 1 && end->y == y + 1,
            "real transport helper did not start a trail between the two stock bays");
    Build_RetireCompletedActor(building);
    require(!BuildId_Ptr(&carrier->building_handle_168) && (carrier->flags & unit_on_map),
            "non-owned transport actor did not survive");
    Units_RetirePlacedActor(carrier);
    Build_RetireCompletedActor(destination);

    Ovl_Close();
    Build_Close();
    Units_FlushAvailList();
    Units_ResetTypeRegistry();
    Parts_Close();
    Sortdisp_FreeLists();
    Trail_Close();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Effects_Shutdown();
    Sprite_Done();
    PackMan_Done();
    std::puts("PASS building association: stock parsed slots, fallback, pickup, trail, refusal and retirement");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building active units: %s\n", error.what());
    return 1;
}
