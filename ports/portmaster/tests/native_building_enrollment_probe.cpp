#include "ai/ai.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/building_minimap_record.h"
#include "sim/buildid.h"
#include "render/effects.h"
#include "world/fog.h"
#include "core/id.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "sim/scenario_team_fields.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/textfile.h"
#include "io/tfbuild.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "sim/unitmisc.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

MAPCELL& cell(int x, int y) { return *Line_GetElement(x, y, __FILE__, __LINE__); }

BUILDING_TYPE* load_stock_hq(EnginePlatform& engine) {
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "initialize PackMan");
    auto* base = engine.memory().get(LegacyRef<int>{0x0074D6A8U});
    auto* expansion = engine.memory().get(LegacyRef<int>{0x0074D6ACU});
    require(PackMan_RegisterClass("sprites", base) && PackMan_RegisterClass("spritesEx", expansion) &&
            PackMan_AddPackFile("$GAME\\graphics", "sprites.ftg", base) &&
            PackMan_AddPackFile("$GAME\\graphics\\barren", "sprites.ftg", base), "register stock sprite packs");
    Sprite_Init();
    Sprite_SetPackClass(base, expansion);
    require(Textfile_LoadOvlEffects("$GAME\\deftxt\\OVLEFF.TXT", 0), "load stock OVLEFF rules");

    // Load only stock FH1 directives consumed by the enrollment stage.
    // The fixture does not substitute for BUILD.TXT's full parser coverage.
    auto* type = Build_NewType();
    require(type != nullptr, "reserve FH1 definition");
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> input(
        Textfile_Open("$GAME\\deftxt\\BUILD.TXT", 0), Textfile_Close);
    require(input != nullptr, "open stock BUILD.TXT");
    char token[64]{};
    require(Textfile_SpecificToken(input.get(), "DefineBuildingType", token) &&
            Textfile_GetArgumentBegin(input.get()) && Textfile_GetString(input.get(), token, sizeof(token)) &&
            std::string_view(token) == "fh1" && Textfile_GetArgumentEnd(input.get()) &&
            Textfile_GetBlockBegin(input.get()), "find original FH1 block");
    std::strcpy(type->symbol, token);
    int depth = 1;
    while (depth && Textfile_NextToken(input.get(), token, sizeof(token))) {
        const std::string_view command(token);
        if (command == "{") ++depth;
        else if (command == "}") --depth;
        else if (depth == 1) {
            if (command == "SetBuildingImages") require(Textfile_ParseSetBuildingImages(type, input.get(), 1), "parse stock artwork");
            else if (command == "SetShadowImage") require(Textfile_ParseSetBuildingShadowImage(type, input.get(), 1), "parse stock shadow");
            else if (command == "SetBay") require(Textfile_ParseSetBay(type, input.get(), 1), "parse stock bay");
            else if (command == "SetSeeingRange") require(Textfile_ParseSetSeeingRange(type, input.get(), 1), "parse stock sight");
            else if (command == "SetSeeingHeight") require(Textfile_ParseSetSeeingHeight(type, input.get(), 1), "parse stock height");
            else if (command == "SetHitpoints") require(Textfile_ParseSetHitpoints(input.get(), 1, &type->hitpoints, &type->field_174), "parse stock HP");
        }
    }
    require(!depth && type->footprint && type->hitpoints == 1200 && type->prerequisite_data[0] == 8,
            "FH1 stock enrollment fields");
    type->overlay_sprites[0] = Textfile_SearchLoadSprite(type->base_image);
    type->overlay_sprites[1] = Textfile_SearchLoadSprite(type->idle_image);
    type->overlay_sprites[2] = Textfile_SearchLoadSprite(type->shadow_image);
    type->damaged_sprite = Textfile_SearchLoadSprite(type->damaged_image);
    const auto width = static_cast<unsigned>(Sprite_XSize(type->overlay_sprites[0]));
    const auto height = static_cast<unsigned>(Sprite_YSize(type->overlay_sprites[0]));
    type->placement |= ((width / 24U) << 16U) | ((height / 24U) << 20U);
    type->pixel_size |= width | (height << 12U);
    require(width / 24 == 5 && height / 24 == 6, "FH1 stock sprite and footprint agree");
    return type;
}

std::pair<int, int> find_site(BUILDING_TYPE* type) {
    // Choose a valid stock site where Ovl_GetEffects' cliff normalization
    // cannot change an initial height (Ovl_ReplaceEffects isn't an undo log).
    for (int y = 10; y + 6 < map_height(); ++y) {
        for (int x = 10; x + 5 < map_width(); ++x) {
            if (!Build_CanBuildHere(type, x, y, nullptr, nullptr)) continue;
            bool stable = true;
            for (int dy = 0; dy < 6; ++dy)
                for (int dx = 0; dx < 5; ++dx) {
                    const auto variants = Map_TileId(x + dx, y + dy);
                    stable &= (variants & 0xFU) && (variants & 0xF0U) && (variants & 0xF00U) && (variants & 0xF000U);
                }
            if (stable) return {x, y};
        }
    }
    throw std::runtime_error("No legal, reversible FH1 site in stock M01F");
}

void released(LegacyAddressSpace& memory, LegacyWord word, const char* message) {
    try { memory.resolve(word, 1); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    const auto word = [&](LegacyWord va) { return load_word(memory.resolve(va, 4)); };
    constexpr int team = 1, id = 50;
    Build_Init();
    Effects_Init();
    Team_SetDefaults();
    store_word(memory.resolve(0x0074D664U, 4), team);
    Id_Reset();
    install_mapgrid_bindings(engine);
    install_fog_bindings(engine);
    install_unit_construct_queue_bindings(engine);
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    Sortdisp_Init();
    Seemap_Init();
    engine.bind(0x0047CCF0U, &Sortdisp_GetExtent);
    engine.bind(0x004C65F0U, &Build_MaybeUnFogAll);
    engine.bind(0x004754E0U, &Ovl_SetRenderType);
    engine.bind(0x00475500U, &Ovl_SetFrame);
    engine.bind(0x004898B0U, &AI_BuildingRemoveUnderConstruction);
    require(word(0x005EB7E4U) == 0, "exercise the genuine stock cold-AI path");

    auto* type = load_stock_hq(engine);
    const std::array sprite_words{
        memory.encode(type->overlay_sprites[0].get()), memory.encode(type->overlay_sprites[1].get()),
        memory.encode(type->overlay_sprites[2].get()), memory.encode(type->damaged_sprite.get())};
    const auto [x, y] = find_site(type);
    type->cpu_load = 13; // Nonzero controlled values to exercise stock CPU arithmetic.
    type->cpu_gain_percent = 17;
    auto* actor = Build_Alloc();
    Build_InitActorFields(actor, type, team, id, x, y, false);
    BUILD_ID handle;
    BuildId_Setup(&handle, actor);
    const auto actor_word = memory.encode(actor);
    constexpr auto team_head = ScenarioTeamFields::base + ScenarioTeamFields::stride * team + 0xF8U;
    const std::array roots{
        0x0071792CU, 0x00717920U, 0x005E8158U, 0x0061B828U, 0x0061B82CU, 0x0061B830U,
        0x005FA914U, 0x005FA918U, team_head
    };
    std::array<LegacyWord, roots.size()> words{};
    for (std::size_t i = 0; i < roots.size(); ++i) words[i] = word(roots[i]);
    std::array<std::byte, sizeof(BUILDING)> before{};
    std::memcpy(before.data(), actor, before.size());
    struct Terrain { const MAPCELL* cell; std::uint16_t height; std::uint8_t run; };
    std::vector<Terrain> terrain;
    for (int row = y; row < y + 6; ++row)
        for (int col = x - 7; col < x + 5; ++col) {
            const auto& tile = cell(col, row);
            terrain.push_back({&tile, tile.height_word, tile.effect_run});
        }
    const auto terrain_unchanged = [&] {
        return std::ranges::all_of(terrain, [](const Terrain& tile) {
            return tile.cell->height_word == tile.height && tile.cell->effect_run == tile.run;
        });
    };
    const auto cpu = [] {
        return std::array{ScenarioTeamFields::get<0xD0>(team), ScenarioTeamFields::get<0xD4>(team),
                          ScenarioTeamFields::get<0xDC>(team)};
    };
    const auto cpu_before = cpu();
    const auto expect_refusal = [&](auto operation, std::string_view reason) {
        bool refused = false;
        try { operation(); }
        catch (const std::logic_error& error) { refused = error.what() == reason; }
        require(refused && !std::memcmp(before.data(), actor, before.size()) && terrain_unchanged() &&
                cpu() == cpu_before && !Build_ID2Pointer(id), "enrollment refusal mutated actor or world");
        for (std::size_t i = 0; i < roots.size(); ++i)
            require(word(roots[i]) == words[i], "enrollment refusal leaked world publication");
    };
    expect_refusal([&] { Build_EnrollActor(actor); }, "Building enrollment requires Build_AddMiniBuilding");
    expect_refusal([&] { Build_RetireEnrolledActor(actor); }, "Building enrollment requires Build_AddMiniBuilding");
    install_build_minimap_bindings(engine);
    expect_refusal([&] { Build_EnrollActor(actor); }, "Construction queue is not initialized");
    Units_InitConstructQueues();

    Build_EnrollActor(actor);
    const auto* rows = memory.get(LegacyRef<StoredData<MAPGRID_CELL>>{word(0x005CE46CU)});
    const auto& grid = rows[y / 16][x / 16];
    const auto* mini = actor->minimap.get();
    const auto mini_word = memory.encode(mini);
    const auto planes = memory.encode(actor->visibility_map.slots[0].map.get());
    require(Build_ID2Pointer(id) == actor && word(0x0071792CU) == actor_word && word(team_head) == actor_word &&
            word(0x00717920U) == 1 && grid.building_heads[team].get() == actor && grid.building_counts[team] == 1,
            "building was not enrolled in global, TEAM and Mapgrid lists");
    const auto expected_load = cpu_before[0] + 13, expected_gain = cpu_before[1] + 17;
    require(cpu() == std::array{expected_load, expected_gain, expected_gain ? expected_load * 100 / expected_gain : 0} &&
            actor->category == 2 && !actor->hp && actor->pending_hp == 1200,
            "enrollment CPU accounting or pre-completion state differs");
    require((cell(x, y + 2).height_word & 0x3E0U) == 3U << 5 &&
            (cell(x, y).height_word & 0x3E0U) == 31U << 5 && !terrain_unchanged(),
            "stock occupied and transparent footprint effects differ");
    require(Fog_Visible(x + 2, y + 3, team) && actor->visibility_map.x == x + 2 &&
            actor->visibility_map.y == y + 3 && mini && mini->fogged && !mini->displayable &&
            mini->identity.pointer.value == actor_word && grid.mini_building_head.get() == mini,
            "real building fog or minimap enrollment differs");
    std::array<OVERLAY*, 3> overlays{actor->overlays[0].get(), actor->overlays[1].get(), actor->extra_overlay.get()};
    std::array<LegacyWord, 3> overlay_words{}, displays{};
    for (std::size_t i = 0; i < overlays.size(); ++i) {
        auto* overlay = overlays[i];
        require(overlay != nullptr, "missing building overlay");
        overlay_words[i] = memory.encode(overlay);
        displays[i] = overlay->element.value;
        const auto* element = memory.get(overlay->element);
        require(overlay->frame == 0 && Sortdisp_GetLayer(element) == (i == 0 ? 1 : 3) &&
                Sortdisp_GetSprite(element) == type->overlay_sprites[i].get(), "stock overlay layer, frame or sprite differs");
        if (i == 2)
            require(Sortdisp_GetRenderType(element) == 2 && Sortdisp_GetTeam(element) == 0x30,
                    "stock shadow render mode/remap differs");
    }
    for (int i = 0; i < 8; ++i) Ovl_UpdateOverlayAndMiniBuildingVisibility();
    require(mini->displayable && !mini->fogged, "real fog processing did not reveal minimap marker");
    for (const auto* overlay : overlays)
        require(!overlay->hidden && Sortdisp_CheckOn(memory.get(overlay->element)), "real fog processing did not reveal overlay");

    require(Units_AddToConstructQueue(4, id) && Units_AddToConstructQueue(4, id + 1), "seed real construct queue");
    Build_RetireEnrolledActor(actor);
    require(!BuildId_Ptr(&handle) && !Build_ID2Pointer(id) && !word(team_head) && !word(0x0071792CU) &&
            !word(0x00717920U) && !grid.building_heads[team].get() && !grid.building_counts[team] &&
            cpu() == cpu_before && terrain_unchanged(), "retirement did not restore lists, terrain or CPU totals");
    require(!Fog_Visible(x + 2, y + 3, team) && Fog_Seen(x + 2, y + 3, team) &&
            !grid.mini_building_head.get() && word(0x005FA918U) == mini_word && !word(0x005E8158U),
            "retirement did not remove current fog, visible marker or overlays");
    require(!Units_NumberOnConstructQueueForBuilding(4, id) && Units_NumberOnConstructQueueForBuilding(4, id + 1) == 1 &&
            Units_NumberOnConstructQueue(4) == 1, "retirement did not remove only this building's queued orders");
    released(memory, planes, "Seemap storage leaked");
    for (auto ref : overlay_words) released(memory, ref, "overlay actor storage leaked");
    for (auto ref : sprite_words) require(memory.resolve(ref, 1) != nullptr, "actor retired borrowed building art");
    Units_ClearConstructQueue();
    Ovl_Close();
    Build_Close();
    Sortdisp_FreeLists();
    for (auto ref : displays) released(memory, ref, "Sortdisp element storage leaked after shutdown");
    released(memory, mini_word, "minimap storage leaked after shutdown");
    released(memory, actor_word, "actor storage leaked after shutdown");
    for (auto ref : sprite_words) released(memory, ref, "building definition did not release its sprites");
    Sprite_Done();
    PackMan_Done();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Effects_Shutdown();
    std::printf("PASS stock FH1 M01F enrollment, retirement and refusal (%d,%d)\n", x, y);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building enrollment: %s\n", error.what());
    return 1;
}
