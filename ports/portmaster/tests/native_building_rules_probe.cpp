#include "render/anim.h"
#include "sim/build.h"
#include "sim/damage.h"
#include "render/display.h"
#include "render/effects.h"
#include "render/expl.h"
#include "audio/gamemsg.h"
#include "render/graph.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "sim/parts.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "io/tfbuild.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "sim/unitinit.h"
#include "sim/weapon.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool condition, const char* detail) {
    if (!condition) throw std::runtime_error(detail);
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-building-rules-probe <gamedata>\n", stderr);
        return 2;
    }
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    constexpr auto buildings = "$GAME\\deftxt\\BUILD.TXT";
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "initialize PackMan");
    struct PackCleanup { ~PackCleanup() { PackMan_Done(); } } pack_cleanup;
    Build_Init();
    struct Cleanup { ~Cleanup() { Build_Close(); } } cleanup;
    bool preflight_refused = false;
    try { Textfile_LoadBuildingTypes(buildings, 0); }
    catch (const std::logic_error& error) {
        preflight_refused = std::string_view(error.what()).find("MP_Teams_Add_Equivalent_Buildings") != std::string_view::npos;
    }
    require(preflight_refused && load_word(memory.resolve(0x0071791CU, 4)) == 0 &&
            load_word(memory.resolve(0x0071793CU, 4)), "missing binding must fail before the stock table is changed");
    require(Textfile_LoadBuildingTypes("$GAME\\deftxt\\missing-build-probe.txt", 0) == 0,
            "an absent optional file must return zero without invalidating the table");

    require(Sound_Init(0, 0), "initialize real asset services without playback");
    Sprite_Init();
    MLString_Init();
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    Weapon_Init();
    MP_Teams_Init();
    struct StageCleanup {
        ~StageCleanup() {
            Build_Close();
            MP_Teams_Delete();
            Units_ResetTypeRegistry();
            Parts_ResetTypeRegistry();
            Ovl_DeleteAllOverlayTypes();
            Weapon_Close();
            GameMsg_Close();
            Expl_Init();
            Anim_Init();
            Damage_Close();
            Effects_Shutdown();
            MLString_Shutdown();
            Sprite_Done();
            Sound_Close();
        }
    } stage_cleanup;
    auto* sprites = memory.get(LegacyRef<int>{0x0074D6A8U});
    auto* sprites_ex = memory.get(LegacyRef<int>{0x0074D6ACU});
    auto* sounds = memory.get(LegacyRef<int>{0x0074D6A0U});
    auto* sounds_ex = memory.get(LegacyRef<int>{0x0074D6A4U});
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("spritesEx", sprites_ex) &&
            PackMan_RegisterClass("sounds", sounds) && PackMan_RegisterClass("soundsEx", sounds_ex), "register pack classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    require(PackMan_AddPackFile("$GAME\\graphics\\barren", "sprites.ftg", sprites), "load barren terrain sprites");
    Sprite_SetPackClass(sprites, sprites_ex);
    Sound_SetPackClass(sounds, sounds_ex);
    Sound_SetMaxCache(1024 * 1024);
    engine.bind(0x00433030U, &Sound_InitEffect);
    engine.bind(0x004638B0U, &GameMsg_SymToData);
    engine.bind(0x00473630U, &Units_SymToTypePtr);
    engine.bind(0x004A0290U, &Graph_BmpCreate);
    engine.bind(0x004A02F0U, &Graph_BmpDispose);
    engine.bind(0x0049CFC0U, &Graph_BmpFill);
    engine.bind(0x0049FBE0U, &Graph_BmpRleSpriteRender);
    engine.bind(0x0049F2E0U, &Graph_BmpScaledCopy);
    Display_SetupRemapColours();
    std::strcpy(reinterpret_cast<char*>(memory.resolve(0x0074DEF0U, 0x104)), "$GAME\\local");
    std::strcpy(reinterpret_cast<char*>(memory.resolve(0x0074E81CU, 0x104)), "$GAME\\scenario\\fixed\\M01F");
    require(MLString_Open("$GAME\\local\\MLSTRING.CFG", 0, 1), "load stock base localization");
    GameMsg_LoadDefinitionFiles();
    require(Textfile_LoadEffectTypes("$GAME\\deftxt\\TRNEFF.TXT", 0) &&
            Textfile_LoadOvlEffects("$GAME\\deftxt\\OVLEFF.TXT", 0) &&
            Textfile_LoadDamageFile("$GAME\\deftxt\\DAMAGE.TXT", 0) &&
            Textfile_LoadAnimationFile("$GAME\\deftxt\\ANIMATE.TXT", 0) &&
            Textfile_LoadWeaponFile("$GAME\\deftxt\\WEAPON.TXT", 0) &&
            Textfile_LoadUnitTypes("$GAME\\deftxt\\UNITS.TXT", 0) &&
            Textfile_LoadOvlTypes("$GAME\\deftxt\\OVERLAY.TXT", 0), "load real dependencies for BUILD.TXT");
    auto* transport = Units_SymToTypePtr("FGBaseMover");
    require(transport != nullptr, "stock headquarters transport is required");

    // Parse the first original block directly to isolate its records before
    // publication. The real MP_Teams building implementation is required
    // to qualify the full-file loader; never replace it with a stub.
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> input(Textfile_Open(buildings, 0), Textfile_Close);
    require(input != nullptr, "open stock BUILD.TXT");
    bool publication_refused = false;
    try { Textfile_ParseDefineBuildingType(input.get(), 0); }
    catch (const std::logic_error& error) {
        publication_refused = std::string_view(error.what()).find("MP_Teams_Add_Equivalent_Buildings") != std::string_view::npos;
    }
    auto* hq = Build_FindType("fh1");
    const int repair = Ovl_FindType("repairgraphic");
    require(publication_refused && hq && hq->hitpoints == 1200 && hq->cost == 750 && hq->footprint &&
            hq->overlay_sprites[0] && hq->overlay_sprites[1] && hq->overlay_sprites[2] && hq->damaged_sprite &&
            hq->health_explosions && hq->health_explosions->threshold == 80 &&
            repair >= 0 && hq->action_indicators[1] == repair,
            "parse the first genuine stock headquarters up to publication");
    require(hq->transport_unit.get() == transport &&
            load_word(reinterpret_cast<const std::byte*>(hq) + 0x164) == memory.encode(transport),
            "headquarters uses the checked reference to the loaded stock transport");
    std::puts("PASS stock BUILD.TXT FH1 parse and missing-equivalence guards; full-file publication not exercised");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building rules: %s\n", error.what());
    return 1;
}
