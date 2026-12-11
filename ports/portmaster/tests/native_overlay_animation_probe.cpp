#include "world/fog.h"
#include "render/display.h"
#include "render/graph.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "render/sortdisp.h"
#include "render/sprite.h"

#include <cstdint>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

int fixed(int frame) { return frame * 65536; }

void check(SPRITE* sprite) {
    auto& memory = portmaster::EnginePlatform::current().memory();
    auto* overlay = Ovl_New(-1, -1, 0, 4, sprite, Sprite_XSize(sprite), Sprite_YSize(sprite), 5, 5);
    auto* element = memory.get(overlay->element);
    SPRITE_SECTION initial{}, idle{};
    Sprite_SectionInfo(sprite, 0, &initial);
    Sprite_SectionInfo(sprite, 3, &idle);
    require(Sprite_Sections(sprite) == 4 && idle.x == 3 && idle.y == 4 && idle.scale == 6553 &&
            overlay->animation.frame == fixed(initial.x) && overlay->animation.step == initial.scale,
            "Stock section data or initial position changed");
    require(Ovl_UpdateAnimation(overlay) == 1 && !Sortdisp_GetFrame(element), "Default stopped mode advanced");
    Ovl_PlayAnimation(overlay, 3, 1);
    require(Ovl_GetFrame(overlay) == idle.x && overlay->animation.step == idle.scale && overlay->hidden &&
            !Sortdisp_CheckOn(element) && !Sortdisp_GetFrame(element), "Hidden idle setup changed the display");
    require(Ovl_UpdateAnimation(overlay) == 0 && overlay->animation.frame == fixed(idle.x) + idle.scale &&
            !Sortdisp_GetFrame(element), "Hidden idle did not advance independently of display");
    Fog_DebugHide(1);
    Ovl_UpdateFogOne(overlay);
    require(!overlay->hidden && Sortdisp_CheckOn(element) && Sortdisp_GetFrame(element) == Ovl_GetFrame(overlay),
            "Fog reveal did not synchronize the current animation frame");

    TILE_BITMAP bitmap{};
    require(Graph_BmpCreate(&bitmap, 256, 256, nullptr), "Could not allocate draw surface");
    struct Dispose { TILE_BITMAP& value; ~Dispose() { Graph_BmpDispose(&value); } } dispose{bitmap};
    const GRAPH_CLIP_RECT clip{0, 0, 256, 256};
    const auto draw = [&] {
        Graph_BmpFill(&bitmap, &clip, nullptr, 0);
        Sortdisp_DrawLayer(4, &bitmap, clip, nullptr, 0, 0, 0, 0, 0);
        std::uint64_t hash = 14695981039346656037ULL;
        bool nonempty = false;
        const auto* pixels = bitmap.pixels.get();
        for (int i = 0; i < 256 * 256; ++i) {
            nonempty |= pixels[i] != 0;
            hash = (hash ^ pixels[i]) * 1099511628211ULL;
        }
        require(nonempty, "Visible stock animation did not render");
        return hash;
    };
    const auto first_pixels = draw();
    int position = overlay->animation.frame;
    Ovl_PlayAnimation(overlay, 3, 1);
    require(overlay->animation.frame == position, "Replaying the same section restarted its timing");
    bool wrapped = false, changed_pixels = false;
    for (int i = 0; i < 1000 && (!wrapped || !changed_pixels); ++i) {
        const auto previous = Ovl_GetFrame(overlay);
        position += idle.scale;
        if (position >= fixed(idle.y + 1)) {
            position -= fixed(idle.y - idle.x + 1);
            if (position >= fixed(idle.y + 1)) position = fixed(idle.x);
            wrapped = true;
        }
        require(!Ovl_UpdateAnimation(overlay) && overlay->animation.frame == position &&
                Sortdisp_GetFrame(element) == position / 65536, "Loop failed to carry its fixed-point step");
        if (!changed_pixels && Ovl_GetFrame(overlay) != previous) changed_pixels = draw() != first_pixels;
    }
    require(wrapped && changed_pixels && overlay->animation.frame == position, "Stock animation never looped or drew new pixels");

    Ovl_PlayAnimation(overlay, 0, 0);
    Ovl_PlayAnimation(overlay, 3, 2);
    require(Ovl_GetFrame(overlay) == idle.x && overlay->animation.frame == fixed(idle.x) &&
            Sortdisp_GetFrame(element) == idle.x, "One-shot section did not start at its first frame");
    const auto check_one_shot = [&](int delta, int bound) {
        for (int tick = 0; tick < 1000; ++tick) {
            const int previous = Ovl_GetFrame(overlay);
            const auto next = overlay->animation.frame + delta;
            const bool crosses = delta > 0 ? next >= bound : next < bound;
            require(Ovl_UpdateAnimation(overlay) == crosses && overlay->animation.frame == next &&
                    Ovl_GetFrame(overlay) == (crosses ? previous : next / 65536) &&
                    Sortdisp_GetFrame(element) == Ovl_GetFrame(overlay), "One-shot timing or terminal frame changed");
            if (crosses) return;
        }
        throw std::runtime_error("One-shot never completed");
    };
    check_one_shot(idle.scale, fixed(idle.y + 1));
    position = overlay->animation.frame;
    Ovl_PlayAnimation(overlay, 3, 3);
    require(overlay->animation.frame == position, "Changing direction on the same section restarted it");
    check_one_shot(-idle.scale, fixed(idle.x));
    position = overlay->animation.frame;
    Ovl_PlayAnimation(overlay, 3, 0);
    require(Ovl_UpdateAnimation(overlay) == 1 && overlay->animation.frame == position, "Stop mode advanced");
    Ovl_Delete(overlay);
    std::printf("Stock Imperium Landing Deck: idle [%d,%d], step %d\n", idle.x, idle.y, idle.scale);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform platform(argv[1]);
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    platform.bind(0x0047CCF0U, &Sortdisp_GetExtent);
    platform.bind(0x0049FBE0U, &Graph_BmpRleSpriteRender);
    require(PackMan_Init(), "PackMan initialization failed");
    Sprite_Init();
    auto* local_pack = platform.memory().get(portmaster::LegacyRef<int>{0x0074D6A8U});
    require(PackMan_RegisterClass("sprites", local_pack) &&
            PackMan_AddPackFile("dark\\graphics", "sprites.ftg", local_pack) &&
            PackMan_AddPackFile("dark\\graphics\\barren", "sprites.ftg", local_pack), "Stock sprite pack missing");
    Sprite_SetPackClass(local_pack, local_pack);
    auto* sprite = Sprite_Load("tirrm1l0.spr", 0, 0);
    require(sprite, "Stock Imperium Landing Deck sprite unavailable");
    Display_SetupRemapColours();
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    Sortdisp_Init();
    check(sprite);
    Sortdisp_FreeLists();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Sprite_Free(sprite);
    Sprite_Done();
    PackMan_Done();
    std::puts("PASS native stock building overlay animation and compositor frames");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
