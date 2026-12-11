#include "render/anim.h"
#include "render/expl.h"
#include "io/packman.h"
#include "render/sprite.h"
#include "io/tfweapon.h"

#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;

void require(bool valid, const char* error) {
    if (!valid) throw std::runtime_error(error);
}

void check_edition(bool expansion) {
    Expl_Init();
    Anim_Init();
    *reinterpret_cast<int*>(va_to_addr(0x0074D704U)) = expansion;
    const char* path = expansion ? "$GAME/deftxtex/ANIMATE.TXT" : "$GAME/deftxt/ANIMATE.TXT";
    const bool loaded = Textfile_LoadAnimationFile(path, 0) != 0;
    require(loaded && Anim_AnimTypeCount() == (expansion ? 257 : 244),
             "stock animation and explosion file did not complete");

    const auto* loop_name = expansion ? "Bloody_animation" : "eomedfl0_animation";
    auto* loop = Anim_FindType(loop_name);
    require(loop && loop->link.get() == loop && loop->loops && loop->sprite && loop->head &&
            loop->head->first == 0 && loop->head->last == (expansion ? 30 : 16) &&
            loop->head->duration == 1 && loop->tail.get() == loop->head.get() &&
            Sprite_Pixmap(loop->sprite, 0, 0), "stock range, self-link or sprite missing");
    ANIM_ITERATOR iterator{};
    require(Anim_IteratorStart(&iterator, loop) && iterator.display_frame == 0 &&
            Anim_IteratorUpdate(&iterator) && iterator.display_frame == 1,
            "parsed stock animation did not advance");
    if (expansion) {
        const auto* linked = Anim_FindType("eoiarex5_animation");
        require(linked && linked->link.get() == Anim_FindType("eoiarex4_animation"),
                "stock link to a different animation did not resolve");
    }

    require(Expl_FindType("bridge2_explosion"), "Final stock explosion definition was not published");
    std::printf("%s: %d stock animation definitions\n",
                expansion ? "Expansion" : "Original", Anim_AnimTypeCount());
    Expl_Init();
    Anim_Init();
    require(Anim_AnimTypeCount() == 0, "animation teardown left definitions live");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "Cannot initialize PackMan");
    Sprite_Init();
    struct Cleanup { ~Cleanup() { Expl_Init(); Anim_Init(); Sprite_Done(); PackMan_Done(); } } cleanup;
    auto* original = reinterpret_cast<int*>(va_to_addr(0x0074D6A8U));
    auto* expansion = reinterpret_cast<int*>(va_to_addr(0x0074D6ACU));
    require(PackMan_RegisterClass("sprites", original) && PackMan_RegisterClass("spritesEx", expansion),
            "Cannot register stock sprite classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    set_packman_edition(true);
    PackMan_AddConfig("$GAME", "PackmnEx.cfg");
    Sprite_SetPackClass(original, expansion);
    check_edition(false);
    check_edition(true);
    require(!Textfile_LoadAnimationFile("$GAME/deftxt/not-an-animation.txt", 0), "Missing file reported success");
    std::puts("PASS complete stock ANIMATE files, animation links and sprite frames");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
