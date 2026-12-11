#include "render/graph.h"
#include "io/packman.h"
#include "render/sortdisp.h"
#include "render/sprite.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
void require(bool valid, const char* detail) {
    if (!valid) throw std::runtime_error(detail);
}
}

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "PackMan initialization failed");
    Sprite_Init();
    Sortdisp_Init();
    struct Cleanup {
        ~Cleanup() { Sortdisp_FreeLists(); Sprite_Done(); PackMan_Done(); }
    } cleanup;

    auto* primary = reinterpret_cast<int*>(va_to_addr(0x0074D6A8U));
    require(PackMan_RegisterClass("sprites", primary), "sprite class registration failed");
    require(PackMan_AddPackFile("dark\\graphics", "sprites.ftg", primary), "stock sprite pack missing");
    Sprite_SetPackClass(primary, primary);
    auto* sprite = Sprite_Load("ucfcnst0.spr", 0, 0);
    require(sprite && Sprite_Caps(sprite) == 0, "stock construction rig RLE sprite missing");

    auto& memory = engine.memory();
    const auto layers = memory.get(portmaster::LegacyRef<portmaster::LegacyWord[34]>{0x0070A368U});
    auto layer_word = (*layers)[3];
    const auto table = memory.get(portmaster::LegacyRef<portmaster::LegacyWord[188]>{layer_word});
    auto* first = Sortdisp_AddElement(sprite, nullptr, 1, 0, 0, 70, 70, 3, 2);
    auto* second = Sortdisp_AddElement(sprite, nullptr, 2, 0, 0, 70, 70, 3, 3);
    auto* first_bucket = Sortdisp_AddElement(sprite, nullptr, 1, 0, 0, 70, 63, 3, 0);
    const auto first_ref = memory.encode(first), second_ref = memory.encode(second);
    require((*table)[0] == memory.encode(first_bucket) && (*table)[1] == second_ref &&
            second->next.value == first_ref && first->previous.value == second_ref &&
            Sortdisp_Test(first, second) == 0, "bucket or equal-depth insertion changed");
    Sortdisp_UpdateXY(first, 70, 69);
    require((*table)[1] == first_ref && first->next.value == second_ref, "same-bucket move did not reorder");
    Sortdisp_UpdateXY(first, 70, 70);
    require((*table)[1] == first_ref, "same-bucket equal key did not retain order");
    Sortdisp_UpdateXY(first, 70, 130);
    require((*table)[1] == second_ref && (*table)[2] == first_ref, "cross-bucket move retained old link");
    Sortdisp_UpdateLayer(first, 4);
    require(!(*table)[2] && Sortdisp_GetLayer(first) == 4, "cross-layer move retained old link");
    Sortdisp_UpdateXY(first, 70, 70);
    Sortdisp_UpdateLayer(first, 3);
    require((*table)[1] == first_ref && first->next.value == second_ref, "layer update did not reinsert at equal key");

    auto* child = Sortdisp_AddElementBefore(sprite, first, 1, 0, 0, 70, -1, 3, 0, 1);
    require((*table)[187] == memory.encode(child) && child->connected_next.value == first_ref &&
            Sortdisp_Connected(first), "negative Y clamp or connected predecessor changed");
    Sortdisp_TurnOff(child);
    require(!Sortdisp_CheckOn(first) && Sortdisp_CheckOn(second), "visibility did not follow connected links");
    Sortdisp_TurnOn(child);
    Sortdisp_DeleteElement(child);
    require(!Sortdisp_Connected(first) && !(*table)[187], "connected retirement did not restore root");
    Sortdisp_DeleteElement(first_bucket);

    TILE_BITMAP bitmap{};
    portmaster::EnginePlatform::current().bind(0x0049FBE0U, &Graph_BmpRleSpriteRender);
    require(Graph_BmpCreate(&bitmap, 160, 160, nullptr), "indexed bitmap allocation failed");
    struct Dispose { TILE_BITMAP* bitmap; ~Dispose() { Graph_BmpDispose(bitmap); } } dispose{&bitmap};
    const GRAPH_CLIP_RECT clip{0, 0, 160, 160};
    const auto remap = [&](unsigned team) {
        return reinterpret_cast<std::uint8_t*>(memory.resolve(0x0076A000U + team * 256, 256));
    };
    // Diagnostic remaps distinguish draw order without modifying stock sprite data.
    std::fill_n(remap(1), 256, 41);
    std::fill_n(remap(2), 256, 97);
    Sortdisp_UpdateRenderType(first, 1);
    Sortdisp_UpdateRenderType(second, 1);
    auto* pixels = bitmap.pixels.get();
    const auto draw = [&] {
        Graph_BmpFill(&bitmap, &clip, nullptr, 0);
        Sortdisp_DrawLayer(3, &bitmap, clip, nullptr, 0, 0, 0, 0, 0);
    };
    draw();
    const auto drawn = std::count(pixels, pixels + 160 * 160, 97);
    require(drawn > 0 && std::count(pixels, pixels + 160 * 160, 41) == 0,
            "later stock sprite did not cover the same-position predecessor");
    Sortdisp_TurnOff(second);
    draw();
    require(std::count(pixels, pixels + 160 * 160, 41) == drawn &&
            std::count(pixels, pixels + 160 * 160, 97) == 0,
            "earlier stock sprite did not render on its own");

    Sortdisp_DeleteConnected(first);
    Sortdisp_FreeLists();
    Sortdisp_FreeLists();
    for (auto word : {first_ref, second_ref, layer_word}) {
        bool retired = false;
        try { memory.resolve(word, 1); } catch (const std::out_of_range&) { retired = true; }
        require(retired, "display element or bucket allocation survived teardown");
    }
    require(Sprite_Frames(sprite) > 0, "display retirement released a borrowed sprite");
    Sprite_Free(sprite);
    std::printf("PASS stock construction rig: %td indexed pixels, bucket order, update and retirement\n", drawn);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
