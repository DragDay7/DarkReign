#include "ai/ai.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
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
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/textfile.h"
#include "io/tfbuild.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;
void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

void probe_fgx1(EnginePlatform& engine) {
    auto* type = Build_NewType();
    require(type != nullptr, "register Satellite Array");
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> input(
        Textfile_Open("dark\\scenario\\FIXED\\FGX1\\Build.txt", 0), Textfile_Close);
    require(input != nullptr, "open FGX1 building definitions");
    char token[64]{};
    bool satellite = false;
    while (Textfile_NextToken(input.get(), token, sizeof(token))) {
        if (std::string_view(token) == "DefineBuildingType") {
            require(Textfile_GetArgumentBegin(input.get()) &&
                Textfile_GetString(input.get(), token, sizeof(token)) && Textfile_GetArgumentEnd(input.get()),
                "read building symbol");
            satellite = false;
            if (std::string_view(token) != "fpd") continue;
            require(Textfile_NextToken(input.get(), token, sizeof(token)) && std::string_view(token) == "{" &&
                Textfile_NextToken(input.get(), token, sizeof(token)) && std::string_view(token) == "SetBuildingImages" &&
                Textfile_GetArgumentBegin(input.get()) &&
                Textfile_GetString(input.get(), type->base_image, sizeof(type->base_image)) &&
                Textfile_GetString(input.get(), type->idle_image, sizeof(type->idle_image)) &&
                Textfile_GetString(input.get(), type->damaged_image, sizeof(type->damaged_image)) &&
                Textfile_GetArgumentEnd(input.get()),
                "read stock fpd artwork");
            satellite = std::string_view(type->idle_image) == "t0rad1l0.spr";
        } else if (satellite && std::string_view(token) == "SetShadowImage") {
            require(Textfile_GetArgumentBegin(input.get()) &&
                Textfile_GetString(input.get(), type->shadow_image, sizeof(type->shadow_image)) &&
                Textfile_GetArgumentEnd(input.get()), "read stock Satellite Array shadow");
        } else if (satellite && std::string_view(token) == "SetIdleAnimation") {
            require(Textfile_ParseSetBuildingAnimation(type, input.get(), 1), "parse FGX1 idle action");
            break;
        }
    }
    require(satellite && type->animation_sections[1] == 3, "stock FGX1 fpd override requests section 3");
    type->footprint = Effects_FindOvlEffect("N0RAD1L0.SPR");
    type->overlay_sprites[0] = Textfile_SearchLoadSprite(type->base_image);
    type->overlay_sprites[1] = Textfile_SearchLoadSprite(type->idle_image);
    type->overlay_sprites[2] = Textfile_SearchLoadSprite(type->shadow_image);
    type->damaged_sprite = Textfile_SearchLoadSprite(type->damaged_image);
    const auto width = static_cast<unsigned>(Sprite_XSize(type->overlay_sprites[0]));
    const auto height = static_cast<unsigned>(Sprite_YSize(type->overlay_sprites[0]));
    type->placement = ((width / 24) << 16) | ((height / 24) << 20);
    type->pixel_size = width | (height << 12);
    type->hitpoints = 2000;
    type->prerequisite_data[0] = 8;
    require(type->footprint && Sprite_Sections(type->overlay_sprites[1]) == 3,
            "stock Satellite Array footprint and three sprite sections");

    engine.bind(0x00475F00U, &Ovl_PlayAnimation);
    bool refused = false;
    try { Build_NewAtCompleted(type, 0, 741, 100, 40); }
    catch (const std::invalid_argument& error) {
        refused = std::string_view(error.what()).find("authored sprite") != std::string_view::npos;
    }
    require(refused && !next_id() && !Build_ID2Pointer(741), "authored action with no sprite must not publish");

    type->action_sprite = type->overlay_sprites[1];
    auto* building = Build_NewAtCompleted(type, 0, 741, 100, 40);
    auto* overlay = building->action_overlay.get();
    require(overlay && building->action_animation == 1 && Ovl_GetFrame(overlay) == 0 &&
            load_word(&overlay->animation.range) == 3 && overlay->animation.step == 65536 &&
            Sortdisp_GetSprite(engine.memory().get(overlay->element)) == type->action_sprite.get(),
            "out-of-range stock section must keep the real sprite and animate frame zero");
    for (int tick = 0; tick < 3; ++tick) {
        Build_UpdateAnimation(building);
        require(Ovl_GetFrame(overlay) == 0 && overlay->animation.frame == 0, "frame-zero fallback must loop");
    }
    Build_RetireCompletedActor(building);

    type->animation_sections[1] = -1;
    type->action_sprite = nullptr;
    building = Build_NewAtCompleted(type, 0, 741, 100, 40);
    require(!building->action_overlay && building->action_animation == -1, "only -1 disables the action overlay");
    Build_RetireCompletedActor(building);
}

void probe_m01f(EnginePlatform& engine);
} // namespace

int main(int argc, char** argv) try {
    const bool fgx1 = argc == 3 && std::string_view(argv[2]) == "--fgx1";
    if (argc != 2 && !fgx1) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    install_mapgrid_bindings(engine);
    install_fog_bindings(engine);
    install_build_minimap_bindings(engine);
    install_unit_construct_queue_bindings(engine);
    install_unit_occupancy_binding(engine);
    engine.bind(0x0047CCF0U, &Sortdisp_GetExtent);
    engine.bind(0x004C65F0U, &Build_MaybeUnFogAll);
    engine.bind(0x004754E0U, &Ovl_SetRenderType);
    engine.bind(0x00475500U, &Ovl_SetFrame);
    engine.bind(0x00475580U, &Ovl_GetFrame);
    engine.bind(0x00475D80U, &Ovl_UpdateAnimation);
    engine.bind(0x004898B0U, &AI_BuildingRemoveUnderConstruction);
    engine.bind(0x004C2070U, &PREREQ_Add);
    engine.bind(0x004C21A0U, &PREREQ_Remove);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "initialize packs");
    auto* base = memory.get(LegacyRef<int>{0x0074D6A8U});
    require(PackMan_RegisterClass("sprites", base) &&
            PackMan_AddPackFile("$GAME\\graphics", "sprites.ftg", base), "register base stock art");
    if (fgx1) {
        require(PackMan_AddPackFile("$GAME\\graphics", "spriteEx.ftg", base) &&
                PackMan_AddPackFile("$GAME\\graphics\\alien", "spriteEx.ftg", base), "register FGX1 stock art");
    } else {
        require(PackMan_AddPackFile("$GAME\\graphics\\barren", "sprites.ftg", base), "register M01F stock art");
    }
    Sprite_Init();
    Sprite_SetPackClass(base, base);
    Build_Init();
    Effects_Init();
    Team_SetDefaults();
    Id_Reset();
    Units_InitConstructQueues();
    Seemap_Init();
    Sortdisp_Init();
    Map_LoadTerrainLayer(fgx1 ? "dark\\scenario\\FIXED\\FGX1\\FGX1.map" : "dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    Fog_DebugHide(1);
    require(Textfile_LoadOvlEffects("$GAME\\deftxt\\OVLEFF.TXT", 0), "stock footprint definitions");
    if (fgx1) {
        require(Textfile_LoadOvlEffects("$GAME\\deftxtex\\OVLEFF.TXT", 0) &&
                Textfile_LoadOvlEffects("dark\\scenario\\FIXED\\FGX1\\ovleff.txt", 0), "stock FGX1 footprints");
        probe_fgx1(engine);
    } else {
        probe_m01f(engine);
    }
    Ovl_Close();
    Build_Close();
    Units_FlushAvailList();
    Units_ResetTypeRegistry();
    Sortdisp_FreeLists();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Effects_Shutdown();
    Sprite_Done();
    PackMan_Done();
    std::puts(fgx1 ? "PASS FGX1 Satellite Array: stock section 3 uses frame zero on the real sprite"
                   : "PASS completed building idle action overlay, tick timing, rollback and retirement");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building idle animation: %s\n", error.what());
    return 1;
}

namespace {
void probe_m01f(EnginePlatform& engine) {
    auto& memory = engine.memory();
    const auto word = [&](LegacyWord va) { return load_word(memory.resolve(va, 4)); };
    // Original Imperium Rearming Deck artwork, 3x3 footprint and idle section.
    auto* type = Build_NewType();
    require(type != nullptr, "register building type");
    std::strcpy(type->base_image, "NIRRM1L0.SPR");
    type->footprint = Effects_FindOvlEffect(type->base_image);
    type->overlay_sprites[0] = Sprite_Load("nirrm1l0.spr", 0, 0);
    type->overlay_sprites[1] = Sprite_Load("tirrm1l0.spr", 0, 0);
    type->action_sprite = type->overlay_sprites[1];
    type->animation_sections[1] = 3;
    type->placement = (3U << 16) | (3U << 20);
    type->pixel_size = 72U | (72U << 12);
    type->hitpoints = 850;
    type->prerequisite_data[0] = 8;
    require(type->footprint && type->overlay_sprites[0] && type->action_sprite, "load Rearming Deck stock art");
    constexpr int x = 10, y = 10;
    bool refused = false;
    try { Build_NewAtCompleted(type, 0, 40, x, y); }
    catch (const std::logic_error& error) {
        refused = std::string_view(error.what()).find("Ovl_PlayAnimation") != std::string_view::npos;
    }
    require(refused && !next_id() && !word(0x005E8158U), "missing animation dependency did not fail before publication");
    engine.bind(0x00475F00U, &Ovl_PlayAnimation);
    auto* bad_unit = Units_NewType();
    require(bad_unit != nullptr, "register unit for rollback test");
    type->active_parts[0] = {0, 0, bad_unit}; // No parts: fails during actor enrollment.
    const auto tile_before = Line_GetElement(x, y, __FILE__, __LINE__)->height_word;
    refused = false;
    try { Build_NewAtCompleted(type, 0, 40, x, y); }
    catch (const std::invalid_argument&) { refused = true; }
    require(refused && !next_id() && !word(0x005E8158U) && !word(0x0071792CU) &&
            !word(0x005FA914U) && !word(0x0061B82CU) &&
            Line_GetElement(x, y, __FILE__, __LINE__)->height_word == tile_before,
            "constructor failure leaked an action, world link or footprint");
    type->active_parts[0] = {};
    auto* building = Build_NewAtCompleted(type, 0, 40, x, y);
    auto* action = building->action_overlay.get();
    require(action && building->action_animation == 1 && action->type == -1 &&
            load_word(&action->animation.type) == 1 && load_word(&action->animation.range) == 3,
            "stock action slot, loop mode, or section");
    const auto* display = memory.get(action->element);
    require(Sortdisp_GetLayer(display) == 4 && Sortdisp_GetSprite(display) == type->action_sprite.get() &&
            Sortdisp_GetFrame(display) == 3 && Ovl_GetFrame(building->overlays[0]) == 1,
            "action overlay art, layer or initial frame");
    int expected = 3 * 65536;
    bool wrapped = false;
    for (int tick = 0; tick < 25; ++tick) {
        expected += 6553;
        if (expected >= 5 * 65536) {
            expected -= 2 * 65536;
            wrapped = true;
        }
        Build_UpdateAnimation(building);
        require(action->animation.frame == expected && Sortdisp_GetFrame(display) == expected / 65536,
                "simulation tick did not apply stock fixed-point loop timing");
    }
    require(wrapped, "stock idle animation did not loop");
    const auto action_ref = memory.encode(action);
    Build_RetireCompletedActor(building);
    bool released = false;
    try { memory.resolve(action_ref, 1); }
    catch (const std::out_of_range&) { released = true; }
    require(released && !word(0x005E8158U) && !Build_ID2Pointer(40), "completed retirement leaked its action overlay");
}
} // namespace
