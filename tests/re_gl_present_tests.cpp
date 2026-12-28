#include "re_test_original_data.h"

#include "platform/dk_platform.h"
#include "platform/sdl_video_options.h"
#include "render/video.h"
#include "platform/video_gl.h"
#include "pixel_filter_fixture.h"

#pragma warning(push, 3)
#include <SDL.h>
#include <SDL_opengl.h>
#pragma warning(pop)

#include "world_shake_fixture.h"
#include "bloom_trail_fixture.h"
#include "blast_overlay_fixture.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace {

using dk::video_gl::FitViewport;
using dk::video_gl::Presenter;

#define REQUIRE(condition) do { \
    if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); return false; } \
} while (false)

struct Window {
    SDL_Window* handle;
    ~Window() { if (handle) SDL_DestroyWindow(handle); }
};

struct Context : Presenter {
    ~Context() { Close(); }
};

bool Pixel(int x, int top_y, int drawable_height, unsigned rgb, int tolerance = 0) {
    std::array<GLubyte, 4> actual{};
    glReadBuffer(GL_BACK);
    glReadPixels(x, drawable_height - 1 - top_y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, actual.data());
    const auto code = glGetError();
    if (code == GL_NO_ERROR &&
        std::abs(actual[0] - static_cast<int>((rgb >> 16) & 255)) <= tolerance &&
        std::abs(actual[1] - static_cast<int>((rgb >> 8) & 255)) <= tolerance &&
        std::abs(actual[2] - static_cast<int>(rgb & 255)) <= tolerance) return true;
    std::fprintf(stderr, "Pixel (%d,%d): expected %06X ± %d, got %02X%02X%02X (GL error 0x%04X)\n",
                 x, top_y, rgb, tolerance, static_cast<unsigned>(actual[0]), static_cast<unsigned>(actual[1]),
                 static_cast<unsigned>(actual[2]), static_cast<unsigned>(code));
    return false;
}

bool ShaderReadback(Context& context, int drawable_height) {
    using namespace pixel_filter_fixture;
    using namespace dk::sdl_video;
    std::string error;
    constexpr int extent = 2 * size;
    constexpr dk::video_gl::Viewport native{3, 5, size, size}, doubled{3, 5, extent, extent};
    constexpr dk::video_gl::Viewport quadrupled{3, 5, 4 * size, 4 * size};
    using Image = std::array<std::array<GLubyte, 4>, extent * extent>;
    std::array<Image, std::size(scaling_filters)> results{};
    std::array<std::uint32_t, size * size> solid{};
    solid.fill(palette[2]);
    REQUIRE(context.AllocateFrame(size, size, false, error));
    for (std::size_t n = 0; n < std::size(scaling_filters); ++n) {
        if (!context.SetScalingFilter(scaling_filters[n], error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return false;
        }
        REQUIRE(glGetError() == GL_NO_ERROR);
        REQUIRE(context.Draw(solid.data(), doubled, drawable_height));
        glReadPixels(doubled.x, drawable_height - doubled.y - extent, extent, extent,
                     GL_RGBA, GL_UNSIGNED_BYTE, results[n].data());
        REQUIRE(glGetError() == GL_NO_ERROR);
        for (const auto& pixel : results[n])
            REQUIRE(pixel[0] == 0x38 && pixel[1] == 0x6F && pixel[2] == 0xA0);

        REQUIRE(context.Draw(argb.data(), native, drawable_height));
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                REQUIRE(Pixel(native.x + x, native.y + y, drawable_height, nearest(x, y, 1)));

        REQUIRE(context.Draw(argb.data(), doubled, drawable_height));
        if (n == 0) {
            for (int y = 0; y < extent; ++y)
                for (int x = 0; x < extent; ++x)
                    REQUIRE(Pixel(doubled.x + x, doubled.y + y, drawable_height, nearest(x, y, 2)));
        } else if (scaling_filters[n] == ScalingFilter::Hq4x) {
            REQUIRE(context.Draw(argb.data(), quadrupled, drawable_height));
            for (const auto& pixel : hq4x_golden)
                REQUIRE(Pixel(quadrupled.x + pixel.x, quadrupled.y + pixel.y, drawable_height, pixel.rgb, 1));
            REQUIRE(context.Draw(argb.data(), doubled, drawable_height));
        } else {
            for (const auto& pixel : golden[n - 1])
                REQUIRE(Pixel(doubled.x + pixel.x, doubled.y + pixel.y, drawable_height, pixel.rgb, 1));
        }
        GLint texture_width{}, texture_height{};
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &texture_width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &texture_height);
        REQUIRE(texture_width == size && texture_height == size);
        glReadPixels(doubled.x, drawable_height - doubled.y - extent, extent, extent,
                     GL_RGBA, GL_UNSIGNED_BYTE, results[n].data());
        REQUIRE(glGetError() == GL_NO_ERROR);
        for (std::size_t previous = 0; previous < n; ++previous)
            REQUIRE(results[n] != results[previous]);
    }
    return true;
}

bool OverlayReadback(Context& context, int drawable_height) {
    using namespace dk::video_gl;
    std::string error;
    constexpr int width = 32, height = 24;
    constexpr Viewport viewport{3, 5, width * 3, height * 3};
    constexpr std::uint32_t base = 0xFFDCA050U;
    std::array<std::uint32_t, width * height> pixels{};
    pixels.fill(base);
    std::array<std::uint8_t, 24 * 16> mask{};
    mask.fill(255);
    mask[0] = 0;
    constexpr std::uint8_t fog[]{255, 0, 0, 255, 255, 0, 0, 255};
    EnhancedOverlay overlay{};
    overlay.clip = {3, 2, 24, 16};
    overlay.mask = mask.data();
    overlay.fog = fog;
    overlay.fog_width = overlay.fog_height = 2;
    REQUIRE(context.SetScalingFilter(dk::sdl_video::ScalingFilter::Off, error));
    REQUIRE(context.AllocateFrame(width, height, false, error));
    if (!context.PrepareOverlay(overlay, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return false;
    }
    REQUIRE(context.Draw(pixels.data(), viewport, drawable_height));
    context.DrawOverlay(overlay);
    REQUIRE(!glIsEnabled(GL_BLEND));
    const auto pixel = [&](int x, int y, unsigned rgb, int tolerance = 0) {
        return Pixel(viewport.x + x * 3 + 1, viewport.y + y * 3 + 1, drawable_height, rgb, tolerance);
    };
    REQUIRE(pixel(2, 2, base) && pixel(3, 2, base) && pixel(4, 2, 0x563F23, 16));
    REQUIRE(pixel(26, 10, 0x07090D, 3) && pixel(27, 10, base));

    constexpr std::uint8_t clear_fog[]{0, 0};
    overlay.fog = clear_fog;
    overlay.fog_width = overlay.fog_height = 1;
    overlay.map_size = {4096, 4096};
    overlay.sky_clip = {0, 0, 24, 16};
    REQUIRE(context.PrepareOverlay(overlay, error));
    bool darkened = false, clearing = false;
    Point shadow_origin{};
    std::array<GLubyte, 4> shadow_color{};
    const auto read_color = [&](int x, int y) {
        std::array<GLubyte, 4> color{};
        glReadPixels(viewport.x + x, drawable_height - 1 - (viewport.y + y), 1, 1, GL_RGBA,
                     GL_UNSIGNED_BYTE, color.data());
        return color;
    };
    for (int y = 0; y < 8 * 240 && !(darkened && clearing); y += 137) {
        for (int x = 0; x < 8 * 240 && !(darkened && clearing); x += 113) {
            overlay.world_origin = {x, y};
            REQUIRE(context.Draw(pixels.data(), viewport, drawable_height));
            context.DrawOverlay(overlay);
            const auto color = read_color(30, 30);
            REQUIRE(glGetError() == GL_NO_ERROR && color[0] <= 0xDC);
            if (color[0] < 0xCC) {
                darkened = true;
                shadow_origin = overlay.world_origin;
                shadow_color = color;
            }
            clearing |= color[0] == 0xDC;
        }
    }
    REQUIRE(darkened && clearing);
    REQUIRE(context.Draw(pixels.data(), viewport, drawable_height) && pixel(26, 10, base));
    context.ReleaseFrame();
    REQUIRE(context.AllocateFrame(width, height, false, error));
    REQUIRE(context.PrepareOverlay(overlay, error));
    overlay.world_origin = {shadow_origin.x + 18, shadow_origin.y + 7};
    overlay.cloud_seconds = 1.;
    REQUIRE(context.Draw(pixels.data(), viewport, drawable_height));
    context.DrawOverlay(overlay);
    REQUIRE(read_color(30, 30) == shadow_color && glGetError() == GL_NO_ERROR);

    // Clip a light at the top-left world edge; mask out the UI there and
    // check both the falloff and the unlit corner outside the circle.
    constexpr unsigned unlit = 0x503020;
    pixels.fill(0xFF000000U | unlit);
    overlay.sky_clip = {};
    constexpr LightQuad light{2.5f, 2.5f, 8.f, 1.f, .5f, .25f, .5f};
    overlay.lights = {&light, 1};
    if (!context.PrepareOverlay(overlay, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return false;
    }
    REQUIRE(context.Draw(pixels.data(), viewport, drawable_height));
    context.DrawOverlay(overlay);
    REQUIRE(pixel(5, 4, 0xD07040, 1));
    REQUIRE(pixel(9, 4, 0x985432, 1));
    REQUIRE(pixel(3, 2, unlit) && pixel(12, 11, unlit));
    constexpr std::uint8_t opaque_fog[]{0, 255, 0, 255, 0, 255, 0, 255};
    overlay.fog = opaque_fog;
    overlay.fog_width = overlay.fog_height = 2;
    REQUIRE(context.PrepareOverlay(overlay, error));
    REQUIRE(context.Draw(pixels.data(), viewport, drawable_height));
    context.DrawOverlay(overlay);
    REQUIRE(pixel(5, 4, 0x07090D, 3) && !glIsEnabled(GL_BLEND));

    // Sample a strip over water, a masked UI pixel, and a dry pixel.
    constexpr unsigned water_base = 0x204063;
    pixels.fill(0xFF000000U | water_base);
    overlay.lights = {};
    overlay.fog = clear_fog;
    overlay.fog_width = overlay.fog_height = 1;
    overlay.world_origin = {};
    constexpr std::uint8_t coast[]{255, 255, 0, 0};
    overlay.terrain = coast;
    overlay.water_shimmer = true;
    overlay.water_width = 2;
    overlay.water_height = 1;
    overlay.water_origin = {-12, 0};
    REQUIRE(context.PrepareOverlay(overlay, error));
    const auto water_strip = [&](double seconds) {
        std::array<GLubyte, 24 * 4> strip{};
        overlay.cloud_seconds = seconds;
        if (context.Draw(pixels.data(), viewport, drawable_height)) {
            context.DrawOverlay(overlay);
            glReadPixels(viewport.x + 10, drawable_height - 1 - (viewport.y + 22), 24, 1,
                         GL_RGBA, GL_UNSIGNED_BYTE, strip.data());
        }
        return strip;
    };
    const auto early = water_strip(0.);
    const auto late = water_strip(5.);
    REQUIRE(early != late && glGetError() == GL_NO_ERROR);
    int peak_blue = 0;
    for (double seconds = 0.; seconds <= 12.; seconds += 1.) {
        const auto strip = water_strip(seconds);
        for (std::size_t i = 2; i < strip.size(); i += 4) peak_blue = std::max(peak_blue, int(strip[i]));
    }
    REQUIRE(peak_blue >= static_cast<int>(water_base & 255U) + 3);
    REQUIRE(pixel(3, 2, water_base) && pixel(26, 10, water_base));
    constexpr std::uint8_t explored_fog[]{255, 0, 255, 0, 255, 0, 255, 0};
    overlay.fog = explored_fog;
    overlay.fog_width = overlay.fog_height = 2;
    REQUIRE(context.PrepareOverlay(overlay, error));
    const auto dim_water = water_strip(5.);
    overlay.water_shimmer = false;
    REQUIRE(water_strip(5.) == dim_water && glGetError() == GL_NO_ERROR);

    // Smoke darkens terrain but doesn't dim bright fire, UI or shroud.
    overlay.fog = clear_fog;
    overlay.fog_width = overlay.fog_height = 1;
    overlay.water_origin = {-8, 0}; // Visibility changes at local x = 16.
    constexpr LightQuad ring{10.5f, 7.5f, 10.f, 1.f, .75f, .4f, .8f, true, .4f, true};
    overlay.battlefield = {&ring, 1};
    REQUIRE(context.PrepareOverlay(overlay, error));
    REQUIRE(context.Draw(pixels.data(), viewport, drawable_height));
    context.DrawOverlay(overlay);
    REQUIRE(pixel(5, 9, 0xECD9B5, 2)); // Additive crest.
    REQUIRE(pixel(6, 9, 0x868D8C, 2)); // Smooth band, not squared falloff.
    REQUIRE(pixel(13, 9, water_base) && pixel(21, 9, water_base)); // Hollow center and hidden crest.
    mask[7 * 24 + 2] = 0;
    REQUIRE(context.Draw(pixels.data(), viewport, drawable_height));
    context.DrawOverlay(overlay);
    REQUIRE(pixel(5, 9, water_base)); // The crest cannot cover UI.
    mask[7 * 24 + 2] = 255;
    overlay.battlefield = {};
    overlay.terrain = nullptr;

    constexpr unsigned smoke_terrain = 0xFFA48055, fire = 0xFFFFEC90;
    pixels.fill(smoke_terrain);
    pixels[4 * width + 6] = fire;
    constexpr SmokeQuad puff{2.5f, 2.5f, 8.f, .42f, .18f};
    overlay.smoke = {&puff, 1};
    REQUIRE(context.PrepareOverlay(overlay, error));
    REQUIRE(context.Draw(pixels.data(), viewport, drawable_height));
    context.DrawOverlay(overlay);
    const auto smoked = read_color(5 * 3 + 1, 4 * 3 + 1);
    REQUIRE(glGetError() == GL_NO_ERROR && smoked[0] + 5 < 0xA4 && smoked[1] < 0x80 && smoked[2] < 0x55);
    REQUIRE(pixel(6, 4, fire, 1));
    REQUIRE(pixel(3, 2, smoke_terrain) && pixel(14, 11, smoke_terrain));
    overlay.fog = opaque_fog;
    overlay.fog_width = overlay.fog_height = 2;
    REQUIRE(context.PrepareOverlay(overlay, error));
    REQUIRE(context.Draw(pixels.data(), viewport, drawable_height));
    context.DrawOverlay(overlay);
    REQUIRE(pixel(5, 4, 0x07090D, 3) && !glIsEnabled(GL_BLEND) && glGetError() == GL_NO_ERROR);
    return true;
}

#ifndef DARKREIGN_PORTMASTER
bool CombatOverlayReadback(Presenter& context, int drawable_height) {
    using namespace dk::video_gl;
    constexpr int width = 104, height = 92;
    constexpr Viewport view{5, 4, width, height}, clip{3, 4, 96, 84};
    using Rgba = std::array<GLubyte, 4>;
    using Image = std::array<Rgba, clip.w * clip.h>;
    std::array<std::uint32_t, width * height> pixels{};
    std::array<std::uint8_t, clip.w * clip.h> mask{};
    std::array<std::uint8_t, 5 * 5 * 2> terrain{};
    std::array<std::uint8_t, 6 * 6 * 2> fog{};
    mask.fill(255);
    for (std::size_t i = 1; i < terrain.size(); i += 2) terrain[i] = 255;
    EnhancedOverlay overlay{};
    overlay.clip = clip;
    overlay.map_size = {clip.w, clip.h};
    overlay.mask = mask.data();
    overlay.fog = fog.data();
    overlay.fog_width = overlay.fog_height = 6;
    overlay.terrain = terrain.data();
    overlay.water_width = overlay.water_height = 5;
    overlay.gameplay = true;
    std::string error;
    REQUIRE(context.SetScalingFilter(dk::sdl_video::ScalingFilter::Off, error));
    REQUIRE(context.AllocateFrame(width, height, false, error));
    const auto draw = [&](Image& image) {
        if (!context.PrepareOverlay(overlay, error) || !context.Draw(pixels.data(), view, drawable_height, &error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return false;
        }
        context.DrawOverlay(overlay);
        glReadBuffer(GL_BACK);
        glReadPixels(view.x + clip.x, drawable_height - view.y - clip.y - clip.h, clip.w, clip.h,
                     GL_RGBA, GL_UNSIGNED_BYTE, image.data());
        return glGetError() == GL_NO_ERROR;
    };
    const auto at = [](const Image& image, int x, int y) -> const Rgba& {
        return image[(clip.h - 1 - y) * clip.w + x];
    };
    const auto fill = [&](int x, int y, int w, int h, std::uint32_t color) {
        for (int row = y; row < y + h; ++row)
            std::fill_n(pixels.begin() + (clip.y + row) * width + clip.x + x, w, color);
    };
    const auto hide = [&](int x, int y, int w, int h) {
        for (int row = y; row < y + h; ++row)
            std::fill_n(mask.begin() + row * clip.w + x, w, 0);
    };
    Image a{}, b{}, c{}, d{};

    // Surface shimmer must not pick up a bright bank or a bright pixel over open water.
    pixels.fill(0xFF1F3957);
    overlay.water_shimmer = true;
    for (std::size_t i = 2 * 5 * 2; i < terrain.size(); i += 2) terrain[i] = 255; // Shore at y=48.
    REQUIRE(draw(a));
    fill(0, 30, clip.w, 14, 0xFFFFDC86);
    REQUIRE(draw(b));
    REQUIRE(at(b, 47, 63) == at(a, 47, 63) && at(b, 47, 55) == at(a, 47, 55));
    // Cover half the water with an opaque hull. Neighbouring open water
    // still animates, but the hull must match a frame with shimmer disabled.
    for (int y = 48; y < clip.h; ++y) std::fill_n(mask.begin() + y * clip.w, clip.w / 2, 253);
    REQUIRE(draw(c));
    overlay.water_shimmer = false;
    REQUIRE(draw(d));
    int glints = 0;
    for (int y = 48; y < clip.h; ++y) {
        for (int x = 0; x < clip.w; ++x) {
            if (x < clip.w / 2) REQUIRE(at(c, x, y) == at(d, x, y));
            else if (at(c, x, y) != at(d, x, y)) ++glints;
        }
    }
    REQUIRE(glints > 0);
    mask.fill(255);
    // Impacts leave cooling embers only on exposed, visible ground.
    pixels.fill(0xFF888888);
    for (int y = 0; y < clip.h; ++y) std::fill_n(mask.begin() + y * clip.w, 42, 253);
    REQUIRE(draw(a));
    ScorchQuad scorch{44.f, 42.f, 25.f, .9f, 1.f, .36f};
    overlay.scorches = {&scorch, 1};
    REQUIRE(draw(b));
    scorch.heat = 0.f;
    REQUIRE(draw(c));
    int ash = 0, coals = 0;
    for (int y = 0; y < clip.h; ++y) {
        for (int x = 0; x < clip.w; ++x) {
            if (x < 42 || y >= 48) {
                REQUIRE(at(b, x, y) == at(a, x, y) && at(c, x, y) == at(a, x, y));
            } else {
                ash += at(c, x, y)[0] + 25 < at(a, x, y)[0];
                coals += at(b, x, y)[0] > at(c, x, y)[0] + 40;
            }
        }
    }
    REQUIRE(ash > 40 && coals > 2);
    overlay.scorches = {};
    FractureQuad fault{44.f, 42.f, 1.f, 0.f, .06f, .32f};
    overlay.fractures = {&fault, 1};
    REQUIRE(draw(b));
    fault.age = .59f;
    REQUIRE(draw(c));
    int fissure = 0, ejected = 0;
    for (int y = 0; y < clip.h; ++y) {
        for (int x = 0; x < clip.w; ++x) {
            if (x < 42 || y >= 48) {
                REQUIRE(at(b, x, y) == at(a, x, y) && at(c, x, y) == at(a, x, y));
            } else {
                fissure += at(c, x, y) != at(a, x, y);
                ejected += at(b, x, y) != at(c, x, y);
            }
        }
    }
    REQUIRE(fissure > 8 && ejected > 15);
    overlay.fractures = {};
    mask.fill(255);
    overlay.water_shimmer = true;
    // A warm light above the bank casts broken streaks over the water.
    // Compare against the same animated surface with the light switched off.
    pixels.fill(0xFF1F3957);
    constexpr LightQuad flare{47.5f, 27.5f, 39.f, 1.f, .5f, .15f, .9f, true};
    hide(45, 50, 5, 24);
    REQUIRE(draw(a));
    overlay.lights = {&flare, 1};
    REQUIRE(draw(b));
    overlay.weather_seconds = overlay.cloud_seconds = 1.7;
    REQUIRE(draw(c));
    overlay.lights = {};
    REQUIRE(draw(d));
    int warm = 0, moving = 0;
    for (int y = 49; y < 74; ++y) {
        for (int x = 33; x < 62; ++x) {
            const int early = at(b, x, y)[0] - at(a, x, y)[0];
            const int late = at(c, x, y)[0] - at(d, x, y)[0];
            if (x >= 45 && x < 50 && y >= 50) REQUIRE(early == 0 && late == 0);
            if (early > 10 && early > at(b, x, y)[2] - at(a, x, y)[2]) ++warm;
            if (std::abs(early - late) > 5) ++moving;
        }
    }
    REQUIRE(warm > 30 && moving > 20);
    mask.fill(255);
    // Both the foam and the moving light pattern must stay fixed to world
    // coordinates during a pan, including a non-tile-aligned camera offset.
    overlay.lights = {&flare, 1};
    REQUIRE(draw(a));
    auto shifted = flare;
    shifted.x -= 7.f;
    shifted.y -= 4.f;
    overlay.lights = {&shifted, 1};
    overlay.world_origin = {7, 4};
    overlay.water_origin = {-7, -4};
    REQUIRE(draw(b));
    for (int y = 40; y < 72; ++y)
        for (int x = 10; x < 74; ++x)
            for (int ch = 0; ch < 3; ++ch)
                REQUIRE(std::abs(at(a, x + 7, y + 4)[ch] - at(b, x, y)[ch]) <= 2);
    overlay.lights = {};
    overlay.world_origin = overlay.water_origin = {};
    overlay.weather_seconds = overlay.cloud_seconds = 0.;
    REQUIRE(draw(a));
    LightQuad ripple{47.5f, 48.5f, 20.f, .7f, .9f, 1.f, .9f, true, .25f};
    ripple.water_only = true;
    overlay.battlefield = {&ripple, 1};
    REQUIRE(draw(b));
    REQUIRE(at(b, 47, 36) == at(a, 47, 36)); // Dry half of the ellipse.
    REQUIRE(at(b, 47, 60)[2] > at(a, 47, 60)[2] + 60);
    mask[60 * clip.w + 47] = 254;
    REQUIRE(draw(c));
    overlay.battlefield = {};
    REQUIRE(draw(d) && at(c, 47, 60) == at(d, 47, 60)); // A wake passes under a hull.
    overlay.battlefield = {&ripple, 1};
    mask[60 * clip.w + 47] = 255;
    terrain[2 * (2 * 5 + 1) + 1] = 0;
    REQUIRE(draw(c) && at(c, 47, 60) == at(a, 47, 60));
    overlay.battlefield = {};
    // Headlights share the world trail shader. Keep the beam off a masked panel and hidden tiles.
    overlay.water_shimmer = false;
    constexpr TrailVertex cone[]{
        {17.f, 58.f, 0.f,  0.f, 1.f, .85f, .6f, .75f,  0.f, 213.f},
        {17.f, 58.f, 0.f,  2.f, 1.f, .85f, .6f, .75f,  1.f, 213.f},
        {55.f, 58.f, 0.f,  0.f, 1.f, .85f, .6f, .12f,  0.f, 213.f},
        {55.f, 58.f, 0.f,  9.f, 1.f, .85f, .6f, .12f,  1.f, 213.f}
    };
    const TrailRibbon lamp{cone, true, true};
    hide(18, 57, 2, 2);
    REQUIRE(draw(a));
    overlay.headlights = {&lamp, 1};
    REQUIRE(draw(b));
    REQUIRE(at(b, 18, 58) == at(a, 18, 58) && at(b, 32, 58) == at(a, 32, 58));
    REQUIRE(at(b, 21, 58)[0] > at(a, 21, 58)[0] + 70);
    mask[58 * clip.w + 20] = 212; // Foreground roof
    mask[58 * clip.w + 21] = 213; // Light's own hull
    mask[58 * clip.w + 22] = 214; // Background sprite
    REQUIRE(draw(c));
    REQUIRE(at(c, 20, 58) == at(a, 20, 58) && at(c, 21, 58) == at(b, 21, 58) &&
            at(c, 22, 58) == at(b, 22, 58));
    // A tower beam clears the roof, with aircraft, HUD and fog still in front.
    auto raised = std::to_array(cone);
    for (auto& vertex : raised) vertex.sprite_depth = 211.f;
    const TrailRibbon sweep{raised, true, true};
    overlay.headlights = {&sweep, 1};
    mask[58 * clip.w + 22] = 210;
    REQUIRE(draw(c));
    REQUIRE(at(c, 20, 58) == at(b, 20, 58) && at(c, 22, 58) == at(a, 22, 58));
    REQUIRE(at(c, 18, 58) == at(a, 18, 58) && at(c, 32, 58) == at(a, 32, 58));
    mask[58 * clip.w + 22] = 214;
    overlay.headlights = {};
    LightQuad brake{21.5f, 58.5f, 4.f, 1.f, .1f, 0.f, .95f, true, 0.f, true};
    brake.sprite_depth = 213.f;
    overlay.battlefield = {&brake, 1};
    REQUIRE(draw(c));
    REQUIRE(at(c, 20, 58) == at(a, 20, 58) && at(c, 21, 58)[0] > at(a, 21, 58)[0] + 70);
    overlay.battlefield = {};
    overlay.lights = {&brake, 1}; // Muzzle flash uses the regular lights pass.
    REQUIRE(draw(b) && at(b, 20, 58) == at(a, 20, 58) && at(b, 21, 58) == at(c, 21, 58));
    overlay.lights = {};
    const SmokeQuad puff{21.5f, 58.5f, 12.f, 1.f, .25f, true, 213.f};
    overlay.smoke = {&puff, 1};
    REQUIRE(draw(c) && at(c, 20, 58) == at(a, 20, 58) && at(c, 21, 58) != at(a, 21, 58));
    overlay.smoke = {};
    brake.additive = false;
    brake.sprite_depth = 255.f;
    overlay.battlefield = {&brake, 1}; // Tire dust belongs below all three sprites.
    REQUIRE(draw(c) && at(c, 21, 58) == at(a, 21, 58) && at(c, 23, 58) != at(a, 23, 58));
    // The amber marker and the pressure jet are both on the foundation,
    // one depth behind the freighter. Exercise both blend modes.
    mask[58 * clip.w + 21] = foundation_depth - 1;
    mask[58 * clip.w + 22] = foundation_depth;
    LightQuad bay{21.5f, 58.5f, 6.f, 1.f, .59f, .19f, .72f, true, 0.f, true};
    bay.sprite_depth = foundation_depth;
    overlay.battlefield = {&bay, 1};
    REQUIRE(draw(c) && at(c, 21, 58) == at(a, 21, 58) && at(c, 22, 58)[0] > at(a, 22, 58)[0] + 60);
    bay.additive = false;
    bay.billow_phase = .15f;
    REQUIRE(draw(d) && at(d, 21, 58) == at(a, 21, 58) && at(d, 22, 58) != at(a, 22, 58));
    overlay.battlefield = {};
    mask.fill(255);
    terrain.fill(255);
    overlay.water_shimmer = true;
    pixels.fill(0xFF1F3957);
    REQUIRE(draw(a));
    fill(0, 20, clip.w, 10, 0xFFFFF4D6);
    REQUIRE(draw(b) && at(b, 47, 53) == at(a, 47, 53));
    overlay.water_shimmer = false;

    // Measure the additive contribution separately from the day/night terrain underneath it.
    pixels.fill(0xFF585858);
    constexpr LightQuad light{49.5f, 27.5f, 12.f, .2f, .8f, 1.f, .37f, true};
    constexpr BlastQuad fire{72.5f, 52.5f, 13.f, 13.f, .12f, .22f, BlastQuad::Dome, 1.f};
    hide(10, 10, 3, 3);
    REQUIRE(draw(a));
    overlay.lights = {&light, 1};
    overlay.blasts = {&fire, 1};
    REQUIRE(draw(b));
    overlay.ambient_tint = {.20f, .30f, .54f, .43f};
    REQUIRE(draw(c));
    overlay.lights = {};
    overlay.blasts = {};
    REQUIRE(draw(d));
    REQUIRE(at(d, 24, 33)[0] < at(a, 24, 33)[0] - 25 && at(d, 24, 33)[2] > at(d, 24, 33)[0]);
    REQUIRE(at(a, 11, 11) == at(c, 11, 11));
    for (int channel = 0; channel < 3; ++channel) {
        const int day = at(b, 49, 27)[channel] - at(a, 49, 27)[channel];
        const int night = at(c, 49, 27)[channel] - at(d, 49, 27)[channel];
        REQUIRE(day > 10 && std::abs(day - night) <= 2);
    }
    REQUIRE(at(c, 72, 52)[0] >= 240 && at(c, 72, 52)[1] >= 225);

    overlay.ambient_tint = {};
    mask.fill(255);
    for (int x = 0; x < clip.w; ++x) {
        const auto channel = static_cast<std::uint32_t>(24 + 2 * x);
        fill(x, 0, 1, clip.h, 0xFF005000U | (channel << 16) | channel);
    }
    hide(53, 32, 8, 7); // Ring crosses UI on its way out.
    hide(65, 40, 12, 9); // The displaced red sample would otherwise pick up this panel.
    REQUIRE(draw(a));
    overlay.screen_pulse = {20.5f / clip.w, 44.5f / clip.h, .27f, 1.f, 0.f};
    REQUIRE(draw(b));
    REQUIRE(at(b, 59, 52)[0] > at(a, 59, 52)[0] + 7 && at(b, 59, 52)[2] < at(a, 59, 52)[2] - 7);
    REQUIRE(at(b, 57, 35) == at(a, 57, 35));
    REQUIRE(at(b, 60, 44)[0] == at(a, 60, 44)[0] && at(b, 60, 44)[2] < at(a, 60, 44)[2]);
    REQUIRE(at(b, 93, 2) == at(a, 93, 2));
    // The red and blue samples fall outside this narrow hull. The final
    // pulse must not mix in terrain, including any effects painted there.
    mask[52 * clip.w + 59] = 253;
    REQUIRE(draw(c) && at(c, 59, 52) == at(a, 59, 52));
    mask[52 * clip.w + 59] = 255;
    overlay.screen_pulse.kind = 1.f;
    REQUIRE(draw(c));
    REQUIRE(at(c, 59, 52) != at(b, 59, 52) && at(c, 57, 35) == at(a, 57, 35));
    REQUIRE(at(c, 93, 2) == at(a, 93, 2));
    overlay.screen_pulse.age = .999f;
    REQUIRE(draw(d) && d == a);

    // Feed the lightning-only ribbon span (no projectile trails) through the additive pass.
    constexpr std::array<Point, 6> path{{{28, -8}, {41, 12}, {34, 34}, {52, 53}, {45, 70}, {45, 72}}};
    std::array<TrailVertex, path.size() * 2> sheath{}, core{};
    const auto fill_ribbon = [&](auto& out, float half_width, float r, float g, float alpha) {
        for (std::size_t i = 0; i < path.size(); ++i) {
            const float x = path[i].x + .5f, y = path[i].y + .5f;
            out[2 * i] = {x, y, -half_width, 0.f, r, g, 1.f, alpha, -1.f};
            out[2 * i + 1] = {x, y, half_width, 0.f, r, g, 1.f, alpha, 1.f};
        }
    };
    fill_ribbon(sheath, 10.f, .36f, .56f, .50f);
    fill_ribbon(core, 2.4f, .94f, .99f, .95f);
    const std::array<TrailRibbon, 2> lightning{{{sheath, true, false}, {core, true, false}}};
    overlay.screen_pulse = {};
    overlay.color_grade = true;
    mask.fill(255);
    hide(30, 30, 10, 9);
    for (int i = 0; i < 2 * overlay.fog_width; ++i) fog[i * 2 + 1] = 255;
    pixels.fill(0xFF202020);
    REQUIRE(draw(a));
    overlay.vortex_lightning = lightning;
    REQUIRE(draw(b));
    for (const auto joint : {Point{52, 53}, Point{45, 70}}) {
        const auto bolt = at(b, joint.x, joint.y);
        REQUIRE(bolt[0] > 170 && bolt[1] > 205 && bolt[2] >= bolt[1]);
    }
    REQUIRE(at(b, 47, 53)[2] > at(a, 47, 53)[2] + 30);
    REQUIRE(at(b, 34, 34) == at(a, 34, 34) && at(b, 41, 12) == at(a, 41, 12));
    REQUIRE(at(b, 80, 53) == at(a, 80, 53));
    return true;
}
#endif

bool WeatherVeilReadback(Presenter& context, int drawable_height) {
    using dk::atmosphere::Biome;
    using namespace dk::video_gl;
    constexpr int width = 100, height = 84;
    constexpr Viewport view{5, 6, width, height}, clip{3, 4, 92, 76};
    using Rgb = std::array<GLubyte, 4>;
    using Image = std::array<Rgb, clip.w * clip.h>;
    constexpr Rgb base{0x60, 0x50, 0x40, 255};
    std::array<std::uint32_t, width * height> pixels{};
    pixels.fill(0xFF605040);
    std::array<std::uint8_t, clip.w * clip.h> mask{};
    mask.fill(255);
    for (int y = 12; y < 25; ++y)
        std::fill_n(mask.begin() + y * clip.w + 17, 12, 0);

    constexpr std::uint8_t clear_fog[]{0, 0};
    std::array<std::uint8_t, 5 * 5 * 2> shroud{};
    for (std::size_t i = 1; i < shroud.size(); i += 2) shroud[i] = 255;
    EnhancedOverlay overlay{};
    overlay.clip = clip;
    overlay.mask = mask.data();
    overlay.fog = clear_fog;
    overlay.fog_width = overlay.fog_height = 1;
    overlay.world_origin = {-9, -6};
    overlay.map_size = {73, 59};
    std::string error;
    REQUIRE(context.SetScalingFilter(dk::sdl_video::ScalingFilter::Off, error));
    REQUIRE(context.AllocateFrame(width, height, false, error));
    const auto draw = [&](Image& image) {
        if (!context.PrepareOverlay(overlay, error) || !context.Draw(pixels.data(), view, drawable_height, &error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return false;
        }
        context.DrawOverlay(overlay);
        glReadPixels(view.x + clip.x, drawable_height - view.y - clip.y - clip.h, clip.w, clip.h,
                     GL_RGBA, GL_UNSIGNED_BYTE, image.data());
        return glGetError() == GL_NO_ERROR;
    };
    const auto at = [](const Image& image, int x, int y) -> const Rgb& {
        return image[(clip.h - 1 - y) * clip.w + x];
    };
    const auto difference = [](const Rgb& a, const Rgb& b) {
        return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
    };

    Image neutral{}, early{}, late{}, panned{}, shaded{};
    overlay.weather_seconds = 0.75;
    REQUIRE(draw(neutral));
    overlay.weather_seconds = 4.4;
    REQUIRE(draw(late) && neutral == late);
    REQUIRE(std::ranges::all_of(neutral, [&](const auto& pixel) { return pixel == base; }));
    overlay.fog = shroud.data();
    overlay.fog_width = overlay.fog_height = 5;
    REQUIRE(draw(shaded) && at(shaded, 40, 40) != base);

    for (const auto biome : {Biome::Snow, Biome::Barren, Biome::Jungle, Biome::Alien}) {
        overlay.biome = biome;
        overlay.fog = clear_fog;
        overlay.fog_width = overlay.fog_height = 1;
        overlay.weather_seconds = 0.75;
        REQUIRE(draw(early));
        overlay.weather_seconds = 4.4;
        REQUIRE(draw(late));
        int visible = 0, animated = 0;
        for (int y = 0; y < clip.h; ++y) {
            for (int x = 0; x < clip.w; ++x) {
                if (!mask[y * clip.w + x] || x < 9 || x >= 82 || y < 6 || y >= 65) {
                    REQUIRE(at(early, x, y) == base && at(late, x, y) == base);
                } else {
                    visible += difference(at(early, x, y), base) >= 12;
                    animated += difference(at(early, x, y), at(late, x, y)) >= 8;
                }
            }
        }
        const bool rain = biome == Biome::Jungle;
        const int min_visible = rain ? 15 : 90, min_animated = rain ? 45 : 75;
        if (visible <= min_visible || animated <= min_animated)
            std::fprintf(stderr, "Weather biome %d: %d visible, %d animated pixels\n",
                         static_cast<int>(biome), visible, animated);
        REQUIRE(visible > min_visible && animated > min_animated);

        if (rain || biome == Biome::Snow) {
            Image before{}, translated{};
            int down = 0, up = 0, still = 0;
            // Look for sparse streaks or individual bright flakes above the
            // softer snow banks. Flakes travel more slowly and sway sideways.
            for (const double time : {0.75, 0.985, 1.31, 2.08, 3.2, 4.7, 5.9, 7.1}) {
                overlay.weather_seconds = time;
                REQUIRE(draw(before));
                overlay.weather_seconds = time + (rain ? 0.025 : 0.10);
                REQUIRE(draw(translated));
                for (int y = rain ? 21 : 11; y < (rain ? 51 : 60); ++y) {
                    for (int x = 33; x < 77; ++x) {
                        if (difference(at(before, x, y), base) < (rain ? 9 : 33)) continue;
                        const auto matches = [&](int direction) {
                            if (!rain) {
                                for (int dy = 2; dy <= 4; ++dy)
                                    for (int dx = 0; dx <= 4; ++dx)
                                        if (difference(at(translated, x + direction * dx, y + direction * dy), base) >= 30)
                                            return true;
                                return false;
                            }
                            for (int dy = 5; dy <= 14; ++dy) {
                                const int dx = static_cast<int>(std::lround(0.24 * dy));
                                if (difference(at(translated, x + direction * dx, y + direction * dy), base) >= 9)
                                    return true;
                            }
                            return false;
                        };
                        down += matches(1);
                        up += matches(-1);
                        still += difference(at(translated, x, y), base) >= (rain ? 9 : 30);
                    }
                }
            }
            const int min_down = rain ? 20 : 5;
            if (down < min_down || down <= 2 * up || 2 * down <= 3 * still)
                std::fprintf(stderr, "%s translation: %d down, %d up, %d stationary\n",
                             rain ? "Rain" : "Snow", down, up, still);
            REQUIRE(down >= min_down && down > 2 * up && 2 * down > 3 * still);
            overlay.weather_seconds = 4.4;
        }

        overlay.world_origin = {-5, -3};
        REQUIRE(draw(panned));
        for (int y = 30; y < 55; ++y)
            for (int x = 35; x < 70; ++x)
                REQUIRE(difference(at(panned, x, y), at(late, x + 4, y + 3)) <= 1);
        overlay.world_origin = {-9, -6};

        overlay.fog = shroud.data();
        overlay.fog_width = overlay.fog_height = 5;
        REQUIRE(draw(late) && late == shaded);
    }
    return true;
}

bool Readback(bool& core_available) {
    std::string info, error;
    const Window window{Presenter::CreateGlWindow("Dark Reign GL readback", 116, 101, SDL_WINDOW_HIDDEN, error)};
    Context context;
    if (!window.handle || !context.Open(window.handle, info, error)) {
        std::fprintf(stderr, "BLOCKED: desktop OpenGL 2.1+ window/context required: %s\n", error.c_str());
        return false;
    }
    std::puts(info.c_str());
    using GetWglExtensions = const char* (WINAPI*)(HDC);
    const auto get_extensions = reinterpret_cast<GetWglExtensions>(SDL_GL_GetProcAddress("wglGetExtensionsStringARB"));
    const auto* extensions = get_extensions ? get_extensions(wglGetCurrentDC()) : nullptr;
    core_available = extensions && std::strstr(extensions, "WGL_ARB_create_context_profile") &&
                     SDL_GL_GetProcAddress("wglCreateContextAttribsARB");
    const auto original_context = SDL_GL_GetCurrentContext();
    int w{}, h{};
    SDL_GL_GetDrawableSize(window.handle, &w, &h);

    constexpr std::uint32_t corners[]{0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFFFFF00};
    auto viewport = FitViewport(2, 2, w, h);
    REQUIRE(viewport.w >= 8 && viewport.h >= 8 && viewport.x > 0);
    REQUIRE(context.AllocateFrame(2, 2, false, error));
    REQUIRE(context.Draw(corners, viewport, h));
    REQUIRE(Pixel(viewport.x, viewport.y, h, 0xFF0000));
    REQUIRE(Pixel(viewport.x + viewport.w - 1, viewport.y, h, 0x00FF00));
    REQUIRE(Pixel(viewport.x, viewport.y + viewport.h - 1, h, 0x0000FF));
    REQUIRE(Pixel(viewport.x + viewport.w - 1, viewport.y + viewport.h - 1, h, 0xFFFF00));
    REQUIRE(Pixel(viewport.x + viewport.w / 4, viewport.y + viewport.h / 4, h, 0xFF0000));
    REQUIRE(Pixel(viewport.x - 1, h / 2, h, 0));
    REQUIRE(Pixel(viewport.x + viewport.w, h / 2, h, 0));
    REQUIRE(context.Swap(&error));

    constexpr std::uint32_t changed[]{0xFFFF0000, 0xFF00FF00, 0xFF00FFFF, 0xFFFF00FF};
    REQUIRE(context.Draw(changed, viewport, h));
    REQUIRE(Pixel(viewport.x, viewport.y, h, 0xFF0000));
    REQUIRE(Pixel(viewport.x + viewport.w - 1, viewport.y, h, 0x00FF00));
    REQUIRE(Pixel(viewport.x, viewport.y + viewport.h - 1, h, 0x00FFFF));
    REQUIRE(Pixel(viewport.x + viewport.w - 1, viewport.y + viewport.h - 1, h, 0xFF00FF));
    REQUIRE(context.Draw(corners, viewport, h));
    REQUIRE(Pixel(viewport.x, viewport.y + viewport.h - 1, h, 0x0000FF));
    REQUIRE(Pixel(viewport.x + viewport.w - 1, viewport.y + viewport.h - 1, h, 0xFFFF00));

    context.ReleaseFrame();
    REQUIRE(!context.HasFrame() && SDL_GL_GetCurrentContext() == original_context);
    REQUIRE(!context.AllocateFrame(0, 1, true, error));
    REQUIRE(!context.HasFrame() && error.find("GL_MAX_TEXTURE_SIZE") != std::string::npos);
    constexpr std::uint32_t transition[]{0xFF0000FF, 0xFFFF0000};
    REQUIRE(context.AllocateFrame(2, 1, true, error));
    viewport = FitViewport(2, 1, w, h);
    REQUIRE(viewport.y > 0);
    REQUIRE(context.Draw(transition, viewport, h));
    const int middle = viewport.w / 2;
    const auto red = static_cast<unsigned>(std::lround(255 * (2.0 * (middle + 0.5) / viewport.w - 0.5)));
    REQUIRE(Pixel(viewport.x + middle, h / 2, h, (red << 16) | (255 - red), 1));
    REQUIRE(Pixel(viewport.x, h / 2, h, 0x0000FF));
    REQUIRE(Pixel(viewport.x + viewport.w - 1, h / 2, h, 0xFF0000));
    REQUIRE(Pixel(w / 2, viewport.y - 1, h, 0));
    REQUIRE(Pixel(w / 2, viewport.y + viewport.h, h, 0));
    REQUIRE(context.Swap(&error));
    REQUIRE(ShaderReadback(context, h));
    REQUIRE(OverlayReadback(context, h));
    REQUIRE(world_shake_fixture::verify(context, dk::video_gl::FrameFormat::Rgba, h, glReadPixels, glGetError));
    REQUIRE(bloom_trail_fixture::verify(context, dk::video_gl::FrameFormat::Rgba, h, glReadPixels, glGetError));
    REQUIRE(blast_overlay_fixture::verify(
        context, dk::video_gl::FrameFormat::Rgba, h, glReadPixels, glGetError));
    REQUIRE(WeatherVeilReadback(context, h));
#ifndef DARKREIGN_PORTMASTER
    REQUIRE(CombatOverlayReadback(context, h));
#endif
    context.Close();
    context.Close();
    REQUIRE(!SDL_GL_GetCurrentContext());
    return true;
}

bool Refusal(bool core_available) {
    std::string info, error;
    const Window window{core_available ?
        Presenter::CreateGlWindow("Dark Reign GL refusal", 64, 64, SDL_WINDOW_HIDDEN, error) :
        SDL_CreateWindow("Dark Reign GL refusal", 0, 0, 64, 64, SDL_WINDOW_HIDDEN)};
    REQUIRE(window.handle);
    if (core_available) {
        REQUIRE(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) == 0);
        REQUIRE(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3) == 0);
        REQUIRE(SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE) == 0);
    }
    Context context;
    const bool opened = context.Open(window.handle, info, error);
    REQUIRE(!opened && !context.HasFrame() && !SDL_GL_GetCurrentContext());
    REQUIRE(info.empty());
    // A 2.1-only driver can refuse the core context at creation. If a core
    // context is created, the fixed-function capability probe must reject it.
    REQUIRE(error.find("compatibility/double-buffered RGB8 setup failed") != std::string::npos ||
            error.starts_with("SDL_GL_CreateContext: "));
    std::printf("Refusal: %s\n", error.c_str());
    return true;
}

bool UploadStartsWith(std::uint32_t argb) {
    GLint texture{}, w{}, h{};
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    if (!texture) return false;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
    if (w != 640 || h != 480) return false;
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(w) * h);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());
    return glGetError() == GL_NO_ERROR && pixels.front() == argb;
}

void WriteRgb565(void* pixels, int, int, void*) {
    *static_cast<std::uint16_t*>(pixels) = 0x07E0;
}

bool VideoLifecycle() {
    const struct Teardown {
        ~Teardown() { dk::Video_DestroyWindow(); }
    } teardown;
    const auto hwnd = dk::Video_CreateWindow(nullptr, nullptr, "Dark Reign video lifecycle", SW_SHOWNORMAL);
    REQUIRE(hwnd && dk::Video_HasSDLWindow() && IsWindow(hwnd));
    const auto context = SDL_GL_GetCurrentContext();
    REQUIRE(context);
    auto* const window = SDL_GL_GetCurrentWindow();
    REQUIRE(window);
    REQUIRE(dk::Video_Init(hwnd, 640, 480, 8, 1) && dk::Video_OffScreenPitch() == 640);
    std::array<PALETTEENTRY, 256> palette{};
    palette[1].peRed = 255;
    palette[2].peBlue = 255;
    dk::Video_SetPalette(palette.data(), 0, 256);
    REQUIRE(UploadStartsWith(0xFF000000));
    REQUIRE(dk::Video_LockOffScreen() == 0 && dk::Video_OffScreenPtr());
    dk::Video_OffScreenPtr()[0] = 1;
    int worker_result = E_FAIL;
    std::thread worker([&] {
        if (SDL_GL_GetCurrentContext()) return;
        worker_result = dk::Video_UnlockOffScreen() | dk::Video_BlitOffScreen() | dk::Video_FlipPages();
        if (SDL_GL_GetCurrentContext()) worker_result = E_FAIL;
    });
    worker.join();
    REQUIRE(worker_result == 0);
    REQUIRE(UploadStartsWith(0xFF000000));
    dk::Video_ServicePendingPresent();
    REQUIRE(SDL_GL_GetCurrentContext() == context && UploadStartsWith(0xFFFF0000));

    SDL_MinimizeWindow(window);
    REQUIRE(dk::Video_PumpEvents(false, nullptr));
    REQUIRE(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED);
    REQUIRE(dk::Video_LockOffScreen() == 0);
    dk::Video_OffScreenPtr()[0] = 2;
    REQUIRE(dk::Video_UnlockOffScreen() == 0 && dk::Video_BlitOffScreen() == 0 && dk::Video_FlipPages() == 0);
    REQUIRE(UploadStartsWith(0xFFFF0000));
    SDL_RestoreWindow(window);
    SDL_SetWindowSize(window, 960, 540);
    REQUIRE(dk::Video_PumpEvents(false, nullptr));
    REQUIRE(UploadStartsWith(0xFF0000FF));
    int w{}, h{};
    SDL_GL_GetDrawableSize(window, &w, &h);
    const auto aspect = FitViewport(640, 480, w, h);
    std::array<GLint, 4> viewport{};
    glGetIntegerv(GL_VIEWPORT, viewport.data());
    REQUIRE(aspect.x > 0 && viewport[0] == aspect.x && viewport[1] == h - aspect.y - aspect.h &&
            viewport[2] == aspect.w && viewport[3] == aspect.h);
    palette[2] = {255, 255, 0, 0};
    dk::Video_SetPalette(palette.data(), 2, 1);
    REQUIRE(UploadStartsWith(0xFFFFFF00));

    dk::Video_Close(hwnd);
    dk::Video_Close(hwnd);
    REQUIRE(!dk::Video_OffScreenPtr() && dk::Video_LockOffScreen() != 0);
    dk::Video_Change_BitDepth(16);
    REQUIRE(dk::Video_Ok() && dk::Video_OffScreenPitch() == 1280);
    dk::Video_Direct(WriteRgb565, nullptr);
    REQUIRE(UploadStartsWith(0xFF00FF00));
    dk::Video_Change_BitDepth(8);
    REQUIRE(dk::Video_Ok() && dk::Video_OffScreenPitch() == 640);
    REQUIRE(SDL_GL_GetCurrentContext() == context && IsWindow(hwnd));
    REQUIRE(!dk::Video_Init(hwnd, 640, 480, 24, 1) && !dk::Video_OffScreenPtr());
    REQUIRE(dk::Video_LockOffScreen() != 0 && SDL_GL_GetCurrentContext() == context);

    // Defer the first frame, then remove the current context to make the
    // real upload fail on restore. A movie's subsequent depth reset must
    // not erase the failure that the application uses for its exit status.
    SDL_MinimizeWindow(window);
    REQUIRE(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED);
    REQUIRE(dk::Video_Init(hwnd, 640, 480, 16, 1));
    REQUIRE(!dk::Video_StartupPresentFailed());
    REQUIRE(SDL_GL_MakeCurrent(window, nullptr) == 0);
    SDL_RestoreWindow(window);
    dk::Video_ServicePendingPresent();
    REQUIRE(dk::Video_StartupPresentFailed());
    REQUIRE(SDL_GL_MakeCurrent(window, context) == 0);
    dk::Video_Change_BitDepth(8);
    REQUIRE(dk::Video_Ok() && dk::Video_StartupPresentFailed());

    dk::Video_DestroyWindow();
    REQUIRE(!dk::Video_HasSDLWindow() && !IsWindow(hwnd) && !SDL_GL_GetCurrentContext());
    REQUIRE(!dk::Video_OffScreenPtr() && !dk::Video_StartupPresentFailed());
    return true;
}

bool CheckWindowMode(const dk::sdl_video::Config& config) {
    const struct Teardown {
        ~Teardown() {
            dk::Video_DestroyWindow();
            dk::sdl_video::SetConfig({});
        }
    } teardown;
    dk::sdl_video::SetConfig(config);
    const auto hwnd = dk::Video_CreateWindow(nullptr, nullptr, "Dark Reign window mode", SW_SHOWNORMAL);
    auto* const window = SDL_GL_GetCurrentWindow();
    REQUIRE(hwnd && window);

    const auto check_windowed = [&] {
        constexpr Uint32 mode_flags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE;
        const Uint32 expected = config.borderless ? SDL_WINDOW_BORDERLESS : SDL_WINDOW_RESIZABLE;
        REQUIRE((SDL_GetWindowFlags(window) & mode_flags) == expected);
        const auto frame_style = GetWindowLongPtrW(hwnd, GWL_STYLE) & (WS_CAPTION | WS_THICKFRAME);
        REQUIRE(frame_style == (config.borderless ? 0 : (WS_CAPTION | WS_THICKFRAME)));
        int w{}, h{};
        SDL_GetWindowSize(window, &w, &h);
        REQUIRE(w == 640 * config.scale && h == 480 * config.scale);
        return true;
    };
    const auto alt_enter = [&] {
        SDL_Event event{};
        event.type = SDL_KEYDOWN;
        event.key.windowID = SDL_GetWindowID(window);
        event.key.keysym.sym = SDLK_RETURN;
        event.key.keysym.mod = KMOD_LALT;
        REQUIRE(SDL_PushEvent(&event) == 1);
        REQUIRE(dk::Video_PumpEvents(false, nullptr));
        return true;
    };

    if (!config.fullscreen) {
        REQUIRE(check_windowed());
        REQUIRE(alt_enter());
    }
    REQUIRE((SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP);
    REQUIRE(alt_enter());
    REQUIRE(check_windowed());
    return true;
}

constexpr int redraw_frames = 84;

unsigned ScrollIndex(int x, int y, int frame) {
    x += frame * 3;
    y += frame;
    return static_cast<unsigned>(((x / 8) * 7 ^ (y / 7) * 3 ^ (x + y) / 5 ^ (x + y * 2) / 13) & 255);
}

template<class Populate, class Draw>
bool TimeScrolling(const char* label, dk::sdl_video::ScalingFilter filter, Populate populate, Draw draw) {
    using Clock = std::chrono::steady_clock;
    std::array<double, redraw_frames - 12> timings{};
    for (int frame = 0; frame < redraw_frames; ++frame) {
        populate(frame);
        const auto start = Clock::now();
        REQUIRE(draw());
        glFinish();
        const auto end = Clock::now();
        if (frame >= 12) timings[frame - 12] = std::chrono::duration<double, std::milli>(end - start).count();
    }
    REQUIRE(glGetError() == GL_NO_ERROR);
    std::sort(timings.begin(), timings.end());
    std::printf("%s %-6s median %.3f ms, p95 %.3f ms\n", label, dk::sdl_video::ScalingFilterName(filter),
                timings[timings.size() / 2], timings[timings.size() * 95 / 100]);
    return true;
}

bool BenchmarkPixelFilters() {
    using namespace dk::sdl_video;
    constexpr int width = 640, height = 480;
    std::array<std::uint32_t, 256> colors{};
    for (unsigned i = 0; i < colors.size(); ++i)
        colors[i] = 0xFF000000U | ((i * 13 & 255) << 16) | ((i * 7 & 255) << 8) | (i * 23 & 255);

    {
        std::string info, error;
        const Window window{Presenter::CreateGlWindow("Scaling filter benchmark", width * 3, height * 3,
                                                       SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS, error)};
        Context context;
        REQUIRE(window.handle && context.Open(window.handle, info, error));
        std::puts(info.c_str());
        int drawable_w{}, drawable_h{};
        SDL_GL_GetDrawableSize(window.handle, &drawable_w, &drawable_h);
        REQUIRE(drawable_w >= width * 3 && drawable_h >= height * 3);
        REQUIRE(context.AllocateFrame(width, height, false, error));
        std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height);
        const auto populate = [&](int frame) {
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x)
                    pixels[y * width + x] = colors[ScrollIndex(x, y, frame)];
        };
        for (const int zoom : {2, 3}) {
            const dk::video_gl::Viewport viewport{0, 0, width * zoom, height * zoom};
            for (const auto filter : scaling_filters) {
                if (!context.SetScalingFilter(filter, error)) {
                    std::fprintf(stderr, "%s\n", error.c_str());
                    return false;
                }
                REQUIRE(TimeScrolling(zoom == 2 ? "640x480 at 2x" : "640x480 at 3x", filter, populate, [&] {
                    return context.Draw(pixels.data(), viewport, drawable_h, &error);
                }));
            }
        }
    }

    const struct Teardown {
        ~Teardown() { dk::Video_DestroyWindow(); dk::Video_SetMouseCapture(true); SetConfig({}); }
    } teardown;
    SetConfig({.borderless = true});
    dk::Video_SetMouseCapture(false);
    const auto hwnd = dk::Video_CreateWindow(nullptr, nullptr, "Dynamic gameplay filter benchmark", SW_SHOWNORMAL);
    REQUIRE(hwnd);
    auto settings = GetDisplaySettings();
    settings.resolution = {1280, 960};
    REQUIRE(ApplyDisplaySettings(settings));
    settings = GetDisplaySettings();
    REQUIRE(settings.resolution == (Resolution{1280, 960}));
    REQUIRE(dk::Video_Init(hwnd, width, height, 8, 1));
    dk::Video_SetDynamicGameplayMode(true);
    REQUIRE(dk::Video_DynamicGameplayMode());
    REQUIRE(dk::Video_ResizeFrame(settings.resolution.width, settings.resolution.height));
    SDL_GL_SetSwapInterval(0);
    std::printf("Dynamic 1:1 benchmark swap interval: %d\n", SDL_GL_GetSwapInterval());
    std::array<PALETTEENTRY, 256> palette{};
    for (std::size_t i = 0; i < colors.size(); ++i) {
        palette[i].peRed = static_cast<BYTE>(colors[i] >> 16);
        palette[i].peGreen = static_cast<BYTE>(colors[i] >> 8);
        palette[i].peBlue = static_cast<BYTE>(colors[i]);
    }
    REQUIRE(dk::Video_SetPalette(palette.data(), 0, 256) == 0);
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(settings.resolution.width) * settings.resolution.height);
    const auto populate = [&](int frame) {
        for (int y = 0; y < settings.resolution.height; ++y)
            for (int x = 0; x < settings.resolution.width; ++x)
                pixels[y * settings.resolution.width + x] = static_cast<std::uint8_t>(ScrollIndex(x, y, frame));
    };
    for (const auto filter : scaling_filters) {
        settings.filter = filter;
        REQUIRE(ApplyDisplaySettings(settings) && GetDisplaySettings().filter == filter);
        REQUIRE(TimeScrolling("dynamic 1280x960 1:1", filter, populate, [&] {
            dk::Video_Direct([](void* dst, int pitch, int rows, void* src) {
                std::memcpy(dst, src, static_cast<std::size_t>(pitch) * rows);
            }, pixels.data());
            return true;
        }));
        std::array<GLint, 4> viewport{};
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        REQUIRE(viewport[2] == settings.resolution.width && viewport[3] == settings.resolution.height);
    }
    return true;
}

} // namespace

namespace dk {
void standalone_startup_stage(const char*) {}
}

int main(int argc, char** argv) {
    if (!LoadTestOriginalData(DARKREIGN_TEST_ORIGINAL_EXE)) return 1;
    dk::original_data::RefreshGraphRuntimeData();
    SDL_SetMainReady();
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "BLOCKED: SDL video initialization: %s\n", SDL_GetError());
        return 1;
    }
    if (argc == 2 && std::strcmp(argv[1], "--benchmark-filters") == 0) {
        const bool passed = BenchmarkPixelFilters();
        SDL_Quit();
        return passed ? 0 : 1;
    }
    bool core_available = false;
    const bool presenter_passed = Readback(core_available) && Refusal(core_available);
    SDL_Quit();
    return presenter_passed && VideoLifecycle() && CheckWindowMode({}) &&
           CheckWindowMode({.fullscreen = true}) &&
           CheckWindowMode({.borderless = true, .scale = 2}) ? 0 : 1;
}
