#include "render/anim.h"
#include "io/packman.h"
#include "render/sprite.h"
#include "io/textfile.h"

#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void check_sprite(const char* filename, bool expansion, int frames, int rotations) {
    auto& engine = portmaster::EnginePlatform::current();
    *reinterpret_cast<int*>(va_to_addr(0x0074D704U)) = expansion;
    auto* sprite = Sprite_Load(filename, 0, 0);
    require(sprite && sprite->references == 1 && (sprite->alternate_pack != 0) == expansion,
            "Sprite was not loaded from the expected stock pack");
    const auto handle = engine.memory().encode(sprite);
    require(Sprite_Frames(sprite) == frames && Sprite_Rotations(sprite) == rotations &&
            Sprite_XSize(sprite) > 0 && Sprite_YSize(sprite) > 0 && Sprite_Pixmap(sprite, frames - 1, rotations - 1),
            "Stock sprite geometry or pixels missing");
    SPRITE_HOTSPOT hotspot{};
    Sprite_HotspotInfo(sprite, 0, 0, 0, &hotspot);
    require(Sprite_Load(filename, 0, 0) == sprite && sprite->references == 2,
            "Cached sprite did not retain the same source record");
    Sprite_Free(sprite);
    require(sprite->references == 1, "First sprite release retired a retained allocation");
    std::printf("%s: %dx%d, %d frames, %d rotations\n", filename, Sprite_XSize(sprite), Sprite_YSize(sprite),
                Sprite_Frames(sprite), Sprite_Rotations(sprite));
    Sprite_Free(sprite);
    bool retired = false;
    try { engine.memory().resolve(handle, sizeof(SPRITE)); }
    catch (const std::out_of_range&) { retired = true; }
    require(retired, "Last sprite release did not retire its record");
}

void check_animation() {
    auto* sprite = Textfile_SearchLoadSprite("bfaarsp0.spr");
    Textfile_ReloadSprite(sprite);
    require(sprite && Sprite_Frames(sprite) == 4, "Stock animated sprite");
    require(sprite->references == 1, "Same-source sprite reload leaked a reference");
    auto* type = Anim_AddType("ProbeStockSprite");
    require(type && Anim_AddSpriteToType(type, sprite) &&
            Anim_AddFramesToType(type, 1, 2, 2) && Anim_AddFramesToType(type, 3, 3, 2) &&
            Anim_AddFramesToType(type, 2, 1, 1), "Animation range creation");
    require(Anim_FindType("probestocksprite") == type && Anim_AnimTypeCount() == 1 &&
            type->head->last == 3 && type->head->next.get() == type->tail.get(),
            "Stock range merger and checked adjacent links");
    ANIM_ITERATOR iterator{};
    require(Anim_IteratorStart(&iterator, type), "Start stock animation iterator");
    constexpr int expected[]{1, 1, 2, 2, 3, 3, 2, 1};
    for (const auto frame : expected) {
        require(iterator.display_frame == frame, "Animation duration or direction changed");
        if (frame != 1 || iterator.range.get() == type->head.get() || iterator.step != -1)
            require(Anim_IteratorUpdate(&iterator), "Animation ended early");
    }
    require(!Anim_IteratorUpdate(&iterator) && iterator.finished, "Animation did not finish");
    auto* first = Anim_AddType("EmptyFirst");
    auto* second = Anim_AddType("EmptySecond");
    auto* lead = Anim_AddType("EmptyLead");
    require(first && second && lead && Anim_AddLinkToType(first, second) &&
            Anim_AddLinkToType(second, first) && Anim_AddLinkToType(lead, first) &&
            !Anim_IteratorStart(&iterator, lead) && iterator.finished,
            "Empty circular animation did not terminate");
    Anim_Init();
    require(Anim_AnimTypeCount() == 0, "Animation teardown left types live");
}
}

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform engine(argv[1]);
    dk::install_pack_io(engine);
    dk::install_packman_io(engine);
    dk::seed_packman_probe_paths();
    require(dk::PackMan_Init(), "Cannot initialize PackMan");
    dk::Sprite_Init();
    struct Cleanup { ~Cleanup() { dk::Anim_Init(); dk::Sprite_Done(); dk::PackMan_Done(); } } cleanup;
    auto* primary = reinterpret_cast<int*>(dk::va_to_addr(0x0074D6A8U));
    auto* alternate = reinterpret_cast<int*>(dk::va_to_addr(0x0074D6ACU));
    require(dk::PackMan_RegisterClass("sprites", primary) && dk::PackMan_RegisterClass("spritesEx", alternate),
            "Cannot register stock sprite classes");
    dk::PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    dk::set_packman_edition(true);
    dk::PackMan_AddConfig("$GAME", "PackmnEx.cfg");
    dk::Sprite_SetPackClass(primary, alternate);
    check_sprite("aoclf000.spr", false, 1, 1);
    check_sprite("b0desmn0.spr", true, 1, 1);
    check_sprite("bfaarsp0.spr", false, 4, 16);
    check_sprite("ucfcnsh0.spr", false, 7, 8);
    check_sprite("lite1.spr", false, 5, 1);
    bool refused = false;
    try {
        auto* obsolete = dk::Sprite_Load("eopxpex0.spr", 0, 0);
        if (obsolete) dk::Sprite_Free(obsolete);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    require(refused, "An unsupported stock version 0x200 sprite must not be registered");
    check_sprite("biagtsp0.spr", true, 3, 16);
    check_animation();
    std::puts("PASS stock base and expansion sprite records, cache, retirement and animation iteration");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
