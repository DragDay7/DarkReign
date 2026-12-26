#include "core/dk_data.h"
#include "core/dk_globals.h"
#include "core/line.h"
#include "platform/sdl_video_options.h"
#include "platform/video_gl.h"
#include "render/enhanced_visuals.h"
#include "render/graph.h"
#include "render/video.h"
#include "render/video_display.h"
#include "pixel_filter_fixture.h"

#include <SDL.h>
#define SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#include <SDL_opengles2.h>
#undef SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#include "world_shake_fixture.h"
#include "bloom_trail_fixture.h"
#include "blast_overlay_fixture.h"
#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {

using namespace dk;

struct Point { int x, y; };

struct Readback {
    decltype(&glReadPixels) read{};
    decltype(&glGetError) error{};
    decltype(&glGetIntegerv) integer{};
    decltype(&glGetTexParameteriv) tex_parameter{};
    std::array<Point, 4> points{};
    std::array<std::uint32_t, 4> pixels{};
    unsigned sequence{};
    GLenum error_code{};
    GLint alignment{}, min_filter{}, mag_filter{};
} frame;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void expect(unsigned sequence, const std::array<std::uint32_t, 4>& colors, GLint alignment, GLint filter) {
    require(frame.sequence > sequence, "No new frame presented");
    require(frame.error_code == GL_NO_ERROR && frame.error() == GL_NO_ERROR, "Unexpected GLES error");
    require(frame.alignment == alignment, "Wrong unpack alignment for the active presenter");
    require(frame.min_filter == filter && frame.mag_filter == filter, "Wrong filtering for the active presenter");
    for (std::size_t i = 0; i < colors.size(); ++i) {
        if (frame.pixels[i] != (colors[i] & 0xFFFFFFU)) {
            std::fprintf(stderr, "Pixel (%d,%d) was #%06x, expected #%06x\n", frame.points[i].x,
                         frame.points[i].y, frame.pixels[i], colors[i] & 0xFFFFFFU);
            throw std::runtime_error("Exact RGB readback mismatch");
        }
    }
}

void solid_index(std::uint8_t index) {
    Video_Direct([](void* pixels, int pitch, int height, void* context) {
        std::fill_n(static_cast<std::uint8_t*>(pixels), static_cast<std::size_t>(pitch) * height,
                    *static_cast<const std::uint8_t*>(context));
    }, &index);
}

const void* primary_address() {
    const void* address = nullptr;
    Video_Direct([](void* pixels, int, int, void* context) {
        *static_cast<const void**>(context) = pixels;
    }, &address);
    return address;
}

void test_indexed(HWND__* window) {
    constexpr int width = 642, height = 480;
    require(Video_ResizeFrame(width, height), "Cannot resize the indexed frame");
    require(Video_OffScreenPitch() == width, "Expected unpadded 642-byte indexed pitch");

    // At 1:1 scale, the first two samples are only two pixels from the left
    // edge. Padding each source row to four bytes would shift them into the
    // next horizontal band well before row 100.
    frame.points = {{{2, 100}, {215, 100}, {2, 380}, {215, 380}}};
    std::array<PALETTEENTRY, 256> palette{};
    palette[0] = {35, 57, 91, 0};
    palette[1] = {175, 89, 15, 0};
    palette[126] = {35, 75, 105, 0};
    palette[127] = {21, 107, 219, 0};
    palette[255] = {81, 163, 63, 0};
    const auto pack = [&](int index, int brightness) {
        const auto& c = palette[index];
        return Video_PackPaletteEntry(c.peRed, c.peGreen, c.peBlue, brightness);
    };
    const auto expected = [&](bool reverse, int brightness) {
        return reverse ? std::array{pack(255, brightness), pack(127, brightness), pack(1, brightness), pack(0, brightness)}
                       : std::array{pack(0, brightness), pack(1, brightness), pack(127, brightness), pack(255, brightness)};
    };
    const auto flip = [&](bool reverse) {
        constexpr std::array<std::uint8_t, 4> indices{0, 1, 127, 255};
        require(Video_LockOffScreen() == 0, "Offscreen lock failed");
        auto* pixels = Video_OffScreenPtr();
        for (int y = 0; y < height; ++y) {
            const int band = y >= height / 2 ? 2 : 0;
            auto* row = pixels + y * width;
            std::fill_n(row, 160, indices[reverse ? 3 - band : band]);
            std::fill_n(row + 160, 160, indices[reverse ? 2 - band : band + 1]);
            std::fill_n(row + 320, width - 320, indices[reverse ? 3 - band : band]);
        }
        require(Video_UnlockOffScreen() == 0 && Video_BlitOffScreen() == 0, "Offscreen blit failed");
        const auto seq = frame.sequence;
        require(Video_FlipPages() == 0, "Indexed flip failed");
        expect(seq, expected(reverse, 5), 1, GL_NEAREST);
    };

    require(Video_SetPalette(palette.data(), 0, 256) == 0, "Initial palette setup failed");
    const auto original = primary_address();
    flip(false);
    const auto front = primary_address();
    require(front && front != original, "First flip did not exchange buffer storage");
    flip(true);
    require(primary_address() == original, "Second flip did not restore original buffer storage");

    // The enhanced frame must still upload indices and preserve later UI pixels.
    SetEnhancedVisuals(true);
    require(Video_LockOffScreen() == 0, "Gameplay offscreen lock failed");
    auto* world = Video_OffScreenPtr();
    std::fill_n(world, width * height, std::uint8_t{127});
    TILE_BITMAP bitmap{world, 0, width, height};
    mist::FadeGrid fog;
    constexpr std::array<std::uint8_t, 4> shroud{2, 2, 2, 2};
    fog.update(2, 2, {0, 0, 2, 2}, shroud, 0.f);
    visuals::capture_world(bitmap, {0, 0, 240, 144}, {{0, 0, 10, 6}, 0, 0}, &fog, 2.);
    world[100 * width + 215] = 1;
    auto seq = frame.sequence;
    require(Video_UnlockOffScreen() == 0 && Video_BlitOffScreen() == 0 && Video_FlipPages() == 0,
            "Enhanced frame flip failed");
    const auto dark = frame.pixels[0];
    require(dark >= 0x040608U && dark <= 0x0B0D10U && (dark & 255U) <= 16,
            "World pixel was not shrouded in true color");
    expect(seq, {dark, pack(1, 5), pack(127, 5), pack(127, 5)}, 1, GL_NEAREST);
    require(!visuals::has_composite_frame(), "Gameplay capture survived presentation");

    // Exercise the real gameplay capture and light program over Indexed8.
    constexpr std::uint8_t terrain_index = 126;
    map_width() = map_height() = 32;
    const auto previous_fog = fog_visibility_enabled, previous_shroud = fog_shroud_enabled;
    fog_visibility_enabled = fog_shroud_enabled = 0;
    require(Video_LockOffScreen() == 0, "Point light frame lock failed");
    world = Video_OffScreenPtr();
    bitmap.pixels = world;
    std::fill_n(world, width * height, terrain_index);
    const GRAPH_CLIP_RECT light_clip{0, 0, 240, 144};
    visuals::record_sky({}, 0, 0, map_width() * 24, map_height() * 24, 0.);
    visuals::record_gameplay(0);
    atmosphere::notify_explosion_light(24, 2, 100);
    atmosphere::notify_explosion_light(24, 215, 100);
    visuals::capture_world(bitmap, light_clip);
    world[100 * width + 215] = 1;
    seq = frame.sequence;
    require(Video_UnlockOffScreen() == 0 && Video_BlitOffScreen() == 0 && Video_FlipPages() == 0,
            "Point light frame flip failed");
    const auto lit = frame.pixels[0];
    require(((lit >> 16U) & 255U) > ((pack(terrain_index, 5) >> 16U) & 255U) + 32, "Point light was not additive");
    expect(seq, {lit, pack(1, 5), pack(terrain_index, 5), pack(terrain_index, 5)}, 1, GL_NEAREST);

    SetEnhancedVisuals(false);
    SetEnhancedVisuals(true);
    Line_Init();
    for (int y = 0; y < map_height(); ++y)
        for (int x = 0; x < map_width(); ++x) map_rows()[y][x].tile_variants = 1;
    frame.points = {{{2, 100}, {215, 100}, {190, 100}, {2, 380}}};
    std::uint32_t dry = 0;
    const auto effects = [&](double seconds) {
        require(Video_LockOffScreen() == 0, "Water/smoke frame lock failed");
        bitmap.pixels = Video_OffScreenPtr();
        std::fill_n(bitmap.pixels, width * height, terrain_index);
        visuals::record_sky({}, 0, 0, map_width() * 24, map_height() * 24, seconds);
        visuals::record_gameplay(0);
        visuals::capture_world(bitmap, light_clip);
        bitmap.pixels[100 * width + 215] = 1;
        const auto previous = frame.sequence;
        require(Video_UnlockOffScreen() == 0 && Video_BlitOffScreen() == 0 && Video_FlipPages() == 0,
                "Water/smoke frame flip failed");
        if (seconds == 0.) dry = frame.pixels[2]; // The grade also applies to the dry world pixel.
        expect(previous, {frame.pixels[0], pack(1, 5), dry, pack(terrain_index, 5)}, 1, GL_NEAREST);
        return frame.pixels[0];
    };
    const unsigned dry_green = (effects(0.) >> 8U) & 255U;
    for (int y = 0; y < map_height(); ++y)
        for (int x = 0; x < 4; ++x) map_rows()[y][x].tile_variants = 0;
    const auto first_wave = effects(0.);
    bool animated = false;
    unsigned peak_green = (first_wave >> 8U) & 255U;
    for (double t = 1.; t <= 12.; ++t) {
        const auto color = effects(t);
        animated |= color != first_wave;
        peak_green = std::max(peak_green, (color >> 8U) & 255U);
    }
    require(animated && peak_green >= dry_green + 2,
            "Water did not animate with a visible crest over Indexed8");
    Line_Closedown();
    frame.points = {{{2, 100}, {215, 100}, {2, 380}, {215, 380}}};
    fog_visibility_enabled = previous_fog;
    fog_shroud_enabled = previous_shroud;
    map_width() = map_height() = 0;
    SetEnhancedVisuals(false);
    flip(true);

    palette[127] = {191, 83, 29, 0};
    seq = frame.sequence;
    require(Video_SetPalette(palette.data(), 127, 1) == 0, "Palette update failed");
    expect(seq, expected(true, 5), 1, GL_NEAREST);
    seq = frame.sequence;
    Video_Set_Brightness_Level(3);
    expect(seq, expected(true, 3), 1, GL_NEAREST);

    require(Video_ResizeFrame(640, 480), "Cannot resize for indexed movie scaling");
    Video_DirectOffScreen([](void* pixels, int pitch, int rows, void*) {
        std::fill_n(static_cast<std::uint8_t*>(pixels), static_cast<std::size_t>(pitch) * rows, 127);
    }, nullptr);
    seq = frame.sequence;
    require(Video_x2() == 0, "Indexed movie scale failed");
    const auto movie_color = pack(127, 3);
    expect(seq, {movie_color, movie_color, movie_color, movie_color}, 1, GL_NEAREST);

    auto config = sdl_video::GetConfig();
    config.linear_filter = true;
    sdl_video::SetConfig(config);
    require(Video_Initialize(window, width, height, 8, 1) == 0, "Linear fallback initialization failed");
    seq = frame.sequence;
    solid_index(127);
    expect(seq, {movie_color, movie_color, movie_color, movie_color}, 4, GL_LINEAR);

    config.linear_filter = false;
    sdl_video::SetConfig(config);
    Video_Change_BitDepth(16);
    require(Video_OffScreenPitch() == 1280 && !Video_StartupPresentFailed(), "16-bit mode switch failed");
    seq = frame.sequence;
    Video_Direct([](void* pixels, int pitch, int rows, void*) {
        std::fill_n(static_cast<std::uint16_t*>(pixels), static_cast<std::size_t>(pitch / 2) * rows, 0x5D62);
    }, nullptr);
    expect(seq, {0x5AAE10, 0x5AAE10, 0x5AAE10, 0x5AAE10}, 4, GL_NEAREST);

    Video_Change_BitDepth(8);
    require(Video_OffScreenPitch() == 640 && !Video_StartupPresentFailed(), "8-bit mode switch failed");
    seq = frame.sequence;
    solid_index(127);
    expect(seq, {movie_color, movie_color, movie_color, movie_color}, 1, GL_NEAREST);

    using sdl_video::ScalingFilter;
    auto settings = sdl_video::GetDisplaySettings();
    const auto* index_buffer = primary_address();
    for (const auto filter : {ScalingFilter::Sai2x, ScalingFilter::Xbrz2x, ScalingFilter::Hq4x, ScalingFilter::Off}) {
        settings.filter = filter;
        const auto before = frame.sequence;
        require(sdl_video::ApplyDisplaySettings(settings), "Could not switch scaling filter");
        require(sdl_video::GetDisplaySettings() == settings, "Scaling filter changed the display geometry");
        require(primary_address() == index_buffer, "Scaling filter replaced the engine framebuffer");
        expect(before, {movie_color, movie_color, movie_color, movie_color}, 1, GL_NEAREST);
        if (filter != ScalingFilter::Off) {
            const auto upper_band = frame.sequence;
            Video_Direct([](void* pixels, int pitch, int, void*) {
                std::fill_n(static_cast<std::uint8_t*>(pixels), pitch * 128, 1);
            }, nullptr);
            const auto changed = pack(1, 3);
            expect(upper_band, {changed, changed, movie_color, movie_color}, 1, GL_NEAREST);
            const auto unchanged = frame.sequence;
            primary_address();
            expect(unchanged, {changed, changed, movie_color, movie_color}, 1, GL_NEAREST);
            solid_index(127);
            const auto brightness_change = frame.sequence;
            Video_Set_Brightness_Level(4);
            const auto brighter = pack(127, 4);
            expect(brightness_change, {brighter, brighter, brighter, brighter}, 1, GL_NEAREST);
            Video_Set_Brightness_Level(3);

            Video_Change_BitDepth(16);
            const auto rgb565 = frame.sequence;
            Video_Direct([](void* pixels, int pitch, int rows, void*) {
                std::fill_n(static_cast<std::uint16_t*>(pixels), static_cast<std::size_t>(pitch / 2) * rows, 0x5D62);
            }, nullptr);
            expect(rgb565, {0x5AAE10, 0x5AAE10, 0x5AAE10, 0x5AAE10}, 4, GL_NEAREST);
            Video_Change_BitDepth(8);
            require(sdl_video::GetDisplaySettings() == settings, "Movie depth switch changed the scaling filter");
            solid_index(127);
        }
    }
}

void test_shader_filters() {
    using namespace pixel_filter_fixture;
    using namespace dk::video_gl;
    using namespace dk::sdl_video;

    std::string info, error;
    struct Context {
        SDL_Window* window;
        Presenter presenter;
        ~Context() { presenter.Close(); SDL_DestroyWindow(window); }
    } context{Presenter::CreateGlWindow("Pixel filter readback", 64, 64, SDL_WINDOW_HIDDEN, error), {}};
    if (!context.window || !context.presenter.Open(context.window, info, error)) throw std::runtime_error(error);
    int w{}, h{};
    SDL_GL_GetDrawableSize(context.window, &w, &h);
    constexpr int extent = 2 * size;
    constexpr Viewport native{3, 5, size, size}, doubled{3, 5, extent, extent};
    constexpr Viewport quadrupled{3, 5, 4 * size, 4 * size};
    require(w >= quadrupled.w + quadrupled.x && h >= quadrupled.h + quadrupled.y, "Drawable too small for shader readback");
    const auto read = reinterpret_cast<decltype(&glReadPixels)>(SDL_GL_GetProcAddress("glReadPixels"));
    const auto gl_error = reinterpret_cast<decltype(&glGetError)>(SDL_GL_GetProcAddress("glGetError"));
    require(read && gl_error, "Missing shader readback entry points");
    for (const auto format : {FrameFormat::Indexed8, FrameFormat::Rgba})
        require(world_shake_fixture::verify(context.presenter, format, h, read, gl_error),
                "World shake changed the UI or did not move the gameplay layers together");
    require(bloom_trail_fixture::verify(context.presenter, FrameFormat::Indexed8, h, read, gl_error),
            "Indexed bloom or projectile trail readback failed");
    for (const auto format : {FrameFormat::Indexed8, FrameFormat::Rgba})
        require(blast_overlay_fixture::verify(context.presenter, format, h, read, gl_error),
                "Detonation, scorch, ability, or atmospheric readback failed");

    // Use a low palette index for bright fire and a high index for terrain.
    // Reading the raw index as luminance would give exactly the wrong result.
    {
        constexpr int width = 32, height = 24;
        constexpr Viewport smoke_view{3, 5, width, height};
        constexpr std::uint32_t terrain = 0xFF986A64, fire = 0xFFFFEF91;
        std::array<std::uint8_t, width * height> indices{};
        indices.fill(240);
        indices[10 * width + 11] = 5;
        std::array<std::uint32_t, 256> lut{};
        lut[240] = terrain;
        lut[5] = fire;
        std::array<std::uint32_t, width * height> argb{};
        std::ranges::transform(indices, argb.begin(), [&](auto i) { return lut[i]; });
        std::array<std::uint8_t, 24 * 16> mask{};
        mask.fill(255);
        constexpr std::uint8_t fog[]{0, 0};
        constexpr SmokeQuad puff{8.5f, 7.5f, 12.f, .42f, .18f};
        EnhancedOverlay overlay{};
        overlay.clip = {2, 3, 24, 16};
        overlay.mask = mask.data();
        overlay.fog = fog;
        overlay.fog_width = overlay.fog_height = 1;
        overlay.smoke = {&puff, 1};
        require(context.presenter.SetScalingFilter(ScalingFilter::Off, error), error.c_str());
        for (const auto format : {FrameFormat::Indexed8, FrameFormat::Rgba}) {
            require(context.presenter.AllocateFrame(width, height, false, error, format), error.c_str());
            require(context.presenter.PrepareOverlay(overlay, error), error.c_str());
            const bool drawn = format == FrameFormat::Indexed8
                ? context.presenter.DrawIndexed(indices.data(), lut.data(), true, smoke_view, h, &error)
                : context.presenter.Draw(argb.data(), smoke_view, h, &error);
            require(drawn, error.c_str());
            context.presenter.DrawOverlay(overlay);
            const auto pixel = [&](int x) {
                std::array<std::uint8_t, 4> color{};
                read(smoke_view.x + x, h - 1 - (smoke_view.y + 10), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, color.data());
                return color;
            };
            const auto bright = pixel(11);
            require(bright[0] == 255 && bright[1] == 239 && bright[2] == 145,
                    "Smoke covered an emissive fire texel on GLES");
            require(pixel(9)[0] < 0x98 - 5, "Smoke did not darken nearby terrain on GLES");
            require(gl_error() == GL_NO_ERROR, "Smoke readback produced a GLES error");
        }
        constexpr std::uint8_t visibility[]{0, 255, 0, 0};
        constexpr LightQuad ring{10.5f, 7.5f, 10.f, .4f, .75f, 1.f, .8f, true, .4f, true};
        overlay.smoke = {};
        overlay.battlefield = {&ring, 1};
        overlay.terrain = visibility;
        overlay.water_width = 2;
        overlay.water_height = 1;
        overlay.water_origin = {-8, 0};
        require(context.presenter.AllocateFrame(width, height, false, error, FrameFormat::Indexed8), error.c_str());
        require(context.presenter.PrepareOverlay(overlay, error), error.c_str());
        const auto ring_blue = [&](int x) {
            std::array<std::uint8_t, 4> color{};
            read(smoke_view.x + x, h - 1 - (smoke_view.y + 10), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, color.data());
            return color[2];
        };
        require(context.presenter.DrawIndexed(indices.data(), lut.data(), true, smoke_view, h, &error), error.c_str());
        context.presenter.DrawOverlay(overlay);
        require(ring_blue(4) == 255 && std::abs(ring_blue(5) - 202) <= 2 &&
                    ring_blue(12) == 0x64 && ring_blue(20) == 0x64,
                "Indexed shockwave lost its ring shape or crossed the hard fog edge");
        auto wake = ring;
        wake.additive = false;
        overlay.battlefield = {&wake, 1};
        require(context.presenter.DrawIndexed(indices.data(), lut.data(), true, smoke_view, h, &error), error.c_str());
        context.presenter.DrawOverlay(overlay);
        require(std::abs(ring_blue(4) - 224) <= 2, "Indexed wake did not use ordinary alpha blending");
        overlay.battlefield = {&ring, 1};
        mask[7 * 24 + 2] = 0;
        require(context.presenter.DrawIndexed(indices.data(), lut.data(), true, smoke_view, h, &error), error.c_str());
        context.presenter.DrawOverlay(overlay);
        require(ring_blue(4) == 0x64 && gl_error() == GL_NO_ERROR, "Indexed shockwave covered a masked UI pixel");
    }

    // Keep each filter selected through an Indexed8 -> RGBA allocation so the
    // other variant works even though selecting the filter compiles only one.
    using FullImage = std::array<std::array<std::uint8_t, 4>, quadrupled.w * quadrupled.h>;
    for (const auto filter : scaling_filters) {
        require(context.presenter.AllocateFrame(size, size, false, error, FrameFormat::Indexed8), error.c_str());
        require(context.presenter.SetScalingFilter(filter, error), error.c_str());
        std::array<FullImage, 5> indexed_reference{};
        const int fixtures = filter == ScalingFilter::Hq4x ? 5 : 4;
        for (const auto format : {FrameFormat::Indexed8, FrameFormat::Rgba}) {
            if (format == FrameFormat::Rgba)
                require(context.presenter.AllocateFrame(size, size, false, error, format), error.c_str());
            for (int fixture = 0; fixture < fixtures; ++fixture) {
                std::array<std::uint8_t, size * size> plane{};
                std::array<std::uint32_t, 256> lut{};
                // This second noise seed also exercises HQ4x YUV threshold rounding.
                std::uint32_t random = fixture == 4 ? 0x2BADFADEu * 22u : 0x2BADFADEu;
                for (unsigned i = 0; i < plane.size(); ++i) {
                    random = random * 1664525u + 1013904223u;
                    plane[i] = static_cast<std::uint8_t>(i);
                    lut[i] = parity_pixel(fixture, i, random);
                }
                const bool drawn = format == FrameFormat::Indexed8
                    ? context.presenter.DrawIndexed(plane.data(), lut.data(), true, quadrupled, h, &error)
                    : context.presenter.Draw(lut.data(), quadrupled, h, &error);
                require(drawn, error.c_str());
                FullImage pixels{};
                read(quadrupled.x, h - quadrupled.y - quadrupled.h, quadrupled.w, quadrupled.h,
                     GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                require(gl_error() == GL_NO_ERROR, "Full-image shader readback failed");
                std::uint64_t hash = 14695981039346656037ull;
                for (const auto& pixel : pixels)
                    for (int channel = 0; channel < 3; ++channel)
                        hash = (hash ^ pixel[channel]) * 1099511628211ull;
                const auto expected = fixture == 4 ? hq4x_threshold_golden :
                    gles_rgb_golden[static_cast<std::size_t>(filter)][fixture];
                if (hash != expected) {
                    std::fprintf(stderr, "%s fixture %d (%s)\n", ScalingFilterName(filter), fixture,
                                 format == FrameFormat::Indexed8 ? "Indexed8" : "RGBA");
                    throw std::runtime_error("Full-image shader output changed");
                }
                if (format == FrameFormat::Indexed8) indexed_reference[fixture] = pixels;
                else require(indexed_reference[fixture] == pixels, "Indexed8 and RGBA readback differ");
            }
        }
    }

    std::array<std::uint32_t, 256> lookup{};
    std::copy(palette.begin(), palette.end(), lookup.begin());
    std::array<std::uint32_t, size * size> solid{};
    solid.fill(palette[2]);
    std::array<std::uint8_t, size * size> solid_indices{};
    solid_indices.fill(2);
    using Image = std::array<std::array<std::uint8_t, 4>, extent * extent>;
    for (const auto format : {FrameFormat::Indexed8, FrameFormat::Rgba}) {
        require(context.presenter.AllocateFrame(size, size, false, error, format), error.c_str());
        std::array<Image, std::size(scaling_filters)> results{};
        for (std::size_t n = 0; n < std::size(scaling_filters); ++n) {
            if (!context.presenter.SetScalingFilter(scaling_filters[n], error)) throw std::runtime_error(error);
            require(gl_error() == GL_NO_ERROR, "Shader setup produced a GL error");
            const auto render = [&](Viewport view, bool flat) {
                const bool drawn = format == FrameFormat::Indexed8
                    ? context.presenter.DrawIndexed(flat ? solid_indices.data() : indices.data(), lookup.data(),
                                                     true, view, h, &error)
                    : context.presenter.Draw(flat ? solid.data() : argb.data(), view, h, &error);
                if (!drawn) throw std::runtime_error(error);
            };
            const auto check = [&](Viewport view, int x, int y, std::uint32_t expected, int tolerance) {
                std::array<std::uint8_t, 4> p{};
                read(view.x + x, h - 1 - view.y - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p.data());
                require(gl_error() == GL_NO_ERROR, "Shader readback produced a GL error");
                for (int component = 0; component < 3; ++component) {
                    if (std::abs(p[component] - static_cast<int>((expected >> (16 - 8 * component)) & 255U)) > tolerance) {
                        std::fprintf(stderr, "%s at %d,%d: got #%02x%02x%02x; expected #%06x\n",
                                     ScalingFilterName(scaling_filters[n]), x, y, p[0], p[1], p[2], expected);
                        throw std::runtime_error("Shader RGB readback mismatch");
                    }
                }
            };

            render(doubled, true);
            read(doubled.x, h - doubled.y - extent, extent, extent, GL_RGBA, GL_UNSIGNED_BYTE, results[n].data());
            require(gl_error() == GL_NO_ERROR, "Solid color readback produced a GL error");
            for (const auto& pixel : results[n])
                require(pixel[0] == 0x38 && pixel[1] == 0x6F && pixel[2] == 0xA0, "Shader changed a solid color");

            render(native, false);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                    check(native, x, y, nearest(x, y, 1), 0);

            render(doubled, false);
            if (n == 0) {
                for (int y = 0; y < extent; ++y)
                    for (int x = 0; x < extent; ++x)
                        check(doubled, x, y, nearest(x, y, 2), 0);
            } else if (scaling_filters[n] == ScalingFilter::Hq4x) {
                render(quadrupled, false);
                for (const auto& pixel : hq4x_golden)
                    check(quadrupled, pixel.x, pixel.y, pixel.rgb, 1);
                render(doubled, false);
            } else {
                for (const auto& pixel : golden[n - 1])
                    check(doubled, pixel.x, pixel.y, pixel.rgb, 1);
            }
            read(doubled.x, h - doubled.y - extent, extent, extent, GL_RGBA, GL_UNSIGNED_BYTE, results[n].data());
            require(gl_error() == GL_NO_ERROR, "Diagonal readback produced a GL error");
            for (std::size_t previous = 0; previous < n; ++previous)
                require(results[n] != results[previous], "Two modes produced the same diagonal");
        }
    }
}

void test_index_only_scaling() {
    const std::array<std::uint8_t, 6> source{1, 127, 0, 255, 0, 1};
    std::array<std::uint8_t, 4> indexed{};
    Video_ScaleIndexedRectToArgb(nullptr, indexed.data(), source.data(), 3,
                                 0, 0, 2, 2, 0, 0, 1, 2, 2, 2, nullptr);
    require(indexed == std::array<std::uint8_t, 4>{1, 1, 255, 255}, "Index-only scaling result differs");
}

} // namespace

namespace dk {
void standalone_startup_stage(const char* stage) { std::puts(stage); }
}

// The back buffer is undefined after swap; read it immediately before the real SDL call.
extern "C" void SDL_GL_SwapWindow(SDL_Window* window) {
    static const auto swap = reinterpret_cast<decltype(&SDL_GL_SwapWindow)>(dlsym(RTLD_NEXT, "SDL_GL_SwapWindow"));
    if (!swap) {
        SDL_SetError("Cannot resolve SDL_GL_SwapWindow for readback");
        return;
    }
    if (frame.read) {
        int w{}, h{};
        SDL_GL_GetDrawableSize(window, &w, &h);
        for (std::size_t i = 0; i < frame.points.size(); ++i) {
            const auto [x, y] = frame.points[i];
            std::array<std::uint8_t, 4> rgba{};
            frame.read(x, h - 1 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            frame.pixels[i] = (std::uint32_t{rgba[0]} << 16) | (std::uint32_t{rgba[1]} << 8) | rgba[2];
        }
        frame.integer(GL_UNPACK_ALIGNMENT, &frame.alignment);
        frame.tex_parameter(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &frame.min_filter);
        frame.tex_parameter(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &frame.mag_filter);
        frame.error_code = frame.error();
        ++frame.sequence;
    }
    swap(window);
}

int main(int argc, char** argv) {
    struct Cleanup {
        ~Cleanup() { Video_DestroyWindow(); SDL_Quit(); }
    } cleanup;
    try {
        require(argc == 2, "Expected the game data executable path");
        std::string error;
        if (!original_data::LoadFromExecutable(argv[1], error)) throw std::runtime_error(error);
        test_index_only_scaling();
        auto* window = Video_CreateWindow(nullptr, nullptr, "Indexed GLES readback", 0);
        require(window, "Cannot create a GLES window");
        auto* sdl_window = reinterpret_cast<SDL_Window*>(window);
        SDL_SetWindowSize(sdl_window, 642, 480);
        int w{}, h{};
        SDL_GL_GetDrawableSize(sdl_window, &w, &h);
        require(w == 642 && h == 480, "Expected a 642x480 drawable for 1:1 readback");
        frame.read = reinterpret_cast<decltype(frame.read)>(SDL_GL_GetProcAddress("glReadPixels"));
        frame.error = reinterpret_cast<decltype(frame.error)>(SDL_GL_GetProcAddress("glGetError"));
        frame.integer = reinterpret_cast<decltype(frame.integer)>(SDL_GL_GetProcAddress("glGetIntegerv"));
        frame.tex_parameter = reinterpret_cast<decltype(frame.tex_parameter)>(SDL_GL_GetProcAddress("glGetTexParameteriv"));
        require(frame.read && frame.error && frame.integer && frame.tex_parameter, "Missing GLES readback entry points");
        require(Video_Initialize(window, 640, 480, 8, 1) == 0, "Cannot initialize video");
        test_indexed(window);
        Video_DestroyWindow();
        require(SDL_InitSubSystem(SDL_INIT_VIDEO) == 0, "Could not initialize video for the shader-only probe");
        test_shader_filters();
        std::puts("PASS indexed GLES readback, palette/brightness, page flip, scaling and fallbacks");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
