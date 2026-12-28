#include "re_test_original_data.h"

#include "audio/sound.h"
#include "core/dk_data.h"
#include "core/dk_globals.h"
#include "core/line.h"
#include "core/timer.h"
#include "io/tfbuild.h"
#include "io/tfparse.h"
#ifndef _WIN32
#include "platform/dk_platform_posix.h"
#endif
#include "platform/video_gl.h"
#include "render/display.h"
#include "render/effects.h"
#include "render/enhanced_visuals.h"
#include "render/enhanced_hud.h"
#include "render/expl.h"
#include "render/graph.h"
#include "render/ovl.h"
#include "render/phaseeff.h"
#include "render/sortdisp.h"
#include "render/swave.h"
#include "render/vortex.h"
#include "sim/build.h"
#include "sim/buildid.h"
#include "sim/damage.h"
#include "sim/target.h"
#include "sim/unitmisc.h"
#include "sim/weapon.h"
#include "world/fog.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "world/pathsrch.h"
#include "world/region.h"
#include "world/seemap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <numbers>
#include <thread>
#include <utility>

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

using namespace dk;
using namespace dk::foliage;

constexpr auto first_actor_depth = video_gl::foundation_depth - 1;
constexpr auto second_actor_depth = first_actor_depth - 1;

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

void check_enhanced_hud() {
    use_gray_palette();
    const int old_viewer = g_viewing_team;
    const int ab = teams()[0].relations[1], ba = teams()[1].relations[0];
    g_viewing_team = 0;
    SetEnhancedVisuals(true);
    constexpr int width = 383, height = 201, cx = 520, cy = 480;
    constexpr GRAPH_CLIP_RECT clip{7, 32, 312, 156};
    std::array<std::uint8_t, width * height> pixels{};
    TILE_BITMAP target{pixels.data(), 0, width, height};
    const auto pixel = [&](int x, int y) { return pixels[y * width + x]; };
    const auto draw = [&](int camera_x, int camera_y, unsigned age = 0) {
        pixels.fill(0);
        hud::draw_attack_alerts(target, clip, camera_x, camera_y, Timer_get_ms() + age);
        return std::ranges::count_if(pixels, [](auto p) { return p != 0; });
    };
    constexpr int x0 = cx - clip.width / 2, y0 = cy - clip.height / 2;
    teams()[0].relations[1] = teams()[1].relations[0] = 4;
    hud::notify_attack(0, 0, 0, 0);
    hud::notify_attack(0, 1, 0, 0);
    hud::notify_attack(1, 0, 0, 0);
    hud::notify_attack(0, 8, 0, 0);
    CHECK(draw(x0, y0) == 0);
    teams()[0].relations[1] = teams()[1].relations[0] = 1;
    hud::notify_attack(0, 1, cx + 500, cy);
    hud::notify_attack(0, 1, cx + 505, cy);
    hud::notify_attack(0, 1, cx + 810, cy);
    const auto one = draw(x0, y0);
    CHECK(one > 50 && one < 300);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (pixel(x, y)) CHECK(x >= clip.x + clip.width - 24 && x < clip.x + clip.width &&
                                   std::abs(y - (clip.y + clip.height / 2)) <= 10);
    // A hit in another direction gets its own bearing. The diagonal must
    // intersect the top edge of this wide camera, not its right edge.
    hud::notify_attack(0, 1, cx + 330, cy - 330);
    CHECK(draw(x0, y0) > one + 50);
    CHECK(pixel(clip.x + clip.width / 2 + 69, clip.y + 9) != 0);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (pixel(x, y)) CHECK(x >= clip.x && x < clip.x + clip.width &&
                                   y >= clip.y && y < clip.y + clip.height);
    draw(x0 + 330, y0 - 330);
    draw(x0 + 505, y0);
    draw(x0 + 810, y0);
    CHECK(draw(x0, y0) == 0);
    hud::notify_attack(0, 1, cx, cy + 400);
    CHECK(draw(x0, y0, 5000) == 0);
    hud::notify_attack(0, 1, 0, 0);
    g_viewing_team = 1;
    CHECK(draw(x0, y0) == 0);
    g_viewing_team = 0;
    hud::notify_attack(0, 1, 0, 0);
    SetEnhancedVisuals(false);
    SetEnhancedVisuals(true);
    CHECK(draw(x0, y0) == 0);

    constexpr int left = width - 44, bottom = height - 7;
    // The animation runs on top of the original indexed bars. Neither the
    // empty gray background nor the demand line and scale may change.
    const auto meter = [&](int x, int h) -> std::uint8_t& {
        return pixels[(bottom - h) * width + left + x];
    };
    const auto classic = [&](int power, std::uint8_t color, int water) {
        pixels.fill(7);
        for (int h = 1; h <= 81; ++h) {
            for (int x = 0; x < 17; ++x) meter(x, h) = h <= power ? color : 14;
            for (int x = 29; x < 38; ++x) meter(x, h) = h <= water ? 26 : 14;
        }
        for (int x = 0; x < 17; ++x) {
            meter(x, 40) = 15;
            meter(x, 39) = 0;
            if (x < 4) {
                meter(x, 32) = 93;
                meter(x, 31) = 0;
            }
        }
        return pixels;
    };
    for (const auto color : std::array<std::uint8_t, 3>{138, 24, 22}) {
        const auto base = classic(64, color, 52);
        auto previous = base;
        int power_changes = 0, water_changes = 0;
        for (const unsigned now : {0U, 620U, 720U, 864U, 1280U, 2400U}) {
            pixels = base;
            hud::animate_meters(target, left, bottom, 64, color, now);
            for (std::size_t i = 0; i < pixels.size(); ++i) {
                if (pixels[i] != base[i]) CHECK(base[i] == color || base[i] == 26);
                if (!now || previous[i] == pixels[i]) continue;
                if (base[i] == color) ++power_changes;
                else ++water_changes;
            }
            previous = pixels;
        }
        CHECK(power_changes && water_changes);
    }
    const auto empty = classic(0, 22, 0);
    hud::animate_meters(target, left, bottom, 0, 22, 0);
    CHECK(pixels == empty);
    const auto full = classic(81, 138, 81);
    hud::animate_meters(target, left, bottom, 81, 138, 1600);
    CHECK(pixels != full && meter(29, 82) == 7 && meter(37, 0) == 7);
    pixels = full;
    hud::animate_meters(target, width - 37, bottom, 81, 138, 620);
    hud::animate_meters(target, left, 80, 81, 138, 620);
    CHECK(pixels == full);
    teams()[0].relations[1] = ab;
    teams()[1].relations[0] = ba;
    g_viewing_team = old_viewer;
    SetEnhancedVisuals(false);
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
            // Fully covered shadow pixels use the exact shaded index, even
            // next to a transparent texel with zero weight at this pose.
            for (int py = clip.y; py < y + base_row + 1; ++py) {
                for (int px = x + 2; px < x + width - encoding; ++px) {
                    const auto offset = py * side + px;
                    if (effect != 2) expected[offset] = rounded_gray(expected[offset]);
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
        CHECK((actual[(y - 1) * side + center] != ground) == (vertical < 0.f));
        CHECK((actual[(y + 1) * side + center] != ground) == (vertical < 0.f));
        CHECK(actual[(y + base_row) * side + center] == rounded_gray(expected[(y + base_row) * side + center]));
    }
    // Both the pose blit and the clamped live raster agree with a crop of an
    // unclipped draw; the live affine transform must not depend on the clip.
    const GRAPH_CLIP_RECT inner{x + 4, y + 3, 12, 14};
    for (const wildlife::Point shock : {wildlife::Point{}, wildlife::Point{3.f, -4.f}}) {
        actual.fill(ground);
        expected.fill(ground);
        CHECK(draw(&reference, nullptr, nullptr, x, y, pixels.data(), width, height,
                   palette_remaps, 0, 0, Kind::Tall, .4f, shock));
        CHECK(draw(&target, &inner, nullptr, x, y, pixels.data(), width, height,
                   palette_remaps, 0, 0, Kind::Tall, .4f, shock));
        for (int py = 0; py < side; ++py) {
            for (int px = 0; px < side; ++px) {
                const int offset = py * side + px;
                const bool inside = px >= inner.x && px < inner.x + inner.width &&
                                    py >= inner.y && py < inner.y + inner.height;
                CHECK(actual[offset] == (inside ? expected[offset] : ground));
            }
        }
    }

    actual.fill(ground);
    expected.fill(ground);
    CHECK(draw(&target, nullptr, nullptr, x, y, pixels.data(), width, height,
               palette_remaps, 0, 1, Kind::Tall, -.015f));
    CHECK(draw(&reference, nullptr, nullptr, x, y, pixels.data(), width, height,
               palette_remaps, 0, 1, Kind::Tall, .015f));
    CHECK(actual == expected); // The shared zero pose still uses the bilinear filter.
    palette_remaps[87] = 170;
    actual.fill(ground);
    CHECK(draw(&target, nullptr, nullptr, x, y, pixels.data(), width, height,
               palette_remaps, 0, 1, Kind::Tall, 0.f));
    const auto edge = (y + base_row) * side + x + width - 1;
    CHECK(actual[edge] == rounded_gray(170));
    std::fill_n(rgb555_palette_indices, 32768, std::uint8_t{9});
    invalidate_poses();
    actual.fill(ground);
    CHECK(draw(&target, nullptr, nullptr, x, y, pixels.data(), width, height,
               palette_remaps, 0, 1, Kind::Tall, 0.f));
    CHECK(actual[edge] == 9);
#ifndef DARKREIGN_PORTMASTER
    // Both the pose cache and the live shock-wave rasterizer should mask
    // lights at the bent canopy, leave gaps open and ignore tree shadows.
    enhanced_visuals = true;
    mist::FadeGrid fog;
    constexpr std::uint8_t clear[]{0};
    fog.update(1, 1, {0, 0, 1, 1}, clear, 0.f);
    const GRAPH_CLIP_RECT full{0, 0, side, side};
    const auto canopy = [&](float wind, wildlife::Point shock, bool shadow) {
        actual.fill(ground);
        visuals::begin_sprites(target, full, 0);
        CHECK(draw(&target, &full, nullptr, x, y, shadow ? shadow_rle.data() : pixels.data(), width, height,
                   palette_remaps, shadow ? 1 : 0, shadow ? 2 : 0, Kind::Tall, wind, shock));
        visuals::record_gameplay(0);
        visuals::capture_world(target, full, {}, &fog);
        const auto overlay = visuals::prepare_overlay(actual.data(), side, side, side);
        CHECK(overlay.mask);
        CHECK(overlay.mask[(y + base_row) * side + x + width / 2] == (shadow ? 255 : first_actor_depth));
        const auto* first = overlay.mask + (y + 3) * side;
        const auto start = std::find(first, first + side, first_actor_depth);
        return static_cast<int>(start - first);
    };
    const int still = canopy(0.f, {}, false);
    CHECK(still == x + 2 && canopy(0.f, {}, true) == side);
    const int right = canopy(1.f, {}, false);
    CHECK(right > still && canopy(1.f, {}, false) == right);
    CHECK(canopy(0.f, {-3.f, 1.f}, false) < still);
    visuals::discard_frame();
    enhanced_visuals = false;
#endif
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
            const float motion = shifts[i] / (bend.shift + above_base * bend.angle);
            // Solve for the raw input so the soft cap still yields this
            // fixture's intended 25%, 50%, or 75% sample coverage.
            constexpr float cap = 1.95f;
            const float wind = cap * std::atanh(motion / cap);
            pixels.fill(ground);
            // A negligible vertical component selects the live rasterizer
            // without moving this fixture off its chosen sampling positions.
            CHECK(draw(&target, nullptr, nullptr, x, y, source, width, height,
                       palette_remaps, mask ? 1 : 0, mask ? 2 : 0, kind, wind, {0.f, 1.e-8f}));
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
    WEAPON_TYPE plasma{}, missile{};
    plasma.field_64 = 20.f;
    plasma.travel_limit = 132.f;
    missile.kind = 1;
    missile.field_64 = 5.f;
    missile.travel_limit = 132.f;
    std::snprintf(plasma.name, sizeof(plasma.name), "PlasmaRifle");
    std::snprintf(missile.name, sizeof(missile.name), "OutriderMissile");
    ANIM plasma_anim{}, missile_anim{};
    std::snprintf(plasma_anim.name, sizeof(plasma_anim.name), "eoplspr0_animation");
    std::snprintf(missile_anim.name, sizeof(missile_anim.name), "eomispr1_animation");
    PROJECTILE projectile{}, hidden_light{}, physical{}, no_animation{}, no_type{};
    projectile.type = hidden_light.type = &plasma;
    projectile.distance = hidden_light.distance = physical.distance = 100.f;
    projectile.animation.type = hidden_light.animation.type = &plasma_anim;
    projectile.element = &visible_projectile;
    projectile.next = &hidden_light;
    hidden_light.element = &hidden_projectile;
    hidden_light.next = &physical;
    physical.type = &missile;
    physical.animation.type = &missile_anim;
    physical.element = no_animation.element = no_type.element = &visible_projectile;
    physical.next = &no_animation;
    no_animation.type = &plasma;
    no_animation.next = &no_type;
    no_type.animation.type = &plasma_anim;
    projectile_head_storage = &projectile;
    low_fog_grids[0][0][0] = 0x8001U;
    visuals::record_sky(clip, 0, -32, map_pixels, map_pixels, 0.);
    visuals::record_gameplay(0);
    Fog_DisplayToBitmap(0, &bitmap);
    const auto lit = visuals::prepare_overlay(pixels.data(), side, side, side);
    CHECK(lit.lights.size() == 1 && lit.lights.front().x == 9.f && lit.lights.front().y == 11.f);
    CHECK(lit.lights.front().r == 1.f && lit.lights.front().g == .68f && lit.lights.front().b == .25f);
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
    scene.blast({0.f, 0.f}, 0.f, 0.);
    CHECK(scene.impulse({20.f, 0.f}, .1).x == 0.f && scene.waves().front().strength == 0.f);
    start.next = &end;
    CHECK(explosion_size(type) == 96);
    scene.blast({0.f, 0.f}, 1.f, 0.);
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
    for (std::size_t i = 0; i < wave_capacity + 3; ++i) scene.blast({0.f, 0.f}, .6f, 4.);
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
    map_width() = map_height() = 32;
    const auto previous_fog = fog_visibility_enabled, previous_shroud = fog_shroud_enabled;
    fog_visibility_enabled = fog_shroud_enabled = 0;
    std::array<std::uint8_t, 64 * 64> pixels{};
    constexpr GRAPH_CLIP_RECT clip{0, 0, 64, 64};
    constexpr GRAPH_CLIP_RECT game_clip{0, 32, 640, 480};
    map_clip_rectangle = &game_clip;
    CHECK(Expl_MakeExplosion(&reference, &type, &part, 0, 0, 0, 0, 0, &sprite));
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
    CHECK(attached.x == 0.f && attached.y == 0.f);
    const auto cosmetic = atmosphere::presentation_shake();
    CHECK(cosmetic.x == 0.f && cosmetic.y == 0.f);

    wildlife::notify_heavy_blast(320, 240, 30, 100);
    const auto impact = wildlife::foliage_impulse(320, 305, foliage::begin_frame().seconds + .35);
    CHECK(impact.x == 0.f && impact.y > 0.f);
    SetEnhancedVisuals(false);
    CHECK(lights.front().intensity == 0.f);
    CHECK(!visuals::has_composite_frame());
    fog_visibility_enabled = previous_fog;
    fog_shroud_enabled = previous_shroud;
    map_width() = map_height() = 0;
    map_clip_rectangle = nullptr;
    Expl_Init();
    Ovl_DeleteAllOverlayTypes();
}

struct BuildingSprite {
    std::uint32_t image_index{}, frame_geometry{};
    SPRITE_SECTION section{0, 0, 65536, 1};
    SPRITE_IMAGE image{};
    SPRITE_HOTSPOT hotspot{};
    SPRITE sprite{};
    DISPLAY_ELEMENT element{};
    OVERLAY overlay{};

    BuildingSprite(int x, int y, int width, int height, std::uint8_t hot_x, std::uint8_t hot_y)
        : hotspot{hot_x, hot_y, 1} {
        sprite.width = width;
        sprite.height = height;
        sprite.frames = sprite.rotations = 1;
        sprite.image_indices = &image_index;
        sprite.frame_geometry = &frame_geometry;
        sprite.section_data = &section;
        sprite.image_data = &image;
        sprite.hotspot_data = &hotspot;
        element.x = x;
        element.y = y;
        element.sprite = &sprite;
        overlay.element = &element;
    }
};

void check_battlefield_effects() {
    using namespace atmosphere;
    constexpr int tiles = 8, side = tiles * 24;
    constexpr GRAPH_CLIP_RECT clip{0, 0, side, side};
    std::array<std::uint8_t, side * side> pixels{};
    TILE_BITMAP bitmap{pixels.data(), 0, side, side};
    const auto previous_team = g_viewing_team;
    const auto previous_fog = fog_visibility_enabled, previous_shroud = fog_shroud_enabled;
    const auto previous_sound_radius = tactics_settings.sound_effect_radius;
    const auto* previous_clip = map_clip_rectangle;
    const auto previous_view = view_tile_coordinates, previous_offset = view_subtile_offset;
    constexpr GRAPH_CLIP_RECT shake_clip{0, 32, side, side};
    map_clip_rectangle = &shake_clip;
    view_tile_coordinates = view_subtile_offset = {};
    const auto sync_seed = random_sync_seed(), client_seed = random_non_sync_seed();
    g_viewing_team = 0;
    tactics_settings.sound_effect_radius = 10;
    map_width() = map_height() = tiles;
    Line_Init();
    Mapgrid_Init();
    Fog_Init(0, "", 1, 1);
    for (int y = 0; y < tiles; ++y) {
        std::fill_n(low_fog_grids[0][y], tiles, std::uint16_t{0x8001});
        for (int x = 0; x < tiles; ++x) map_rows()[y][x].tile_variants = x >= 5 ? 0 : 1;
    }

    const auto capture = [&](double sky_seconds = 0., int camera_x = 0) {
        visuals::record_sky(clip, camera_x, 0, side, side, sky_seconds);
        visuals::record_gameplay(0);
        visuals::capture_world(bitmap, clip);
        return visuals::prepare_overlay(pixels.data(), side, side, side);
    };
    const auto rings = [](const video_gl::EnhancedOverlay& overlay) {
        return std::ranges::count_if(overlay.battlefield, [](const auto& quad) { return quad.ring_width > 0.f; });
    };
    const auto reset = [] {
        atmosphere::reset();
        wildlife::reset();
    };

    BUILDING_TYPE type{};
    type.max_hp = 100;
    std::ranges::fill(type.action_frames, -1);
    std::snprintf(type.base_sprite_name, sizeof(type.base_sprite_name), "test_battle");
    Effects_AddOvlEffect(type.base_sprite_name, 0, 0, nullptr);
    std::array<std::uint8_t, 4 * 4 * 2> footprint_cells{};
    OVERLAY_EFFECT footprint{nullptr, 1, 1, footprint_cells.data()};
    type.footprint = &footprint;
    Sound_ClearEffect(&type.destruction_sound);
    BuildingSprite body{62, 54, 60, 44, 13, 9};
    DISPLAY_ELEMENT base_element{};
    OVERLAY base{};
    base.element = &base_element;
    MINI_BUILDING mini{};
    mini.fogged = 1;
    base.hidden = body.overlay.hidden = 1; // The fixture owns the overlay storage.
    Sortdisp_TurnOn(&body.element);
    const auto make_building = [&] {
        auto* building = Build_Alloc();
        building->type = &type;
        building->hp = 100;
        building->team = 8;
        building->id = 194;
        building->tile_x = building->tile_y = 2;
        building->minimap = &mini;
        building->overlays[0] = &base;
        building->overlays[1] = &body.overlay;
        building->scan_words[1] = 1; // Leave the fixture fog grid unchanged.
        Seemap_Get(&building->sight_map);
        building_head() = teams()[8].building_head = building;
        ++native_building_count();
        Mapgrid_PutBuilding(building, 2, 2);
        return building;
    };

    SetEnhancedVisuals(false);
    Build_DoDamaged(make_building(), 0);
    CHECK(!building_head() && capture().blasts.empty() && wildlife::active_waves().empty());
    SetEnhancedVisuals(true);
    Build_Delete(make_building());
    CHECK(!building_head() && capture().blasts.empty() && wildlife::active_waves().empty());
    Build_SellBuilding(make_building());
    for (int i = 0; i < 20 && building_head(); ++i) Build_Business();
    CHECK(!building_head() && capture().blasts.empty() && wildlife::active_waves().empty());
    auto* target = make_building();
    Build_DoDamaged(target, 80);
    CHECK(building_head() == target && capture().lights.empty() && wildlife::active_waves().empty());
    Build_DoDamaged(target, 0);
    auto overlay = capture();
    CHECK(!building_head() && overlay.lights.size() == 1 && overlay.blasts.size() == 3);
    CHECK(overlay.scorches.empty()); // Building destruction already has a native crater.
    CHECK(overlay.lights[0].x == 79.f && overlay.lights[0].y == 67.f && overlay.lights[0].strict_fog);
    CHECK(overlay.lights[0].intensity < .40f);
    CHECK(overlay.smoke.empty() && overlay.battlefield.empty());
    const auto& ring = overlay.blasts[0];
    const auto& haze = overlay.blasts[1];
    const auto& dome = overlay.blasts[2];
    CHECK(ring.kind == video_gl::BlastQuad::Shockwave && ring.x == 79.f && ring.y == 67.f);
    CHECK(std::abs(ring.radius_y / ring.radius_x - .65f) < .001f);
    CHECK(haze.kind == video_gl::BlastQuad::HeatHaze && haze.x == 79.f && haze.y < 67.f);
    CHECK(dome.kind == video_gl::BlastQuad::Dome && dome.x == 79.f && dome.y <= 67.f);
    CHECK(std::abs(dome.radius_y / dome.radius_x - .78f) < .001f);
    CHECK(overlay.trails.size() >= 5 && overlay.trails.size() <= 7);
    for (const auto& ribbon : overlay.trails) {
        CHECK(ribbon.additive && ribbon.strict_fog && ribbon.vertices.size() == 4);
        const auto& tail = ribbon.vertices[0];
        const auto& head = ribbon.vertices[2];
        CHECK(std::hypot(head.x - tail.x, head.y - tail.y) >= 3.99f && head.alpha > tail.alpha);
        CHECK(std::abs((head.x - tail.x) * head.offset_x + (head.y - tail.y) * head.offset_y) < .001f);
    }
    CHECK(!wildlife::active_waves().empty() && wildlife::active_waves()[0].origin.x == 79.f);
    CHECK(wildlife::active_waves()[0].radius >= 120.f && wildlife::active_waves()[0].radius <= 170.f);
    std::this_thread::sleep_for(std::chrono::milliseconds(205));
    overlay = capture();
    CHECK(overlay.blasts.size() == 3);
    const auto peak_radius = [](const video_gl::BlastQuad& quad, float initial) {
        const float growth = quad.age * (2.f - quad.age);
        return initial + (quad.radius_x - initial) / growth;
    };
    const float tiny_dome_radius = peak_radius(overlay.blasts[2], 10.f);
    const float tiny_ring_radius = peak_radius(overlay.blasts[0], 8.f);
    CHECK(tiny_dome_radius >= 24.f && tiny_dome_radius <= 32.f);
    CHECK(tiny_ring_radius >= 35.f && tiny_ring_radius <= 50.f);
    const auto tiny_shake = atmosphere::presentation_shake();
    CHECK(tiny_shake.x == 0.f && tiny_shake.y == 0.f);
    low_fog_grids[0][2][3] = 0x8000;
    overlay = capture();
    CHECK(overlay.lights.empty() && overlay.smoke.empty() && overlay.blasts.empty() && overlay.trails.empty());
    reset();
    Build_DoDamaged(make_building(), 0);
    CHECK(wildlife::active_waves().empty() && capture().blasts.empty());
    low_fog_grids[0][2][3] = 0x8001;

    std::snprintf(type.name, sizeof(type.name), "SmallWall1");
    body.sprite.width = 24;
    Build_DoDamaged(make_building(), 0);
    overlay = capture();
    CHECK(overlay.blasts.size() == 2 && overlay.blasts[0].kind == video_gl::BlastQuad::HeatHaze &&
          overlay.blasts[1].kind == video_gl::BlastQuad::Dome);
    reset();
    {
        auto& terrain = scenario_paths.terrain_directory;
        std::array<char, sizeof(terrain)> previous{};
        std::copy(std::begin(terrain), std::end(terrain), previous.begin());
        std::snprintf(terrain, sizeof(terrain), "snow");
        overlay = capture(3.75);
        CHECK(overlay.gameplay && overlay.color_grade && overlay.biome == Biome::Snow);
#ifndef DARKREIGN_PORTMASTER
        CHECK(overlay.weather_seconds == 3.75);
        CHECK(overlay.ambient_tint.darkness == 0.f);
        const auto sunset = capture(3.75 + 54.).ambient_tint;
        const auto twilight = capture(3.75 + 126.).ambient_tint;
        const auto dawn = capture(3.75 + 212.4).ambient_tint;
        CHECK(sunset.r > sunset.g && sunset.g > sunset.b && std::abs(sunset.darkness - .14f) < .001f);
        CHECK(twilight.b > twilight.g && twilight.g > twilight.r && twilight.darkness >= .38f);
        CHECK(dawn.r > dawn.b && dawn.darkness < sunset.darkness);
        CHECK(capture(3.75 + 360.).ambient_tint.darkness == 0.f);
        for (int second = 0; second <= 360; second += 4) {
            const auto ambient = capture(3.75 + second).ambient_tint;
            CHECK(ambient.darkness >= 0.f && ambient.darkness <= .44f);
        }
#endif
        std::copy(previous.begin(), previous.end(), std::begin(terrain));
        reset();
    }

    std::snprintf(type.name, sizeof(type.name), "HQ");
    type.spy_effect = 1;
    body.sprite.width = 132;
    footprint.width = footprint.height = 4;
    type.max_hp = 2000;
    type.cost = 2500;
    Build_DoDamaged(make_building(), 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(205));
    overlay = capture();
    CHECK(overlay.blasts.size() == 6 && overlay.scorches.empty());
#ifndef DARKREIGN_PORTMASTER
    CHECK(overlay.screen_pulse.kind == 0.f && overlay.screen_pulse.strength == .95f &&
          overlay.screen_pulse.age > 0.f && overlay.screen_pulse.age < 1.f);
#endif
    const auto& pressure = overlay.blasts[0];
    const auto& hq_haze = overlay.blasts[1];
    const auto& main = overlay.blasts[2];
    const auto& first = overlay.blasts[3];
    const auto& second = overlay.blasts[4];
    const auto& column = overlay.blasts[5];
    CHECK(column.kind == video_gl::BlastQuad::Headquarters && !column.refracts());
    CHECK(column.radius_x == column.radius_y);
    // With no decoded pixels the short fixture uses the lower quarter
    // of its sprite. The beam and the pressure wave share a ground point.
    CHECK(column.x == main.x && std::abs(column.y + .70f * column.radius_y - pressure.y) < .001f);
    CHECK(pressure.y == 78.f);
    CHECK(pressure.kind == video_gl::BlastQuad::Shockwave && hq_haze.kind == video_gl::BlastQuad::HeatHaze &&
          main.kind == video_gl::BlastQuad::Dome && first.kind == video_gl::BlastQuad::Dome &&
          second.kind == video_gl::BlastQuad::Dome);
    CHECK(main.x == 115.f && first.x < main.x && second.x > main.x);
    CHECK(main.age > first.age && first.age > second.age);
    CHECK(main.seed != first.seed && first.seed != second.seed && main.seed != second.seed);
    CHECK(main.radius_x > first.radius_x && first.radius_x > second.radius_x);
    CHECK(peak_radius(main, 14.f) > 2.5f * tiny_dome_radius);
    CHECK(peak_radius(pressure, 10.f) > 3.5f * tiny_ring_radius);
    CHECK(wildlife::active_waves()[0].radius >= 460.f);
    const auto flagship_shake = atmosphere::presentation_shake();
    CHECK(std::hypot(flagship_shake.x, flagship_shake.y) > 0.f);

    // Flood the independent vehicle pools while the HQ still has six active shader quads.
    const std::array building_seeds{pressure.seed, hq_haze.seed, main.seed, first.seed, second.seed, column.seed};
    UNIT_TYPE flood_type{};
    flood_type.mass = 10;
    flood_type.max_hp = 1200;
    flood_type.material_cost = 2000;
    UNIT flood_vehicle{};
    flood_vehicle.type = &flood_type;
    flood_vehicle.pixel_x = 150;
    flood_vehicle.pixel_y = 140;
    for (int i = 0; i < 40; ++i) atmosphere::notify_unit_destroyed(flood_vehicle);
    overlay = capture();
    CHECK(overlay.blasts.size() == 14 && overlay.blasts.size() <= video_gl::blast_capacity);
    for (const float seed : building_seeds)
        CHECK(std::ranges::any_of(overlay.blasts, [&](const auto& q) { return q.seed == seed; }));
    CHECK(overlay.lights[0].x == 115.f);

    // The foundation and the body have different hotspots and transparent
    // margins. An upgraded body can extend past the old foundation.
    {
        BuildingSprite foundation{118, 116, 120, 20, 60, 6};
        BuildingSprite shell{115, 30, 120, 144, 60, 20};
        const auto hq_frame = [](int height, int row) {
            std::vector<std::uint8_t> pixels;
            for (int y = 0; y < height; ++y) {
                if (y == row) pixels.insert(pixels.end(), {60, 1, 7, 59});
                else if (y == height - 2) pixels.insert(pixels.end(), {2, 1, 7, 117}); // Off to one side.
                else pixels.push_back(120);
            }
            return pixels;
        };
        auto pad = hq_frame(20, 8), original = hq_frame(144, 100), upgraded = hq_frame(144, 120);
        foundation.sprite.pixels = pad.data();
        BUILDING hq{};
        hq.type = &type;
        hq.overlays[0] = &foundation.overlay;
        hq.overlays[1] = &shell.overlay;
        const auto check_front = [&](auto& frame, float edge) {
            reset();
            shell.sprite.pixels = frame.data();
            atmosphere::notify_building_destroyed(hq);
            const auto view = capture(0., 8);
            CHECK(!view.blasts.empty());
            const auto& wave = view.blasts.front();
            CHECK(wave.kind == video_gl::BlastQuad::Shockwave && wave.x == 107.f);
            CHECK(std::abs(wave.y + .44f * .305f * 164.f - edge) < .001f);
        };
        check_front(original, 119.f);
        low_fog_grids[0][4][4] = 0; // Front in fog, HQ center still visible.
        check_front(upgraded, 131.f);
        low_fog_grids[0][4][4] = 0x8001;
    }

    reset();
    body.sprite.width = 60;
    type.spy_effect = 0;
    type.max_hp = 100;
    footprint.width = footprint.height = 1;

    UNIT_TYPE vehicle_type{};
    vehicle_type.max_hp = 100;
    vehicle_type.material_cost = 200;
    vehicle_type.mass = 5;
    UNIT vehicle{};
    vehicle.type = &vehicle_type;
    vehicle.category = 3;
    vehicle.pixel_x = 150;
    vehicle.pixel_y = 140;
    const auto destroy_vehicle = [&] {
        const auto previous_total = g_unit_initialization_state;
        vehicle.hp = vehicle_type.max_hp;
        g_unit_initialization_state = static_cast<unsigned>(vehicle.hp);
        Units_SetHitpoints(&vehicle, -1);
        CHECK(vehicle.hp == 0);
        g_unit_initialization_state = previous_total;
    };
    vehicle_type.flags = 0x400U;
    destroy_vehicle();
    CHECK(capture().blasts.empty() && wildlife::active_waves().empty());
    vehicle_type.flags = 0;
    vehicle_type.mass = 4;
    destroy_vehicle();
    CHECK(capture().blasts.empty());
    vehicle_type.mass = 5;
    low_fog_grids[0][5][6] = 0x8000;
    destroy_vehicle();
    CHECK(capture().blasts.empty() && capture().trails.empty());
    low_fog_grids[0][5][6] = 0x8001;
    SetEnhancedVisuals(false);
    destroy_vehicle();
    CHECK(capture().blasts.empty());
    SetEnhancedVisuals(true);

    destroy_vehicle();
    std::this_thread::sleep_for(std::chrono::milliseconds(90));
    overlay = capture();
    CHECK(overlay.blasts.size() == 1 && overlay.lights.size() == 1 && overlay.trails.size() == 4);
    CHECK(overlay.blasts[0].kind == 0 && overlay.blasts[0].x == 150.f && overlay.blasts[0].y < 140.f);
    const float light_vehicle_radius = overlay.blasts[0].radius_x;
    const auto light_shake = atmosphere::presentation_shake();
    CHECK(light_shake.x == 0.f && light_shake.y == 0.f && wildlife::active_waves().empty());
    Units_SetHitpoints(&vehicle, 0);
    CHECK(capture().blasts.size() == 1);
    reset();

    BuildingSprite hull{118, 90, 50, 34, 11, 9};
    PART_TYPE hull_type{};
    PART vehicle_part{};
    vehicle_part.type = &hull_type;
    vehicle_part.element = &hull.element;
    vehicle.primary_part = &vehicle_part;
    vehicle.category = 1; // Hover.
    vehicle_type.max_hp = 450;
    vehicle_type.material_cost = 800;
    destroy_vehicle();
    std::this_thread::sleep_for(std::chrono::milliseconds(90));
    overlay = capture();
    CHECK(overlay.blasts.size() == 2 && overlay.lights.size() == 1);
    CHECK(overlay.blasts[0].kind == 1 && overlay.blasts[1].kind == 0 && overlay.blasts[1].x == 132.f);
    const float medium_vehicle_radius = overlay.blasts[1].radius_x;
    CHECK(medium_vehicle_radius > light_vehicle_radius);
    CHECK(!wildlife::active_waves().empty() && wildlife::active_waves()[0].radius <= 165.f);
    const auto medium_shake = atmosphere::presentation_shake();
    CHECK(medium_shake.x == 0.f && medium_shake.y == 0.f);
    reset();

    hull.sprite.width = 70;
    vehicle.category = 0; // Aircraft.
    vehicle_type.max_hp = 1200;
    vehicle_type.material_cost = 2000;
    destroy_vehicle();
    CHECK(capture().blasts.size() == 2);
    std::this_thread::sleep_for(std::chrono::milliseconds(90));
    overlay = capture();
    CHECK(overlay.blasts.size() == 3 && overlay.lights.size() == 2);
    CHECK(overlay.blasts[0].kind == 1 && overlay.blasts[1].kind == 0 && overlay.blasts[2].kind == 0);
    CHECK(overlay.blasts[1].radius_x > medium_vehicle_radius && overlay.blasts[2].x > overlay.blasts[1].x);
    CHECK(overlay.blasts[2].age < overlay.blasts[1].age && overlay.blasts[2].seed != overlay.blasts[1].seed);
    CHECK(!wildlife::active_waves().empty() && wildlife::active_waves()[0].radius > 165.f);
    const auto heavy_shake = atmosphere::presentation_shake();
    CHECK(std::hypot(heavy_shake.x, heavy_shake.y) > 0.f);
    reset();

    BUILDING shelter{};
    shelter.id = 42;
    BuildId_Setup(&vehicle.service_building, &shelter);
    vehicle.hp = vehicle_type.max_hp;
    Units_SetHitpoints(&vehicle, 0);
    CHECK(vehicle.hp == vehicle_type.max_hp && capture().blasts.empty());
    BuildId_Clear(&vehicle.service_building);

    UNIT_TYPE heavy{};
    heavy.max_hp = 100;
    heavy.mass = 10;
    PART part{};
    part.element = &body.element;
    part.type = &hull_type;
    UNIT unit{};
    unit.type = &heavy;
    unit.primary_part = &part;
    unit.category = 3;
    unit.tile_x = unit.tile_y = 2;
    auto* damaged_building = make_building();
    // Units_AddToMap takes a unit out of unit_head. Only category lists are on the map.
    teams()[0].unit_head = &unit;
    unit.hp = 10;
    CHECK(capture().battlefield.empty());
    teams()[0].unit_head = nullptr;
    teams()[0].unit_heads_by_category[3] = &unit;
    unit.hp = damaged_building->hp = 51;
    CHECK(capture().smoke.empty());
    unit.hp = damaged_building->hp = 50;
    CHECK(capture().smoke.empty());
    unit.hp = damaged_building->hp = 30;
    overlay = capture();
    CHECK(overlay.smoke.size() == 2 && overlay.battlefield.empty());
    unit.hp = damaged_building->hp = 25;
    CHECK(capture().battlefield.empty());
    unit.hp = damaged_building->hp = 24;
    overlay = capture();
    CHECK(overlay.battlefield.size() == 4 && overlay.lights.size() == 2);
    low_fog_grids[0][2][3] = 0;
    overlay = capture();
    CHECK(overlay.smoke.empty() && overlay.battlefield.empty() && overlay.lights.empty());
    low_fog_grids[0][2][3] = 0x8001;
    unit.hp = damaged_building->hp = 100;
    reset();
    CHECK(capture().smoke.empty() && capture().battlefield.empty());
    Build_Delete(damaged_building);

    std::array<BUILDING, 17> damaged{};
    for (std::size_t i = 0; i < damaged.size(); ++i) {
        damaged[i].type = &type;
        damaged[i].overlays[1] = &body.overlay;
        damaged[i].id = static_cast<int>(i);
        damaged[i].hp = i == damaged.size() - 1 ? 15 : 45;
        damaged[i].next = i + 1 < damaged.size() ? &damaged[i + 1] : nullptr;
    }
    building_head() = damaged.data();
    overlay = capture();
    CHECK(overlay.smoke.size() == 14 && overlay.battlefield.size() == 2);
    building_head() = nullptr;

    reset();
    WEAPON_TYPE gun{};
    gun.offense.base = 20;
    PROJECTILE projectile{};
    projectile.type = &gun;
    projectile.impact_x = 92.f;
    projectile.impact_y = 55.f;
    projectile.id = 3;
#ifndef DARKREIGN_PORTMASTER
    heavy.mass = 15;
    int l{}, t{}, r{}, b{};
    Sortdisp_GetExtent(&body.element, &l, &t, &r, &b);
    const float cx = (l + r) * .5f, cy = (t + b) * .5f;
    unit.map_level = 1;
    overlay = capture();
    CHECK(overlay.shadows.empty() && overlay.headlights.empty());
    heavy.mass = 10;
    part.angle = 0;
    overlay = capture(130.);
    CHECK(overlay.shadows.empty() && overlay.headlights.size() == 1);
    const auto& lamps = overlay.headlights.front();
    CHECK(lamps.additive && lamps.strict_fog && lamps.vertices.size() == 38);
    const auto idle = lamps.vertices.front();
    CHECK(idle.x > cx && idle.y < cy && lamps.vertices[20].y > cy && idle.r > idle.b);
    CHECK(lamps.vertices[6].alpha == 0.f && lamps.vertices[6].x > idle.x);
    CHECK(lamps.vertices[6].sprite_depth == video_gl::foundation_depth);
    // Cover one lamp with a foreground sprite. Transparent runs must leave
    // the other lamp intact. Drawing the same roof behind the hull restores both.
    const int lamp_x = static_cast<int>(idle.x), lamp_y = static_cast<int>(idle.y);
    const int second_y = static_cast<int>(lamps.vertices[20].y);
    constexpr std::uint8_t solid[]{0, 1, 7};
    constexpr std::uint8_t gap[]{1, 0x81, 7, 1};
    const auto paint_hull = [&] {
        visuals::record_sprite(&body.element, lamp_x, lamp_y, solid, 1, 1);
        visuals::record_sprite(&body.element, lamp_x, second_y, solid, 1, 1);
    };
    const auto paint_roof = [&] {
        visuals::record_sprite(&base_element, lamp_x - 1, lamp_y, gap, 3, 1);
        visuals::record_sprite(&base_element, lamp_x, second_y, gap, 3, 1);
    };
    visuals::begin_sprites(bitmap, clip, 0);
    paint_hull();
    paint_roof();
    overlay = capture(130.);
    CHECK(overlay.headlights.size() == 1 && overlay.headlights.front().vertices.size() == 18);
    const auto open_lamp = overlay.headlights.front().vertices.front();
    CHECK(open_lamp.y > cy && open_lamp.sprite_depth == first_actor_depth);
    CHECK(overlay.mask[lamp_y * side + lamp_x] == second_actor_depth && overlay.mask[lamp_y * side + lamp_x - 1] == 255);
    CHECK(overlay.mask[second_y * side + lamp_x] == first_actor_depth &&
          overlay.mask[second_y * side + lamp_x + 1] == second_actor_depth);
    // The final viewport can be smaller than the display-list clip. Keep
    // the lamp lookup aligned with the cropped depth texture.
    constexpr GRAPH_CLIP_RECT crop{7, 11, side - 7, side - 11};
    visuals::begin_sprites(bitmap, clip, 0);
    paint_hull();
    paint_roof();
    visuals::record_sky(clip, 0, 0, side, side, 130.);
    visuals::record_gameplay(0);
    visuals::capture_world(bitmap, crop);
    overlay = visuals::prepare_overlay(pixels.data(), side, side, side);
    CHECK(overlay.headlights.size() == 1 && overlay.headlights.front().vertices.size() == 18);
    CHECK(overlay.headlights.front().vertices.front().y == open_lamp.y - crop.y);
    CHECK(overlay.mask[(lamp_y - crop.y) * crop.width + lamp_x - crop.x] == second_actor_depth);
    // A reallocated viewport can reuse its base pointer and pitch.
    auto shorter = bitmap;
    shorter.height -= 1;
    visuals::begin_sprites(shorter, clip, 0);
    paint_hull();
    paint_roof();
    overlay = capture(130.);
    CHECK(overlay.headlights.front().vertices.size() == 38 && overlay.mask[lamp_y * side + lamp_x] == 255);
    visuals::begin_sprites(bitmap, clip, 0);
    paint_roof();
    paint_hull();
    overlay = capture(130.);
    CHECK(overlay.headlights.front().vertices.size() == 38 && overlay.mask[lamp_y * side + lamp_x] == first_actor_depth);
    visuals::begin_sprites(bitmap, clip, 0);
    paint_hull();
    paint_roof();
    visuals::record_sprite(&base_element, lamp_x, second_y, solid, 1, 1);
    CHECK(capture(130.).headlights.empty());
    CHECK(capture(130.).headlights.front().vertices.size() == 38); // No stale roof in the next frame.
    part.angle = 0x400000;
    motion::begin_sim_tick(15);
    motion::record_update(&body.element, body.element.x, body.element.y - 2);
    motion::end_sim_tick();
    overlay = capture(130.);
    CHECK(overlay.shadows.empty() && overlay.headlights.size() == 1);
    const auto beam = overlay.headlights.front().vertices;
    CHECK(beam.front().alpha > idle.alpha && beam[6].y < beam.front().y && beam.front().y < cy);
    CHECK(overlay.battlefield.size() == 2 && overlay.battlefield[0].y > cy &&
          overlay.battlefield[0].r > overlay.battlefield[0].b);
    const auto tail = overlay.battlefield[0];
    const float driving = beam.front().alpha;
    motion::begin_sim_tick(15);
    motion::end_sim_tick();
    overlay = capture(130.10);
    CHECK(overlay.battlefield.size() == 2 && overlay.battlefield.front().intensity > tail.intensity);
    CHECK(overlay.headlights.front().vertices.front().alpha < driving &&
          overlay.headlights.front().vertices.front().alpha > idle.alpha);
    overlay = capture(130.5);
    CHECK(overlay.battlefield.empty() && overlay.headlights.front().vertices.front().alpha == idle.alpha);
    motion::erase(&body.element);
    for (unsigned mode : {3U, 5U, 6U, 7U}) {
        Sortdisp_UpdateRenderType(&body.element, mode);
        overlay = capture(130.);
        CHECK(overlay.headlights.empty() && overlay.shadows.empty());
    }
    Sortdisp_UpdateRenderType(&body.element, 0);
    unit.team = 1;
    CHECK(capture(130.).headlights.empty());
    unit.visibility[0] = 1;
    CHECK(!capture(130.).headlights.empty());
    unit.team = 0;
    unit.visibility[0] = 0;
    low_fog_grids[0][2][3] = 0x8000;
    CHECK(capture(130.).headlights.empty());
    low_fog_grids[0][2][3] = 0x8001;
    heavy.mass = 1;
    CHECK(capture(130.).headlights.empty());
    heavy.mass = 15;
    unit.category = 4;
    unit.map_level = Units_GetMapLevel(unit.category);
    CHECK(capture(130.).battlefield.empty());
    unit.category = 0;
    unit.map_level = Units_GetMapLevel(unit.category);
    part.angle = 0;
    overlay = capture();
    CHECK(overlay.shadows.empty() && overlay.trails.empty() && overlay.headlights.empty());
    CHECK(overlay.battlefield.empty());
    // Moving aircraft keep their native silhouette at night, too.
    part.angle = 0x400000U;
    motion::begin_sim_tick(15);
    motion::record_update(&body.element, body.element.x, body.element.y + 2);
    motion::end_sim_tick();
    overlay = capture(130.);
    CHECK(overlay.trails.empty() && overlay.battlefield.empty() &&
          overlay.shadows.empty() && overlay.headlights.empty());
    motion::erase(&body.element);
    unit.category = 3;
    unit.map_level = 0;
    heavy.mass = 10;

    BUILDING radar{};
    radar.type = &type;
    radar.hp = type.max_hp;
    radar.overlays[1] = &body.overlay;
    building_head() = &radar;
    type.flags |= 0x800U;
    overlay = capture();
    CHECK(overlay.headlights.empty() && overlay.shadows.size() == 1);
    CHECK(std::abs(overlay.shadows.front().y - (cy + (b - t) * .44f)) < .01f);
    overlay = capture(130.);
    CHECK(overlay.headlights.size() == 1 && overlay.headlights[0].vertices.size() == 18);
    const auto mast = overlay.headlights[0].vertices.front(), pool = overlay.headlights[0].vertices[6];
    CHECK(mast.b > mast.r && mast.y < cy && pool.y > cy && pool.alpha == 0.f);
    CHECK(overlay.battlefield.size() == 4 && overlay.battlefield[1].radius_y < overlay.battlefield[1].radius);
    CHECK(std::abs(overlay.battlefield[1].x - pool.x) < .001f);
    CHECK(pool.sprite_depth == 0.f && overlay.battlefield[1].sprite_depth == 0.f &&
          overlay.battlefield[2].sprite_depth == 0.f);
    // A neighbouring roof crosses the projected beam. An aircraft crossing
    // the mast hides just that pixel, without extinguishing the rest.
    DISPLAY_ELEMENT roof{}, plane{};
    roof.flags = 3U << 25;
    plane.flags = 5U << 25;
    const int roof_x = static_cast<int>((mast.x + pool.x) * .5f);
    const int roof_y = static_cast<int>((mast.y + pool.y) * .5f);
    visuals::begin_sprites(bitmap, clip, 0);
    visuals::record_sprite(&roof, roof_x, roof_y, solid, 1, 1);
    visuals::record_sprite(&plane, static_cast<int>(mast.x), static_cast<int>(mast.y), solid, 1, 1);
    overlay = capture(130.);
    CHECK(overlay.headlights.size() == 1 && overlay.headlights[0].vertices.size() == 18);
    CHECK(overlay.mask[roof_y * side + roof_x] == first_actor_depth &&
          first_actor_depth >= overlay.airborne_depth);
    CHECK(overlay.mask[static_cast<int>(mast.y) * side + static_cast<int>(mast.x)] < overlay.airborne_depth);
    const auto above_roofs = [&](const auto& effect) { return effect.sprite_depth == overlay.airborne_depth; };
    CHECK(std::ranges::all_of(overlay.headlights[0].vertices, above_roofs));
    CHECK(overlay.battlefield.size() == 4 && std::ranges::all_of(overlay.battlefield, above_roofs));
    overlay = capture(132.);
    CHECK(overlay.headlights.size() == 1 && overlay.headlights[0].vertices[0].x == mast.x &&
          std::abs(overlay.headlights[0].vertices[6].x - pool.x) > .1f);
    // A separate antenna layer has its own hotspot and transparent border.
    BuildingSprite antenna{65, 34, 8, 6, 2, 1};
    std::array<std::uint8_t, 9> mast_pixels{8, 8, 6, 1, 7, 1, 8, 8, 8};
    antenna.sprite.pixels = mast_pixels.data();
    radar.overlays[0] = &antenna.overlay;
    Sortdisp_TurnOn(&antenna.element);
    overlay = capture(132.);
    CHECK(overlay.headlights.front().vertices[0].x == 69.5f && overlay.headlights.front().vertices[0].y == 35.5f);
    overlay = capture(132., 8);
    CHECK(overlay.headlights.front().vertices[0].x == 61.5f);
    Sortdisp_TurnOff(&antenna.element);
    CHECK(capture(132.).headlights.front().vertices[0].x == mast.x);
    radar.overlays[0] = nullptr;
    // The Imperium foreground sprite changes on upgrade. Both high points
    // move, and a damaged frame can lose one of the masts entirely.
    BuildingSprite tower{76, 43, 40, 50, 20, 10};
    Sortdisp_TurnOn(&tower.element);
    radar.overlays[1] = &tower.overlay;
    const auto mast_frame = [](int lx, int ly, int rx, int ry) {
        std::vector<std::uint8_t> rows;
        for (int y = 0; y < 50; ++y) {
            if (y != ly && y != ry) {
                rows.push_back(40);
                continue;
            }
            const auto x = static_cast<std::uint8_t>(y == ly ? lx : rx);
            rows.insert(rows.end(), {x, 1, 7, static_cast<std::uint8_t>(39 - x)});
        }
        return rows;
    };
    auto twins = mast_frame(8, 3, 30, 2), upgraded = mast_frame(11, 0, 34, 8), damaged_mast = mast_frame(11, 0, 34, 20);
    std::snprintf(tower.sprite.name, sizeof(tower.sprite.name), "jungle/TIHQT1L0.SPR");
    tower.sprite.pixels = twins.data();
    auto beams = capture(130.).headlights.front().vertices;
    CHECK(beams.size() == 38 && beams[0].x == 64.5f && beams[0].y == 36.5f &&
          beams[20].x == 86.5f && beams[20].y == 35.5f);
    const float left_focus = beams[6].x, right_focus = beams[26].x;
    beams = capture(131.).headlights.front().vertices;
    CHECK(std::abs(beams[6].x - left_focus) > .1f && std::abs(beams[26].x - right_focus) > .1f);
    std::snprintf(tower.sprite.name, sizeof(tower.sprite.name), "TIHQT2L0.SPR");
    tower.sprite.pixels = upgraded.data();
    beams = capture(131.).headlights.front().vertices;
    CHECK(beams.size() == 38 && beams[0].x == 67.5f && beams[0].y == 33.5f &&
          beams[20].x == 90.5f && beams[20].y == 41.5f);
    const auto left_target = beams[6], right_target = beams[26];
    tower.sprite.pixels = damaged_mast.data();
    beams = capture(131.).headlights.front().vertices;
    CHECK(beams.size() == 18 && beams[6].x == left_target.x && beams[6].y == left_target.y);
    auto right_only = mast_frame(11, 20, 34, 8);
    tower.sprite.pixels = right_only.data();
    beams = capture(131.).headlights.front().vertices;
    CHECK(beams.size() == 18 && beams[6].x == right_target.x && beams[6].y == right_target.y);
    auto final_tier = mast_frame(6, 10, 31, 0);
    std::snprintf(tower.sprite.name, sizeof(tower.sprite.name), "TIHQT3L0.SPR");
    tower.sprite.pixels = final_tier.data();
    beams = capture(132.).headlights.front().vertices;
    CHECK(beams.size() == 38 && beams[0].x == 62.5f && beams[0].y == 43.5f &&
          beams[20].x == 87.5f && beams[20].y == 33.5f);
    radar.category = 7; // Both antenna towers are down during the upgrade.
    CHECK(capture(132.).headlights.empty());
    radar.category = 0;
    CHECK(capture(132.).headlights.front().vertices.size() == 38);
    radar.overlays[1] = &body.overlay;
    // Production keeps the radar online. The bay advances a pair of cyan
    // lights toward the exit, switching to steady amber when paused.
    radar.tile_x = 3;
    radar.tile_y = 1;
    radar.category = 6;
    type.flags |= 0x40U;
    type.bay = 0x111;
    overlay = capture(130.);
    CHECK(overlay.headlights.size() == 1 && overlay.battlefield.size() == 9);
    const auto pad = overlay.battlefield[4], guide = overlay.battlefield[5];
    CHECK(pad.x == 96.f && pad.y == 52.f && pad.radius_y == 9.f && pad.b > pad.r);
    CHECK(guide.x == 86.f && guide.y == 48.f && guide.additive && guide.strict_fog);
    const float outer_intensity = overlay.battlefield[6].intensity;
    // Both lamps and their pool must sit on the painted apron. The first
    // object in front can be an unlit unit and have holes in its sprite.
    DISPLAY_ELEMENT floor{};
    floor.flags = 1U << 25; // Display layer 1 (Build::make_overlay).
    OVERLAY_TYPE wreck{};
    SPRITE crater_sprite{};
    wreck.sprite = &crater_sprite;
    DISPLAY_ELEMENT crater{};
    crater.sprite = &crater_sprite;
    const auto previous_crater = std::exchange(crater_types[0], &wreck);
    visuals::begin_sprites(bitmap, clip, 0);
    visuals::record_sprite(&crater, 85, 48, solid, 1, 1);
    crater_types[0] = previous_crater;
    visuals::record_sprite(&floor, 86, 48, solid, 1, 1);
    visuals::record_sprite(&floor, 87, 48, solid, 1, 1);
    visuals::record_sprite(&body.element, 86, 48, gap, 3, 1);
    DISPLAY_ELEMENT aircraft{};
    aircraft.flags = 5U << 25;
    visuals::record_sprite(&aircraft, 88, 48, solid, 1, 1);
    overlay = capture(130.);
    CHECK(overlay.mask[48 * side + 85] == video_gl::crater_depth &&
          overlay.mask[48 * side + 86] == video_gl::foundation_depth && overlay.mask[48 * side + 87] == first_actor_depth);
    CHECK(overlay.mask[48 * side + 87] >= overlay.airborne_depth &&
          overlay.mask[48 * side + 88] < overlay.airborne_depth);
    CHECK(std::ranges::all_of(overlay.battlefield.first(4), above_roofs));
    CHECK(std::ranges::all_of(overlay.battlefield.subspan(4), [](const auto& light) {
        return light.sprite_depth == video_gl::foundation_depth;
    }));
    overlay = capture(130.6); // Half a cycle later, the outer pair is brighter.
    CHECK(overlay.battlefield[5].intensity < guide.intensity - .05f &&
          overlay.battlefield[6].intensity > outer_intensity + .05f);
    radar.production_paused = 1;
    overlay = capture(130.);
    CHECK(overlay.battlefield[4].r > overlay.battlefield[4].b);
    const float paused = overlay.battlefield[5].intensity;
    CHECK(capture(131.).battlefield[5].intensity == paused);
    radar.production_paused = 0;
    low_fog_grids[0][2][4] = 0x8000;
    CHECK(std::ranges::none_of(capture(130.).battlefield, [](const auto& light) { return light.radius == 17.f; }));
    low_fog_grids[0][2][4] = 0x8001;
    // The last opaque row over the bay is at y=59. The guide lights
    // should clear that overhang even if the spawn tile is under it.
    std::array<std::uint8_t, 47> overhang{};
    overhang.fill(60);
    overhang[14] = 47;
    overhang[15] = 1;
    overhang[16] = 7;
    overhang[17] = 12;
    body.sprite.pixels = overhang.data();
    overlay = capture(130.);
    CHECK(overlay.battlefield.size() == 9 && overlay.battlefield[5].y == 61.f);
    body.sprite.pixels = nullptr;
    type.bay = 0x1FF;
    CHECK(capture(130.).battlefield.size() == 4);
    type.bay = 0x111;
    radar.operational_flags = 2U;
    overlay = capture(130.);
    CHECK(overlay.headlights.empty() && overlay.battlefield.empty());
    radar.operational_flags = 0;
    radar.team = 1;
    overlay = capture(130.);
    CHECK(overlay.headlights.empty() && overlay.battlefield.empty());
    radar.team = 0;
    radar.category = 0;
    type.flags &= ~0x40U;
    low_fog_grids[0][2][3] = 0x8000;
    CHECK(capture(130.).headlights.empty());
    low_fog_grids[0][2][3] = 0x8001;
    type.flags &= ~0x800U;
    CHECK(capture(130.).headlights.empty());
    building_head() = nullptr;
    reset();
    // The gun and the damaged hull share one display-list head. Recompute
    // their depth for each frame, even when a different unit draws first.
    DISPLAY_ELEMENT turret{};
    turret.connected_previous = &body.element;
    unit.map_level = 1;
    unit.hp = 10;
    notify_muzzle(87.f, 65.f, gun, &turret);
    visuals::begin_sprites(bitmap, clip, 0);
    paint_hull();
    paint_roof();
    overlay = capture();
    CHECK(overlay.lights.size() == 2 && overlay.battlefield.size() == 2 && overlay.smoke.size() == 1);
    const auto at_hull = [](const auto& effect) { return effect.sprite_depth == first_actor_depth; };
    CHECK(std::ranges::all_of(overlay.lights, at_hull) && std::ranges::all_of(overlay.battlefield, at_hull) &&
          at_hull(overlay.smoke.front()));
    notify_muzzle(87.f, 65.f, gun, &base_element);
    visuals::begin_sprites(bitmap, clip, 0);
    paint_roof();
    paint_hull();
    overlay = capture();
    CHECK(overlay.smoke.front().sprite_depth == second_actor_depth &&
          overlay.battlefield.front().sprite_depth == second_actor_depth);
    CHECK(std::ranges::count_if(overlay.lights, at_hull) == 1);
    unit.hp = 100;
    unit.map_level = 0;
    reset();
#endif
    notify_muzzle(87.f, 65.f, gun);
    notify_impact(projectile, true);
    overlay = capture();
    CHECK(overlay.lights.size() == 1 && overlay.lights[0].strict_fog);
    CHECK(overlay.lights[0].x == 87.f && overlay.lights[0].y == 65.f && overlay.lights[0].radius == 10.f);
    CHECK(overlay.lights[0].intensity <= .36f);
    CHECK(overlay.battlefield.size() == 6 && rings(overlay) == 0 && overlay.scorches.empty());
    for (const auto& spark : overlay.battlefield) {
        CHECK(spark.additive && std::abs(spark.x - 92.f) < 1.f && std::abs(spark.y - 55.f) < 1.f);
    }
    for (int i = 0; i < 64; ++i) {
        notify_muzzle(87.f, 65.f, gun);
        notify_impact(projectile);
    }
    overlay = capture();
    CHECK(overlay.lights.size() == 4 && overlay.battlefield.size() == 64);
    CHECK(overlay.scorches.size() == 1 && overlay.scorches[0].x == 92.f && overlay.scorches[0].heat > .9f);
    CHECK(std::ranges::all_of(overlay.battlefield, [](const auto& dust) { return dust.sprite_depth == 255.f; }));
    CHECK(overlay.battlefield.front().r < .9f); // Ground impact dust, not a bright spark.
    CHECK(std::ranges::none_of(overlay.battlefield, &video_gl::LightQuad::additive));
    CHECK(std::ranges::none_of(overlay.battlefield, &video_gl::LightQuad::water_only));
    low_fog_grids[0][2][3] = 0x8000;
    CHECK(capture().scorches.empty());
    low_fog_grids[0][2][3] = 0x8001;
    reset();
    projectile.impact_x = 152.f;
    notify_impact(projectile);
    overlay = capture(0., 12);
    CHECK(rings(overlay) == 1 && overlay.battlefield.size() == 7 && overlay.scorches.empty());
    for (const auto& drop : overlay.battlefield) {
        CHECK(drop.strict_fog && !drop.additive && drop.b > drop.r && drop.sprite_depth == 255.f);
        CHECK(drop.water_only == (drop.ring_width > 0.f));
        if (drop.water_only) CHECK(drop.x == 140.f && drop.y == 55.f);
    }
    low_fog_grids[0][2][6] = 0x8000;
    CHECK(capture().battlefield.empty());
    reset();
    notify_impact(projectile);
    low_fog_grids[0][2][6] = 0x8001;
    CHECK(capture().battlefield.empty());
    notify_impact(projectile, true);
    overlay = capture();
    CHECK(overlay.battlefield.size() == 6 && rings(overlay) == 0);
    CHECK(std::ranges::all_of(overlay.battlefield, &video_gl::LightQuad::additive));
    projectile.impact_x = 92.f;
    reset();
    low_fog_grids[0][2][3] = 0x8000;
    notify_muzzle(87.f, 65.f, gun);
    notify_impact(projectile);
    low_fog_grids[0][2][3] = 0x8001;
    CHECK(capture().lights.empty() && capture().battlefield.empty());
    std::snprintf(gun.name, sizeof(gun.name), "MechanicRepair");
    notify_muzzle(87.f, 65.f, gun);
    notify_impact(projectile);
    CHECK(capture().lights.empty() && capture().battlefield.empty());
    std::snprintf(gun.name, sizeof(gun.name), "NeutronAss");
    ANIM neutron{};
    std::snprintf(neutron.name, sizeof(neutron.name), "eoncnpr0_animation");
    gun.animation = &neutron;
    notify_muzzle(87.f, 65.f, gun);
    notify_impact(projectile, true);
    overlay = capture();
    CHECK(overlay.lights.size() == 1 && overlay.lights[0].g == .68f && overlay.lights[0].b == .25f);
    CHECK(overlay.battlefield.size() == 6);

    reset();
    CHECK(capture().battlefield.empty());
    body.element.x += 3;
    overlay = capture();
    CHECK(overlay.battlefield.size() == 2 && rings(overlay) == 0);
    CHECK(overlay.battlefield[0].y + 5.f < overlay.battlefield[1].y);
    for (const auto& dust : overlay.battlefield) {
        CHECK(dust.x < 82.f && dust.sprite_depth == 255.f && dust.billow_phase >= 0.f);
        CHECK(!dust.additive && !dust.water_only && dust.radius >= 4.f &&
              dust.radius <= 5.f && dust.intensity <= .58f);
    }

    // Two rows of tread impressions on the terrain, even during the dust cooldown.
    use_gray_palette();
    constexpr std::uint8_t ground = 180;
    std::array<std::uint8_t, 12 * 12> marks{};
    GRAPH_DIRTY_GRID dirty{marks.data(), 1, 12, 12};
    const auto tracks = [&](int camera_x = 0, int viewer = 0, double age = 0.) {
        pixels.fill(ground);
        marks.fill(0);
        draw_treads(bitmap, clip, &dirty, camera_x, 0, viewer, foliage::begin_frame().seconds + age);
        return std::ranges::count_if(pixels, [&](auto pixel) { return pixel < ground; });
    };
    CHECK(tracks() == 0);
    body.element.x += 8;
    capture();
    CHECK(tracks() == 18);
    const auto printed = pixels;
    CHECK(tracks(5) == 18);
    for (int i = 0; i < side * side; ++i) {
        if (pixels[i] == ground) continue;
        CHECK(pixels[i] == printed[i + 5]);
        CHECK(marks[(i / side / 16) * 12 + i % side / 16] == 2);
    }
    CHECK(tracks(0, 1) == 0 && tracks(0, 0, 6.) == 0);
    low_fog_grids[0][2][3] = 0x8000;
    low_fog_grids[0][3][3] = 0x8000;
    CHECK(tracks() == 0);
    low_fog_grids[0][2][3] = low_fog_grids[0][3][3] = 0x8001;
    reset();
    capture();
    body.element.x -= 38;
    capture();
    CHECK(tracks() == 0); // No trail across a teleport.
    heavy.mass = 1;
    body.element.x += 12;
    capture();
    CHECK(tracks() == 0);
    heavy.mass = 10;
    reset();
    teams()[0].unit_heads_by_category[3] = nullptr;
    unit.category = 1;
    teams()[0].unit_heads_by_category[1] = &unit;
    unit.tile_x = 6;
    body.element.x = 143;
    CHECK(capture().battlefield.empty());
    body.element.x += 3;
    overlay = capture();
    CHECK(overlay.battlefield.size() == 3 && rings(overlay) == 1);
    CHECK(overlay.battlefield[1].y < overlay.battlefield[0].y && overlay.battlefield[2].y > overlay.battlefield[0].y);
    for (const auto& crest : overlay.battlefield) {
        CHECK(crest.water_only && !crest.additive && crest.b > crest.r);
    }
    CHECK(tracks() == 0);

    reset();
    std::array<DISPLAY_ELEMENT, 18> vehicle_sprites{};
    std::array<PART, 18> vehicle_parts{};
    std::array<UNIT, 18> vehicles{};
    for (std::size_t i = 0; i < vehicles.size(); ++i) {
        vehicle_sprites[i] = body.element;
        vehicle_parts[i].element = &vehicle_sprites[i];
        vehicles[i] = unit;
        vehicles[i].id = static_cast<int>(i + 1);
        vehicles[i].primary_part = &vehicle_parts[i];
        vehicles[i].next = i + 1 < vehicles.size() ? &vehicles[i + 1] : nullptr;
    }
    teams()[0].unit_heads_by_category[1] = vehicles.data();
    CHECK(capture().battlefield.empty());
    for (auto& element : vehicle_sprites) element.x += 3;
    CHECK(rings(capture()) == 16);
    low_fog_grids[0][2][6] = 0x8000;
    CHECK(capture().battlefield.empty());
    low_fog_grids[0][2][6] = 0x8001;
    teams()[0].unit_heads_by_category[1] = &unit;

    // Exercise the real transport path, including a stopped transfer and a
    // hostile vehicle. The only rendered change is a successful local transfer.
    BuildingSprite dock_sprite{98, 67, 42, 42, 21, 21};
    Sortdisp_TurnOn(&dock_sprite.element);
    BUILDING_TYPE depot_type{};
    BUILDING depot{};
    depot.type = &depot_type;
    depot.overlays[1] = &dock_sprite.overlay;
    depot.hp = 100;
    heavy.load_angle = heavy.unload_angle = -1;
    for (int resource : {0, 1}) {
        reset();
        auto& store = depot_type.resources[resource];
        store.generation = 1;
        store.supplied = -1;
        store.capacity = 100;
        auto& rates = heavy.resource_transport[resource];
        rates[0] = rates[1] = rates[2] = 10;
        CHECK(Units_UnitTransportActions(&unit, &depot));
        CHECK(capture().battlefield.empty());
        depot.resources[resource].stored = 10;
        CHECK(Units_UnitTransportActions(&unit, &depot));
        CHECK(unit.detection_state[resource] == 10 && depot.resources[resource].stored == 0);
        const auto loading = capture().battlefield;
        CHECK(loading.size() >= 2 && loading[0].additive && loading[0].strict_fog && loading[0].x < 140.f);
        CHECK(resource == 0 ? loading[0].b > loading[0].g : loading[0].g > loading[0].b);
        low_fog_grids[0][2][5] = 0x8000;
        CHECK(capture().battlefield.empty());
        low_fog_grids[0][2][5] = 0x8001;
        reset();
        store.generation = 0;
        depot.operational_flags = 0;
        CHECK(!Units_UnitTransportActions(&unit, &depot));
        CHECK(capture().battlefield.empty() && unit.detection_state[resource] == 10);
        depot.operational_flags = 1;
        auto& collected = teams()[0].resources_collected[resource];
        const int before = collected;
        CHECK(Units_UnitTransportActions(&unit, &depot));
        CHECK(unit.detection_state[resource] == 0 && depot.resources[resource].stored == 10 && collected == before + 10);
        visuals::begin_sprites(bitmap, clip, 0);
        constexpr std::uint8_t truck_pixel[]{0, 1, 7};
        visuals::record_sprite(&body.element, 146, 67, truck_pixel, 1, 1);
        const auto unloading = capture().battlefield;
        CHECK(unloading.size() >= 2 && unloading[0].x > 145.f);
        CHECK(std::ranges::all_of(unloading, [](const auto& effect) {
            return effect.sprite_depth == video_gl::foundation_depth && effect.strict_fog;
        }));
        collected = before;
        reset();
        unit.team = 1;
        notify_transfer(unit, depot, resource, false);
        CHECK(capture().battlefield.empty());
        unit.team = 0;
        rates[0] = rates[1] = rates[2] = 0;
    }

    reset();
    using Effect = video_gl::BlastQuad;
    {
        const auto classes = damage_classes;
        const auto old_hp = g_unit_initialization_state;
        Region_Init();
        Damage_Init();
        char armor[] = "Hull";
        const int offense = Damage_AddOffensiveClass(0);
        const int defense = Damage_AddDefensiveClass(armor, 100, 0, 0);
        Damage_AddDefenseToOffenseCat(defense, 0, 100, 0, 0);
        UNIT patient = unit;
        UNIT_TYPE patient_type = heavy;
        PART hull_part = part;
        PART_TYPE patient_hull{};
        hull_part.type = &patient_hull;
        patient.primary_part = &hull_part;
        patient.type = &patient_type;
        patient_type.defense = static_cast<std::int8_t>(defense);
        patient_type.damage_scale = 100;
        patient.flags = 2U;
        patient.pixel_x = 144;
        patient.pixel_y = 48;
        patient.hp = 80;
        teams()[0].unit_heads_by_category[1] = &patient;
        WEAPON_TYPE tool{};
        tool.ground = 1;
        tool.alternate_damage = -10;
        std::snprintf(tool.name, sizeof(tool.name), "MechanicRepair");
        PROJECTILE treatment{};
        treatment.type = &tool;
        treatment.offense.category = offense;
        treatment.impact_x = 144.f;
        treatment.impact_y = 48.f;
        Target_Setup(&treatment.target, 2, &patient, nullptr, 0, 0);
        Weapon_ProcessHit(&treatment);
        overlay = capture();
        CHECK(patient.hp == 90 && overlay.abilities.size() == 1 && overlay.abilities[0].kind == Effect::Repair);
        patient_type.flags |= 0x400U;
        std::snprintf(tool.name, sizeof(tool.name), "MedicHeal");
        Weapon_ProcessHit(&treatment);
        overlay = capture();
        CHECK(patient.hp == 100 && overlay.abilities.size() == 1 && overlay.abilities[0].kind == Effect::Heal);
        reset();
        Weapon_ProcessHit(&treatment);
        CHECK(capture().abilities.empty()); // No flash when the patient is already healthy.
        tool.alternate_damage = 0;
        tool.reject_field_10C = 1;
        tool.knockback_duration = 100;
        std::snprintf(tool.name, sizeof(tool.name), "AmperAmp");
        Weapon_ProcessHit(&treatment);
        overlay = capture();
        CHECK(patient.action_state[3] && overlay.abilities.size() == 1 && overlay.abilities[0].kind == Effect::Boost);
        reset();
        Weapon_ProcessHit(&treatment);
        CHECK(capture().abilities.empty());
        teams()[0].unit_heads_by_category[1] = &unit;
        Damage_Close();
        Region_Shutdown();
        damage_classes = classes;
        g_unit_initialization_state = old_hp;
    }
    heavy.flags |= 0x400U;
    notify_support(unit, false);
    notify_support(unit, false);
    overlay = capture();
    CHECK(overlay.abilities.size() == 1 && overlay.abilities.front().kind == Effect::Heal);
    const float heal_x = overlay.abilities.front().x;
    body.element.x += 4;
    overlay = capture(0., 11);
    CHECK(overlay.abilities.size() == 1 && overlay.abilities.front().x == heal_x - 7.f);
    body.element.x -= 4;
    notify_support(unit, true);
    overlay = capture();
    CHECK(overlay.abilities.size() == 1 && overlay.abilities.front().kind == Effect::Boost);
    heavy.flags &= ~0x400U;
    notify_support(unit, false);
    overlay = capture();
    CHECK(overlay.abilities.size() == 1 && overlay.abilities.front().kind == Effect::Repair);
    low_fog_grids[0][2][6] = 0x8000;
    CHECK(capture().abilities.empty());
    notify_support(unit, false);
    low_fog_grids[0][2][6] = 0x8001;
    CHECK(capture().abilities.empty());
    notify_support(unit, false);
    ++unit.id;
    CHECK(capture().abilities.empty());
    --unit.id;
    notify_support(unit, false);
    Sortdisp_UpdateRenderType(&body.element, 7);
    CHECK(capture().abilities.empty());
    Sortdisp_UpdateRenderType(&body.element, 0);
    CHECK(capture().abilities.empty());

    reset();
    PhaseEff_Add(&unit);
    overlay = capture();
    CHECK(overlay.lights.size() == 1 && overlay.battlefield.size() >= 4 && overlay.battlefield.size() <= 6);
    CHECK(overlay.abilities.size() == 1 && overlay.abilities[0].kind == video_gl::BlastQuad::ElectricArc &&
          overlay.abilities[0].radius_x == 36.f);
    PhaseEff_Delete(unit.id);
    notify_emp(unit);
    overlay = capture();
    CHECK(rings(overlay) == 1 && overlay.abilities.size() == 2 && overlay.abilities[1].radius_x == 55.f);
#ifndef DARKREIGN_PORTMASTER
    CHECK(overlay.screen_pulse.kind == 1.f && overlay.screen_pulse.strength == .85f);
#endif
    BUILDING power_plant{};
    power_plant.overlays[1] = &body.overlay;
    notify_power_spike(power_plant);
    overlay = capture();
    CHECK(rings(overlay) == 2 && overlay.abilities.size() == 3 && overlay.abilities[2].radius_x == 63.f);
#ifndef DARKREIGN_PORTMASTER
    CHECK(overlay.screen_pulse.kind == 1.f && overlay.screen_pulse.strength == .85f);
#endif
    CHECK(VORTEX_ApplyArchive({}));
    projectile.x = projectile.y = 96.f;
    VORTEX_Create(&projectile);
    overlay = capture();
    CHECK(overlay.lights.size() == 5 && rings(overlay) == 3 && overlay.battlefield.size() >= 22);
    CHECK(overlay.blasts.size() == 1 && overlay.blasts[0].kind == video_gl::BlastQuad::VortexShockwave);
#ifndef DARKREIGN_PORTMASTER
    CHECK(overlay.screen_pulse.kind == 1.f && overlay.screen_pulse.strength == 1.f &&
          overlay.screen_pulse.u == .5f && overlay.screen_pulse.v == .5f);
#endif
    CHECK(overlay.abilities.size() == 4 && overlay.abilities[0].kind == video_gl::BlastQuad::VortexLens &&
          std::abs(overlay.abilities[0].x - 96.f) <= 1.f && std::abs(overlay.abilities[0].y - 96.f) <= 1.f);
    const Point eye{overlay.abilities[0].x, overlay.abilities[0].y};
    CHECK(std::ranges::any_of(overlay.lights, [&](const auto& light) {
        return light.x == eye.x && light.y == eye.y && light.strict_fog &&
               light.g == .87f && light.b == 1.f && light.intensity > .65f;
    }));
#ifdef DARKREIGN_PORTMASTER
    CHECK(overlay.vortex_lightning.size() == 6);
#else
    CHECK(overlay.vortex_lightning.size() == 10);
#endif
    const auto trunk = overlay.vortex_lightning[0].vertices;
    CHECK(trunk.size() == 34 && trunk.front().y <= eye.y - 260.f && trunk.front().y <= -24.f);
    CHECK(trunk.back().x == eye.x && trunk.back().y == eye.y);
    bool jagged = false;
    for (std::size_t i = 2; i < trunk.size() - 2; i += 2) {
        const auto before = trunk[i - 2], joint = trunk[i], after = trunk[i + 2];
        jagged |= std::abs((joint.x - before.x) * (after.y - joint.y) -
                           (joint.y - before.y) * (after.x - joint.x)) > 20.f;
    }
    CHECK(jagged);
    for (std::size_t i = 0; i < overlay.vortex_lightning.size(); i += 2) {
        const auto& sheath = overlay.vortex_lightning[i];
        const auto& core = overlay.vortex_lightning[i + 1];
        CHECK(sheath.additive && core.additive && !sheath.strict_fog && !core.strict_fog);
        CHECK(sheath.vertices.size() == core.vertices.size());
        const auto outer = sheath.vertices.front(), inner = core.vertices.front();
        CHECK(outer.x == inner.x && outer.y == inner.y && outer.alpha < inner.alpha && outer.r < inner.r);
        const auto half_width = [](const auto& vertex) { return std::hypot(vertex.offset_x, vertex.offset_y); };
        CHECK(std::abs(half_width(outer) - (i == 0 ? 4.2f : 3.4f)) < .01f);
        CHECK(std::abs(half_width(inner) - (i == 0 ? .95f : .75f)) < .01f);
        if (i == 0) {
            CHECK(std::abs(half_width(sheath.vertices.back()) - 6.5f) < .01f);
            CHECK(std::abs(half_width(core.vertices.back()) - 1.45f) < .01f);
        }
        if (i > 0) {
            CHECK(std::ranges::any_of(trunk, [&](const auto& joint) { return joint.x == outer.x && joint.y == outer.y; }));
            CHECK(sheath.vertices.back().y > outer.y && sheath.vertices.back().alpha == 0.f &&
                  core.vertices.back().offset_x == 0.f && core.vertices.back().offset_y == 0.f);
        }
    }
    CHECK(std::ranges::all_of(overlay.battlefield, &video_gl::LightQuad::additive));
    CHECK(!wildlife::active_waves().empty() && wildlife::active_waves()[0].origin.x == 96.f);
    for (int i = 0; i < 12; ++i) notify_vortex(96.f, 96.f);
    CHECK(capture().blasts.size() == 13);

    reset();
    auto* previous_projectiles = projectile_head_storage;
    projectile_head_storage = &projectile;
    const auto corner = static_cast<int>(96.f - original_data::vortex_center);
    VortexSaveState lightning_state{0, {{projectile.id, corner, corner, 100, 0.f, 1.f, 0.f, 1.f}}};
    CHECK(VORTEX_ApplyArchive(lightning_state));
    auto& eye_fog = low_fog_grids[0][static_cast<int>(eye.y) / 24][static_cast<int>(eye.x) / 24];
    eye_fog = 0x8000;
    overlay = capture();
    CHECK(overlay.vortex_lightning.empty() && overlay.lights.empty());
    eye_fog = 0x8001;
    reset();
    overlay = capture(); // A visible peak-phase vortex can strike without an opening notification.
    CHECK(!overlay.vortex_lightning.empty() && overlay.lights.size() == 1 && rings(overlay) == 1);
    const auto peak_tip = overlay.vortex_lightning.front().vertices.back();
    CHECK(std::abs(peak_tip.x - eye.x) <= 5.f && std::abs(peak_tip.y - eye.y) <= 5.f);
    {
        // Let the actual vortex damage loop hit a unit off center. An
        // unaffected target in the radius must not attract a strike.
        const auto classes = damage_classes;
        const auto old_hp = g_unit_initialization_state;
        const auto previous_type = heavy;
        const auto previous_unit = unit;
        const auto old_gun = gun;
        Region_Init();
        Damage_Init();
        char armor[] = "Hull";
        gun.offense.category = Damage_AddOffensiveClass(0);
        heavy.defense = static_cast<std::int8_t>(Damage_AddDefensiveClass(armor, 100, 0, 0));
        Damage_AddDefenseToOffenseCat(heavy.defense, 0, 100, 0, 0);
        heavy.damage_scale = 100;
        unit.map_level = 1;
        unit.flags = 2U;
        unit.hp = 100;
        unit.tile_x = 6;
        unit.tile_y = 2;
        gun.ground = 1;
        gun.offense.base = 0;
        auto& occupant = map_rows()[2][6].unit_head;
        CHECK(!occupant);
        occupant = &unit;
        reset();
        VORTEX_UpdateDamage();
        overlay = capture();
        CHECK(unit.hp == 100 && !overlay.vortex_lightning.empty());
        CHECK(std::abs(overlay.vortex_lightning.front().vertices.back().x - eye.x) <= 5.f);
        reset();
        gun.offense.base = 4;
        VORTEX_UpdateDamage();
        overlay = capture();
        CHECK(unit.hp == 96 && !overlay.vortex_lightning.empty());
        const auto bolt = overlay.vortex_lightning.front().vertices;
        const auto tip = bolt.back(), sky = bolt.front();
        CHECK(tip.x == heal_x && std::abs(tip.x - eye.x) > 24.f);
        CHECK(std::ranges::any_of(overlay.battlefield, [&](const auto& flare) {
            return flare.additive && flare.x == tip.x && flare.y == tip.y;
        }));
        body.element.x += 6;
        overlay = capture();
        CHECK(!overlay.vortex_lightning.empty());
        const auto moved = overlay.vortex_lightning.front().vertices;
        CHECK(moved.front().x == sky.x && moved.front().y == sky.y && moved.back().x == tip.x + 6.f);
        const auto fork_root = overlay.vortex_lightning[2].vertices.front();
        CHECK(std::ranges::any_of(moved, [&](const auto& p) { return p.x == fork_root.x && p.y == fork_root.y; }));
        body.element.x -= 6;
        low_fog_grids[0][2][6] = 0x8000;
        CHECK(capture().vortex_lightning.empty());
        low_fog_grids[0][2][6] = 0x8001;
        occupant = nullptr;
        unit = previous_unit;
        heavy = previous_type;
        gun = old_gun;
        Damage_Close();
        Region_Shutdown();
        damage_classes = classes;
        g_unit_initialization_state = old_hp;

        reset();
        depot.id = 291;
        building_head() = &depot;
        notify_vortex_hit(projectile.id + 1, depot);
        overlay = capture();
        CHECK(!overlay.vortex_lightning.empty() && std::abs(overlay.vortex_lightning.front().vertices.back().y - eye.y) <= 5.f);
        reset();
        notify_vortex_hit(projectile.id, depot);
        overlay = capture();
        CHECK(!overlay.vortex_lightning.empty() && overlay.vortex_lightning.front().vertices.back().y == 67.f);
        ++depot.id;
        CHECK(capture().vortex_lightning.empty());
        building_head() = nullptr;
        reset();
        CHECK(!capture().vortex_lightning.empty());
    }
    lightning_state.entries.front().remaining = 28;
    CHECK(VORTEX_ApplyArchive(lightning_state));
    CHECK(!capture().vortex_lightning.empty()); // An active bolt is allowed to decay.
    std::this_thread::sleep_for(std::chrono::milliseconds(335));
    overlay = capture();
    CHECK(overlay.vortex_lightning.empty() && overlay.lights.empty());
    VORTEX_Done();
    CHECK(std::ranges::none_of(capture().abilities, [](const auto& quad) {
        return quad.kind == video_gl::BlastQuad::VortexLens;
    }));

    reset();
    const auto fixed = [](std::uint32_t value) { return value << 8; };
    ShockWaveSaveState shock_state{{{projectile.id, 0., fixed(3), fixed(75), fixed(80), 90 << 8,
                                    fixed(3), 0, 20, 3,
                                    {{fixed(42), fixed(74), 0, 0}, {fixed(96), fixed(92), 0, 1},
                                     {fixed(130), fixed(83), 0, -1}, {fixed(67), fixed(100), 0, 2}}}}};
    CHECK(Swaves_ApplyArchive(shock_state));
    ShockWaveVisual wave{};
    CHECK(Swaves_CollectVisuals(&wave, 1) == 1 && wave.id == projectile.id && wave.remaining == (90 << 8));
    CHECK(wave.center_x == 75.f && wave.center_y == 80.f && wave.node_count == 2);
    CHECK(wave.nodes[0].index == 0 && wave.nodes[0].x == 42.f && wave.nodes[0].y == 74.f);
    CHECK(wave.nodes[1].index == 1 && wave.nodes[1].x == 96.f && wave.nodes[1].y == 92.f);
    auto& left_fog = low_fog_grids[0][3][1];
    auto& right_fog = low_fog_grids[0][3][4];
    left_fog = right_fog = 0x8000;
    overlay = capture();
    CHECK(overlay.vortex_lightning.empty() && overlay.lights.empty() && overlay.seismic_fronts.empty() &&
          overlay.earth_particles.empty());
    left_fog = right_fog = 0x8001;

    overlay = capture();
    CHECK(overlay.vortex_lightning.empty() && overlay.lights.empty());
    CHECK(overlay.fractures.size() == 2);
    CHECK(overlay.seismic_fronts.size() == 1);
    CHECK(overlay.earth_particles.size() == 2); // One clod immediately, smaller chips follow.
    CHECK(overlay.fractures.front().x == 42.f && overlay.fractures.front().y == 74.f);
    CHECK(overlay.fractures.back().x == 96.f && overlay.fractures.back().y == 92.f);
    CHECK(overlay.fractures.front().dx == 1.f && overlay.fractures.front().dy == 0.f);
    const auto first_break = overlay.fractures.front();
    auto& nodes = shock_state.waves.front().nodes;
    nodes[0].x += fixed(22);
    const auto alternate = nodes[1];
    nodes[1].x = fixed(130); // Land filtering compacts the snapshot, not the native node IDs.
    CHECK(Swaves_ApplyArchive(shock_state));
    CHECK(Swaves_CollectVisuals(&wave, 1) == 1 && wave.node_count == 1 && wave.nodes[0].index == 0);
    overlay = capture();
    CHECK(overlay.vortex_lightning.empty() && overlay.fractures.size() == 3);
    CHECK(overlay.fractures.front().x == first_break.x && overlay.fractures.front().seed == first_break.seed);
    CHECK(overlay.fractures.back().x == 64.f && overlay.fractures.back().y == 74.f);
    CHECK(overlay.seismic_fronts.size() == 1 && overlay.seismic_fronts[0].x == 64.f);
    CHECK(capture().fractures.size() == 3); // Repainting cannot open another crack.
    right_fog = 0x8000;
    CHECK(capture().fractures.size() == 2); // The old scar also respects fog.
    right_fog = 0x8001;
    nodes[1] = alternate;
    shock_state.waves.front().remaining = 0;
    CHECK(Swaves_ApplyArchive(shock_state));
    overlay = capture();
    CHECK(overlay.vortex_lightning.empty() && overlay.fractures.size() == 3);
    CHECK(overlay.seismic_fronts.empty()); // The crest stops immediately. The scars fade in place.

    reset();
    shock_state.waves.front().remaining = 90 << 8;
    shock_state.waves.front().active_nodes = 5;
    nodes = {{fixed(58), fixed(70), 0, 0}, {fixed(66), fixed(90), 0, 1},
             {fixed(92), fixed(92), 0, 2}, {fixed(105), fixed(102), 0, 3}, {fixed(116), fixed(114), 0, 4}};
    CHECK(Swaves_ApplyArchive(shock_state));
    const auto shake_length = [] {
        const auto offset = presentation_shake();
        return std::hypot(offset.x, offset.y);
    };
    capture(0., 117); // One node is just outside the viewport; it still cannot cause a quake.
    std::this_thread::sleep_for(std::chrono::milliseconds(35));
    CHECK(capture(0., 117).blasts.empty() && shake_length() == 0.f);
    for (const auto& node : nodes)
        low_fog_grids[0][(node.y >> 8) / 24][(node.x >> 8) / 24] = 0;
    capture();
    std::this_thread::sleep_for(std::chrono::milliseconds(35));
    overlay = capture();
    CHECK(overlay.blasts.empty() && overlay.battlefield.empty() && overlay.fractures.empty() &&
          overlay.seismic_fronts.empty() && shake_length() == 0.f);
    for (const auto& node : nodes)
        low_fog_grids[0][(node.y >> 8) / 24][(node.x >> 8) / 24] = 0x8001;

    reset();
    low_fog_grids[0][3][3] = 0;
    CHECK(capture().seismic_fronts.size() == 2); // Hidden middle lane splits the front.
    low_fog_grids[0][3][3] = 0x8001;
    reset();
    overlay = capture();
    CHECK(overlay.seismic_fronts.size() == 1 && overlay.earth_particles.size() == 5);
    const auto clod = overlay.earth_particles.front();
    CHECK(shake_length() == 0.f); // The first visible frame starts from rest.
    float quake_peak = 0.f;
    int rumbling_frames = 0;
    std::size_t max_refractions = 0, max_dust = 0, max_pieces = 0;
    bool rose = false, landed = false;
    const auto at_node = [&](float x, float y, float lateral, float rise) {
        return std::ranges::any_of(nodes, [&](const auto& node) {
            const float dx = x - static_cast<float>(node.x >> 8);
            const float dy = static_cast<float>(node.y >> 8) - y;
            return std::abs(dx) <= lateral && dy >= 0.f && dy <= rise;
        });
    };
    for (int i = 0; i < 17; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        if (i == 3)
            for (int blast_index = 0; blast_index < 4; ++blast_index)
                wildlife::notify_heavy_blast(96, 96, .95f, 115.f, true);
        overlay = capture();
        CHECK(overlay.vortex_lightning.empty() && overlay.fractures.size() == 5);
        max_pieces = std::max(max_pieces, overlay.earth_particles.size());
        landed |= std::ranges::any_of(overlay.earth_particles, &video_gl::EarthParticle::dust);
        if (!overlay.earth_particles.empty()) {
            const auto& piece = overlay.earth_particles.front();
            rose |= !piece.dust && piece.y < clod.y - 5.f && piece.angle != clod.angle;
        }
        const float amplitude = shake_length();
        CHECK(amplitude <= shake_cap + .001f);
        if (i >= 5) rumbling_frames += amplitude > .08f;
        quake_peak = std::max(amplitude, quake_peak);
        for (const auto& quad : overlay.blasts) {
            CHECK(quad.kind == video_gl::BlastQuad::Shockwave && at_node(quad.x, quad.y, 0.f, 0.f));
            CHECK(quad.radius_x >= 12.f && quad.radius_x <= 88.f && quad.intensity >= .65f && quad.intensity <= .85f);
        }
        std::size_t dust = 0;
        for (const auto& puff : overlay.battlefield) {
            if (puff.additive) continue;
            ++dust;
            CHECK(at_node(puff.x, puff.y, 6.7f, 10.f) && puff.radius >= 3.5f && puff.radius <= 9.f);
        }
        max_refractions = std::max(max_refractions, overlay.blasts.size());
        max_dust = std::max(max_dust, dust);
    }
    CHECK(rumbling_frames >= 10 && quake_peak >= .9f);
    CHECK(max_refractions >= 2 && max_dust >= 3 && max_pieces == 15 && rose);
    CHECK(std::ranges::any_of(wildlife::active_waves(), [&](const auto& tremor) {
        return tremor.radius == 135.f && at_node(tremor.origin.x, tremor.origin.y, 0.f, 0.f);
    }));

    shock_state.waves.front().remaining = 0;
    CHECK(Swaves_ApplyArchive(shock_state));
    capture();
    CHECK(shake_length() > 0.f);
    float early_decay = 0.f, late_decay = 0.f;
    for (int i = 0; i < 23; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        overlay = capture();
        landed |= std::ranges::any_of(overlay.earth_particles, &video_gl::EarthParticle::dust);
        const float amplitude = shake_length();
        if (i < 4) early_decay = std::max(early_decay, amplitude);
        if (i >= 13) late_decay = std::max(late_decay, amplitude);
    }
    CHECK(early_decay > late_decay + .15f && late_decay < .16f && shake_length() == 0.f);
    CHECK(overlay.blasts.empty() && overlay.battlefield.empty() && landed && overlay.earth_particles.empty());
    Swaves_ClearArchiveState();
    projectile_head_storage = previous_projectiles;

    teams()[0].unit_heads_by_category[1] = nullptr;
    SetEnhancedVisuals(false);
    Build_DeAllocUnused();
    Effects_FreeOvlEffects();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    map_width() = map_height() = 0;
    g_viewing_team = previous_team;
    fog_visibility_enabled = previous_fog;
    fog_shroud_enabled = previous_shroud;
    tactics_settings.sound_effect_radius = previous_sound_radius;
    map_clip_rectangle = previous_clip;
    view_tile_coordinates = previous_view;
    view_subtile_offset = previous_offset;
    CHECK(random_sync_seed() == sync_seed && random_non_sync_seed() == client_seed);
}

void check_building_assembly() {
    constexpr int tiles = 8, side = tiles * 24;
    constexpr GRAPH_CLIP_RECT clip{0, 0, side, side};
    std::array<std::uint8_t, side * side> pixels{};
    TILE_BITMAP bitmap{pixels.data(), 0, side, side};
    use_gray_palette();
    const auto previous_fog = fog_visibility_enabled, previous_shroud = fog_shroud_enabled;
    map_width() = map_height() = tiles;
    Fog_Init(0, "", 1, 1);
    for (int y = 0; y < tiles; ++y) std::fill_n(low_fog_grids[0][y], tiles, std::uint16_t{0x8001U});
    const auto sync_seed = random_sync_seed(), client_seed = random_non_sync_seed();
    SetEnhancedVisuals(true);

    OVERLAY_EFFECT footprint{};
    footprint.width = footprint.height = 2;
    BUILDING_TYPE type{};
    type.footprint = &footprint;
    BuildingSprite secondary{48, 48, 48, 48, 5, 6}, body{58, 54, 50, 62, 17, 11};
    constexpr float left = 41.f, top = 43.f, right = 91.f, bottom = 105.f;
    constexpr float center_x = 66.f, center_y = 74.f;
    BUILDING building{};
    building.type = &type;
    building.overlays[0] = &secondary.overlay;
    building.overlays[1] = &body.overlay;
    building.team = 1; // Visible enemy: visibility, not ownership, gates the effects.
    building.tile_x = building.tile_y = 2;
    building.category = 2;
    building.hp = 80;
    building_head() = &building;
    std::span<const video_gl::BlastQuad> sweeps;
    std::span<const video_gl::LightQuad> torches;
    const auto frame = [&](double now) {
        pixels.fill(0);
        atmosphere::draw_assembly(bitmap, clip, nullptr, 0, 0, 0, now);
        visuals::record_sky(clip, 0, 0, side, side, now);
        visuals::record_gameplay(0);
        visuals::capture_world(bitmap, clip);
        const auto overlay = visuals::prepare_overlay(pixels.data(), side, side, side);
        sweeps = overlay.abilities;
        torches = overlay.battlefield;
        return overlay.lights;
    };
    const auto check_spark_bounds = [&](const atmosphere::WeldingSpark& spark) {
        CHECK(spark.origin.x >= left && spark.origin.x < right && spark.origin.y >= top && spark.origin.y < bottom);
        CHECK(spark.emitter.x == center_x && spark.emitter.y == center_y);
    };
    CHECK(frame(10.).empty());
    const auto burst = atmosphere::welding_sparks();
    CHECK(burst.size() >= 2 && burst.size() <= 4);
    CHECK(torches.size() == 2 && torches[0].b > torches[0].r && torches[0].radius > torches[1].radius);
    CHECK(torches[0].additive && torches[0].strict_fog);
    const float flash_strength = torches[1].intensity;
    CHECK(std::ranges::any_of(pixels, [](auto index) { return index > 100; }));
    for (const auto& spark : burst) {
        check_spark_bounds(spark);
        CHECK(spark.origin.x == torches[0].x && spark.origin.y == torches[0].y);
        CHECK(spark.duration >= .25 && spark.duration <= .45);
        const auto start = atmosphere::welding_spark_pose(spark, 10.);
        const auto up = atmosphere::welding_spark_pose(spark, 10.1);
        const auto falling = atmosphere::welding_spark_pose(spark, 10.24);
        CHECK(start && up && falling && !atmosphere::welding_spark_pose(spark, 10.46));
        CHECK(start->center.y > up->center.y &&
              (falling->center.y - up->center.y) / .14f > (up->center.y - start->center.y) / .1f);
        CHECK(start->g > up->g && up->opacity > falling->opacity && start->size == 2 && falling->size == 1);
    }
    frame(10.08);
    CHECK(torches.size() == 2 && torches[1].intensity < flash_strength * .3f);
    frame(10.17);
    CHECK(torches.empty() && !atmosphere::welding_sparks().empty());

    building.category = 0;
    auto lights = frame(10.5);
    CHECK(sweeps.size() == 1 && sweeps.front().kind == video_gl::BlastQuad::Construction);
    CHECK(sweeps.front().x == center_x && sweeps.front().y == center_y &&
          sweeps.front().radius_x == 25.f && sweeps.front().radius_y == 31.f);
    CHECK(atmosphere::welding_sparks().empty());
    CHECK(lights.size() == 1 && lights[0].x == center_x && lights[0].y == center_y &&
          lights[0].radius == bottom - top);
    CHECK(lights[0].r == 1.f && lights[0].g == .92f && lights[0].b == .72f && lights[0].intensity == .55f);
    lights = frame(10.6);
    CHECK(lights.size() == 1 && lights[0].intensity < .55f);
    CHECK(frame(10.86).empty()); // Still idle; no second flash.
    CHECK(sweeps.size() == 1 && std::abs(sweeps.front().age - .5f) < .001f);

    building.repairing = 1;
    CHECK(frame(11.).empty() && atmosphere::welding_sparks().size() >= 2);
    CHECK(torches.size() == 2 && torches[0].r > torches[0].b);
    for (const auto& spark : atmosphere::welding_sparks()) check_spark_bounds(spark);
    building.repairing = 0;
    CHECK(frame(11.5).empty() && atmosphere::welding_sparks().empty());
    CHECK(sweeps.empty());

    // One painted pixel in otherwise transparent padding. Welds must land on it.
    std::array<std::uint8_t, 65> rle{};
    rle.fill(50);
    rle[16] = 9;
    rle[17] = 1;
    rle[18] = 7;
    rle[19] = 40;
    body.sprite.pixels = rle.data();
    building.category = 7;
    CHECK(frame(12.).empty() && frame(12.32).empty());
    CHECK(torches.size() == 2 && torches[0].x == left + 9.5f && torches[0].y == top + 16.5f);
    body.sprite.pixels = nullptr;
    building.category = 0;
    lights = frame(13.4);
    CHECK(sweeps.size() == 1 && sweeps.front().kind == video_gl::BlastQuad::Upgrade);
    CHECK(lights.size() == 1 && lights[0].r == .55f && lights[0].b == 1.f &&
          lights[0].intensity == .55f && lights[0].x == center_x && lights[0].y == center_y &&
          lights[0].radius == bottom - top);
    lights = frame(13.5);
    CHECK(lights.size() == 1 && lights[0].intensity < .55f);
    CHECK(frame(13.76).empty());

    auto& visibility = low_fog_grids[0][static_cast<int>(center_y) / 24][static_cast<int>(center_x) / 24];
    for (const auto& [category, fog] : {std::pair{5, 0x8000}, std::pair{7, 0}}) {
        const double now = category == 5 ? 15. : 17.;
        visibility = static_cast<std::uint16_t>(fog);
        building.category = category;
        CHECK(frame(now).empty() && atmosphere::welding_sparks().empty());
        CHECK(frame(now + .5).empty());
        building.category = 0;
        CHECK(frame(now + .6).empty());
        visibility = 0x8001;
        CHECK(frame(now + .7).empty() && sweeps.empty()); // No replay of a hidden completion.
    }

    building.category = 2;
    frame(18.);
    CHECK(!atmosphere::welding_sparks().empty());
    visibility = 0x8000;
    CHECK(frame(18.05).empty() && std::ranges::all_of(pixels, [](auto index) { return index == 0; }));
    CHECK(torches.empty());
    visibility = 0x8001;
    building_head() = nullptr;
    frame(18.5);
    building.category = 0;
    building_head() = &building;
    CHECK(frame(18.6).empty()); // Removed actors leave no transition history.
    building.category = 13;
    frame(18.7);
    building.category = 0;
    CHECK(frame(18.8).empty() && sweeps.empty()); // Cancelled upgrade.
    building.category = 5;
    frame(18.9);
    // The sweep should just clear the roof, even with generous padding.
    std::vector<std::uint8_t> padded;
    for (int y = 0; y < 62; ++y) {
        if (y < 18 || y >= 50) {
            padded.push_back(50);
            continue;
        }
        padded.insert(padded.end(), {8, 30});
        padded.insert(padded.end(), 30, 7);
        padded.push_back(12);
    }
    body.sprite.pixels = padded.data();
    building.category = 0;
    CHECK(frame(19.).size() == 1 && sweeps.size() == 1 && sweeps.front().kind == video_gl::BlastQuad::Construction);
    CHECK(sweeps.front().x == 64.f && sweeps.front().y == 77.f &&
          sweeps.front().radius_x == 15.f && sweeps.front().radius_y == 16.f);
    body.sprite.pixels = nullptr;

    std::array<BUILDING, 26> construction{};
    for (std::size_t i = 0; i < construction.size(); ++i) {
        construction[i] = building;
        construction[i].category = 2;
        construction[i].next = i + 1 < construction.size() ? &construction[i + 1] : nullptr;
    }
    building_head() = construction.data();
    frame(20.);
    CHECK(atmosphere::welding_sparks().size() == atmosphere::welding_spark_capacity);
    CHECK(!torches.empty() && torches.size() <= atmosphere::welding_spark_capacity);
    foliage::clear_cache();
    CHECK(atmosphere::welding_sparks().empty());
    building.category = 0;
    building_head() = &building;
    CHECK(frame(20.1).empty());
    building.category = 2;
    frame(20.2);
    SetEnhancedVisuals(false);
    CHECK(frame(20.3).empty() && atmosphere::welding_sparks().empty());
    building.category = 0;
    SetEnhancedVisuals(true);
    CHECK(frame(20.4).empty()); // Re-enabling doesn't replay a completion from OFF mode.
    SetEnhancedVisuals(false);
    CHECK(random_sync_seed() == sync_seed && random_non_sync_seed() == client_seed);
    building_head() = nullptr;
    Fog_Done();
    map_width() = map_height() = 0;
    fog_visibility_enabled = previous_fog;
    fog_shroud_enabled = previous_shroud;
}

void check_projectile_glows() {
    using atmosphere::projectile_glow;
    using atmosphere::projectile_trail;
    using atmosphere::TrailKind;
    constexpr std::pair<std::string_view, std::string_view> physical[]{
        {"ArtilleryShell", "eofarpr0_animation"}, {"OutriderMissile", "eomispr1_animation"},
        {"SkirmishGun1", "eomispr4_animation"}, {"ModCannon", "generic_shell"}
    };
    for (const auto& [weapon, animation] : physical) CHECK(!projectile_glow(weapon, animation));
    constexpr std::pair<std::string_view, std::string_view> no_projectile_fx[]{
        {"NeutronAss", "EONCNPR0_animation"}, {"Unknown", "eoncnpr0_animation"},
        {"CycloneCannon", "eoncnpr0_animation"}, {"HunterGun", "eoncnpr0_animation"},
        {"RailGun", "eorgnpr5_animation"}, {"DoubleRailGun", "eorgnpr3_animation"},
        {"TripleRailGun", "eorgnpr2_animation"}, {"SniperRifle", "eorgnpr1_animation"},
        {"Radec", "eorgnpr1_animation"}, {"FixedLaserPlat", "eorgnpr3_animation"},
        {"LaserRifle", "eolaspr2_animation"}, {"LaserPistol", "eolaspr0_animation"},
        {"CivilianPistol", "eolaspr0_animation"}, {"PhaseTankCannon", "eolaspr4_animation"},
        {"LaserCannon", "eolaspr3_animation"}, {"GatLaser", "eolaspr3_animation"},
        {"FixedGroundToAirLaser", "eolaspr1_animation"}, {"GroundToAirLaser", "eoorbpr0_animation"},
        {"IMPFixedGroundToAirLaser", "eoorbpr0_animation"}, {"GatPlasma", "eoplspr1_animation"},
        {"PlasmaCannon", "eoplspr1_animation"}, {"PLASMACANNON", "custom_animation"},
        {"ElectroBlast", "eothnpr0_animation"}, {"GeminiFull", "eolgtpr2_animation"},
        {"GeminiHalf", "eolgtpr1_animation"}, {"FuryGun2", "eolaspr2_animation"},
        {"Unknown", "eochfpr0_animation"}, {"Unknown", "eorfgpr0_animation"},
        {"TemporalRift", ""}, {"SeismicWave", ""}, {"SelfDestruct1", ""},
        {"neutronass", "custom_animation"}, {"Unknown", "eorgnpr1_animation"},
        {"Unknown", "eolaspr1_animation"}, {"Unknown", "eoorbpr0_animation"}, {"Unknown", "eolgtpr1_animation"},
        {"TachyonCannon", "eotacpr0_animation"}, {"TACHYONCANNON", "eoplspr1_animation"}, {"Unknown", "EOTACPR1_animation"}
    };
    for (const auto& [weapon, animation] : no_projectile_fx) {
        CHECK(!projectile_glow(weapon, animation));
        CHECK(projectile_trail(weapon, animation) == TrailKind::None);
    }
    for (const auto weapon : {"Claws", "Contaminator", "mEdIcHeAl", "AmperAmp", "MechanicRepair",
                              "Chaff", "PolyAcid", "Shredder", "NoWeapon", "NoWeapon2", "SuicideNuke"})
        CHECK(!projectile_glow(weapon, "eothnpr0_animation"));

    const auto check = [&](std::string_view weapon, std::string_view animation, float r, float g, float b) {
        const auto glow = projectile_glow(weapon, animation);
        CHECK(glow && glow->r == r && glow->g == g && glow->b == b);
        CHECK(glow->radius >= 28.f && glow->radius <= 36.f);
        CHECK(glow->intensity >= .22f && glow->intensity <= .28f);
    };
    check("PlasmaRifle", "eoplspr0_animation", 1.f, .68f, .25f);
    check("FortressCannon", "eoskypr0_animation", 1.f, .68f, .25f);
    check("FuryGun1", "TWINT_ANIMATION", .30f, .78f, 1.f);
    check("TankHunterGun", "eothnpr0_animation", .30f, .78f, 1.f);
    for (const auto& [weapon, animation] : {std::pair{"IMPArtilleryShell", "eoiarpr0_animation"},
                                            std::pair{"HadesBomb", "eoiarpr1_animation"}}) {
        const auto fireball = projectile_glow(weapon, animation);
        CHECK(fireball && fireball->r == 1.f && fireball->g == .52f && fireball->b == .16f);
        CHECK(fireball->radius == 34.f && fireball->intensity == .22f);
    }
}

void check_projectile_trails() {
    using atmosphere::projectile_trail;
    using atmosphere::TrailKind;
    CHECK(projectile_trail("ArtilleryShell", "eofarpr0_animation") == TrailKind::Smoke);
    CHECK(projectile_trail("OutriderMissile", "EOMISPR1_animation") == TrailKind::Smoke);
    CHECK(projectile_trail("IMPArtilleryShell", "eoiarpr0_animation") == TrailKind::FierySmoke);
    CHECK(projectile_trail("PlasmaRifle", "eoplspr0_animation") == TrailKind::Energy);
    CHECK(projectile_trail("TachyonCannon", "eotacpr0_animation") == TrailKind::None);
    CHECK(projectile_trail("TACHYONCANNON", "generic_shell") == TrailKind::None);
    CHECK(projectile_trail("ModCannon", "EOTACPR1_animation") == TrailKind::None);
    CHECK(projectile_trail("ModCannon", "generic_shell") == TrailKind::Tracer);
    for (const auto weapon : {"Claws", "mEdIcHeAl", "MechanicRepair", "Chaff", "NoWeapon"})
        for (const auto anim : {"eothnpr0_animation", "eomispr0_animation", "generic_shell"})
            CHECK(projectile_trail(weapon, anim) == TrailKind::None);

    constexpr int tiles = 8, side = tiles * 24;
    constexpr GRAPH_CLIP_RECT clip{0, 0, side, side};
    std::array<std::uint8_t, side * side> pixels{};
    TILE_BITMAP bitmap{pixels.data(), 0, side, side};
    const auto previous_fog = fog_visibility_enabled, previous_shroud = fog_shroud_enabled;
    map_width() = map_height() = tiles;
    Fog_Init(0, "", 1, 1);
    for (int y = 0; y < tiles; ++y) std::fill_n(low_fog_grids[0][y], tiles, std::uint16_t{0x8001U});
    SetEnhancedVisuals(true);
    WEAPON_TYPE missile{};
    missile.kind = 1;
    missile.field_64 = 5.f;
    missile.travel_limit = 132.f;
    std::snprintf(missile.name, sizeof(missile.name), "OutriderMissile");
    ANIM animation{};
    std::snprintf(animation.name, sizeof(animation.name), "eomispr1_animation");
    DISPLAY_ELEMENT element{};
    element.y = 60;
    Sortdisp_TurnOn(&element);
    PROJECTILE projectile{};
    projectile.distance = 100.f;
    projectile.speed = 5.f;
    projectile.element = &element;
    projectile.type = &missile;
    projectile.animation.type = &animation;
    projectile_head_storage = &projectile;

    const auto capture = [&](double now, int x) {
        element.x = x;
        visuals::record_sky(clip, 0, 0, side, side, now);
        visuals::record_gameplay(0);
        visuals::capture_world(bitmap, clip);
        return visuals::prepare_overlay(pixels.data(), side, side, side);
    };
    const auto frame = [&](double now, int x) { return capture(now, x).trails; };
    CHECK(frame(10., 55).empty());
    const auto live = frame(10.1, 72);
    CHECK(live.size() == 1 && live[0].vertices.size() == 4 && !live[0].additive);
    const float head_alpha = live[0].vertices.back().alpha;
    projectile_head_storage = nullptr;
    const auto detaching = frame(10.3, 100);
    CHECK(detaching.size() == 1 && std::abs(detaching[0].vertices.back().x - 72.f) <= 1.01f);
    const float detached_alpha = detaching[0].vertices.back().alpha;
    CHECK(detached_alpha > 0.f && detached_alpha < head_alpha);
    const auto fading = frame(10.8, 100);
    CHECK(fading.size() == 1 && fading[0].vertices.back().alpha < detached_alpha);
    CHECK(frame(11.25, 100).empty());

    projectile_head_storage = &projectile;
    low_fog_grids[0][2][2] = 0;
    CHECK(frame(12., 50).empty() && frame(12.1, 60).empty());
    CHECK(frame(12.2, 75).empty()); // No ribbon attached to the previously shrouded samples.
    CHECK(frame(12.3, 81).size() == 1);
    foliage::clear_cache();
    CHECK(frame(13., 32).empty());
    CHECK(frame(13.1, 81).empty()); // Endpoints visible, but segment would cross shroud.
    CHECK(frame(13.2, 94).size() == 1);
    SetEnhancedVisuals(false);
    CHECK(frame(13.3, 100).empty());
    SetEnhancedVisuals(true);
    CHECK(frame(13.4, 105).empty()); // No retained trail across a settings change.
    missile.kind = 0;
    std::snprintf(missile.name, sizeof(missile.name), "PlasmaRifle");
    std::snprintf(animation.name, sizeof(animation.name), "eoplspr0_animation");
    CHECK(frame(14., 110).empty());
    const auto energy = frame(14.03, 127);
    CHECK(energy.size() == 1 && energy[0].additive);
    CHECK(energy[0].vertices.front().alpha == 0.f && energy[0].vertices.front().offset_y == 0.f);
    projectile_head_storage = nullptr;
    CHECK(frame(14.08, 140).size() == 1 && frame(14.18, 140).empty());

    projectile_head_storage = &projectile;
    std::snprintf(missile.name, sizeof(missile.name), "ModCannon");
    std::snprintf(animation.name, sizeof(animation.name), "generic_shell");
    CHECK(frame(15., 110).empty());
    CHECK(frame(15.02, 120).size() == 1);
    const auto tracer = frame(15.04, 130);
    CHECK(tracer.size() == 1 && tracer[0].additive && tracer[0].vertices.size() == 6);
    const auto streak = tracer[0].vertices;
    CHECK(streak.front().x == 110.f && streak.front().y == 60.f);
    CHECK(streak.front().alpha == 0.f && streak.front().offset_y == 0.f);
    CHECK(streak[2].x == 120.f && streak[2].y == 60.f);
    CHECK(streak[2].alpha > 0.f && streak[2].alpha < streak.back().alpha);
    CHECK(std::abs(std::abs(streak.back().offset_y) - .95f) < .001f && streak.back().alpha == .42f);
    CHECK(streak.back().r == 1.f && streak.back().g == .88f && streak.back().b == .62f);
    projectile_head_storage = nullptr;
    CHECK(frame(15.12, 130).size() == 1 && frame(15.126, 130).empty());

    projectile_head_storage = &projectile;
    std::snprintf(missile.name, sizeof(missile.name), "IMPArtilleryShell");
    std::snprintf(animation.name, sizeof(animation.name), "eoiarpr0_animation");
    CHECK(frame(16., 110).empty());
    const auto fiery = frame(16.216, 130);
    CHECK(fiery.size() == 1 && !fiery[0].additive);
    const auto soot = fiery[0].vertices.front(), ember = fiery[0].vertices.back();
    constexpr float age = .18f;
    CHECK(soot.r == .14f && soot.g == .12f && soot.b == .11f);
    CHECK(soot.alpha > .36f * (1.f - age) * (1.f - age));
    CHECK(std::hypot(soot.offset_x, soot.offset_y) > std::lerp(1.f, 2.75f, age));
    CHECK(ember.r == 1.f && ember.g == .52f && ember.b == .16f && ember.alpha == .54f);

    // Fill the pool in both orders: a tracer flood cannot displace special
    // trails, and special trails still get slots when the pool starts full.
    constexpr std::size_t capacity = 64, special_count = 3, total = capacity + special_count;
    ANIM trail_anims[4]{};
    constexpr const char* names[]{"eomispr1_animation", "eoiarpr0_animation", "eoplspr0_animation", "shell"};
    for (int i = 0; i < 4; ++i) std::snprintf(trail_anims[i].name, sizeof(trail_anims[i].name), "%s", names[i]);
    std::array<DISPLAY_ELEMENT, total> elements{};
    std::array<PROJECTILE, total> projectiles{};
    for (std::size_t i = 0; i < total; ++i) {
        elements[i].y = 80 + static_cast<int>(i);
        Sortdisp_TurnOn(&elements[i]);
        projectiles[i].type = &missile;
        projectiles[i].distance = 100.f;
        projectiles[i].animation.type = &trail_anims[std::min(i, special_count)];
        projectiles[i].element = &elements[i];
    }
    const auto link = [&](std::size_t first, std::size_t end) {
        projectile_head_storage = &projectiles[first];
        for (auto i = first; i < end; ++i)
            projectiles[i].next = i + 1 < end ? &projectiles[i + 1] : nullptr;
    };
    const auto pool_frame = [&](double now, int x) {
        for (auto& entry : elements) entry.x = x;
        return frame(now, x);
    };
    for (const bool tracers_first : {false, true}) {
        atmosphere::reset();
        if (tracers_first) link(special_count, total);
        else link(0, special_count);
        CHECK(pool_frame(20., 110).empty());
        CHECK(pool_frame(20.02, 120).size() == (tracers_first ? capacity : special_count));
        link(0, total);
        pool_frame(20.04, 130);
        const auto saturated = pool_frame(20.06, 140);
        CHECK(saturated.size() == capacity);
        std::array<bool, special_count> found{};
        for (const auto& ribbon : saturated) {
            const auto& head = ribbon.vertices.back();
            if (head.y >= 80.f + special_count) continue;
            const auto i = static_cast<std::size_t>(head.y - 80.f);
            CHECK(ribbon.additive == (i == 2));
            CHECK(head.alpha == (i == 0 ? .36f : i == 1 ? .54f : .65f));
            found[i] = true;
        }
        CHECK(std::ranges::all_of(found, [](bool present) { return present; }));
    }
    foliage::clear_cache();
    projectile_head_storage = &projectile;
    std::snprintf(missile.name, sizeof(missile.name), "PlasmaRifle");
    std::snprintf(animation.name, sizeof(animation.name), "eoplspr0_animation");
    const auto no_fx = [&](double now) {
        for (int x : {90, 100}) {
            const auto overlay = capture(now, x);
            CHECK(overlay.trails.empty() && overlay.lights.empty());
            now += .02;
        }
    };
    // Both collectors use the structural filter even when the art is normally eligible.
    missile.kind = 2;
    no_fx(30.);
    missile.kind = 0;
    missile.field_64 = 132.f;
    no_fx(31.); // One-tick weapon.
    missile.field_64 = 60.f;
    missile.field_68 = 12.f;
    missile.field_6C = 72.f;
    no_fx(32.); // Accelerates enough to reach maximum range in two ticks.

    missile.field_64 = projectile.speed = 20.f;
    missile.field_68 = 0.f;
    projectile.distance = 20.f;
    motion::begin_sim_tick(25);
    motion::record_spawn(&element);
    motion::end_sim_tick();
    no_fx(33.); // Close shot with one tick remaining on its launch tick.
    motion::erase(&element);
    projectile.distance = 70.f;
    CHECK(capture(34., 90).lights.size() == 1);
    projectile.distance = 10.f;
    const auto travelling = capture(34.02, 100);
    CHECK(travelling.lights.size() == 1 && travelling.trails.size() == 1);
    atmosphere::reset();
    std::snprintf(missile.name, sizeof(missile.name), "PlasmaCannon");
    std::snprintf(animation.name, sizeof(animation.name), "eoplspr1_animation");
    projectile.distance = 100.f;
    no_fx(35.); // A travelling Plasma Tank shot gets neither a glow nor a trail.
    projectile_head_storage = nullptr;
    SetEnhancedVisuals(false);
    Fog_Done();
    map_width() = map_height() = 0;
    fog_visibility_enabled = previous_fog;
    fog_shroud_enabled = previous_shroud;
}

void check_stock_water(const std::filesystem::path& assets, const std::filesystem::path& graphics) {
    constexpr int side = 7 * 24;
    constexpr GRAPH_CLIP_RECT clip{0, 0, side, side};
    constexpr struct {
        const char* map;
        int water_x, water_y, land_x, land_y;
    } maps[]{{"M01F", 12, 25, 13, 22}, {"M03F", 92, 54, 89, 51}, {"M02F", 36, 24, 33, 21}};
    std::array<std::uint8_t, side * side> pixels{};
    TILE_BITMAP bitmap{pixels.data(), 0, side, side};
    const auto previous_fog = fog_visibility_enabled, previous_shroud = fog_shroud_enabled;
    auto& media = tactics_save_state.media_directory;
    CHECK(graphics.string().size() < sizeof(media));
    std::snprintf(media, sizeof(media), "%s", graphics.string().c_str());
    SetEnhancedVisuals(true);
    for (const auto& fixture : maps) {
        const auto file = assets / "dark/scenario/FIXED" / fixture.map / (std::string(fixture.map) + ".MAP");
        CHECK(Map_GetMap(file.string().c_str()));
        CHECK((Map_TileId(fixture.water_x, fixture.water_y) & 0xFFFFU) == 0);
        const int left = fixture.water_x - 3, top = fixture.water_y - 3;
        for (int y = top - 1; y <= top + 7; ++y)
            std::fill_n(low_fog_grids[0][y] + left - 1, 9, std::uint16_t{0x8001});
        visuals::record_sky(clip, left * 24, top * 24, map_width() * 24, map_height() * 24, 0.);
        visuals::record_gameplay(0);
        visuals::capture_world(bitmap, clip);
        const auto overlay = visuals::prepare_overlay(pixels.data(), side, side, side);
        CHECK(overlay.water_shimmer && overlay.terrain && overlay.water_width == 9 && overlay.water_height == 9);
        const auto water_at = [&](int x, int y) {
            const int col = x - left - overlay.water_origin.x / 24;
            const int row = y - top - overlay.water_origin.y / 24;
            return overlay.terrain[2 * (row * overlay.water_width + col)];
        };
        CHECK(water_at(fixture.water_x, fixture.water_y) == 255);
        CHECK(water_at(fixture.land_x, fixture.land_y) == 0);
        std::ptrdiff_t marked = 0;
        for (int i = 0; i < 81; ++i) marked += overlay.terrain[2 * i] == 255;
        std::printf("%s: %td water texels in a 9x9 mask\n", fixture.map, marked);
        Fog_Done();
        Mapgrid_Done();
        Pathsrch_CloseCells();
        Line_Closedown();
    }
    SetEnhancedVisuals(false);
    media[0] = '\0';
    map_width() = map_height() = 0;
    fog_visibility_enabled = previous_fog;
    fog_shroud_enabled = previous_shroud;
}

std::array<BUILDING_TYPE, 3> stock_producer_resources(const std::filesystem::path& file) {
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> input(
        Textfile_Open(file.string().c_str(), 0), Textfile_Close);
    CHECK(input);
    std::array<BUILDING_TYPE, 3> types{};
    for (auto& type : types) {
        for (auto& resource : type.resources) resource.supplied = -1;
        std::fill(std::begin(type.action_frames), std::end(type.action_frames), -1);
        type.max_hp = 100;
    }
    BUILDING_TYPE* current = nullptr;
    char token[128]{}, name[64]{};
    while (Textfile_NextToken(input.get(), token, sizeof(token))) {
        const std::string_view command(token);
        if (command == "DefineBuildingType") {
            CHECK(Textfile_GetArgumentBegin(input.get()) && Textfile_GetString(input.get(), name, sizeof(name)) &&
                  Textfile_GetArgumentEnd(input.get()));
            const std::string_view symbol(name);
            current = symbol == "fgpp" ? &types[0] : symbol == "imppp" ? &types[1] :
                      symbol == "impww" ? &types[2] : nullptr;
        } else if (current && command == "SetResource") {
            CHECK(Textfile_ParseSetResource(current, input.get(), 1));
        } else if (current && command == "SupplyResource") {
            CHECK(Textfile_ParseSupplyResource(current, input.get(), 1));
        }
    }
    return types;
}

void check_water_smoke_and_building_lights(const std::filesystem::path& build_file) {
    constexpr int tiles = 8, side = tiles * 24;
    constexpr GRAPH_CLIP_RECT clip{0, 0, side, side};
    std::array<std::uint8_t, side * side> pixels{};
    TILE_BITMAP bitmap{pixels.data(), 0, side, side};
    const auto previous_team = g_viewing_team;
    const auto previous_fog = fog_visibility_enabled, previous_shroud = fog_shroud_enabled;
    g_viewing_team = 0;
    map_width() = map_height() = tiles;
    Line_Init();
    Fog_Init(0, "", 1, 1);
    SetEnhancedVisuals(true);
    for (int y = 0; y < tiles; ++y) {
        std::fill_n(low_fog_grids[0][y], tiles, std::uint16_t{0x8001});
        for (int x = 0; x < tiles; ++x)
            map_rows()[y][x].tile_variants = map_rows()[y][x].seen_tile_variants = x < 2 ? 0 : 1;
    }
    OVERLAY spring{};
    spring.tile_x = spring.tile_y = 3;
    spring.type = Ovl_NrTypes();
    auto* spring_type = Ovl_NewType();
    std::snprintf(spring_type->lookup_name, sizeof(spring_type->lookup_name), "water2");
    overlay_head() = &spring;

    const auto capture = [&] {
        visuals::record_sky(clip, 0, 0, side, side, 0.);
        visuals::record_gameplay(0);
        visuals::capture_world(bitmap, clip);
        return visuals::prepare_overlay(pixels.data(), side, side, side);
    };
    const auto water_at = [](const video_gl::EnhancedOverlay& overlay, int x, int y) {
        const int col = x - overlay.water_origin.x / 24, row = y - overlay.water_origin.y / 24;
        return overlay.terrain[2 * (row * overlay.water_width + col)];
    };
    auto [freedom_plant, imperium_plant, spring_building_type] = stock_producer_resources(build_file);
    CHECK(spring_building_type.resources[0].generation == 20);
    OVERLAY_EFFECT spring_footprint{};
    spring_footprint.width = spring_footprint.height = 2;
    spring_building_type.footprint = &spring_footprint;
    BuildingSprite spring_sprite{66, 65, 48, 50, 15, 12};
    OVERLAY empty_overlay{};
    BUILDING spring_building{};
    spring_building.type = &spring_building_type;
    spring_building.team = 8; // Neutral, distinct from the viewing team.
    spring_building.tile_x = spring_building.tile_y = 2;
    spring_building.hp = 500;
    spring_building.operational_flags = 1;
    spring_building.overlays[0] = &spring_sprite.overlay;
    spring_building.overlays[1] = &empty_overlay;
    building_head() = &spring_building;
    overlay_head() = nullptr;
    const auto spring_only = capture();
    CHECK(spring_only.lights.empty());
    CHECK(water_at(spring_only, 3, 3) == 0);
    overlay_head() = &spring;

    const auto previous_power = teams()[0].resources[2];
    const auto previous_completed = teams()[0].buildings_completed;
    BuildingSprite plant_shadow{120, 72, 50, 44, 5, 6}, plant_body{120, 72, 50, 44, 11, 7};
    BUILDING plant{};
    for (auto* type : {&freedom_plant, &imperium_plant}) {
        CHECK(type->resources[2].generation == 0 && type->resources[1].initial_amount == 500 &&
              type->resources[1].supplied == 2 && type->resources[1].supply_scale == 100);
        plant = {};
        plant.type = type;
        plant.tile_x = 5;
        plant.tile_y = 3;
        plant.category = 2;
        plant.action_words[0] = type->max_hp;
        plant.overlays[0] = &plant_shadow.overlay;
        plant.overlays[1] = &plant_body.overlay;
        spring_building.next = &plant;
        CHECK(capture().lights.empty());
        Build_CompleteConstruction(&plant);
        CHECK(plant.category == 0 && (plant.operational_flags & 3U) == 1U &&
              plant.resources[1].stored == 500 && teams()[0].resources[2].supply == previous_power.supply + 500);
        CHECK(capture().lights.empty());
        teams()[0].resources[2] = previous_power;
        teams()[0].buildings_completed = previous_completed;
    }
    auto overlay = capture();
    CHECK(water_at(overlay, 0, 0) == 255 && water_at(overlay, 6, 6) == 0);
    CHECK(water_at(overlay, 3, 3) == 255);
    CHECK(overlay.lights.empty());
    for (auto fog : {std::uint16_t{0}, std::uint16_t{0x8000}}) {
        low_fog_grids[0][3][3] = low_fog_grids[0][3][5] = fog;
        overlay = capture();
        CHECK(overlay.lights.empty() && water_at(overlay, 3, 3) == 0);
        wildlife::notify_heavy_blast(84, 84, 120, 100);
        CHECK(capture().smoke.empty());
    }
    low_fog_grids[0][3][3] = low_fog_grids[0][3][5] = 0x8001;

    WEAPON_TYPE plasma{};
    plasma.field_64 = 20.f;
    plasma.travel_limit = 132.f;
    std::snprintf(plasma.name, sizeof(plasma.name), "PlasmaRifle");
    ANIM plasma_anim{};
    std::snprintf(plasma_anim.name, sizeof(plasma_anim.name), "eoplspr0_animation");
    std::array<DISPLAY_ELEMENT, 12> bolts{};
    std::array<PROJECTILE, 12> projectiles{};
    for (std::size_t i = 0; i < projectiles.size(); ++i) {
        bolts[i].x = bolts[i].y = 60;
        Sortdisp_TurnOn(&bolts[i]);
        projectiles[i].element = &bolts[i];
        projectiles[i].type = &plasma;
        projectiles[i].distance = 100.f;
        projectiles[i].animation.type = &plasma_anim;
        if (i + 1 < projectiles.size()) projectiles[i].next = &projectiles[i + 1];
        atmosphere::notify_explosion_light(24, 60, 60);
    }
    projectile_head_storage = projectiles.data();
    overlay = capture();
    // Overlapping volley impacts at (60, 60) coalesce into one capped blast light plus the 12 projectile glows.
    CHECK(overlay.lights.size() == 13);
    CHECK(overlay.lights[0].b == .20f && overlay.lights[0].intensity <= .58f);
    for (std::size_t i = 0; i < 12; ++i) {
        CHECK(overlay.lights[i + 1].b == .25f);

    }
    projectile_head_storage = nullptr;

    wildlife::notify_heavy_blast(60, 60, 9, 0);
    CHECK(capture().smoke.empty());
    wildlife::notify_heavy_blast(60, 60, 120, 100);
    overlay = capture();
    CHECK(overlay.smoke.size() >= 3 && overlay.smoke.size() <= 6);
    const atmosphere::SmokePuff puff{{60.f, 60.f}, {10.f, -12.f}, 20., 3., .4f, 0.f};
    const auto a = atmosphere::smoke_pose(puff, 20.);
    const auto delayed = atmosphere::smoke_pose(puff, 20.14);
    const auto rising = atmosphere::smoke_pose(puff, 20.25);
    const auto full = atmosphere::smoke_pose(puff, 20.50);
    const auto b = atmosphere::smoke_pose(puff, 21.);
    const auto c = atmosphere::smoke_pose(puff, 22.);
    const auto tail = atmosphere::smoke_pose(puff, 22.99);
    CHECK(a && delayed && rising && full && b && c && tail && !atmosphere::smoke_pose(puff, 23.));
    CHECK(a->center.x < b->center.x && b->center.x < c->center.x);
    CHECK(a->center.y > b->center.y && b->center.y > c->center.y);
    CHECK(a->radius == 14.f && a->radius < b->radius && b->radius < c->radius);
    CHECK(a->opacity == 0.f && delayed->opacity == 0.f && rising->opacity > 0.f &&
          rising->opacity < full->opacity && full->opacity < puff.peak);
    CHECK(full->opacity > b->opacity && b->opacity > c->opacity && c->opacity > tail->opacity &&
          tail->opacity < .00001f);
    for (int i = 0; i < 20; ++i) wildlife::notify_heavy_blast(60, 60, 120, 100);
    CHECK(capture().smoke.size() == atmosphere::smoke_capacity);
    foliage::clear_cache();
    CHECK(!visuals::has_composite_frame() && capture().smoke.empty());
    wildlife::notify_heavy_blast(60, 60, 120, 100);
    SetEnhancedVisuals(false);
    CHECK(!capture().terrain && capture().smoke.empty());
    SetEnhancedVisuals(true);
    CHECK(capture().smoke.empty());

    overlay_head() = nullptr;
    building_head() = nullptr;
    SetEnhancedVisuals(false);
    Ovl_DeleteAllOverlayTypes();
    Fog_Done();
    Line_Closedown();
    map_width() = map_height() = 0;
    g_viewing_team = previous_team;
    fog_visibility_enabled = previous_fog;
    fog_shroud_enabled = previous_shroud;
}

void check_bird_flights() {
    using namespace wildlife;
    const auto sync_seed = random_sync_seed(), client_seed = random_non_sync_seed();
    constexpr Tree tree[]{ {100, 0, 20.f} };
    Scene startled(17);
    startled.blast({0.f, 0.f}, .07f, 0.);
    startled.visit_trees(tree, .34);
    CHECK(startled.birds().empty());
    startled.blast({0.f, 0.f}, 1.f, 1.);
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
    startled.blast({0.f, 0.f}, 1.f, 4.5);
    startled.visit_trees(tree, 5.05);
    CHECK(startled.birds().empty());
    startled.advance(7.);
    startled.blast({0.f, 0.f}, 1.f, 7.);
    startled.visit_trees(tree, 7.55);
    CHECK(startled.birds().size() >= 2);

    Scene crowded(17);
    std::array<Tree, 40> forest{};
    for (int i = 0; i < static_cast<int>(forest.size()); ++i) forest[i] = {120, i, 20.f};
    crowded.blast({0.f, 0.f}, 1.f, 0.);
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
    CHECK(medium->light.radius == 42.f && large->light.radius == 120.f);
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
        const auto initial = weather;
        weather.advance(biome, view, start + .02);
        float min_speed = 100.f, max_speed = 0.f;
        Point first_delta{};
        bool different_angle = false;
        for (std::size_t i = 0; i < weather.particles().size(); ++i) {
            const auto& particle = weather.particles()[i];
            const auto before = initial.particles()[i].position;
            const Point delta{particle.position.x - before.x, particle.position.y - before.y};
            CHECK(particle.wraps == 0);
            if (biome == Biome::Snow) CHECK(delta.y > 0.f);
            if (i == 0) first_delta = delta;
            different_angle |= std::abs(delta.x * first_delta.y - delta.y * first_delta.x) > .005f;
            const float speed = std::hypot(delta.x, delta.y);
            min_speed = std::min(min_speed, speed);
            max_speed = std::max(max_speed, speed);
        }
        CHECK(different_angle && max_speed - min_speed > .05f);
        weather.advance(biome, moved, start + .16);
        for (const auto& particle : weather.particles()) {
            CHECK(particle.position.x >= moved.x && particle.position.x < moved.x + moved.width);
            CHECK(particle.position.y >= moved.y && particle.position.y < moved.y + moved.height);
        }
    }
    weather.advance(Biome::Snow, {0, 0, 640, 480}, start + .2);
    const auto original = weather.particles().front().position;
    weather.advance(Biome::Snow, {0, 0, 1280, 960}, start + .2);
    CHECK(weather.particles().size() == 160);
    CHECK(weather.particles().front().position.x == original.x && weather.particles().front().position.y == original.y);
    weather.advance(Biome::Snow, {0, 0, 3840, 2160}, start + .2);
    CHECK(weather.particles().size() == 240);
    weather.advance(Biome::Snow, view, start + .2);
    CHECK(weather.particles().size() == 40);
    weather.advance(Biome::None, view, start + .2);
    constexpr GRAPH_CLIP_RECT wrap_view{120, 80, 640, 12};
    Weather looping, replay;
    looping.advance(Biome::Snow, wrap_view, start);
    replay.advance(Biome::Snow, wrap_view, start);
    int reentries = 0;
    float previous_entry = -1.f;
    for (int step = 1; step <= 120 && reentries < 3; ++step) {
        const auto before = looping.particles().front();
        looping.advance(Biome::Snow, wrap_view, start + step * .05);
        replay.advance(Biome::Snow, wrap_view, start + step * .05);
        const auto& after = looping.particles().front();
        const auto& repeated = replay.particles().front();
        CHECK(after.position.x == repeated.position.x && after.position.y == repeated.position.y);
        if (after.position.y >= before.position.y) continue;
        CHECK(after.wraps == before.wraps + 1);
        CHECK(after.position.x >= wrap_view.x && after.position.x < wrap_view.x + wrap_view.width);
        CHECK(std::abs(after.position.x - before.position.x) > 4.f);
        CHECK(std::abs(after.position.x - previous_entry) > 4.f);
        previous_entry = after.position.x;
        ++reentries;
    }
    CHECK(reentries == 3);
    CHECK(weather.particles().empty() && random_sync_seed() == sync && random_non_sync_seed() == client);

    const Point center{150.f, 112.f};
    CHECK(blast_shake(.34f, center, view, start).amplitude == 0.f);
    const auto near = blast_shake(1.f, center, view, start);
    const auto edge = blast_shake(1.f, {230.f, 112.f}, view, start);
    CHECK(near.amplitude == shake_cap && edge.amplitude > 0.f && edge.amplitude < near.amplitude);
    CHECK(blast_shake(1.f, {400.f, 112.f}, view, start).amplitude == 0.f);
    CHECK(blast_shake(.35f, center, view, start).amplitude < near.amplitude);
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

void check_weather_clip_and_fog() {
    SetEnhancedVisuals(true);
    constexpr int tiles = 8, side = tiles * 24, hidden_x = 4 * 24;
    constexpr GRAPH_CLIP_RECT clip{23, 24, 126, 128};
    std::array<std::uint8_t, side * side> clear{}, masked{};
    TILE_BITMAP bitmap{clear.data(), 0, side, side};
    const auto previous_fog = fog_visibility_enabled, previous_shroud = fog_shroud_enabled;
    const auto previous_paths = scenario_paths;
    map_width() = map_height() = tiles;
    Mapgrid_Init();
    Fog_Init(0, "", 1, 1);
    use_gray_palette();
    for (const char* terrain : {"snow", "barren", "jungle", "alien"}) {
        atmosphere::reset();
        auto& directory = scenario_paths.terrain_directory;
        std::snprintf(directory, sizeof(directory), "%s", terrain);
        for (int y = 0; y < tiles; ++y) std::fill_n(low_fog_grids[0][y], tiles, std::uint16_t{0x8001U});
        clear.fill(0);
        masked.fill(0);
        bitmap.pixels = clear.data();
        atmosphere::draw_weather(bitmap, clip, nullptr, 0, 0, 0, 10.);
        const auto capture = [&](double seconds) {
            visuals::record_sky(clip, 0, 0, side, side, seconds);
            visuals::record_gameplay(0);
            visuals::capture_world(bitmap, clip);
            return visuals::prepare_overlay(bitmap.pixels, side, side, side);
        };
        const auto day = capture(10.);
        const bool luminous = terrain[0] == 'j' || terrain[0] == 'a';
        CHECK(day.gameplay && (day.lights.size() > 0) == luminous);
        if (luminous) {
            const auto first = day.lights.front();
            CHECK(first.strict_fog && first.radius < 10.f && first.g > first.r);
#ifndef DARKREIGN_PORTMASTER
            const auto night = capture(150.);
            CHECK(night.lights.size() == day.lights.size() && night.lights.front().intensity > first.intensity * 2.f);
#endif
        }
        for (int y = 0; y < tiles; ++y) std::fill_n(low_fog_grids[0][y] + 4, tiles - 4, std::uint16_t{0});
        bitmap.pixels = masked.data();
        atmosphere::draw_weather(bitmap, clip, nullptr, 0, 0, 0, 10.);
        for (const auto& glow : capture(150.).lights) CHECK(glow.x + clip.x < hidden_x);
        visuals::discard_frame();
        int shown = 0, hidden = 0;
        for (int y = 0; y < side; ++y) {
            for (int x = 0; x < side; ++x) {
                const int offset = y * side + x;
                const bool clipped = x < clip.x || x >= clip.x + clip.width ||
                                     y < clip.y || y >= clip.y + clip.height;
                if (clipped) CHECK(clear[offset] == 0 && masked[offset] == 0);
                else if (x >= hidden_x) {
                    CHECK(masked[offset] == 0);
                    hidden += clear[offset] != 0;
                } else {
                    CHECK(masked[offset] == clear[offset]);
                    shown += masked[offset] != 0;
                }
            }
        }
        CHECK(shown > 0 && hidden > 0);
    }
    SetEnhancedVisuals(false);
    scenario_paths = previous_paths;
    Fog_Done();
    Mapgrid_Done();
    map_width() = map_height() = 0;
    fog_visibility_enabled = previous_fog;
    fog_shroud_enabled = previous_shroud;
}

void check_weapon_blasts() {
    using namespace wildlife;
    constexpr GRAPH_CLIP_RECT view{0, 0, 600, 400};
    constexpr Point origin{300.f, 200.f};
    for (const auto& [damage, radius] : {std::pair{11, 8}, {14, 10}, {170, 8}, {0, 100}}) {
        const auto power = weapon_blast_power(damage, radius);
        Scene scene;
        scene.blast(origin, power, 0.);
        CHECK(power == 0.f && scene.waves().front().strength == 0.f);
        CHECK(atmosphere::blast_shake(power, origin, view, 0.).amplitude == 0.f);
    }
    Scene tank;
    const auto mild = weapon_blast_power(30, 20);
    tank.blast(origin, mild, 0.);
    CHECK(mild >= .08f && mild < .35f);
    CHECK(tank.waves().front().strength > 0.f && tank.waves().front().strength < 1.f);
    CHECK(atmosphere::blast_shake(mild, origin, view, 0.).amplitude == 0.f);
    for (const auto& [damage, radius] : {std::pair{24, 20}, {20, 40}}) { // Triple Rail, Outrider
        const auto power = weapon_blast_power(damage, radius);
        CHECK(power >= .08f && atmosphere::blast_shake(power, origin, view, 0.).amplitude == 0.f);
    }
    for (const auto& [damage, radius] : {std::pair{30, 100}, {180, 100}, {650, 36}, {150, 70}}) {
        const auto power = weapon_blast_power(damage, radius);
        Scene scene;
        scene.blast(origin, power, 0.);
        const auto shake = atmosphere::blast_shake(power, origin, view, 0.);
        CHECK(scene.waves().front().strength > 1.5f);
        CHECK(shake.amplitude > 0.f && shake.amplitude <= atmosphere::shake_cap);
        CHECK(std::hypot(shake.offset_at(.02).x, shake.offset_at(.02).y) <= atmosphere::shake_cap);
    }

    const auto moderate = foliage::soft_motion(0.f, {1.f, 1.f});
    CHECK(moderate.x > .8f && moderate.x < 1.f);
    for (const float sign : {-1.f, 1.f}) {
        const auto motion = foliage::soft_motion(sign, {sign * 10.f, sign * 10.f});
        const auto horizontal = foliage::bend_at(Kind::Tall, motion.x, 1.f);
        const auto vertical = foliage::bend_at(Kind::Tall, motion.y, 1.f);
        CHECK(std::abs(horizontal.shift) > 6.f && std::abs(horizontal.shift) < 6.6f);
        CHECK(std::abs(vertical.shift) > 3.f && std::abs(vertical.shift) < 3.52f);
        CHECK(std::abs(horizontal.angle) < 7.5f * std::numbers::pi_v<float> / 180.f);
        for (const auto kind : {Kind::Low, Kind::Shadow}) {
            const auto reduced = foliage::bend_at(kind, motion.x, 1.f);
            CHECK(std::abs(reduced.shift) < std::abs(horizontal.shift));
            CHECK(std::abs(reduced.angle) < std::abs(horizontal.angle));
        }
    }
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
    check_building_assembly();
    check_projectile_glows();
    check_projectile_trails();
    check_water_smoke_and_building_lights(assets / "dark/deftxt/Build.txt");
    check_stock_water(assets, fog_file.parent_path());
    check_weapon_blasts();
    check_blast_origins();
    check_bird_flights();
    check_atmosphere();
    check_weather_clip_and_fog();
    check_motion();
    check_motion_draw();
    check_battlefield_effects();
    check_enhanced_hud();
}
