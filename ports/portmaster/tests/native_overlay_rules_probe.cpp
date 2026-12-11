#include "render/anim.h"
#include "render/display.h"
#include "render/expl.h"
#include "render/graph.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "render/sprite.h"
#include "io/tfovl.h"
#include "io/tfweapon.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
auto& arena() { return portmaster::EnginePlatform::current().memory(); }

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void require_retired(portmaster::LegacyWord ref) {
    try { arena().resolve(ref, 1); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("Overlay bitmap allocation still live");
}

void reset() {
    Ovl_DeleteAllOverlayTypes();
    Expl_Init();
    Anim_Init();
}

void check_edition(bool expansion) {
    reset();
    *arena().get(portmaster::LegacyRef<int>{0x0074D704U}) = expansion;
    set_packman_edition(expansion);
    const auto* animate = expansion ? "$GAME/deftxtex/ANIMATE.TXT" : "$GAME/deftxt/ANIMATE.TXT";
    const auto* overlay = expansion ? "$GAME/deftxtex/OVERLAY.TXT" : "$GAME/deftxt/OVERLAY.TXT";
    require(Textfile_LoadAnimationFile(animate, 0) && Textfile_LoadOvlTypes(overlay, 0), "Stock overlay load failed");
    require(Ovl_NrTypes() == 48 && Ovl_FindType("REPAIRGRAPHIC") == 0 && Ovl_FindType("watercrater") == 1,
            "Stock overlay ordering or case-insensitive lookup differs");
    const auto& water = *Ovl_TypeAt(1);
    const auto& medium = *Ovl_TypeAt(3);
    require(water.initial_health == (expansion ? 4000 : 0) && (water.flags & 2U) == (expansion ? 2U : 0U) &&
            medium.secondary_animation && std::string_view(medium.secondary_animation->name) == "medcrater_shadow_animation",
            "Stock edition fields or secondary animation differ");
    require(portmaster::load_word(arena().resolve(0x00727360U + 10 * 4, 4)) == arena().encode(&water),
            "Stock crater lookup does not point into published registry");

    unsigned nonempty = 0;
    std::uint64_t fingerprint = 14695981039346656037ULL;
    for (int index = 0; index < Ovl_NrTypes(); ++index) {
        const auto* type = Ovl_TypeAt(index);
        const auto& image = type->menu_image;
        require(type->index == index && type->animation && type->sprite &&
                type->animation->sprite.get() == type->sprite.get() && image.pixels &&
                image.width > 0 && image.width <= 54 && image.height > 0 && image.height <= 40,
                "Overlay record or derived menu image is invalid");
        const auto* pixels = image.pixels.get();
        const auto size = image.width * image.height;
        require(arena().allocation_size({arena().encode(pixels)}) == static_cast<unsigned>(size),
                "Wrong menu bitmap storage");
        nonempty += std::any_of(pixels, pixels + size, [](auto pixel) { return pixel != 0; });
        for (int i = 0; i < size; ++i) fingerprint = (fingerprint ^ pixels[i]) * 1099511628211ULL;
    }
    require(nonempty == 47 && fingerprint == 0x28D391136C33BF5FULL, "Stock menu image pixels changed");
    const auto previous = arena().encode(water.menu_image.pixels.get());
    require(Textfile_LoadOvlTypes(overlay, 0) && Ovl_NrTypes() == 48 && Ovl_TypeAt(1) == &water &&
            arena().encode(water.menu_image.pixels.get()) != previous, "Redefinition did not replace art in place");
    require_retired(previous);
    const auto last = arena().encode(water.menu_image.pixels.get());
    Ovl_DeleteAllOverlayTypes();
    require(Ovl_NrTypes() == 0 && Ovl_FindType("watercrater") == -1 &&
            portmaster::load_word(arena().resolve(0x00727360U + 10 * 4, 4)) == 0 &&
            Anim_FindType("watercrater_animation"), "Shutdown did not retire overlay-only state");
    require_retired(last);
    std::printf("%s: 48 definitions, %u nonempty menu images, pixels=%016llx\n",
                expansion ? "Expansion" : "Original", nonempty, static_cast<unsigned long long>(fingerprint));
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform platform(argv[1]);
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    platform.bind(0x004A0290U, &Graph_BmpCreate);
    platform.bind(0x004A02F0U, &Graph_BmpDispose);
    platform.bind(0x0049CFC0U, &Graph_BmpFill);
    platform.bind(0x0049FBE0U, &Graph_BmpRleSpriteRender);
    platform.bind(0x0049F2E0U, &Graph_BmpScaledCopy);
    Display_SetupRemapColours();
    require(PackMan_Init(), "PackMan initialization");
    Sprite_Init();
    struct Cleanup { ~Cleanup() { reset(); Sprite_Done(); PackMan_Done(); } } cleanup;
    auto* base = arena().get(portmaster::LegacyRef<int>{0x0074D6A8U});
    auto* expansion = arena().get(portmaster::LegacyRef<int>{0x0074D6ACU});
    require(PackMan_RegisterClass("sprites", base) && PackMan_RegisterClass("spritesEx", expansion), "Sprite classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    set_packman_edition(true);
    PackMan_AddConfig("$GAME", "PackmnEx.cfg");
    Sprite_SetPackClass(base, expansion);
    check_edition(false);
    check_edition(true);
    std::puts("PASS stock overlay definition registry and Graph menu art");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
