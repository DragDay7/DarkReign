#include "render/anim.h"
#include "sim/build.h"
#include "render/effects.h"
#include "render/expl.h"
#include "io/packman.h"
#include "render/sprite.h"
#include "io/tfovl.h"
#include "io/tfweapon.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {

using namespace dk;
using namespace dk::portmaster;

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void retired(LegacyAddressSpace& memory, LegacyWord ref) {
    try { memory.resolve(ref, 1); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("Owned building definition allocation survived");
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-building-type-registry-probe <gamedata>\n", stderr);
        return 2;
    }
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init() != 0, "initialize PackMan");
    Sprite_Init();
    Effects_Init();
    Anim_Init();
    Expl_Init();
    struct Cleanup {
        ~Cleanup() { Build_Close(); Expl_Init(); Anim_Init(); Effects_Shutdown(); Sprite_Done(); PackMan_Done(); }
    } cleanup;
    auto* sprites = memory.get(LegacyRef<int>{0x0074D6A8U});
    auto* expansion_sprites = memory.get(LegacyRef<int>{0x0074D6ACU});
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("spritesEx", expansion_sprites) &&
            PackMan_AddPackFile("$GAME\\graphics", "sprites.ftg", sprites) &&
            PackMan_AddPackFile("$GAME\\graphics\\barren", "sprites.ftg", sprites), "register stock sprite packs");
    Sprite_SetPackClass(sprites, expansion_sprites);
    require(Textfile_LoadOvlEffects("$GAME\\deftxt\\OVLEFF.TXT", 0) &&
            Textfile_LoadAnimationFile("$GAME\\deftxt\\ANIMATE.TXT", 0), "load stock footprints and explosions");

    const auto count = [&] { return load_word(memory.resolve(0x0071791CU, 4)); };
    const auto base = [&] { return load_word(memory.resolve(0x0071793CU, 4)); };
    Build_Init();
    require(count() == 0 && base() && !Build_FindType("fh1"), "initialized empty building table");
    const auto table_word = base();
    auto* first = Build_NewType();
    auto* second = Build_NewType();
    require(first && second && count() == 2 && memory.encode(first) == table_word &&
            memory.encode(second) == table_word + 0x2CC && second->index == 1 && second->equivalence_index == 1,
            "Mapgrid table address, stride and index");
    require(first->bay == 0xFF && first->pixel_size == 0xFF000000U && first->sell_rate == 3 &&
            first->steal_time == 200 && first->on_time == 6 && first->off_time == 6 &&
            first->resources[4].supplied == -1 && first->death_sound.id == -1 &&
            first->death_sound.loops == -1 && first->death_sound.volume == -1 &&
            first->hp_efficiency_base == 100 && first->resource_efficiency_base == 100 &&
            first->animation_sections[7] == -1 && first->action_indicators[4] == -1 &&
            first->interface_first == -1 && first->interface_second == -1 &&
            std::memcmp(first->base_image, memory.resolve(0x005FA9E8U, 5), 5) == 0 &&
            std::memcmp(first->idle_image, memory.resolve(0x005FA9F0U, 5), 5) == 0, "stock building defaults");

    // Exercise the owned fields from stock BUILD.TXT's fh1, not the full tfbuild parser.
    std::strcpy(first->symbol, "fh1");
    require(Build_FindType("FH1") == first && Build_SymbolToType("fH1") == first, "legacy case-insensitive lookup");
    auto* footprint = Effects_FindOvlEffect("nfhqt1l0.spr");
    require(footprint && footprint->width == 5 && footprint->height == 6, "stock headquarters footprint");
    first->footprint = footprint;
    first->build_effect = Effects_AddBuildEffects(footprint);
    require(first->build_effect && !Build_IsInBuildingArea(first, 2, 3, 2, 3) &&
            Build_IsInBuildingArea(first, 2, 3, 2, 5) && !Build_IsInBuildingArea(first, 2, 3, 1, 5),
            "checked placement reads real occupied and empty cells");
    first->flags = 0x2000;
    require(Build_IsInBuildingArea(first, 2, 3, 1, 5), "original footprint one-cell margin");
    first->overlay_sprites[0] = Sprite_Load("nfhqt1l0.spr", 0, 0);
    first->overlay_sprites[1] = Sprite_Load("tfhqt1l0.spr", 0, 0);
    first->overlay_sprites[2] = Sprite_Load("bfhqtsh0.spr", 0, 0);
    first->damaged_sprite = Sprite_Load("bfhqtmn0.spr", 0, 0);
    require(first->overlay_sprites[0] && first->overlay_sprites[1] && first->overlay_sprites[2] &&
            first->damaged_sprite, "real headquarters sprites");
    first->action_sprite = first->overlay_sprites[1];
    const auto base_sprite = memory.encode(first->overlay_sprites[0].get());

    auto* explosion80 = Expl_FindType("headquarter_80_explosion");
    auto* explosion60 = Expl_FindType("headquarter_60_explosion");
    require(explosion80 && explosion60 && Build_AddHealthExplosion(first, 60, 0, explosion60) &&
            Build_AddHealthExplosion(first, 80, 0, explosion80) && first->health_explosions->threshold == 80 &&
            first->health_explosions->type.get() == explosion80 && first->health_explosions->next->type.get() == explosion60,
            "stock explosion relations and descending thresholds");
    const auto health_node = memory.encode(first->health_explosions.get());
    Build_FreeType(first);
    retired(memory, health_node);
    retired(memory, base_sprite);
    require(count() == 2 && Build_FindType("FH1") == first && !first->action_sprite &&
            Expl_FindType("headquarter_80_explosion") == explosion80 && first->footprint.get() == footprint,
            "type override releases only owned relations");
    first->flags = UINT32_MAX;
    first->hitpoints = 1200;
    Build_InitType(first);
    require(first->flags == 0xFF807FFFU && first->hitpoints == 1200 && !first->footprint &&
            !Build_FindType("FH1"), "original override reset preserves unspecified fields");
    for (int i = 2; i < 200; ++i) require(Build_NewType()->index == i, "contiguous registration");
    require(!Build_NewType() && count() == 200, "stock capacity enforced");
    Build_DeAllocTypes();
    Build_Close();
    require(!base() && !count(), "definition teardown clears Mapgrid roots");
    retired(memory, table_word);
    Build_Init();
    require(base() != table_word && Build_NewType()->index == 0, "fresh registry after teardown");
    std::puts("PASS building definitions: stock defaults and FH1 relations, checked Mapgrid table, cleanup");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building definitions: %s\n", error.what());
    return 1;
}
