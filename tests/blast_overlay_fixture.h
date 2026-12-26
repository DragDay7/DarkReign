#pragma once

#include "platform/sdl_video_options.h"
#include "platform/video_gl.h"

#include <array>
#include <cmath>
#include <cstdio>

namespace blast_overlay_fixture {

template<typename ReadPixels, typename GetError>
bool verify(dk::video_gl::Presenter& presenter, dk::video_gl::FrameFormat format, int drawable_height,
            ReadPixels read, GetError get_error) {
    using namespace dk::video_gl;
    constexpr int width = 52, height = 46;
    constexpr Viewport view{2, 2, width, height}, clip{2, 3, 48, 40};
    using Pixel = std::array<std::uint8_t, 4>;
    using Image = std::array<Pixel, clip.w * clip.h>;
    constexpr std::uint32_t color = 0xFF604838, marker = 0xFFF0D0B0;
    constexpr Pixel base{0x60, 0x48, 0x38, 255};
    std::array<std::uint32_t, width * height> argb{};
    argb.fill(color);
#ifndef _WIN32
    std::array<std::uint8_t, width * height> indices{};
    indices.fill(19);
    std::array<std::uint32_t, 256> palette{};
    palette[19] = color;
    palette[20] = marker;
#endif
    const auto paint_rect = [&](int x0, int y0, int x1, int y1, std::uint32_t c, std::uint8_t idx) {
        (void)idx;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                argb[(clip.y + y) * width + clip.x + x] = c;
#ifndef _WIN32
                indices[(clip.y + y) * width + clip.x + x] = idx;
#endif
            }
    };
    std::array<std::uint8_t, clip.w * clip.h> mask{};
    mask.fill(255);
    std::array<std::uint8_t, 8> terrain{0, 255, 0, 255, 0, 255, 0, 255};
    constexpr std::uint8_t clear_fog[]{0, 0};
    constexpr std::uint8_t shroud[]{0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255};
    EnhancedOverlay overlay{};
    overlay.clip = clip;
    overlay.mask = mask.data();
    overlay.fog = clear_fog;
    overlay.fog_width = overlay.fog_height = 1;
    overlay.terrain = terrain.data();
    overlay.water_width = overlay.water_height = 2;
    std::string error;
    if (!presenter.SetScalingFilter(dk::sdl_video::ScalingFilter::Off, error) ||
        !presenter.AllocateFrame(width, height, false, error, format)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return false;
    }

    const auto draw = [&](Image& image, const WorldShake& shake = {}) {
        if (!presenter.PrepareOverlay(overlay, error, shake.active())) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return false;
        }
#ifndef _WIN32
        if (format == FrameFormat::Indexed8) {
            if (!presenter.DrawIndexed(indices.data(), palette.data(), true, view, drawable_height, &error)) return false;
        } else
#endif
        if (!presenter.Draw(argb.data(), view, drawable_height, &error)) return false;
        presenter.DrawOverlay(overlay, shake);
        read(view.x + clip.x, drawable_height - view.y - clip.y - clip.h, clip.w, clip.h,
             GL_RGBA, GL_UNSIGNED_BYTE, image.data());
        return get_error() == GL_NO_ERROR;
    };
    const auto at = [&clip](const Image& image, int x, int y) -> const Pixel& {
        return image[(clip.h - 1 - y) * clip.w + x];
    };
    const auto check = [](bool ok, const char* message) {
        if (!ok) std::fprintf(stderr, "Blast readback: %s\n", message);
        return ok;
    };

    BlastQuad dome{22.5f, 20.5f, 12.f, 9.36f, .20f, .27f, BlastQuad::Dome, 1.f};
    BlastQuad ring{24.5f, 20.5f, 20.f, 13.f, .25f, .61f, BlastQuad::Shockwave, 1.f};
    Image early{}, changed{}, pressure{}, clipped{}, shaded{};
    overlay.blasts = {&dome, 1};
    if (!draw(early) || !check(at(early, 22, 20)[0] > base[0] + 80 && at(early, 25, 20)[0] > base[0] + 40 &&
                                 at(early, 2, 2) == base, "dome did not emit a local hot core")) return false;
    dome.seed = .63f;
    if (!draw(changed) || !check(early != changed, "dome seed did not change the flame structure")) return false;
    dome.seed = .27f;
    dome.age = .82f;
    if (!draw(changed) ||
        !check(at(changed, 22, 20)[0] < at(early, 22, 20)[0] - 25 &&
               at(changed, 29, 20)[0] < base[0] - 4, "dome did not cool into dark smoke")) return false;
    dome.age = .999f;
    if (!draw(changed) || !check(std::abs(at(changed, 22, 20)[0] - base[0]) <= 1,
                                 "dome did not dissolve")) return false;
    dome.age = .20f;

    // Place bright markers outside the refraction band so radial refraction pulls them inward.
    paint_rect(0, 17, 7, 24, marker, 20);
    paint_rect(41, 17, 48, 24, marker, 20);
    paint_rect(21, 0, 28, 7, marker, 20);
    overlay.blasts = {&ring, 1};
    if (!draw(pressure) || !check(at(pressure, 11, 20)[0] > base[0] + 25 &&
                                  at(pressure, 38, 20)[0] > base[0] + 25 &&
                                  at(pressure, 24, 11)[0] > base[0] + 15 &&
                                  at(pressure, 24, 20) == base,
                                  "shockwave did not refract as an oval with a hollow center")) return false;
    if (!draw(changed, {view, drawable_height, 3.f, -1.f}) ||
        !check(std::abs(at(changed, 14, 19)[0] - at(pressure, 11, 20)[0]) <= 3,
               "shockwave did not follow world shake")) return false;

    terrain[3] = 0; // Hard fog edge at x=24 with no soft shroud.
    mask[20 * clip.w + 11] = 0;
    if (!draw(clipped) || !check(at(clipped, 11, 20) == base && at(clipped, 38, 20) == base,
                                 "shockwave crossed the UI mask or hard fog")) return false;
    paint_rect(0, 17, 7, 24, color, 19);
    paint_rect(41, 17, 48, 24, color, 19);
    paint_rect(21, 0, 28, 7, color, 19);
    overlay.blasts = {&dome, 1};
    mask[20 * clip.w + 22] = 0;
    if (!draw(clipped) || !check(at(clipped, 22, 20) == base && at(clipped, 25, 20) == base &&
                                 at(clipped, 21, 20)[0] > base[0] + 70,
                                 "fireball crossed the UI mask or hard fog")) return false;
    terrain[3] = 255;
    overlay.fog = shroud;
    overlay.fog_width = overlay.fog_height = 3;
    const std::array<BlastQuad, 2> both{ring, dome};
    overlay.blasts = both;
    if (!draw(clipped)) return false;
    overlay.blasts = {};
    return draw(shaded) && check(clipped == shaded, "detonation drew through opaque soft shroud");
}

} // namespace blast_overlay_fixture
