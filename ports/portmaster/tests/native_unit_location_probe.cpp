#include "render/anim.h"
#include "sim/damage.h"
#include "render/effects.h"
#include "render/expl.h"
#include "core/line.h"
#include "world/map.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "io/packman.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "io/tfovl.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "sim/parts.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"
#include "sim/weapon.h"

#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void check(const char* map) {
    auto& memory = portmaster::EnginePlatform::current().memory();
    auto* rig = Units_FindType("FGConstructionCrew");
    auto* tank = Units_FindType("FGMediumTank");
    require(rig && tank && rig->map_level == 1 && tank->map_level == 1, "Stock ground types missing");
    Map_LoadTerrainLayer(map);
    auto unit = Units_PreviewActorDefaults(rig, 0);
    const auto closest = orig_fn<decltype(&Units_ClosestLocation)>(0x0046D5F0U);
    const auto non_bay = orig_fn<decltype(&Units_ClosestNonBayLocation)>(0x0046D940U);
    const auto effects = orig_fn<decltype(&Units_GetTileEffects)>(0x0046CFA0U);
    constexpr int x = 15, y = 15;
    int speed = -1, grade = -1;
    auto* origin = Line_GetElement(x, y, __FILE__, __LINE__);
    const auto base = origin->tile_variants & 15U;
    const auto* foot = Effects_FindSymbol("Foot");
    require((origin->height_word & 0x3E0U) == 0x3E0U && foot &&
            effects(rig, x, y, &speed, &grade) == foot->passable[base][0] &&
            speed == foot->passable[base][0] && grade == foot->relative_speed[base][0],
            "Stock base terrain tile-effect lookup differs");
    Map_SetEffects(x, y, 1);
    require(effects(rig, x, y, &speed, &grade) == 60 && speed == 60 && grade == 2 &&
            effects(tank, x, y, &speed, &grade) == 0 && !speed && grade == 2,
            "Stock Foot and Track special-terrain rules differ");

    int out_x = -99, out_y = -98;
    const auto matches = [&](auto search, int sx, int sy, int radius, int result, int rx, int ry) {
        return search(&unit, sx, sy, &out_x, &out_y, radius) == result && out_x == rx && out_y == ry;
    };
    Map_SetEffects(x, y, 2);
    require(matches(closest, x, y, 0, 1, x, y) && matches(non_bay, x, y, 0, 0, x, y),
            "Ground bay selector 2 did not distinguish the two searches");
    Map_SetEffects(x, y, 5);
    require(effects(rig, x, y, &speed, &grade) == 25 && matches(closest, x, y, 0, 0, x, y),
            "Ground search accepted forbidden selector 5 despite nonzero movement");
    unit.map_level = 2;
    require(matches(closest, x, y, 0, 1, x, y), "Ground-only block was applied to the air level");
    unit.map_level = 1;

    for (const auto& tile : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
        Map_SetEffects(x + tile.first, y + tile.second, 2);
    require(matches(closest, x, y, 1, 1, x + 1, y), "First Manhattan tie was not east");
    auto* occupant = Units_AllocateActorStorage();
    occupant->id = 91;
    occupant->type = tank;
    occupant->map_level = 1;
    occupant->flags = unit_on_map;
    occupant->tile_x = x + 1;
    occupant->tile_y = y;
    auto* east = Line_GetElement(x + 1, y, __FILE__, __LINE__);
    portmaster::store_word(east->pad_0x00, memory.encode(occupant));
    require(matches(closest, x, y, 1, 1, x - 1, y), "Ground search did not skip a live east occupant");
    occupant->map_level = 2;
    require(matches(closest, x, y, 1, 1, x + 1, y), "Ground search incorrectly blocked an air occupant");
    portmaster::store_word(east->pad_0x00, 0);
    occupant->flags = 0;
    Units_RecycleDetachedActor(occupant);
    Units_FlushAvailList();

    Map_SetEffects(x + 1, y, 3);
    Map_SetEffects(x - 1, y, 3);
    require(matches(closest, x, y, 1, 1, x, y + 1), "Passability or south-before-north order changed");
    Map_SetEffects(x, y + 1, 3);
    Map_SetEffects(x, y - 1, 3);
    require(matches(closest, x, y, 1, 0, x, y - 1), "Exhausted search did not leave its final candidate");
    require(matches(closest, x, y, -1, 0, x, y - 1), "Negative radius changed outputs");
    Map_SetEffects(1, 1, 2);
    require(matches(closest, 0, 1, 1, 1, 1, 1), "Search did not respect the stock playable edge");

    Map_SetEffects(x, y, 16);
    bool rejected = false;
    try { closest(&unit, x, y, &out_x, &out_y, 0); } catch (const std::out_of_range&) { rejected = true; }
    require(rejected && out_x == 1 && out_y == 1, "Malformed terrain changed the published coordinates");
    Line_Closedown();
    std::printf("%s: stock Foot/Track effects, Manhattan ordering, and level occupancy verified\n", map);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform platform(argv[1]);
    install_unit_location_bindings(platform);
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    require(PackMan_Init(), "PackMan initialization failed");
    Sprite_Init();
    MLString_Init();
    require(Sound_Init(0, 0) && MLString_Open("$GAME/local/MLSTRING.CFG", 0, 1), "Stock strings or sound unavailable");
    auto& memory = platform.memory();
    auto* sprites = memory.get(portmaster::LegacyRef<int>{0x0074D6A8U});
    auto* sounds = memory.get(portmaster::LegacyRef<int>{0x0074D6A0U});
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("sounds", sounds), "Pack classes missing");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    Sprite_SetPackClass(sprites, sprites);
    Sound_SetPackClass(sounds, sounds);
    Sound_SetMaxCache(1024 * 1024);
    platform.bind(0x00433030U, &Sound_InitEffect);
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    Weapon_Init();
    MP_Teams_Init();
    require(Textfile_LoadEffectTypes("$GAME/deftxt/TRNEFF.TXT", 0) &&
            Textfile_LoadDamageFile("$GAME/deftxt/DAMAGE.TXT", 0) &&
            Textfile_LoadAnimationFile("$GAME/deftxt/ANIMATE.TXT", 0) &&
            Textfile_LoadWeaponFile("$GAME/deftxt/WEAPON.TXT", 0) &&
            Textfile_LoadUnitTypes("$GAME/deftxt/UNITS.TXT", 0), "Could not load stock unit rules");
    check("dark\\scenario\\FIXED\\M01F\\M01F.map");
    check("dark\\scenario\\FIXED\\FGX1\\FGX1.map");
    MP_Teams_Delete();
    Units_ResetTypeRegistry();
    Parts_ResetTypeRegistry();
    Weapon_Close();
    Expl_Init();
    Anim_Init();
    Damage_Close();
    Effects_Shutdown();
    Sound_Close();
    MLString_Shutdown();
    Sprite_Done();
    PackMan_Done();
    std::puts("PASS native stock closest-location search");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
