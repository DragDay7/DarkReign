#include "render/anim.h"
#include "world/cre.h"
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
#include "sim/unitact.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"
#include "sim/unitmove.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;
auto& memory() { return EnginePlatform::current().memory(); }
template<class T> T& at(LegacyWord address) { return *memory().get(LegacyRef<T>{address}); }

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

UNIT_TYPE* load_stock_rig(EnginePlatform& engine) {
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init() && Sound_Init(0, 0), "native stock asset services");
    Sprite_Init();
    MLString_Init();
    require(MLString_Open("$GAME/LOCAL/MLSTRING.CFG", 0, 1), "stock strings");
    auto* sprites = &at<int>(0x0074D6A8U);
    auto* sprites_ex = &at<int>(0x0074D6ACU);
    auto* sounds = &at<int>(0x0074D6A0U);
    auto* sounds_ex = &at<int>(0x0074D6A4U);
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("spritesEx", sprites_ex) &&
            PackMan_RegisterClass("sounds", sounds) && PackMan_RegisterClass("soundsEx", sounds_ex),
            "stock pack classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    Sprite_SetPackClass(sprites, sprites_ex);
    Sound_SetPackClass(sounds, sounds_ex);
    engine.bind(0x00433030U, &Sound_InitEffect);
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    MP_Teams_Init();
    Trail_Init();
    Seemap_Init();
    Sortdisp_Init();
    Team_SetDefaults();
    ScenarioTeamFields::get<ScenarioTeamFields::type>(0) = 1; // Local human path heuristic.
    require(Textfile_LoadDamageFile("$GAME/DEFTXT/DAMAGE.TXT", 0) &&
            Textfile_LoadEffectTypes("$GAME/DEFTXT/TRNEFF.TXT", 0) &&
            Textfile_LoadAnimationFile("$GAME/DEFTXT/ANIMATE.TXT", 0), "stock movement definitions");
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> file(
        Textfile_Open("$GAME/DEFTXT/UNITS.TXT", 0), Textfile_Close);
    char token[64]{};
    require(file && Textfile_NextToken(file.get(), token, sizeof(token)) &&
            std::string_view(token) == "DefineUnitType" && Textfile_ParseUnitType(file.get()), "stock rig definition");
    auto* rig = Units_FindType("FGConstructionCrew");
    require(rig && rig->part_count == 1, "stock one-part rig");
    return rig;
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    install_mapgrid_bindings(engine);
    install_fog_bindings(engine);
    install_unit_occupancy_binding(engine);
    install_unit_location_bindings(engine);
    engine.bind(0x004C2070U, &PREREQ_Add);
    engine.bind(0x004C21A0U, &PREREQ_Remove);
    engine.bind(0x00471EC0U, &Units_ClaimTile);
    engine.bind(0x00471FF0U, &Units_UnClaimTile);
    engine.bind(0x00405820U, &Path_Clear);
    engine.bind(0x00405890U, &Path_Push);
    engine.bind(0x00405E70U, &Path_Peek);
    engine.bind(0x004099A0U, &Pathsrch_PrepareLine);
    engine.bind(0x004A4C60U, &Units_ProcessSOMove);
    engine.bind(0x004424A0U, &Units_ProcessOrderState);
    engine.bind(0x00468EA0U, &Parts_Process);
    const auto tick = engine.find_function<decltype(&Units_ProcessOrderState)>(0x004424A0U);
    const auto standing = engine.find_function<decltype(&Units_ProcessSOMove)>(0x004A4C60U);
    const auto part_tick = engine.find_function<decltype(&Parts_Process)>(0x00468EA0U);
    require(tick && standing && part_tick, "typed native order-state dispatchers");
    auto* rig = load_stock_rig(engine);

    constexpr char map[] = "dark\\scenario\\FIXED\\M01F\\M01F.map";
    Map_LoadTerrainLayer(map);
    std::memcpy(memory().resolve(0x0074EA24U, sizeof(map)), map, sizeof(map));
    CRE_Init();
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    Path_Init();
    Pathsrch_Init(50, 50, 200);
    Pathsrch_Reset();
    const auto* foot = Effects_FindSymbol("Foot");
    require(foot, "stock foot effect");
    int sx = 0, sy = 0;
    for (int y = 3; y < map_height() - 3 && !sx; ++y) {
        for (int x = 3; x < map_width() - 5 && !sx; ++x) {
            const auto region = CRE_Get_Region_For_X_Y(foot->index, x, y);
            const auto height = Line_GetElement(x, y, __FILE__, __LINE__)->height_word;
            int speed{}, grade{};
            Units_GetTileEffects(rig, x, y, &speed, &grade);
            bool same = region && speed > 0 && ((height >> 5) & 31U) == 31;
            for (int dx = 1; dx <= 3 && same; ++dx) {
                same = CRE_Get_Region_For_X_Y(foot->index, x + dx, y) == region &&
                       Line_GetElement(x + dx, y, __FILE__, __LINE__)->height_word == height &&
                       Units_GetTileEffects(rig, x + dx, y, nullptr, nullptr) == speed;
            }
            for (int dx = 2; dx <= 3 && same; ++dx) {
                same = CRE_Get_Region_For_X_Y(foot->index, x + dx, y - 1) == region &&
                       Line_GetElement(x + dx, y - 1, __FILE__, __LINE__)->height_word == height &&
                       Units_GetTileEffects(rig, x + dx, y - 1, nullptr, nullptr) == speed;
            }
            if (same) { sx = x; sy = y; }
        }
    }
    require(sx && sy, "flat stock Foot corridor");
    auto* unit = Units_NewAt(rig, 0, 100, sx, sy);
    auto& part = *unit->primary_part.get();
    auto& display = *memory().get(part.element);
    require(part.angle == 0, "stock rig starts facing east");
    const auto base = memory().encode(unit);
    auto& path = at<PATH>(base + 0x1A8);
    auto& mode = at<unsigned>(base + 0x188);
    auto& group = at<unsigned>(base + 0x1BC);
    auto& ready = at<std::uint8_t>(base + 0x1E8);
    auto& speed = at<std::uint8_t>(base + 0x1D8);
    auto& target = at<std::uint8_t>(base + 0x1D9);
    require(unit->tile_x == sx && unit->tile_y == sy, "stock placement");
    unit->autonomy = 0; // Test the stock no-attack policy, not target acquisition.
    at<unsigned>(0x005E5D04U) = 75;
    Units_SOrderMove(unit, sx + 2, sy);
    auto& standing_kind = at<int>(base + 0x58);
    auto& tries = at<unsigned>(base + 0x6C);
    require(standing_kind == 2 && !tries, "standing order published by the real move entry");
    const UNIT before_poll = *unit;
    standing(unit);
    require(!std::memcmp(unit, &before_poll, sizeof(UNIT)),
            "queued target scan with no eligible targets must preserve the order");
    tick(unit);
    require(!ready && mode == 3 && group == 75, "queued unready path does not promote");
    Pathsrch_ProcessQueue();
    int nx{}, ny{}, gx{}, gy{};
    require(ready == 1 && path.count == 2 && Path_Peek(&path, &nx, &ny, 0) &&
            Path_Peek(&path, &gx, &gy, 1) && nx == sx + 1 && gx == sx + 2 && ny == sy && gy == sy,
            "native A* must produce the straight two-tile route");
    require(!engine.find_function<decltype(&Path_Pop)>(0x00405D40U) &&
            mode == 3 && group == 75 && unit->tile_x == sx && unit->pixel_x == sx * 24 &&
            !unit->interpolation && Units_UnitAtMapLevel(1, sx, sy) == unit,
            "queued path must start without a dynamic Path_Pop binding or world mutation");
    auto* blocker = Units_NewAt(rig, 0, 130, nx, ny);
    part.angle = 0x1000000U;
    const PART before_promotion = part;
    tick(unit);
    require(mode == 1 && !group && ready == 1 && path.count == 2 && unit->tile_x == sx &&
            unit->pixel_x == sx * 24 && !unit->interpolation &&
            !std::memcmp(&part, &before_promotion, sizeof(PART)) &&
            Units_UnitAtMapLevel(1, sx, sy) == unit && Units_UnitAtMapLevel(1, nx, ny) == blocker,
            "stock promotion must not inspect angle, consume the path, or change either tile claim");
    part.angle = 0;
    tick(unit);
    require(Units_UnitAtMapLevel(1, sx, sy) == unit && Units_UnitAtMapLevel(1, nx, ny) == blocker &&
            unit->tile_x == sx && unit->pixel_x == sx * 24 && !unit->interpolation &&
            (!Path_Peek(&path, &nx, &ny, 0) || nx != sx + 1 || ny != sy || mode == 2),
            "stock obstacle handling must preserve both claims and avoid stepping onto the blocker");
    Units_RetirePlacedActor(blocker);

    Units_SOrderMove(unit, gx, gy);
    if (mode == 1) tick(unit); // A moving lower order defers replacement to the next tick.
    Pathsrch_ProcessQueue();
    require(ready && path.count == 2 && Path_Peek(&path, &nx, &ny, 0) && nx == sx + 1 && ny == sy,
            "unblocked route must be laid again from the original tile");
    tick(unit);
    require(mode == 1 && !group && ready == 1 && path.count == 2 && unit->tile_x == sx &&
            unit->pixel_x == sx * 24 && !unit->interpolation, "mode-3 promotion must be its own stock tick");
    tick(unit);
    int terrain_speed{}, grade{};
    Units_GetTileEffects(rig, nx, ny, &terrain_speed, &grade);
    SPRITE_SECTION section{};
    Sprite_SectionInfo(part.sprite.get(), part.base_animation, &section);
    require(path.count == 1 && unit->tile_x == nx && unit->destination_x == sx && unit->pixel_x == sx * 24 &&
            target > 3 && speed == 3 && unit->interpolation == 3 && at<LegacyWord>(base + 0x1E0) == 0x005D4D50U &&
            Units_UnitAtMapLevel(1, sx, sy) == nullptr && Units_UnitAtMapLevel(1, nx, ny) == unit &&
            Fog_Visible(nx, ny, unit->team) && part.mode == 3 &&
            part.animation == part.base_animation && part.animation_mode == 1 &&
            part.animation_rate == ((terrain_speed * 65536 / 150) >> 8) * (section.scale >> 8),
            "native claim transfer, stock initial acceleration and animation without a pixel snap");

    while (unit->interpolation < 100) {
        const auto previous = unit->interpolation;
        const auto next_speed = std::min<int>(speed + 3, target);
        const auto sample = at<std::int8_t>(0x005D4D50U + 3U * previous);
        tick(unit);
        part_tick(&part);
        require(unit->pixel_x == sx * 24 + sample && unit->pixel_y == sy * 24 &&
                unit->interpolation == previous + next_speed && speed == next_speed && path.count == 1 &&
                display.x == unit->pixel_x && display.y == unit->pixel_y &&
                Sortdisp_GetFrame(&display) == Parts_GetDisplayFrame(&part),
                "stock data sample and acceleration for every first-tile tick");
    }
    const auto carry = unit->interpolation - 100U;
    tick(unit);
    require(!path.count && unit->tile_x == gx && unit->destination_x == nx &&
            !Units_UnitAtMapLevel(1, nx, ny) && Units_UnitAtMapLevel(1, gx, gy) == unit &&
            unit->pixel_x == nx * 24 + at<std::int8_t>(0x005D4D50U + 3U * carry) &&
            unit->interpolation == carry + speed, "second real step keeps fractional rollover and consumes one path node");
    while (unit->interpolation < 100) tick(unit);
    unit->path_target_x = gx + 1;
    tick(unit);
    const bool stop_loop = part.stop_animation != -1;
    const auto stop_animation = stop_loop ? part.stop_animation : part.base_animation;
    Sprite_SectionInfo(part.sprite.get(), stop_animation, &section);
    require(!mode && ready == 1 && !unit->interpolation && !speed && !target && !path.count &&
            unit->pixel_x == gx * 24 && unit->pixel_y == gy * 24 &&
            unit->destination_x == gx && unit->destination_y == gy &&
            part.order == 4 && part.animation == stop_animation && part.animation_mode == stop_loop &&
            part.animation_rate == 256 * (section.scale >> 8) && Units_UnitAtMapLevel(1, gx, gy) == unit,
            "nearby exhausted route must restore stock idle coordinates and stop animation without giving up its claim");
    standing(unit);
    require(!standing_kind && tries == 1 && unit->autonomy == unit->initial_autonomy &&
            unit->tenacity == unit->initial_tenacity && unit->self_preservation == unit->initial_self_preservation,
            "standing move completion must clear the order and restore the stock behavior defaults");
    part_tick(&part);
    require(part.mode == 4 && !part.order && display.x == unit->pixel_x && display.y == unit->pixel_y,
            "part tick must publish the exact endpoint and advance the queued stop");
    part_tick(&part);
    require(!part.mode && !part.order, "stopped part must become available for the next order");
    // The next command must reuse the actor, not a reset copy of its state.
    unit->autonomy = 0;
    Units_SOrderMove(unit, gx + 1, gy);
    require(standing_kind == 2 && mode == 3 && !ready && !tries, "next order must reset path readiness and attempts");
    Pathsrch_ProcessQueue();
    require(ready && path.count == 1, "next order must publish its own path");
    for (int cycle = 0; cycle < 40 && mode; ++cycle) {
        tick(unit);
        part_tick(&part);
    }
    standing(unit);
    require(!mode && !standing_kind && tries == 1 &&
            !Units_UnitAtMapLevel(1, gx, gy) && Units_UnitAtMapLevel(1, gx + 1, gy) == unit &&
            display.x == (gx + 1) * 24 && display.y == gy * 24,
            "second real standing order must complete on the same actor");
    part_tick(&part);
    require(!part.mode, "second stop must leave the part idle");
    unit->autonomy = 0;
    Units_SOrderMove(unit, gx, gy);
    Pathsrch_ProcessQueue();
    require(ready && path.count == 1, "westbound order must find the real return path");
    tick(unit);
    tick(unit);
    const auto turn_rate = part.type->rotation_speed;
    constexpr unsigned west = 128U << 16;
    require(mode == 1 && part.mode == 3 && part.target_angle == west && !part.angle && path.count == 1,
            "westbound route must turn before consuming a path node");
    for (int turns = 0; part.angle != west; ++turns) {
        require(turns < 64, "stock rig failed to finish its turn");
        const auto expected = (part.angle - std::min((part.angle - west) & 0xFFFFFFU, turn_rate)) & 0xFFFFFFU;
        tick(unit);
        part_tick(&part);
        require(part.angle == expected && display.x == (gx + 1) * 24 && path.count == 1 &&
                Units_UnitAtMapLevel(1, gx + 1, gy) == unit && !Units_UnitAtMapLevel(1, gx, gy),
                "in-place turn must use stock angular steps without consuming the route");
    }
    for (int cycle = 0; cycle < 40 && mode; ++cycle) {
        tick(unit);
        part_tick(&part);
    }
    standing(unit);
    require(!mode && !standing_kind && part.angle == west && Units_UnitAtMapLevel(1, gx, gy) == unit &&
            !Units_UnitAtMapLevel(1, gx + 1, gy) && display.x == gx * 24,
            "westbound standing order must finish after turning");
    part_tick(&part);
    unit->autonomy = 0;
    Units_SOrderMove(unit, gx + 1, gy - 1);
    Pathsrch_ProcessQueue();
    require(ready && path.count == 1, "stock ground diagonal must be one search step");
    constexpr unsigned northeast = 32U << 16;
    const auto diagonal_samples = 0x005D4D50U + 300U * at<std::uint8_t>(0x005D5458U + 9);
    for (int cycle = 0; cycle < 100 && mode; ++cycle) {
        const auto previous = unit->interpolation;
        tick(unit);
        part_tick(&part);
        if (previous > 0 && previous < 100) {
            require(at<LegacyWord>(base + 0x1E0) == diagonal_samples && part.angle == northeast &&
                    unit->pixel_x == gx * 24 + at<std::int8_t>(diagonal_samples + 3U * previous) &&
                    unit->pixel_y == gy * 24 + at<std::int8_t>(diagonal_samples + 3U * previous + 1),
                    "diagonal must follow the stock two-axis interpolation samples");
        }
    }
    standing(unit);
    require(!mode && !standing_kind && part.angle == northeast && Units_UnitAtMapLevel(1, gx + 1, gy - 1) == unit &&
            !Units_UnitAtMapLevel(1, gx, gy) && display.x == (gx + 1) * 24 && display.y == (gy - 1) * 24,
            "diagonal order must complete on the real terrain and display");
    part_tick(&part);
    unit->autonomy = 0;
    Units_SOrderMove(unit, gx - 1, gy);
    Pathsrch_ProcessQueue();
    int corner_x{}, corner_y{};
    require(ready && path.count == 2 && Path_Peek(&path, &corner_x, &corner_y, 0) &&
            corner_x == gx && (corner_y == gy || corner_y == gy - 1),
            "stock A* must find an adjacent turn between west and southwest legs");
    const unsigned first_direction = corner_y == gy ? 5 : 4;
    const unsigned second_direction = corner_y == gy ? 4 : 5;
    const unsigned shape_index = ((second_direction - (first_direction & ~1U)) & 7U) + (first_direction & 1U) * 8U;
    const auto sample_address = 0x005D4D50U + 300U * at<std::uint8_t>(0x005D5458U + shape_index);
    bool saw_curve = false;
    for (int cycle = 0; cycle < 140 && mode; ++cycle) {
        const auto previous = unit->interpolation;
        const bool sampling_corner = previous > 0 && previous < 100 && path.count == 1;
        tick(unit);
        part_tick(&part);
        if (sampling_corner) {
            const auto sample = sample_address + 3U * previous;
            const auto heading = static_cast<std::uint8_t>(128 + at<std::int8_t>(sample + 2));
            const auto transform = 0x005D5478U + 6U;
            const int sample_x = at<std::int8_t>(sample), sample_y = at<std::int8_t>(sample + 1);
            int dx = at<std::uint8_t>(transform) ? -sample_x : sample_x;
            int dy = at<std::uint8_t>(transform + 1) ? -sample_y : sample_y;
            if (at<std::uint8_t>(transform + 2)) std::swap(dx, dy);
            require(at<LegacyWord>(base + 0x1E0) == sample_address &&
                    part.angle == (static_cast<unsigned>(heading) << 16) &&
                    display.x == (gx + 1) * 24 + dx && display.y == (gy - 1) * 24 + dy &&
                    Units_UnitAtMapLevel(1, corner_x, corner_y) == unit,
                    "curved step must use stock lookahead samples for position and heading");
            saw_curve |= heading != first_direction * 32U;
        }
    }
    standing(unit);
    require(saw_curve && !mode && !standing_kind && display.x == (gx - 1) * 24 && display.y == gy * 24 &&
            Units_UnitAtMapLevel(1, gx - 1, gy) == unit && !Units_UnitAtMapLevel(1, corner_x, corner_y),
            "curved order must finish at the authored destination");
    Units_RetirePlacedActor(unit);
    Units_FlushAvailList();
    Parts_FlushAvailList();
    Pathsrch_Shutdown();
    Path_Shutdown();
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
    MLString_Shutdown();
    Sprite_Done();
    Sound_Close();
    PackMan_Done();
    std::puts("PASS stock M01F rig: consecutive standing moves, cardinal/diagonal routes, stock curves and retirement");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native ground step: %s\n", error.what());
    return 1;
}
