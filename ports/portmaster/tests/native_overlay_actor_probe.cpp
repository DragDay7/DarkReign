#include "render/anim.h"
#include "render/display.h"
#include "render/expl.h"
#include "world/fog.h"
#include "render/graph.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "io/tfovl.h"
#include "io/tfweapon.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
constexpr portmaster::LegacyWord head_address = 0x005E8158U;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool refuses(const auto& operation) {
    try { operation(); }
    catch (const std::logic_error&) { return true; }
    return false;
}

void check(portmaster::LegacyAddressSpace& memory) {
    const auto head = [&] {
        return portmaster::load_word(memory.resolve(head_address, sizeof(portmaster::LegacyWord)));
    };
    const auto retired = [&](portmaster::LegacyRef<OVERLAY> ref) {
        try { memory.get(ref); }
        catch (const std::out_of_range&) { return true; }
        return false;
    };
    require(head() == 0, "Overlay list was not empty at startup");
    auto* type = Ovl_NewType();
    require(type && type->index == 0, "Fixture could not create an overlay definition");
    type->initial_health = 73;
    require(refuses([] { Ovl_AllocateActorStorage(1, 11, 2, 96, 48, 0, 0); }) && head() == 0,
            "Invalid type modified the overlay list");

    auto* tail = Ovl_AllocateActorStorage(0, 11, 2, 96, 48, -25, 71);
    auto* middle = Ovl_AllocateActorStorage(-1, -1, 0, 24, 24, 0, 0);
    auto* first = Ovl_AllocateActorStorage(0, 11, 3, 96, 48, 48, 24);
    const auto tail_ref = memory.reference(tail), middle_ref = memory.reference(middle), first_ref = memory.reference(first);
    require(memory.allocation_size({tail_ref.value}) == 0x94 &&
            head() == first_ref.value && !first->previous && first->next == middle_ref &&
            middle->previous == first_ref && middle->next == tail_ref &&
            tail->previous == middle_ref && !tail->next, "Legacy overlay head or actor links differ");
    require(type->instances == 2 && tail->type == 0 && tail->owner_id == 11 && first->owner_id == 11 &&
            tail->team_color == 2 && first->team_color == 3 && tail->health == 73 &&
            middle->type == -1 && middle->owner_id == -1 && middle->health == 0,
            "Actor owner or type accounting differs");
    require(tail->x == -25 && tail->y == 71 && tail->tile_x == -1 && tail->tile_y == 2 &&
            tail->x_extent == 96 && tail->y_extent == 48 && !tail->frame && tail->hidden &&
            !tail->pending_delete && !tail->element && !tail->secondary_element &&
            !tail->grid_next && !tail->grid_previous && tail->animation.finished &&
            tail->secondary_animation.finished, "Raw storage was not initialized independently of display");
    require(refuses([&] { Ovl_FreeType(type); }) && refuses([] { Ovl_DeleteAllOverlayTypes(); }),
            "Type cleanup accepted referenced definitions");

    const auto display = memory.allocate(sizeof(DISPLAY_ELEMENT));
    middle->secondary_element = {display.value};
    require(refuses([&] { Ovl_ReleaseDetachedActor(middle); }) && first->next == middle_ref,
            "Retirement accepted an owned display element");
    middle->secondary_element = {};
    memory.release(display);
    middle->grid_next = tail_ref;
    require(refuses([&] { Ovl_ReleaseDetachedActor(middle); }) && tail->previous == middle_ref,
            "Retirement accepted a linked Mapgrid actor");
    middle->grid_next = {};

    Ovl_ReleaseDetachedActor(middle);
    require(head() == first_ref.value && first->next == tail_ref && tail->previous == first_ref &&
            retired(middle_ref) && type->instances == 2,
            "Retiring the untyped middle actor corrupted the list or count");
    Ovl_ReleaseDetachedActor(first);
    require(head() == tail_ref.value && !tail->previous && !tail->next &&
            retired(first_ref) && type->instances == 1,
            "Retiring the head did not promote its successor");
    Ovl_ReleaseDetachedActor(tail);
    require(!head() && retired(tail_ref) && type->instances == 0,
            "Retiring the final actor did not clear the head and release storage");
    Ovl_DeleteAllOverlayTypes();
    require(Ovl_NrTypes() == 0, "Unowned fixture definition was not cleared");
}

void check_stock(bool expansion, const char* map) {
    auto& memory = portmaster::EnginePlatform::current().memory();
    const auto released = [&](portmaster::LegacyWord ref) {
        try { memory.resolve(ref, 1); }
        catch (const std::out_of_range&) { return true; }
        return false;
    };
    const auto grid_count = [] {
        unsigned count = 0;
        Mapgrid_IterateOverlaysInPixelRect([](OVERLAY*, void* value) { ++*static_cast<unsigned*>(value); },
                                         &count, 0, 0, 456, 456);
        return count;
    };
    Expl_Init();
    Anim_Init();
    *memory.get(portmaster::LegacyRef<int>{0x0074D704U}) = expansion;
    *memory.get(portmaster::LegacyRef<int>{0x0074D664U}) = 0;
    set_packman_edition(expansion);
    require(Textfile_LoadAnimationFile(expansion ? "$GAME/deftxtex/ANIMATE.TXT" : "$GAME/deftxt/ANIMATE.TXT", 0) &&
            Textfile_LoadOvlTypes(expansion ? "$GAME/deftxtex/OVERLAY.TXT" : "$GAME/deftxt/OVERLAY.TXT", 0),
            "Stock overlay rules did not load");
    auto& medium = *Ovl_TypeAt(Ovl_FindType("medcrater"));
    auto& water = *Ovl_TypeAt(Ovl_FindType("watercrater"));
    Map_LoadTerrainLayer(map);
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);
    Sortdisp_Init();

    require(refuses([&] { Ovl_New(medium.index, 901, -1, 34, medium.sprite, medium.x_extent,
                                 medium.y_extent, 4, 4); }) && !medium.instances && grid_count() == 0,
            "Failed Sortdisp creation left an overlay in the map");

    auto* overlay = Ovl_New(medium.index, 902, -1, medium.display_layer, medium.sprite,
                            medium.x_extent, medium.y_extent, 4, 4);
    const auto ref = memory.encode(overlay);
    const auto primary_ref = overlay->element, secondary_ref = overlay->secondary_element;
    auto* primary = memory.get(primary_ref);
    auto* secondary = memory.get(secondary_ref);
    require(overlay->owner_id == 902 && overlay->x == 96 && overlay->y == 96 && overlay->tile_x == 4 &&
            medium.instances == 1 && grid_count() == 1 && overlay->animation.type.get() == medium.animation.get() &&
            overlay->secondary_animation.type.get() == medium.secondary_animation.get() &&
            Sortdisp_GetSprite(primary) == medium.sprite.get() &&
            Sortdisp_GetSprite(secondary) == overlay->secondary_animation.sprite.get() &&
            Sortdisp_GetLayer(secondary) == 1 && Sortdisp_GetRenderType(secondary) == 2 &&
            Sortdisp_GetTeam(secondary) == 0x30, "Stock medium crater did not initialize both display elements");
    require(overlay->hidden && !Sortdisp_CheckOn(primary) && !Sortdisp_CheckOn(secondary),
            "Shrouded overlay was initially visible");
    const auto old_frame = Sortdisp_GetFrame(primary);
    Ovl_SetFrame(overlay, static_cast<int>(old_frame + 1));
    Ovl_SetRenderType(overlay, 7, 10);
    require(overlay->frame == static_cast<int>(old_frame + 1) && Sortdisp_GetFrame(primary) == old_frame &&
            Sortdisp_GetRenderType(primary) == 7 && Sortdisp_GetTeam(primary) == 10 &&
            Sortdisp_GetRenderType(secondary) == 2 && Sortdisp_GetTeam(secondary) == 0x30,
            "Typed overlay frame or primary-only render update differs");
    Ovl_Delete(overlay);
    require(overlay->pending_delete && grid_count() == 1, "Hidden deletion did not defer until reveal");
    Ovl_UpdateFogOne(overlay);
    require(overlay->pending_delete && medium.instances == 1, "Hidden fog refresh prematurely retired the overlay");
    Fog_DebugHide(1);
    Ovl_UpdateFogOne(overlay);
    require(!medium.instances && grid_count() == 0 && released(ref) && released(primary_ref.value) &&
            released(secondary_ref.value), "Fog reveal did not retire the pending actor and both elements");

    auto* visible = Ovl_NewAtPixelPos(water.index, 903, -1, water.display_layer, water.sprite,
                                      water.x_extent, water.y_extent, 117, 97);
    auto* untyped = Ovl_NewAtPixelPos(-1, -1, -1, water.display_layer, water.sprite,
                                     water.x_extent, water.y_extent, 149, 101);
    SPRITE_SECTION section{};
    Sprite_SectionInfo(water.sprite, 0, &section);
    require(!visible->hidden && visible->tile_x == 4 && visible->x == 117 &&
            visible->health == water.initial_health && Sortdisp_CheckOn(memory.get(visible->element)) &&
            untyped->animation.frame == std::bit_cast<int>(static_cast<unsigned>(section.x) << 16) &&
            untyped->animation.step == section.scale && !untyped->secondary_element && grid_count() == 2,
            "Visible typed or untyped overlay differed from its stock sprite/animation setup");
    const auto visible_ref = memory.encode(visible);
    const auto element_ref = visible->element;
    const auto untyped_ref = memory.encode(untyped);
    const auto untyped_element = untyped->element;
    TILE_BITMAP bitmap{};
    require(Graph_BmpCreate(&bitmap, 256, 256, nullptr), "Overlay draw bitmap allocation failed");
    const GRAPH_CLIP_RECT clip{0, 0, 256, 256};
    Graph_BmpFill(&bitmap, &clip, nullptr, 0);
    Sortdisp_DrawLayer(water.display_layer, &bitmap, clip, nullptr, 0, 0, 0, 0, 0);
    const auto* pixels = bitmap.pixels.get();
    const auto drawn = std::count_if(pixels, pixels + 256 * 256, [](auto index) { return index != 0; });
    Graph_BmpDispose(&bitmap);
    require(drawn > 0, "Stock visible overlay did not draw indexed pixels");
    const int frame = Sprite_Frames(water.sprite) - 1;
    Ovl_SetFrame(untyped, frame);
    require(untyped->frame == frame && Sortdisp_GetFrame(memory.get(untyped_element)) == static_cast<unsigned>(frame),
            "Visible untyped overlay did not apply its frame to the display element");
    Ovl_Delete(visible);
    require(!water.instances && grid_count() == 1 && released(visible_ref) && released(element_ref.value),
            "Visible overlay deletion left an actor or display element");
    Ovl_Close();
    require(Ovl_NrTypes() == 0 && grid_count() == 0 && released(untyped_ref) && released(untyped_element.value),
            "Overlay shutdown did not release the remaining untyped actor");
    Sortdisp_FreeLists();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    std::printf("%s: stock overlay placement, fog retirement and %td indexed pixels\n",
                expansion ? "Expansion" : "Original", drawn);
}
}

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    check(platform.memory());
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    platform.bind(0x0047CCF0U, &Sortdisp_GetExtent);
    platform.bind(0x004A0290U, &Graph_BmpCreate);
    platform.bind(0x004A02F0U, &Graph_BmpDispose);
    platform.bind(0x0049CFC0U, &Graph_BmpFill);
    platform.bind(0x0049FBE0U, &Graph_BmpRleSpriteRender);
    platform.bind(0x0049F2E0U, &Graph_BmpScaledCopy);
    Display_SetupRemapColours();
    require(PackMan_Init(), "PackMan initialization failed");
    Sprite_Init();
    auto& memory = platform.memory();
    auto* base = memory.get(portmaster::LegacyRef<int>{0x0074D6A8U});
    auto* expansion = memory.get(portmaster::LegacyRef<int>{0x0074D6ACU});
    require(PackMan_RegisterClass("sprites", base) && PackMan_RegisterClass("spritesEx", expansion), "Sprite classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    set_packman_edition(true);
    PackMan_AddConfig("$GAME", "PackmnEx.cfg");
    Sprite_SetPackClass(base, expansion);
    check_stock(false, "dark\\scenario\\FIXED\\M01F\\M01F.map");
    check_stock(true, "dark\\scenario\\FIXED\\FGX1\\FGX1.map");
    Anim_Init();
    Expl_Init();
    Sprite_Done();
    PackMan_Done();
    std::puts("PASS native stock overlay placement, identity, drawing and retirement");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
