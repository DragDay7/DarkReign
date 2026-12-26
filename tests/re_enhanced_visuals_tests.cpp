#include "re_test_original_data.h"

#include "core/dk_globals.h"
#include "core/line.h"
#ifndef _WIN32
#include "platform/dk_platform_posix.h"
#endif
#include "platform/video_gl.h"
#include "render/display.h"
#include "render/enhanced_visuals.h"
#include "render/expl.h"
#include "render/graph.h"
#include "render/ovl.h"
#include "render/sortdisp.h"
#include "world/fog.h"
#include "world/map.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <numbers>

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

using namespace dk;
using namespace dk::foliage;

#define CHECK(expression) do { \
    if (!(expression)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); std::abort(); } \
} while (false)

void use_gray_palette() {
    for (int i = 0; i < 256; ++i) {
        const auto gray = static_cast<std::uint8_t>(i);
        saved_video_palette[i] = {gray, gray, gray, 0};
    }
    for (unsigned i = 0; i < 32768; ++i) {
        const auto gray = ((i >> 10U) + ((i >> 5U) & 31U) + (i & 31U)) / 3U;
        rgb555_palette_indices[i] = static_cast<std::uint8_t>(gray * 8U + 4U);
    }
}

std::uint8_t rounded_gray(std::uint8_t index) {
    const double srgb = index / 255.;
    const auto linear_step = std::lround(srgb * srgb * 1024.);
    const auto five_bits = std::lround(std::sqrt(linear_step / 1024.) * 31.);
    return rgb555_palette_indices[five_bits * 0x421];
}

void check_wind() {
    float least = 1.f, greatest = -1.f;
    for (int y = -840; y <= 1680; y += 84) {
        for (int x = -840; x <= 1680; x += 84) {
            for (double t : {0., 8., 21.}) {
                const float w = wind_at(x, y, t);
                CHECK(w >= -1.f && w <= 1.f && w == wind_at(x, y, t));
                CHECK(std::abs(w - wind_at(x + 1, y, t)) < .04f);
                CHECK(std::abs(w - wind_at(x, y + 1, t)) < .04f);
                CHECK(std::abs(w - wind_at(x, y, t + .016)) < .06f);
                if (t == 0.) {
                    least = std::min(least, w);
                    greatest = std::max(greatest, w);
                }
            }
        }
    }
    CHECK(greatest - least > .5f);
    CHECK(wind_at(0, 0, .6) > .6f && wind_at(0, 0, 1.8) < -.6f && wind_at(0, 0, 3.0) > .6f);

    for (const auto kind : {Kind::Tall, Kind::Low, Kind::Shadow}) {
        const auto base = bend_at(kind, 1.f, 0.f);
        const auto lower = bend_at(kind, 1.f, .2f);
        const auto middle = bend_at(kind, 1.f, .5f);
        const auto top = bend_at(kind, 1.f, 1.f);
        CHECK(base.shift == 0.f && base.angle == 0.f);
        CHECK(lower.shift > .09f * top.shift && middle.shift > .33f * top.shift && middle.shift < top.shift);
        CHECK(lower.angle > .09f * top.angle && middle.angle > .33f * top.angle && middle.angle < top.angle);
        CHECK(bend_at(kind, -1.f, 1.f).shift == -top.shift);
    }
    const auto tall = bend_at(Kind::Tall, 1.f, 1.f);
    const auto low = bend_at(Kind::Low, 1.f, 1.f);
    const auto shadow = bend_at(Kind::Shadow, 1.f, 1.f);
    constexpr float degrees = 180.f / std::numbers::pi_v<float>;
    CHECK(std::abs(tall.shift - 3.333f) < .001f && std::abs(tall.angle * degrees - 3.667f) < .001f);
    CHECK(std::abs(low.shift - 2.167f) < .001f && std::abs(low.angle * degrees - 2.5f) < .001f);
    CHECK(std::abs(shadow.shift - 1.833f) < .001f && std::abs(shadow.angle * degrees - .733f) < .001f);
}

void check_sky_field() {
    float least = 0.f, greatest = 0.f;
    constexpr double t = 13.;
    int total = 0, strong_shadows = 0, clearings = 0, moved = 0;
    for (int y = 0; y < 6144; y += 61) {
        for (int x = 0; x < 6144; x += 61) {
            const float density = sky::cloud_density(x, y, t);
            least = std::min(least, density);
            greatest = std::max(greatest, density);
            CHECK(std::abs(density - sky::cloud_density(x + 1, y, t)) < .035f);
            CHECK(std::abs(density - sky::cloud_density(x, y + 1, t)) < .035f);
            CHECK(std::abs(density - sky::cloud_density(x, y, t + .016)) < .01f);
            CHECK(density == sky::cloud_density(x + 18, y + 7, t + 1.));
            const float shadow = sky::sample(x, y, t);
            CHECK(shadow >= 0.f && shadow <= 1.f);
            CHECK(std::abs(shadow - sky::sample(x + 18, y + 7, t + 1.)) < .00001f);
            CHECK(std::abs(shadow - sky::sample(x, y, t + .016)) < .035f);
            const double cloud_x = x - 48. * .8, cloud_y = y - 48. * .6;
            const float projected_density = sky::cloud_density(cloud_x, cloud_y, t);
            if (projected_density >= .34f) CHECK(shadow == 1.f);
            if (projected_density <= .06f) CHECK(shadow == 0.f);
            if (shadow >= .7f) ++strong_shadows;
            if (shadow == 0.f) ++clearings;
            if (std::abs(shadow - sky::sample(x, y, t + 1.)) > .1f) ++moved;
            ++total;
        }
    }
    CHECK(greatest - least > 1.f);
    CHECK(strong_shadows * 10 >= total && clearings * 2 >= total && moved * 10 >= total);

    // Measure shadow runs bounded by light on both sides. A one-dimensional
    // cut can skim the edge of a cloud, so short runs are expected too.
    constexpr int tile = 24;
    int runs = 0, compact = 0, cumulus = 0;
    for (int y = 120; y < 2048; y += 154) {
        int start = -1;
        bool was_shadowed = sky::sample(0, y, t) > .1f;
        for (int x = 4; x < 4096; x += 4) {
            const bool shadowed = sky::sample(x, y, t) > .1f;
            if (shadowed && !was_shadowed) start = x;
            if (!shadowed && was_shadowed && start >= 0) {
                const int width = x - start;
                ++runs;
                if (width <= 12 * tile) ++compact;
                if (width >= 6 * tile && width <= 12 * tile) ++cumulus;
                start = -1;
            }
            was_shadowed = shadowed;
        }
    }
    CHECK(runs >= 50 && compact * 3 >= runs * 2 && cumulus * 4 >= runs);
}

void check_sky_rendering() {
    struct Point { int x{}, y{}; };
    constexpr int grid_step = 12;
    Point strong, clear;
    for (int y = grid_step; y < 4096 && !(strong.x && clear.x); y += grid_step) {
        for (int x = grid_step; x < 4096; x += grid_step) {
            const float shadow = sky::sample(x, y, 0.);
            if (!strong.x && shadow == 1.f) strong = {x, y};
            if (!clear.x) {
                bool neutral = true;
                for (int dy : {0, grid_step}) {
                    for (int dx : {0, grid_step}) {
                        neutral &= sky::sample(x + dx, y + dy, 0.) == 0.f;
                    }
                }
                if (neutral) clear = {x, y};
            }
        }
    }
    CHECK(strong.x && clear.x);
    constexpr int width = 384, height = 32, map_size = 4600;
    constexpr std::uint32_t base = 0xF5C89664U, overlay = 0xFE12A35BU;
    std::array<std::uint8_t, width * height> indexed{};
    std::array<std::uint32_t, width * height> pixels{}, first{};
    TILE_BITMAP world{indexed.data(), 0, width, height};
    const auto stage = [&](Point origin, const GRAPH_CLIP_RECT& clip, int map_right) {
        indexed.fill(42);
        pixels.fill(base);
        visuals::record_sky(clip, origin.x, origin.y, map_right, map_size, 0.);
        visuals::capture_world(world, clip);
    };
    const auto composite = [&] {
        visuals::composite_argb(pixels.data(), indexed.data(), width, height);
        visuals::discard_frame();
    };
    SetEnhancedVisuals(true);
    stage(strong, {0, 0, 8, 8}, map_size);
    CHECK(visuals::has_composite_frame());
    SetEnhancedVisuals(false);
    CHECK(!visuals::has_composite_frame());
    composite();
    CHECK(std::ranges::all_of(pixels, [](auto color) { return color == base; }));
    stage(strong, {0, 0, 8, 8}, map_size);
    CHECK(!visuals::has_composite_frame());
    SetEnhancedVisuals(true);
    stage(clear, {0, 0, 8, 8}, map_size);
    composite();
    CHECK(std::ranges::all_of(pixels, [](auto color) { return color == base; }));
    stage(strong, {0, 0, width, 16}, map_size);
    indexed[1] = 17;
    pixels[1] = overlay;
    composite();
    CHECK(pixels.front() == 0xF5806046U && pixels[1] == overlay && pixels.back() == base);
    std::array<bool, 256> levels{};
    for (int x = 2; x < width; ++x) {
        const int red = (pixels[x] >> 16U) & 255U;
        levels[red] = true;
        if (x > 2) CHECK(std::abs(red - static_cast<int>((pixels[x - 1] >> 16U) & 255U)) <= 10);
    }
    CHECK(std::count(levels.begin(), levels.end(), true) > 20);
    stage(strong, {0, 0, 24, 24}, map_size);
    composite();
    first = pixels;
    stage({strong.x + 3, strong.y + 5}, {0, 0, 24, 24}, map_size);
    composite();
    for (int y = 0; y < 19; ++y)
        for (int x = 0; x < 21; ++x) CHECK(pixels[y * width + x] == first[(y + 5) * width + x + 3]);

    stage(strong, {3, 2, 40, 5}, strong.x + 11);
    composite();
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            CHECK((pixels[y * width + x] < base) == (x >= 3 && x < 11 && y >= 2 && y < 7));
    SetEnhancedVisuals(false);
}

void check_cache() {
    for (auto name : {"tree1", "tree2", "tree3", "tree4", "tree6", "TREE6"})
        CHECK(classify(name) == Kind::Tall);
    for (auto name : {"tree5", "plnt1", "plnt2", "plnt3"})
        CHECK(classify(name) == Kind::Low);
    for (auto name : {"rock1", "clif1", "rubble1", "smcrater", "tree7", "plant1"})
        CHECK(classify(name) == Kind::None);

    SPRITE tree{}, shadow{}, plant{};
    for (auto* sprite : {&tree, &shadow, &plant}) sprite->width = sprite->height = 24;
    ANIM shadow_animation{};
    shadow_animation.sprite = &shadow;
    auto* def = Ovl_NewType();
    std::snprintf(def->lookup_name, sizeof(def->lookup_name), "tree1");
    def->sprite = &tree;
    def->secondary_animation = &shadow_animation;
    CHECK(begin_frame().padding > 0);
    CHECK(sprite_kind(&tree) == Kind::Tall && sprite_kind(&shadow) == Kind::Shadow);
    auto* extra = Ovl_NewType();
    std::snprintf(extra->lookup_name, sizeof(extra->lookup_name), "tree5");
    extra->sprite = &plant;
    CHECK(begin_frame().padding > 0 && sprite_kind(&plant) == Kind::Low);
    Ovl_InitType(def, 0);
    CHECK(begin_frame().padding > 0);
    CHECK(sprite_kind(&tree) == Kind::None && sprite_kind(&shadow) == Kind::None);
    Ovl_DeleteAllOverlayTypes();
    const auto bare = begin_frame();
    CHECK(sprite_kind(&plant) == Kind::None && bare.padding == 0 && bare.seconds > 0.);
}

void check_rendering() {
    constexpr int width = 32, height = 40, side = 96, x = 38, y = 32, base_row = height - 2;
    constexpr std::uint8_t ground = 252;
    std::array<std::uint8_t, height * (width + 2)> pixels{};
    std::array<std::uint8_t, height * 3> shadow_rle{};
    for (int row = 0; row < height; ++row) {
        auto* run = pixels.data() + row * (width + 2);
        auto* shadow_run = shadow_rle.data() + row * 3;
        if (row > base_row) {
            run[0] = shadow_run[0] = width; // transparent bottom padding
            continue;
        }
        run[0] = 2; // transparent
        run[1] = 0x80 | (width - 3);
        for (int col = 0; col < width - 3; ++col)
            run[col + 2] = static_cast<std::uint8_t>(col == 0 ? 255 : (col - 1) * 5 + 2);
        run[width - 1] = 0;
        run[width] = 1;
        run[width + 1] = 87;
        // The last opaque pixel completes the row; the next skip starts immediately.
        shadow_run[0] = 2;
        shadow_run[1] = width - 3;
        shadow_run[2] = 1;
    }
    use_gray_palette();
    for (int i = 0; i < 256; ++i) palette_remaps[i] = static_cast<std::uint8_t>(i + 1);
    for (int i = 0; i < 65536; ++i) {
        terrain_blend_low[i] = static_cast<std::uint8_t>(3 * (i >> 8) + (i & 255));
        terrain_blend_high[i] = static_cast<std::uint8_t>((i >> 8) + 2 * (i & 255));
    }
    rgb555_palette_indices[0x3DEF] = 12;

    std::uint32_t image_index{}, frame_geometry{};
    SPRITE_SECTION section{0, 0, 65536, 1};
    SPRITE_IMAGE image{};
    SPRITE_HOTSPOT hotspot{0, 0, 1}; // Placement hotspot at the top, like some stock plants.
    SPRITE tree{};
    tree.width = width;
    tree.height = height;
    tree.frames = tree.rotations = 1;
    tree.image_indices = &image_index;
    tree.frame_geometry = &frame_geometry;
    tree.section_data = &section;
    tree.image_data = &image;
    tree.hotspot_data = &hotspot;
    tree.pixels = pixels.data();
    auto* def = Ovl_NewType();
    std::snprintf(def->lookup_name, sizeof(def->lookup_name), "tree1");
    def->sprite = &tree;
    CHECK(begin_frame().padding > 0);

    DISPLAY_ELEMENT element{};
    element.x = x;
    element.y = y - 32;
    element.sprite = &tree;
    Sortdisp_TurnOn(&element);
    std::array<DISPLAY_ELEMENT*, display_bucket_count> buckets{};
    buckets[element.y / 64] = &element;
    auto* layer = buckets.data();
    GRAPH_CLIP_RECT clip{24, 35, 54, 47};
    map_clip_rectangle = &clip;
    std::array<std::uint8_t, side * side> actual{}, expected{};
    TILE_BITMAP target{actual.data(), 0, side, side}, reference{expected.data(), 0, side, side};
    std::array<std::uint8_t, 36> dirty_cells{};
    GRAPH_DIRTY_GRID grid{dirty_cells.data(), 1, 6, 6};

    enhanced_visuals = false;
    for (int encoding : {0, 1}) {
        tree.caps = encoding;
        auto* source = encoding ? shadow_rle.data() : pixels.data();
        tree.pixels = source;
        for (int effect = 0; effect <= 8; ++effect) {
            actual.fill(ground);
            expected.fill(ground);
            Sortdisp_UpdateRenderType(&element, effect);
            Graph_BmpRleSpriteRender(&reference, &clip, nullptr, x, y, source,
                                    width, height, palette_remaps, encoding, effect);
            Sortdisp_DisplayListToBitmap(&layer, &target);
            CHECK(actual == expected); // The actual disabled display-list route.
            if (effect == 7 || (encoding == 1 && effect != 2)) continue;
            actual.fill(ground);
            CHECK(draw(&target, &clip, nullptr, x, y, source, width, height,
                       palette_remaps, encoding, effect, Kind::Tall, 0.f));
            // Mixed footprints use RGB555, while solid shadow interiors retain
            // the exact shaded index. Uncovered pixels retain the background.
            for (int py = clip.y; py < y + base_row + 1; ++py) {
                for (int px = x + 2; px < x + width - encoding; ++px) {
                    const auto offset = py * side + px;
                    const bool uniform_shadow = encoding == 1 && py < y + base_row && px < x + width - 2;
                    if (!uniform_shadow) expected[offset] = rounded_gray(expected[offset]);
                }
            }
            if (actual != expected) {
                const auto mismatch = std::mismatch(actual.begin(), actual.end(), expected.begin());
                const auto offset = mismatch.first - actual.begin();
                std::fprintf(stderr, "encoding %d effect %d at (%td, %td): got %u, expected %u\n",
                             encoding, effect, offset % side, offset / side,
                             static_cast<unsigned>(*mismatch.first), static_cast<unsigned>(*mismatch.second));
            }
            CHECK(actual == expected);
        }
    }

    tree.caps = 0;
    tree.pixels = pixels.data();
    Sortdisp_UpdateRenderType(&element, 0);
    map_dirty_grid = &grid;
    actual.fill(ground);
    enhanced_visuals = true;
    Sortdisp_DisplayListToBitmap(&layer, &target);
    CHECK(dirty_cells[(clip.y / 16) * 6 + clip.x / 16] == 2); // Padded tile left of sprite.
    enhanced_visuals = false;
    map_dirty_grid = nullptr;

    clip = {24, 28, 54, 51};
    actual.fill(ground);
    expected.fill(ground);
    dirty_cells.fill(0);
    Graph_BmpRleSpriteRender(&reference, &clip, nullptr, x, y, pixels.data(),
                            width, height, palette_remaps, 0, 0);
    CHECK(draw(&target, &clip, &grid, x, y, pixels.data(), width, height,
               palette_remaps, 0, 0, Kind::Tall, 1.f));
    CHECK(actual != expected);
    CHECK(dirty_cells[1 * 6 + 1] == 2 && dirty_cells[4 * 6 + 4] == 2);
    CHECK(dirty_cells[0] == 0 && dirty_cells.back() == 0);
    auto opposite = actual;
    TILE_BITMAP next{opposite.data(), 0, side, side};
    std::array<std::uint8_t, side * side> terrain{};
    terrain.fill(ground);
    TILE_BITMAP ground_bitmap{terrain.data(), 0, side, side};
    Graph_BmpCopy(&next, &clip, nullptr, 0, 0, &ground_bitmap, 0, 0, side, side);
    dirty_cells.fill(0);
    CHECK(draw(&next, &clip, &grid, x, y, pixels.data(), width, height,
               palette_remaps, 0, 0, Kind::Tall, -1.f));
    int vacated = 0;
    for (int py = 0; py < side; ++py) {
        int first = side, last = -1;
        for (int px = 0; px < side; ++px) {
            const auto offset = py * side + px;
            if (py == y + base_row) {
                const auto base = px >= x + 2 && px < x + width ? rounded_gray(expected[offset]) : expected[offset];
                CHECK(actual[offset] == base && opposite[offset] == base);
            }
            if (actual[offset] != ground) {
                first = std::min(first, px);
                last = px;
                if (opposite[offset] == ground) {
                    ++vacated;
                    CHECK(dirty_cells[(py / 16) * 6 + px / 16] == 2);
                }
            }
            if (px < clip.x || px >= clip.x + clip.width || py < clip.y || py >= clip.y + clip.height)
                CHECK(actual[offset] == ground && opposite[offset] == ground);
        }
        for (int px = first; px <= last; ++px) CHECK(actual[py * side + px] != ground);
    }
    CHECK(vacated > 0);
    // A pure vertical blast moves the canopy up or down without moving the base.
    const int center = x + width / 2;
    for (const float vertical : {-3.4f, 3.4f}) {
        actual.fill(ground);
        CHECK(draw(&target, &clip, &grid, x, y, pixels.data(), width, height,
                   palette_remaps, 0, 0, Kind::Tall, 0.f, {0.f, vertical}));
        CHECK((actual[(y - 2) * side + center] != ground) == (vertical < 0.f));
        CHECK((actual[(y + 1) * side + center] != ground) == (vertical < 0.f));
        CHECK(actual[(y + base_row) * side + center] == rounded_gray(expected[(y + base_row) * side + center]));
    }
    map_clip_rectangle = nullptr;
    Ovl_DeleteAllOverlayTypes();
}

void check_fractional_blending() {
    constexpr int width = 4, height = 4, side = 8, x = 2, y = 2;
    constexpr std::uint8_t ground = 99, foreground = 17;
    constexpr std::uint8_t edge[]{
        1, 0x83, 1, 1, 1, 1, 0x83, 1, 1, 1, 1, 0x83, 1, 1, 1, 1, 0x83, 1, 1, 1};
    constexpr std::uint8_t interior[]{
        1, 0x83, 2, 1, 1, 1, 0x83, 2, 1, 1, 1, 0x83, 2, 1, 1, 1, 0x83, 2, 1, 1};
    constexpr std::uint8_t shadow[]{1, 3, 1, 3, 1, 3, 1, 3};
    SPRITE sprite{};
    sprite.width = width;
    sprite.height = height;
    auto* def = Ovl_NewType();
    std::snprintf(def->lookup_name, sizeof(def->lookup_name), "tree1");
    def->sprite = &sprite;
    CHECK(begin_frame().padding > 0);

    saved_video_palette[ground] = {16, 28, 108, 0};
    saved_video_palette[foreground] = {163, 92, 44, 0};
    palette_remaps[1] = palette_remaps[ground] = foreground;
    palette_remaps[2] = ground;
    std::fill_n(rgb555_palette_indices, 32768, std::uint8_t{0});
    // Linear-light keys at 75%, 50%, and 25% coverage, rounded directly to
    // 0..31. Truncating the 75% blue channel would give 7 instead of 8.
    rgb555_palette_indices[(17 << 10) | (10 << 5) | 8] = 51;
    rgb555_palette_indices[(14 << 10) | (8 << 5) | 10] = 52;
    rgb555_palette_indices[(10 << 10) | (6 << 5) | 12] = 53;
    rgb555_palette_indices[(20 << 10) | (11 << 5) | 5] = 54;
    saved_video_palette[52] = {120, 72, 80, 0};
    constexpr float shifts[]{.25f, .5f, .75f};
    std::array<std::uint8_t, side * side> pixels{};
    TILE_BITMAP target{pixels.data(), 0, side, side};
    for (int i = 0; i < 3; ++i) {
        for (const auto* source : {edge, interior, shadow}) {
            const bool mask = source == shadow;
            const auto kind = mask ? Kind::Shadow : Kind::Tall;
            constexpr int above_base = height - 2; // The sample is on row 1.
            const auto bend = bend_at(kind, 1.f, static_cast<float>(above_base) / (height - 1));
            // Small-angle correction for horizontal motion caused by the rotation.
            const float wind = shifts[i] / (bend.shift + above_base * bend.angle);
            CHECK(wind <= 1.f);
            pixels.fill(ground);
            CHECK(draw(&target, nullptr, nullptr, x, y, source, width, height,
                       palette_remaps, mask ? 1 : 0, mask ? 2 : 0, kind, wind));
            const int column = source == interior ? 2 : 1;
            const auto result = pixels[(y + 1) * side + x + column];
            CHECK(result == 51 + i);
            if (i == 1) CHECK(saved_video_palette[result].red > (16 + 163) * .5f);
            CHECK(pixels[(y + height - 1) * side + x + column] == 54);
            // Those same transformed rows also have uniform 2x2 samples.
            // The exact remapped/shaded index must bypass the RGB555 table.
            if (source != edge)
                CHECK(pixels[(y + 1) * side + x + (mask ? 2 : 3)] == foreground);
            CHECK(pixels[0] == ground);
        }
    }
    // A non-remapped uniform run likewise preserves its original palette index.
    auto normal = std::to_array(interior);
    for (int row = 0; row < height; ++row) normal[row * 5 + 1] = 3;
    pixels.fill(ground);
    CHECK(draw(&target, nullptr, nullptr, x, y, normal.data(), width, height,
               palette_remaps, 0, 0, Kind::Tall, .5f));
    CHECK(pixels[(y + 1) * side + x + 3] == 1);
    Ovl_DeleteAllOverlayTypes();
}

void check_fog_fade() {
    mist::FadeGrid fog;
    constexpr mist::Region region{0, 0, 3, 1};
    constexpr std::uint8_t initial[]{0, 1, 2}, changed[]{1, 2, 0};
    fog.update(3, 1, region, initial, 0.f);
    CHECK(fog.at(0, 0).dim == 0.f && fog.at(0, 0).shroud == 0.f);
    CHECK(fog.at(1, 0).dim == 1.f && fog.at(1, 0).shroud == 0.f);
    CHECK(fog.at(2, 0).dim == 0.f && fog.at(2, 0).shroud == 1.f);
    fog.update(3, 1, region, changed, 10.f);
    const float remaining = std::exp(-.1f / .11f);
    CHECK(std::abs(fog.at(2, 0).shroud - remaining) < .0001f);
    for (int i = 0; i < 20; ++i) {
        const auto a = fog.at(0, 0), b = fog.at(1, 0), c = fog.at(2, 0);
        fog.update(3, 1, region, changed, .02f);
        CHECK(fog.at(0, 0).dim > a.dim && fog.at(1, 0).dim < b.dim);
        CHECK(fog.at(1, 0).shroud > b.shroud && fog.at(2, 0).shroud < c.shroud);
    }
    CHECK(fog.at(1, 0).shroud > .95f && fog.at(2, 0).shroud < .05f);
    // Both map resize and newly sampled camera regions snap without stale history.
    fog.update(4, 1, region, initial, .02f);
    CHECK(fog.at(2, 0).shroud == 1.f && fog.at(1, 0).dim == 1.f);
    constexpr std::uint8_t shrouded[]{2, 2};
    fog.update(4, 1, {2, 0, 2, 1}, shrouded, 0.f);
    CHECK(fog.at(3, 0).shroud == 1.f);
}

void check_fog_gradient() {
    SetEnhancedVisuals(true);
    mist::FadeGrid fog;
    constexpr int width = 8 * 24, height = 24;
    constexpr std::uint32_t ground = 0xFFDCDCDCU, ui = 0xFD124BF1U;
    constexpr mist::Region region{0, 0, 9, 3};
    std::array<std::uint8_t, 27> states{};
    for (int y = 0; y < region.height; ++y)
        for (int x = 0; x < region.width; ++x)
            states[y * region.width + x] = static_cast<std::uint8_t>(x / 3);
    fog.update(region.width, region.height, region, states, 0.f);

    std::array<std::uint8_t, width * height> indexed{};
    std::array<std::uint32_t, width * height> pixels{}, alternate{};
    TILE_BITMAP world{indexed.data(), 0, width, height};
    const GRAPH_CLIP_RECT clip{0, 1, width, height - 2};
    const mist::View view{{0, 0, 8, 1}, 0, 0};
    pixels.fill(ground);
    visuals::capture_world(world, clip, view, &fog, 2.);
    constexpr int overlay = 7 * 24 + 1 + width;
    indexed[overlay] = 4;
    pixels[overlay] = ui;
    visuals::composite_argb(pixels.data(), indexed.data(), width, height);
    CHECK(pixels[overlay] == ui);
    indexed[overlay] = 0;
    alternate.fill(0xFF243648U);
    visuals::composite_argb(alternate.data(), indexed.data(), width, height);
    const auto red = [](std::uint32_t color) { return static_cast<int>((color >> 16U) & 255U); };
    const auto pixel = [&](int x) { return red(pixels[12 * width + x]); };
    CHECK(pixel(0) == red(ground) && pixel(23) == red(ground));
    CHECK(pixel(96) > 65 && pixel(96) < 108);
    CHECK(pixels.front() == ground && pixels.back() == ground);
    for (int y = 1; y < height - 1; ++y) {
        for (int x = 7 * 24; x < width; ++x)
            if (const int offset = y * width + x; offset != overlay)
                CHECK(pixels[offset] == alternate[offset] && (pixels[offset] & 255U) <= 16);
    }
    for (int boundary : {3 * 24, 6 * 24}) {
        std::array<bool, 256> levels{};
        for (int x = boundary - 24; x <= boundary; ++x) {
            levels[pixel(x)] = true;
            if (x != boundary - 24) CHECK(std::abs(pixel(x) - pixel(x - 1)) <= 32);
        }
        CHECK(std::count(levels.begin(), levels.end(), true) >= 10);
    }
    auto later = alternate;
    later.fill(0xFF243648U);
    visuals::capture_world(world, clip, view, &fog, 15.);
    visuals::composite_argb(later.data(), indexed.data(), width, height);
    CHECK(later != alternate);
    SetEnhancedVisuals(false);
}

void check_isolated_fog() {
    SetEnhancedVisuals(true);
    constexpr int tile = 24, corner = 2 * tile, side = 5 * tile;
    constexpr std::uint32_t ground = 0xFFDCDCDCU;
    constexpr mist::Region region{0, 0, 6, 6};
    constexpr mist::View view{{0, 0, 5, 5}, 0, 0};
    constexpr GRAPH_CLIP_RECT clip{0, 0, side, side};
    std::array<std::uint8_t, 36> states{};
    std::array<std::uint8_t, side * side> indexed{};
    std::array<std::uint32_t, side * side> pixels{}, reference{};
    TILE_BITMAP world{indexed.data(), 0, side, side};
    const auto offset = [](int x, int y) { return y * side + x; };
    for (const auto code : {std::uint8_t{1}, std::uint8_t{2}}) {
        states.fill(code);
        mist::FadeGrid uniform;
        uniform.update(region.width, region.height, region, states, 0.f);
        reference.fill(ground);
        visuals::capture_world(world, clip, view, &uniform, 2.);
        visuals::composite_argb(reference.data(), indexed.data(), side, side);
        for (const bool whole_tile : {false, true}) {
            states.fill(0);
            states[2 * region.width + 2] = code;
            if (whole_tile) {
                states[2 * region.width + 3] = code;
                states[3 * region.width + 2] = code;
                states[3 * region.width + 3] = code;
            }
            mist::FadeGrid isolated;
            isolated.update(region.width, region.height, region, states, 0.f);
            pixels.fill(ground);
            visuals::capture_world(world, clip, view, &isolated, 2.);
            visuals::composite_argb(pixels.data(), indexed.data(), side, side);
            CHECK(pixels[offset(corner, corner)] == reference[offset(corner, corner)]);
            const int interior = corner + (whole_tile ? tile / 2 : 2);
            CHECK(pixels[offset(interior, interior)] == reference[offset(interior, interior)]);
            CHECK(pixels[offset(corner - tile, corner)] == ground);
            int feathered = 0;
            for (int x = corner - tile + 1; x < corner; ++x) {
                const int i = offset(x, corner);
                if (pixels[i] < ground && pixels[i] > reference[i]) ++feathered;
                CHECK(std::abs(static_cast<int>(pixels[i] & 255U) - static_cast<int>(pixels[i - 1] & 255U)) <= 32);
            }
            CHECK(feathered >= 6 && feathered <= 14);
        }
    }
    SetEnhancedVisuals(false);
}

void check_fog_display(const char* descriptor) {
    // Exercise the real world pass without creating a video window.
    constexpr int side = 96, map_tiles = 3, map_pixels = map_tiles * 24;
    map_width() = map_height() = map_tiles;
    Line_Init();
    std::array<std::uint8_t, 24 * 24> texture{};
    tile_texture_pixmaps[1] = texture.data();
    for (int y = 0; y < map_tiles; ++y)
        for (int x = 0; x < map_tiles; ++x)
            map_rows()[y][x].tile_variants = map_rows()[y][x].seen_tile_variants = 1;
    Fog_Init(3, descriptor, 1, 1);
    Map_SetViewportSize(448, 448);
    Map_MakeMapView(0, 0, 0);
    CHECK(Map_ViewTileXSize() == map_tiles && Map_ViewTileYSize() == map_tiles);

    constexpr GRAPH_CLIP_RECT clip{3, 33, 90, 60};
    map_clip_rectangle = &clip;
    std::array<std::uint8_t, side * side> pixels{}, original{};
    std::array<std::uint32_t, side * side> argb{}, shrouded{};
    TILE_BITMAP bitmap{pixels.data(), 0, side, side};
    constexpr std::uint8_t terrain = 220;
    constexpr std::uint32_t terrain_argb = 0xFFDCDCDCU;
    original.fill(terrain);
    const auto inside = [](int x, int y) { return x >= 3 && x < map_pixels && y >= 33 && y < 93; };
    const auto check_legacy = [&](bool covered) {
        SetEnhancedVisuals(false);
        pixels = original;
        Fog_DisplayToBitmap(0, &bitmap);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                CHECK(pixels[y * side + x] == (covered && inside(x, y) ? 0 : terrain));
    };
    check_legacy(true);
    SetEnhancedVisuals(true);
    constexpr GRAPH_CLIP_RECT hidden{4, 36, 20, 20};
    CHECK(Fog_OpaqueShroudCovers(0, hidden));
    CHECK(!Fog_OpaqueShroudCovers(0, {0, 0, 8, 8}));
    Fog_DebugHide(1);
    CHECK(!Fog_OpaqueShroudCovers(0, hidden));
    Fog_DebugHide(0);
    low_fog_grids[0][1][1] = 0x8001U;
    CHECK(!Fog_OpaqueShroudCovers(0, hidden)); // The neighboring corner feathers this area.
    low_fog_grids[0][1][1] = 0;
    std::array<std::uint8_t, 36> marks{};
    GRAPH_DIRTY_GRID dirty{marks.data(), 1, 6, 6};
    const auto capture = [&] {
        pixels = original;
        argb.fill(terrain_argb);
        map_dirty_grid = &dirty;
        Fog_DisplayToBitmap(0, &bitmap);
        map_dirty_grid = nullptr;
        CHECK(std::ranges::all_of(marks, [](auto mark) { return mark == 0; }));
        CHECK(pixels == original && visuals::has_composite_frame());
        visuals::composite_argb(argb.data(), pixels.data(), side, side);
        visuals::discard_frame();
    };
    capture();
    shrouded = argb;
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            CHECK(inside(x, y) ? (argb[y * side + x] & 255U) <= 16 : argb[y * side + x] == terrain_argb);

    mist::reset();
    visuals::record_sky(clip, 0, -32, map_pixels, map_pixels, 15.);
    capture();
    CHECK(argb == shrouded); // Fully unexplored shroud must hide the sky pass too.

    UNIT unit{};
    unit.id = 1;
    unit.flags = 2;
    unit.visibility[0] = 1;
    map_rows()[1][1].unit_head = &unit;
    high_fog_grids[0][1][1] = 0x8001U;
    SetEnhancedVisuals(false);
    SetEnhancedVisuals(true);
    capture();
    CHECK((argb[56 * side + 24] & 255U) > (shrouded[56 * side + 24] & 255U) + 30);
    CHECK(low_fog_grids[0][1][1] == 0 && high_fog_grids[0][1][1] == 0x8001U);
    CHECK(!Fog_OpaqueShroudCovers(0, hidden));
    high_fog_grids[0][1][1] = 0;
    CHECK(!Fog_OpaqueShroudCovers(0, hidden)); // The previous opening has not faded back yet.

    DISPLAY_ELEMENT visible_projectile{}, hidden_projectile{};
    visible_projectile.x = visible_projectile.y = 12;
    hidden_projectile.x = 36;
    hidden_projectile.y = 12;
    Sortdisp_TurnOn(&visible_projectile);
    Sortdisp_TurnOn(&hidden_projectile);
    PROJECTILE projectile{}, hidden_light{};
    projectile.element = &visible_projectile;
    projectile.next = &hidden_light;
    hidden_light.element = &hidden_projectile;
    projectile_head_storage = &projectile;
    low_fog_grids[0][0][0] = 0x8001U;
    visuals::record_sky(clip, 0, -32, map_pixels, map_pixels, 0.);
    visuals::record_gameplay(0);
    Fog_DisplayToBitmap(0, &bitmap);
    const auto lit = visuals::prepare_overlay(pixels.data(), side, side, side);
    CHECK(lit.lights.size() == 1 && lit.lights.front().x == 9.f && lit.lights.front().y == 11.f);
    visuals::discard_frame();
    projectile_head_storage = nullptr;

    for (int y = 0; y < map_tiles; ++y) std::fill_n(low_fog_grids[0][y], map_tiles, std::uint16_t{0x8001});
    check_legacy(false);
    SetEnhancedVisuals(true);
    capture();
    CHECK(std::ranges::all_of(argb, [](auto color) { return color == terrain_argb; }));
    Fog_DisplayToBitmap(0, &bitmap);
    CHECK(visuals::has_composite_frame());
    Fog_Done();
    CHECK(!visuals::has_composite_frame());
    SetEnhancedVisuals(false);
    Line_Closedown();
    Display_ShutdownTerrainBuffer();
    map_clip_rectangle = nullptr;
    tile_texture_pixmaps[1] = nullptr;
    map_width() = map_height() = 0;
}

void check_blasts() {
    using namespace wildlife;
    SPRITE small{}, large{};
    small.width = 27;
    small.height = 9;
    large.width = 64;
    large.height = 96;
    ANIM spark{}, shell{};
    spark.sprite = &small;
    shell.sprite = &large;
    EXPLOSION_ANIMATION_TYPE start{}, end{};
    start.animation = &spark;
    end.animation = &shell;
    EXPLOSION_TYPE type{};
    type.animations = &start;
    Scene scene(17);
    CHECK(explosion_size(type) == 27);
    scene.blast({0.f, 0.f}, explosion_size(type), 0.);
    CHECK(scene.impulse({20.f, 0.f}, .1).x == 0.f && scene.waves().front().strength == 0.f);
    start.next = &end;
    CHECK(explosion_size(type) == 96);
    scene.blast({0.f, 0.f}, explosion_size(type), 0.);
    const auto wave = scene.waves().front();
    constexpr double crest = .8;
    const float r = wave_radius(wave, crest);
    CHECK(wave.speed >= 145.f && wave.speed <= 185.f && r > wave_radius(wave, .4));
    const auto east = scene.impulse({r, 0.f}, crest);
    const auto west = scene.impulse({-r, 0.f}, crest);
    const auto north = scene.impulse({0.f, -r}, crest);
    const auto south = scene.impulse({0.f, r}, crest);
    CHECK(east.x > 0.f && west.x == -east.x && east.y == 0.f && west.y == 0.f);
    CHECK(north.y == -east.x && south.y == east.x && north.x == 0.f && south.x == 0.f);
    CHECK(east.x > scene.impulse({r - 35.f, 0.f}, crest).x && east.x > scene.impulse({r + 35.f, 0.f}, crest).x);
    CHECK(scene.impulse({0.f, 0.f}, .15).x > 0.f && scene.impulse({0.f, 0.f}, .15).y > 0.f);
    const auto sample = [&](double t) { return scene.impulse({r, 0.f}, t).x; };
    CHECK(sample(crest - .35) > 0.f && sample(crest - .35) < sample(crest - .15));
    CHECK(sample(crest - .15) < sample(crest) && sample(crest + .15) < sample(crest));
    CHECK(sample(crest + .15) > sample(crest + .35) && sample(crest + .35) > 0.f);
    const float recoil = sample(crest + .67);
    CHECK(recoil < 0.f && recoil > -.26f * east.x);
    float previous = 1.f;
    for (float distance = 10.f; distance < wave.radius; distance += 10.f) {
        const float decay = radial_decay(distance, wave.radius);
        CHECK(decay > 0.f && decay < previous);
        previous = decay;
    }
    CHECK(radial_decay(wave.radius - 1.f, wave.radius) < .001f);
    CHECK(radial_decay(wave.radius, wave.radius) == 0.f);
    CHECK(scene.impulse({wave.radius + 1.f, 0.f}, wave.radius / wave.speed).x == 0.f);
    scene.advance(5.);
    CHECK(scene.waves().front().strength == 0.f && scene.impulse({100.f, 20.f}, 5.).x == 0.f);
    for (std::size_t i = 0; i < wave_capacity + 3; ++i) scene.blast({0.f, 0.f}, 60, 4.);
    CHECK(std::count_if(scene.waves().begin(), scene.waves().end(),
                        [](const auto& entry) { return entry.strength > 0.f; }) ==
          static_cast<std::ptrdiff_t>(wave_capacity));
}

void check_blast_origins() {
    SPRITE sprite{};
    sprite.width = sprite.height = 96;
    sprite.frames = sprite.rotations = 1;
    ANIM animation{};
    animation.sprite = &sprite;
    EXPLOSION_ANIMATION_TYPE pending{};
    pending.animation = &animation;
    pending.delay = 1; // Resolve the part without allocating a legacy display element in this test.
    EXPLOSION_TYPE type{};
    type.animations = &pending;
    PART part{};
    UNIT owner{};
    owner.pixel_x = 320;
    owner.pixel_y = 240;
    owner.primary_part = &part;
    part.owner = &owner;
    part.sprite = &sprite;
    auto* overlay = Ovl_NewType();
    std::snprintf(overlay->lookup_name, sizeof(overlay->lookup_name), "tree1");
    overlay->sprite = &sprite;
    EXPLOSION_REF reference{};
    SetEnhancedVisuals(true);
    CHECK(Expl_MakeExplosion(&reference, &type, &part, 0, 0, 0, 0, 0, &sprite));
    map_width() = map_height() = 32;
    const auto previous_fog = fog_visibility_enabled, previous_shroud = fog_shroud_enabled;
    fog_visibility_enabled = fog_shroud_enabled = 0;
    std::array<std::uint8_t, 64 * 64> pixels{};
    constexpr GRAPH_CLIP_RECT clip{0, 0, 64, 64};
    TILE_BITMAP bitmap{pixels.data(), 0, 64, 64};
    const auto capture_lights = [&] {
        visuals::record_sky(clip, 300, 220, 768, 768, 0.);
        visuals::record_gameplay(0);
        visuals::capture_world(bitmap, clip);
        return visuals::prepare_overlay(pixels.data(), 64, 64, 64).lights;
    };
    const auto lights = capture_lights();
    CHECK(lights.size() == 1 && lights.front().x == 20.f && lights.front().y == 20.f);
    const auto now = foliage::begin_frame().seconds + .35;
    const auto attached = wildlife::foliage_impulse(320, 305, now);
    CHECK(attached.x == 0.f && attached.y > 0.f);
    CHECK(wildlife::foliage_impulse(0, 65, now).y == 0.f);

    wildlife::reset();
    CHECK(Expl_MakeExplosion(&reference, &type, nullptr, 0, 0, 0, 260, 380, &sprite));
    const auto fixed = wildlife::foliage_impulse(325, 380, foliage::begin_frame().seconds + .35);
    CHECK(fixed.x > 0.f && fixed.y == 0.f);
    SetEnhancedVisuals(false);
    CHECK(lights.front().intensity == 0.f);
    CHECK(!visuals::has_composite_frame());
    fog_visibility_enabled = previous_fog;
    fog_shroud_enabled = previous_shroud;
    map_width() = map_height() = 0;
    Expl_Init();
    Ovl_DeleteAllOverlayTypes();
}

void check_bird_flights() {
    using namespace wildlife;
    const auto sync_seed = random_sync_seed(), client_seed = random_non_sync_seed();
    constexpr Tree tree[]{ {100, 0, 20.f} };
    Scene startled(17);
    startled.blast({0.f, 0.f}, 27, 0.);
    startled.visit_trees(tree, .34);
    CHECK(startled.birds().empty());
    startled.blast({0.f, 0.f}, 96, 1.);
    startled.visit_trees(tree, 1.47);
    CHECK(startled.birds().empty());
    startled.visit_trees(tree, 1.55);
    CHECK(startled.birds().size() >= 2 && startled.birds().size() <= 4);
    for (const auto& bird : startled.birds()) {
        CHECK(bird.from.x == 100.f && bird.to.x > bird.from.x && bird.lift >= 20.f);
        const float speed = std::hypot(bird.to.x - bird.from.x, bird.to.y - bird.from.y) / bird.duration;
        CHECK(speed >= 89.99f && speed <= 140.01f);
    }
    startled.advance(4.5);
    CHECK(startled.birds().empty());
    startled.blast({0.f, 0.f}, 96, 4.5);
    startled.visit_trees(tree, 5.05);
    CHECK(startled.birds().empty());
    startled.advance(7.);
    startled.blast({0.f, 0.f}, 96, 7.);
    startled.visit_trees(tree, 7.55);
    CHECK(startled.birds().size() >= 2);

    Scene crowded(17);
    std::array<Tree, 40> forest{};
    for (int i = 0; i < static_cast<int>(forest.size()); ++i) forest[i] = {120, i, 20.f};
    crowded.blast({0.f, 0.f}, 96, 0.);
    crowded.visit_trees(forest, .69);
    CHECK(crowded.birds().size() >= bird_capacity - 1 && crowded.birds().size() <= bird_capacity);

    Scene ambient(17);
    constexpr Tree pair[]{{20, 40, 20.f}, {220, 40, 22.f}};
    ambient.visit_trees(pair, 1.);
    ambient.visit_trees(pair, 3.49);
    CHECK(ambient.birds().empty());
    ambient.visit_trees(pair, 6.);
    CHECK(ambient.birds().size() >= 1 && ambient.birds().size() <= 2);
    const auto bird = ambient.birds().front();
    const auto origin = bird_pose(bird, bird.start);
    const auto next = bird_pose(bird, bird.start + .13);
    const auto middle = bird_pose(bird, bird.start + bird.duration * .5);
    const auto end = bird_pose(bird, bird.start + bird.duration * .999);
    CHECK(origin && next && middle && end);
    CHECK(origin->ground.x == bird.from.x && origin->ground.y == bird.from.y && origin->altitude == bird.from_height);
    CHECK(std::abs(next->ground.x - origin->ground.x) < 10.f && next->flap != origin->flap);
    CHECK(std::abs(middle->ground.x - 120.f) < .001f && middle->altitude > bird.from_height);
    CHECK(std::abs(end->ground.x - bird.to.x) < 1.f);
    CHECK(!bird_pose(bird, bird.start + bird.duration));
    ambient.advance(12.);
    CHECK(ambient.birds().empty());
    CHECK(sync_seed == random_sync_seed() && client_seed == random_non_sync_seed());
}

void check_atmosphere() {
    using namespace atmosphere;
    constexpr double start = 10.;
    CHECK(!explosion_light(23, {0, 0}, start));
    const auto medium = explosion_light(24, {11, 13}, start);
    const auto large = explosion_light(128, {17, 19}, start);
    CHECK(medium && large && medium->light.origin.x == 11.f && large->light.origin.y == 19.f);
    CHECK(medium->light.radius == 55.f && large->light.radius == 180.f);
    CHECK(large->light.r > large->light.g && large->light.g > large->light.b);
    CHECK(large->light.intensity > medium->light.intensity && large->duration > medium->duration);
    for (const auto& pulse : {*medium, *large}) {
        CHECK(pulse.intensity_at(start - .01) == 0.f && pulse.intensity_at(start) == pulse.light.intensity);
        float previous = pulse.light.intensity;
        for (int step = 1; step < 20; ++step) {
            const auto intensity = pulse.intensity_at(start + pulse.duration * step / 20.);
            CHECK(intensity > 0.f && intensity < previous);
            previous = intensity;
        }
        CHECK(pulse.intensity_at(start + pulse.duration + .001) == 0.f);
    }

    CHECK(detect_biome("dark/terrain/SNOW", "") == Biome::Snow);
    CHECK(detect_biome("BARREN", "") == Biome::Barren);
    CHECK(detect_biome("terrain", "JUNGLE.PAL") == Biome::Jungle);
    CHECK(detect_biome("alien", "snow") == Biome::Alien);
    CHECK(detect_biome("temperate", "default") == Biome::None);
    const auto sync = random_sync_seed(), client = random_non_sync_seed();
    Weather weather;
    constexpr GRAPH_CLIP_RECT view{120, 80, 60, 64}, moved{901, 1043, 60, 64};
    for (const auto biome : {Biome::Snow, Biome::Barren, Biome::Jungle, Biome::Alien}) {
        weather.advance(biome, view, start);
        CHECK(weather.particles().size() >= 32 && weather.particles().size() <= 40);
        const auto initial = weather.particles().front().position;
        weather.advance(biome, view, start + .08);
        const auto advanced = weather.particles().front().position;
        CHECK(biome == Biome::Snow || biome == Biome::Barren ? advanced.y > initial.y : advanced.y < initial.y);
        weather.advance(biome, moved, start + .16);
        for (const auto& particle : weather.particles()) {
            CHECK(particle.position.x >= moved.x && particle.position.x < moved.x + moved.width);
            CHECK(particle.position.y >= moved.y && particle.position.y < moved.y + moved.height);
        }
    }
    weather.advance(Biome::None, view, start + .2);
    CHECK(weather.particles().empty() && random_sync_seed() == sync && random_non_sync_seed() == client);

    const Point center{150.f, 112.f};
    CHECK(explosion_shake(59, center, view, start).amplitude == 0.f);
    const auto near = explosion_shake(160, center, view, start);
    const auto edge = explosion_shake(160, {230.f, 112.f}, view, start);
    CHECK(near.amplitude == shake_cap && edge.amplitude > 0.f && edge.amplitude < near.amplitude);
    CHECK(explosion_shake(160, {400.f, 112.f}, view, start).amplitude == 0.f);
    CHECK(explosion_shake(60, center, view, start).amplitude < near.amplitude);
    std::array<ShakeImpulse, 8> stack;
    stack.fill(near);
    bool moved_frame = false;
    for (int step = 0; step < 300; ++step) {
        const auto offset = shake_offset(stack, start + step / 1000.);
        const auto length = std::hypot(offset.x, offset.y);
        CHECK(length <= shake_cap + .00001f);
        moved_frame |= length > 1.f;
    }
    const auto finished = shake_offset(stack, start + .29);
    CHECK(moved_frame && finished.x == 0.f && finished.y == 0.f);
}

void check_motion() {
    using namespace std::chrono_literals;
    constexpr auto start = motion::Clock::time_point{} + 1s;
    DISPLAY_ELEMENT element{};
    element.x = 100;
    element.y = 80;
    const auto at = [&](int x, int y) {
        const auto result = motion::position(&element);
        CHECK(result.x == x && result.y == y);
    };
    const auto move = [&](int x, int y) {
        motion::record_update(&element, x, y);
        element.x = x;
        element.y = y;
    };
    SetEnhancedVisuals(true);
    at(100, 80);
    motion::begin_sim_tick(25, start);
    move(106, 77);
    move(132, 68); // A second update in the same tick must preserve the initial position.
    motion::end_sim_tick();
    for (int step = 0; step <= 4; ++step) {
        motion::begin_frame(false, start + step * 10ms);
        at(100 + step * 8, 80 - step * 3);
        const auto offset = motion::offset(&element);
        CHECK(offset.x == (step - 4) * 8 && offset.y == (4 - step) * 3);
        CHECK(element.x == 132 && element.y == 68);
    }

    motion::begin_sim_tick(25, start + 40ms);
    move(165, 70);
    motion::end_sim_tick();
    motion::begin_frame(false, start + 50ms);
    at(165, 70); // 33 pixels on X snaps.
    motion::begin_sim_tick(25, start + 80ms);
    move(164, 37);
    motion::end_sim_tick();
    motion::begin_frame(false, start + 90ms);
    at(164, 37); // The same guard applies independently on Y.

    motion::begin_sim_tick(25, start + 120ms);
    move(168, 40);
    motion::end_sim_tick();
    motion::begin_frame(false, start + 140ms);
    at(166, 39); // 38.5 rounds to the nearest pixel, not down.
    motion::erase(&element);
    at(168, 40); // Reuse the same address during a new spawn.
    motion::begin_sim_tick(25, start + 160ms);
    element.x = 170;
    motion::record_spawn(&element);
    move(173, 41);
    motion::end_sim_tick();
    motion::begin_frame(false, start + 170ms);
    at(173, 41);

    motion::begin_sim_tick(25, start + 200ms);
    move(181, 49);
    motion::end_sim_tick();
    motion::begin_frame(false, start + 210ms);
    at(175, 43);
    motion::begin_frame(true, start + 211ms);
    at(181, 49);
    motion::begin_frame(false, start + 212ms);
    at(181, 49); // Resuming within the same tick must not rewind the sprite.

    motion::begin_sim_tick(25, start + 240ms);
    motion::end_sim_tick();
    motion::begin_frame(false, start + 240ms);
    at(181, 49); // A tick with no movement must not replay the previous segment.
    motion::begin_sim_tick(25, start + 280ms);
    move(201, 49);
    motion::end_sim_tick();
    motion::begin_frame(false, start + 290ms);
    at(186, 49);
    enhanced_visuals = false; // Verify OFF ignores even a populated history.
    at(201, 49);
    enhanced_visuals = true;
    SetEnhancedVisuals(false);
    SetEnhancedVisuals(true);
    at(201, 49);
    SetEnhancedVisuals(false);
}

void check_motion_draw() {
    using namespace std::chrono_literals;
    constexpr auto start = motion::Clock::time_point{} + 1s;
    constexpr int side = 64;
    constexpr std::uint8_t ground = 2, ink = 42;
    std::uint8_t rle[]{0, 1, ink};
    std::uint32_t image_index{}, frame_geometry{};
    SPRITE_SECTION section{0, 0, 65536, 1};
    SPRITE_IMAGE image{};
    SPRITE_HOTSPOT hotspot{0, 0, 1};
    SPRITE sprite{};
    sprite.width = sprite.height = sprite.frames = sprite.rotations = 1;
    sprite.image_indices = &image_index;
    sprite.frame_geometry = &frame_geometry;
    sprite.section_data = &section;
    sprite.image_data = &image;
    sprite.hotspot_data = &hotspot;
    sprite.pixels = rle;

    const auto saved_tile = view_tile_coordinates, saved_offset = view_subtile_offset, saved_pixel = view_pixel_origin;
    view_tile_coordinates = view_subtile_offset = view_pixel_origin = {};
    constexpr GRAPH_CLIP_RECT clip{0, 32, side, side - 32};
    std::array<std::uint8_t, side * side> pixels{}, terrain{};
    terrain.fill(ground);
    TILE_BITMAP target{pixels.data(), 0, side, side}, background{terrain.data(), 0, side, side};
    std::array<std::uint8_t, 16> marks{};
    GRAPH_DIRTY_GRID grid{marks.data(), 1, 4, 4};
    auto* const old_clip = map_clip_rectangle;
    auto* const old_grid = map_dirty_grid;
    map_clip_rectangle = &clip;
    map_dirty_grid = &grid;

    SetEnhancedVisuals(true);
    Sortdisp_Init();
    auto* hull = Sortdisp_AddElement(&sprite, nullptr, 0, 0, 0, 5, 8, 0, 0);
    auto* turret = Sortdisp_AddElement(&sprite, hull, 0, 0, 0, 7, 8, 0, 0);
    // No foliage is registered. This must still use the interpolating list path.
    CHECK(foliage::begin_frame().padding == 0);
    motion::begin_sim_tick(25, start);
    Sortdisp_UpdateXY(hull, 37, 8);
    Sortdisp_UpdateXY(turret, 39, 8);
    motion::end_sim_tick();
    std::array<DISPLAY_ELEMENT*, display_bucket_count> buckets{};
    buckets[0] = hull;
    auto* layer = buckets.data();
    const auto draw_frame = [&](int ms) {
        // The map restores terrain, then sends both old and new dirty cells.
        Graph_BmpCopy(&target, &clip, nullptr, 0, 32, &background, 0, 32, side, side - 32);
        marks.fill(0);
        motion::begin_frame(false, start + std::chrono::milliseconds(ms));
        Sortdisp_DisplayListToBitmap(&layer, &target);
    };
    const auto pixel = [&](int x) { return pixels[40 * side + x]; };
    draw_frame(10);
    CHECK(pixel(13) == ink && pixel(15) == ink && pixel(37) == ground);
    draw_frame(30);
    CHECK(pixel(29) == ink && pixel(31) == ink && pixel(13) == ground && pixel(15) == ground);
    CHECK(marks[8] == 2 && marks[9] == 2); // Vacated and newly occupied dirty-grid cells.
    int x{}, y{};
    Sortdisp_GetXY(hull, &x, &y);
    CHECK(x == 37 && y == 8);
    Sortdisp_DeleteConnected(hull);
    Sortdisp_FreeLists();
    SetEnhancedVisuals(false);
    map_clip_rectangle = old_clip;
    map_dirty_grid = old_grid;
    view_tile_coordinates = saved_tile;
    view_subtile_offset = saved_offset;
    view_pixel_origin = saved_pixel;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2 || !LoadTestOriginalData(argv[1])) return 1;
    namespace fs = std::filesystem;
    const auto assets = fs::absolute(argv[1]).parent_path();
    fs::path fog_file = "dark/graphics/FOGTILE.FOG";
#ifdef _WIN32
    fog_file = assets / fog_file;
#else
    dk::posix::ConfigureRoots(assets.c_str(), "", "");
#endif
    check_wind();
    check_sky_field();
    check_sky_rendering();
    check_cache();
    check_rendering();
    check_fractional_blending();
    check_fog_fade();
    check_fog_gradient();
    check_isolated_fog();
    check_fog_display(fog_file.string().c_str());
    check_blasts();
    check_blast_origins();
    check_bird_flights();
    check_atmosphere();
    check_motion();
    check_motion_draw();
}
