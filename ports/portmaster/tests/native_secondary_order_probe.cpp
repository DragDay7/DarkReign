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
#include "sim/parts.h"
#include "world/path.h"
#include "world/pathsrch.h"
#include "world/pathsrch_records.h"
#include "sim/prereq.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfbuild.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "render/trail.h"
#include "sim/unitact.h"
#include "sim/unitid.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"
#include "sim/unitmove.h"
#include "sim/weapon.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* detail) {
    if (!valid) throw std::runtime_error(detail);
}

template<class T> T& cell(LegacyWord address) {
    return *EnginePlatform::current().memory().get(LegacyRef<T>{address});
}

LegacyWord actor_word(const UNIT* unit, unsigned offset) {
    return load_word(reinterpret_cast<const std::byte*>(unit) + offset);
}

void check(const char* map, const char* scenario, int target, bool follow) {
    auto& platform = EnginePlatform::current();
    auto& memory = platform.memory();
    const auto order = platform.find_function<void (*)(UNIT*, int)>(follow ? 0x004A1E00U : 0x004A1FF0U);
    require(order != nullptr, "Missing typed initial order");
    Map_LoadTerrainLayer(map);
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    std::ifstream source(platform.gamedata() / scenario);
    require(source.is_open(), "Cannot open stock scenario text");
    int team = -1;
    UNIT* unit = nullptr;
    int points = 0;
    bool attached = false;
    const auto& directions = cell<StoredData<const char>[3]>(0x005F6938U);
    for (std::string line; std::getline(source, line);) {
        if (std::sscanf(line.c_str(), "SetDefaultTeam(%d)", &team) == 1) continue;
        int id{}, x{}, y{}, delay{}, mode{}, consumed{};
        char name[64]{}, option[16]{}, direction[16]{};
        if (std::sscanf(line.c_str(), "PutUnitAt(%d %63s %d %d)", &id, name, &x, &y) == 4 && id == target) {
            auto* type = Units_FindType(name);
            require(type && team >= 0, "Stock actor definition or owner missing");
            unit = Units_NewAt(type, team, id, x, y);
            continue;
        }
        if (follow && std::sscanf(line.c_str(), "AddWaypoint(%d %63s %d %d %d)", &id, name, &x, &y, &delay) == 5 &&
            id == target) {
            require(unit && std::string_view(name) == "Move", "Unexpected stock waypoint action");
            Trail_AddWaypoint(unit->local_trail.get(), 0, x, y, delay);
            ++points;
        }
        if (follow && std::sscanf(line.c_str(), "SetSOrderTrail(%d %63s %15s %15[^)])",
                                  &id, name, option, direction) == 4 && id == target) {
            require(unit && std::string_view(name) == "Local" && std::string_view(direction) == "Forward" &&
                    std::string_view(option) == "Loop", "Unexpected stock local order");
            for (mode = 0; mode < 3 && std::string_view(option) != directions[mode].get(); ++mode) {}
            require(mode < 3, "Unknown pinned trail option");
        } else if (follow || std::sscanf(line.c_str(), "SetSOrderAutoMove(%d %d)%n", &id, &mode, &consumed) != 2 ||
                   !consumed || id != target) {
            continue;
        }
        require(unit != nullptr, "Order precedes stock unit placement");
        cell<std::uint32_t>(0x007275BCU) = 73;
        if (follow) {
            auto* part = unit->primary_part.get();
            const auto element = part->element;
            part->element = {memory.encode(unit->local_trail.get())}; // Known-short allocation: renderer rejects it.
            bool refused = false;
            try { order(unit, mode); } catch (const std::out_of_range&) { refused = true; }
            part->element = element;
            require(refused && !actor_word(unit, 0x58) && !actor_word(unit, 0x6C) && !actor_word(unit, 0x70),
                    "Failed render refresh published a borrowed order reference");
        }
        const auto prior_preservation = unit->self_preservation;
        order(unit, mode);
        if (follow) {
            auto* trail = unit->local_trail.get();
            require(points == 7 && trail->head->x == 94 && trail->head->y == 97 &&
                    trail->tail->x == 93 && trail->tail->y == 90 &&
                    actor_word(unit, 0x58) == 9 && actor_word(unit, 0x5C) == 73 &&
                    (actor_word(unit, 0x60) & 255U) == 1 && !actor_word(unit, 0x64) &&
                    actor_word(unit, 0x68) == static_cast<unsigned>(mode) &&
                    actor_word(unit, 0x6C) == memory.encode(trail) &&
                    actor_word(unit, 0x70) == memory.encode(trail->head.get()),
                    "Stock local-trail secondary order differs");
        } else {
            require(mode == 2 && actor_word(unit, 0x58) == 18 && !actor_word(unit, 0x5C) &&
                    actor_word(unit, 0x60) == 2 && !actor_word(unit, 0x64) &&
                    unit->tenacity == 2 && unit->autonomy == 2 && unit->self_preservation == prior_preservation,
                    "Stock automove secondary order differs");
            order(unit, 0);
            require(unit->tenacity == 2 && !unit->autonomy && unit->self_preservation == prior_preservation,
                    "Scout automove changed self-preservation instead of autonomy");
        }
        require(!actor_word(unit, 0x188) && !actor_word(unit, 0x18C) && !actor_word(unit, 0x1B0),
                "Initial secondary order ran movement or pathfinding");
        attached = true;
        break;
    }
    require(attached && unit && Units_IdToUnitPtr(target, unit->team) == unit,
            "Stock initial order or actor did not load");
    const auto trail_address = memory.encode(unit->local_trail.get());
    const auto waypoint_address = memory.encode(unit->local_trail->head.get());
    Units_RetirePlacedActor(unit);
    require(unit->id == -1 && !actor_word(unit, 0x58) && !actor_word(unit, 0x6C) && !actor_word(unit, 0x70) &&
            !unit->local_trail, "Retirement retained a secondary order or borrowed reference");
    Trail_Close();
    for (auto address : {trail_address, waypoint_address}) {
        if (!address) continue;
        bool released = false;
        try { memory.resolve(address, 1); } catch (const std::out_of_range&) { released = true; }
        require(released, "Retired actor trail storage remains live");
    }
    Units_FlushAvailList();
    Parts_FlushAvailList();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    std::printf("PASS stock actor %d: %s, real render refresh, no movement, and synchronous retirement\n",
                target, follow ? "seven-waypoint local loop" : "automove mode 2");
}

void check_pickup() {
    auto& platform = EnginePlatform::current();
    const auto issue = platform.find_function<void (*)(UNIT*)>(0x004A1FA0U);
    require(issue != nullptr, "Pickup binding is missing");
    Build_Init();
    auto* type = Build_NewType();
    require(type != nullptr, "Cannot reserve a building definition");
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> file(
        Textfile_Open("$GAME/DEFTXTEX/BUILD.TXT", 0), Textfile_Close);
    require(bool(file), "Cannot open stock building rules");
    bool tunnel = false;
    char token[64]{};
    while (Textfile_NextToken(file.get(), token, sizeof(token))) {
        if (std::string_view(token) == "DefineBuildingType") {
            require(Textfile_GetArgumentBegin(file.get()) &&
                    Textfile_GetString(file.get(), token, sizeof(token)) && Textfile_GetArgumentEnd(file.get()),
                    "Invalid stock building name");
            tunnel = std::string_view(token) == "ft2";
        } else if (tunnel && std::string_view(token) == "AssociatedUnit") {
            require(Textfile_ParseAssociatedUnit(type, file.get(), 1, "AssociatedUnit"),
                    "Cannot parse the stock pickup association");
            break;
        }
    }
    auto* pickup_type = type->associated_unit.get();
    require(pickup_type && pickup_type == Units_FindType("FGundergtunnel") && (pickup_type->flags & 0x1000U),
            "Stock ft2 pickup unit differs");
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\FGX1\\FGX1.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    Trail_Init();
    auto* building = Build_Alloc();
    Build_InitActorFields(building, type, 0, 3010, 15, 15, true);
    // Isolate the pickup entry from full building completion: the real actor
    // allocator and weak handles are used, but the building is not enrolled.
    auto* unit = Units_NewAt(pickup_type, 0, 3011, 15, 15);
    UnitId_Setup(&building->associated_unit, unit);
    BuildId_Setup(&unit->building_handle_168, building);
    const auto original_handle = unit->building_handle_168;
    --unit->building_handle_168.id;
    issue(unit);
    require(!unit->building_handle_168.pointer && unit->building_handle_168.id == -1 &&
            !actor_word(unit, 0x58), "Stale pickup handle was not a stock no-op");
    unit->building_handle_168 = original_handle;
    auto* bytes = reinterpret_cast<std::byte*>(unit);
    const auto expect_pickup = [&](auto& field, auto value) {
        const auto original = field;
        field = value;
        auto* part = unit->primary_part.get();
        const auto before = *unit;
        const auto part_before = *part;
        Units_OrderStop(unit);
        auto expected = *unit;
        const auto part_expected = *part;
        *unit = before;
        *part = part_before;
        auto* expected_bytes = reinterpret_cast<std::byte*>(&expected);
        store_word(expected_bytes + 0x58, 12);
        store_word(expected_bytes + 0x5C, 91);
        store_word(expected_bytes + 0x60, 0);
        issue(unit);
        require(!std::memcmp(&expected, unit, sizeof(expected)) &&
                !std::memcmp(&part_expected, part, sizeof(part_expected)),
                "Pickup must stop and stamp the order without unrelated actor or part changes");
        *unit = before;
        *part = part_before;
        field = original;
    };
    cell<std::uint32_t>(0x007275BCU) = 91;
    expect_pickup(cell<int>(0x005EB7E4U), 1);
    expect_pickup(cell<std::uint8_t>(0x0074F161U), std::uint8_t{1});
    expect_pickup(unit->primary_part->mode, 2);
    const auto idle_unit = *unit;
    portmaster::store_word(bytes + 0x188, 1);
    auto active_expected = *unit;
    auto* active_bytes = reinterpret_cast<std::byte*>(&active_expected);
    store_word(active_bytes + 0x58, 12);
    store_word(active_bytes + 0x5C, 91);
    store_word(active_bytes + 0x60, 0);
    store_word(active_bytes + 0x18C, 1);
    issue(unit);
    require(!std::memcmp(unit, &active_expected, sizeof(active_expected)),
            "Moving unit must defer the stop, retain its motion and publish pickup");
    *unit = idle_unit;

    portmaster::store_word(bytes + 0x64, 123);
    issue(unit);
    require(actor_word(unit, 0x58) == 12 && actor_word(unit, 0x5C) == 91 &&
            !actor_word(unit, 0x60) && actor_word(unit, 0x64) == 123 &&
            !actor_word(unit, 0x188) && !actor_word(unit, 0x18C) && !actor_word(unit, 0x1B0) &&
            BuildId_Ptr(&unit->building_handle_168) == building,
            "Pickup order fields or initial path state differ");
    Units_RetirePlacedActor(unit);
    require(unit->id == -1 && !actor_word(unit, 0x58) && !unit->building_handle_168.pointer &&
            !UnitId_Valid(&building->associated_unit), "Retirement retained pickup state or a live weak handle");
    Build_Free(building);
    Build_DeAlloc();
    Build_Close();
    Units_FlushAvailList();
    Parts_FlushAvailList();
    Trail_Close();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    std::puts("PASS stock ft2/FGundergtunnel pickup: idle order, stale handle, live and deferred stop, and retirement");
}

void check_move(EnginePlatform& engine) {
    engine.bind(0x004A1430U, &Units_SOrderMove);
    engine.bind(0x004A1430U, &Units_PreflightSOrderMove);
    const auto issue = orig_fn<decltype(&Units_SOrderMove)>(0x004A1430U);
    const auto preflight = orig_fn<decltype(&Units_PreflightSOrderMove)>(0x004A1430U);
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\FGX1\\FGX1.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    Trail_Init();
    auto* type = Units_FindType("FGConstructionCrew");
    require(type, "Missing stock move actor definition");
    auto* unit = Units_NewAt(type, 0, 7070, 15, 15);
    auto* part = unit->primary_part.get();
    auto& group = cell<std::uint32_t>(0x005E5D04U);
    auto& queue = cell<PATH_UNIT_QUEUE>(0x0074F534U);
    auto* bytes = reinterpret_cast<std::byte*>(unit);
    const UNIT initial = *unit;
    const PART initial_part = *part;
    group = 43;
    cell<std::uint32_t>(0x007275BCU) = 912;
    const auto refused = [&](int x, int y, std::string_view expected) {
        bool caught = false;
        try { preflight(unit, x, y); }
        catch (const std::logic_error& error) { caught = error.what() == expected; }
        require(caught && !std::memcmp(unit, &initial, sizeof(initial)) &&
                !std::memcmp(part, &initial_part, sizeof(initial_part)) && group == 43 && !queue.count,
                "Unavailable standing move mutated actor, parts or request state");
    };
    refused(0, 16, "Standing move target is outside the loaded map");
    issue(unit, 0, 16);
    require(!std::memcmp(unit, &initial, sizeof(initial)) &&
            !std::memcmp(part, &initial_part, sizeof(initial_part)) && group == 43 && !queue.count,
            "Rejected invalid live move changed actor, parts or request state");
    refused(16, 16, "Missing native Pathsrch_PrepareLine binding");
    engine.bind(0x004099A0U, &Pathsrch_PrepareLine);
    refused(16, 16, "Standing move requires initialized path frontier and cells");

    // Same-tile moves are real orders but do not ask for a path.
    group = UINT32_MAX;
    store_word(bytes + 0x70, 0xABCDEF01U);
    issue(unit, 15, 15);
    require(group == 1 && actor_word(unit, 0x58) == 2 && actor_word(unit, 0x5C) == 912 &&
            actor_word(unit, 0x60) == 15 && actor_word(unit, 0x64) == 15 && actor_word(unit, 0x68) == UINT32_MAX &&
            !actor_word(unit, 0x6C) && actor_word(unit, 0x70) == 0xABCDEF01U &&
            actor_word(unit, 0x1BC) == UINT32_MAX && unit->path_target_x == 15 && unit->path_target_y == 15 &&
            !queue.count, "Same-tile order, timestamp, group wrap or untouched payload differs");

    // The stock lower order defers instead of replacing an in-flight move.
    store_word(bytes + 0x188, 1);
    part->mode = 2;
    part->order = 1;
    issue(unit, 17, 16);
    require(group == 2 && actor_word(unit, 0x188) == 1 && actor_word(unit, 0x18C) == 3 &&
            actor_word(unit, 0x194) == 17 && actor_word(unit, 0x198) == 16 && actor_word(unit, 0x19C) == 1 &&
            actor_word(unit, 0x60) == 17 && actor_word(unit, 0x64) == 16 && actor_word(unit, 0x68) == 1 &&
            unit->path_target_x == 15 && !queue.count && part->order == 4,
            "Deferred movement and active part stop differ from stock");
    const auto retirement_refuses = [&] {
        const auto before = *unit;
        const auto ring_before = queue;
        bool rejected = false;
        try { Units_RetirePlacedActor(unit); }
        catch (const std::logic_error&) { rejected = true; }
        require(rejected && !std::memcmp(unit, &before, sizeof(before)) &&
                !std::memcmp(&queue, &ring_before, sizeof(queue)) &&
                Units_IdToUnitPtr(unit->id, unit->team) == unit &&
                Units_UnitAtMapLevel(unit->map_level, unit->tile_x, unit->tile_y) == unit,
                "Refused retirement mutated the actor, path ring or spatial links");
    };
    unit->interpolation = 1;
    retirement_refuses();
    unit->interpolation = 0;
    store_word(bytes + 0x19C, 9);
    retirement_refuses();
    store_word(bytes + 0x19C, 1);
    Units_RetirePlacedActor(unit);
    require(unit->id == -1 && !actor_word(unit, 0x58) && !actor_word(unit, 0x188) && !actor_word(unit, 0x18C),
            "Cold deferred order blocked genuine actor retirement");

    unit = Units_NewAt(type, 0, 7071, 15, 15);
    bytes = reinterpret_cast<std::byte*>(unit);
    Pathsrch_Init(0x4000, 0, 16);
    Pathsrch_Reset();
    Path_Init();
    const UNIT queued_initial = *unit;
    const PART queued_initial_part = *unit->primary_part.get();
    preflight(unit, 17, 18);
    require(group == 2 && !queue.count && !std::memcmp(unit, &queued_initial, sizeof(queued_initial)) &&
            !std::memcmp(unit->primary_part.get(), &queued_initial_part, sizeof(queued_initial_part)),
            "Move admission changed actors or queued a path");
    issue(unit, 17, 18);
    require(actor_word(unit, 0x58) == 2 && actor_word(unit, 0x5C) == 912 &&
            actor_word(unit, 0x60) == 17 && actor_word(unit, 0x64) == 18 &&
            actor_word(unit, 0x68) == 2 && !actor_word(unit, 0x6C) &&
            actor_word(unit, 0x188) == 3 && actor_word(unit, 0x1BC) == 2 &&
            unit->path_target_x == 17 && unit->path_target_y == 18 &&
            actor_word(unit, 0x1C8) == 17 && actor_word(unit, 0x1CC) == 18 &&
            queue.count == 1 && queue.entries[queue.read_index].unit.get() == unit &&
            queue.entries[queue.read_index].generation == unit->id && unit->tile_x == 15 && unit->tile_y == 15,
            "Native path submission, standing move record or unchanged position differed");
    auto& queued_unit = queue.entries[queue.read_index];
    --queued_unit.generation;
    retirement_refuses();
    ++queued_unit.generation;
    auto& dispatched = cell<LegacyRef<UNIT>>(0x0074F4F0U);
    dispatched = engine.memory().reference(unit);
    retirement_refuses();
    dispatched = {};
    // A retained block uses the real path owner registry, not a stand-in.
    auto* path = reinterpret_cast<PATH*>(unit->empty_path);
    require(Path_Push(path, 16, 15), "Cannot allocate an actor-owned path block");
    const auto block = path->head;
    path->tail = {};
    retirement_refuses();
    path->tail = block;
    Units_RetirePlacedActor(unit);
    require(unit->id == -1 && !queue.count && !actor_word(unit, 0x58) && !actor_word(unit, 0x188) &&
            !path->head && !path->tail && !path->count && !Units_IdToUnitPtr(7071, 0),
            "Retirement left a real path request, path block or actor published");
    Path_Shutdown();
    bool freed = false;
    try { (void)engine.memory().allocation_size({block.value}); }
    catch (const std::out_of_range&) { freed = true; }
    require(freed, "Owned path block was not returned to the pool before teardown");
    Pathsrch_Shutdown();
    Units_FlushAvailList();
    Parts_FlushAvailList();
    Trail_Close();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    std::puts("PASS stock FGConstructionCrew Move: deferred and queued retirement, owned path cleanup and atomic refusal");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init() && Sound_Init(0, 0), "Cannot initialize stock asset services");
    const auto init_class = [](const char* name, LegacyWord address) {
        auto& index = cell<int>(address);
        require(PackMan_RegisterClass(name, &index), "Cannot register archive class");
        return &index;
    };
    auto* sprites = init_class("sprites", 0x0074D6A8U);
    auto* sprites_ex = init_class("spritesEx", 0x0074D6ACU);
    auto* sounds = init_class("sounds", 0x0074D6A0U);
    auto* sounds_ex = init_class("soundsEx", 0x0074D6A4U);
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    set_packman_edition(true);
    PackMan_AddConfig("$GAME", "PackmnEx.cfg");
    Sprite_Init();
    Sprite_SetPackClass(sprites, sprites_ex);
    Sound_SetPackClass(sounds, sounds_ex);
    Sound_SetMaxCache(1024 * 1024);
    MLString_Init();
    require(MLString_Open("$GAME/LOCAL/MLSTRING.CFG", 0, 1) &&
            MLString_Open("$GAME/LOCAL/MlstrnEx.cfg", 0, 0), "Cannot load localization");
    cell<int>(0x0074D704U) = 1;
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    Weapon_Init();
    MP_Teams_Init();
    Sortdisp_Init();
    Seemap_Init();
    Trail_Init();
    Team_SetDefaults();
    install_fog_bindings(engine);
    install_mapgrid_bindings(engine);
    install_unit_occupancy_binding(engine);
    engine.bind(0x00433030U, &Sound_InitEffect);
    engine.bind(0x004C2070U, &PREREQ_Add);
    engine.bind(0x004C21A0U, &PREREQ_Remove);
    engine.bind(0x004A1E00U, &Units_SOrderFollowLocalTrail);
    engine.bind(0x004A1FF0U, &Units_SOrderAutomove);
    engine.bind(0x004A1FA0U, &Units_SOrderPickUp);
    engine.bind(0x00473630U, &Units_SymToTypePtr);
    require(Textfile_LoadDamageFile("$GAME/DEFTXTEX/DAMAGE.TXT", 0) &&
            Textfile_LoadEffectTypes("$GAME/DEFTXTEX/TRNEFF.TXT", 0) &&
            Textfile_LoadAnimationFile("$GAME/DEFTXTEX/ANIMATE.TXT", 0) &&
            Textfile_LoadWeaponFile("$GAME/DEFTXTEX/WEAPON.TXT", 0) &&
            Textfile_LoadUnitTypes("$GAME/DEFTXTEX/UNITS.TXT", 0), "Cannot load stock Expansion definitions");
    check("dark\\scenario\\FIXED\\FGX1\\FGX1.map", "dark/scenario/FIXED/FGX1/FGX1.scn", 1343, true);
    Trail_Init();
    check("dark\\scenario\\FIXED\\FGX6\\Fgx6.map", "dark/scenario/FIXED/FGX6/Fgx6.scn", 567, false);
    check_pickup();
    check_move(engine);
    Sortdisp_FreeLists();
    MP_Teams_Delete();
    Units_ResetTypeRegistry();
    Parts_ResetTypeRegistry();
    Weapon_Close();
    Expl_Init();
    Anim_Init();
    Effects_Shutdown();
    Damage_Close();
    MLString_Shutdown();
    Sprite_Done();
    Sound_Close();
    PackMan_Done();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
