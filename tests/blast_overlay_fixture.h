#pragma once

#include "platform/sdl_video_options.h"
#include "platform/video_gl.h"
#include "render/enhanced_visuals.h"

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
    paint_rect(0, 17, 5, 24, marker, 20);
    paint_rect(43, 17, 48, 24, marker, 20);
    paint_rect(21, 0, 28, 5, marker, 20);
    overlay.blasts = {&ring, 1};
    if (!draw(pressure) || !check(at(pressure, 8, 20)[0] > base[0] + 25 &&
                                  at(pressure, 41, 20)[0] > base[0] + 25 &&
                                  at(pressure, 24, 9)[0] > base[0] + 15 &&
                                  at(pressure, 24, 20) == base,
                                  "shockwave did not refract as an oval with a hollow center")) return false;
    if (!draw(changed, {view, drawable_height, 3.f, -1.f}) ||
        !check(std::abs(at(changed, 11, 19)[0] - at(pressure, 8, 20)[0]) <= 3,
               "shockwave did not follow world shake")) return false;

    terrain[3] = 0; // Hard fog edge at x=24 with no soft shroud.
    mask[20 * clip.w + 8] = 0;
    if (!draw(clipped) || !check(at(clipped, 8, 20) == base && at(clipped, 41, 20) == base,
                                 "shockwave crossed the UI mask or hard fog")) return false;
    paint_rect(0, 17, 5, 24, color, 19);
    paint_rect(43, 17, 48, 24, color, 19);
    paint_rect(21, 0, 28, 5, color, 19);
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
    if (!draw(shaded) || !check(clipped == shaded, "detonation drew through opaque soft shroud")) return false;

    mask.fill(255);
    overlay.fog = clear_fog;
    overlay.fog_width = overlay.fog_height = 1;

    BlastQuad lens{24.5f, 20.5f, 20.f, 16.f, .4f, .27f, BlastQuad::VortexLens, 1.f};
    overlay.abilities = {&lens, 1};
    if (!draw(pressure)) return false;
    paint_rect(34, 0, 38, clip.h, marker, 20);
    if (!draw(changed)) return false;
    int warped = 0, plasma = 0;
    for (int y = 0; y < clip.h; ++y) {
        for (int x = 0; x < clip.w; ++x) {
            if (x < 34 || x >= 38) warped += at(changed, x, y)[0] > at(pressure, x, y)[0] + 15;
            plasma += at(pressure, x, y)[2] > base[2] + 30;
        }
    }
    if (!check(warped > 10 && plasma > 25 && at(pressure, 1, 1) == base,
               "live vortex lacked scene warp or bright accretion plasma")) return false;
    paint_rect(34, 0, 38, clip.h, color, 19);
    BlastQuad arc{24.5f, 20.5f, 19.f, 15.f, .06f, .62f, BlastQuad::ElectricArc, .55f};
    overlay.abilities = {&arc, 1};
    if (!draw(changed)) return false;
    int lightning = 0;
    for (const auto& pixel : changed) lightning += pixel[2] > base[2] + 45 && pixel[1] > base[1] + 35;
    arc.age = .22f;
    if (!draw(pressure) || !check(lightning > 24 && pressure != changed && at(changed, 1, 1) == base,
                                   "electric arc was dim, stationary, or not localized")) return false;
    for (const auto kind : {BlastQuad::Heal, BlastQuad::Repair, BlastQuad::Boost,
                            BlastQuad::Construction, BlastQuad::Upgrade}) {
        BlastQuad pulse{24.5f, 20.5f, 18.f, 16.f, .28f, .34f, kind, 1.f};
        overlay.abilities = {&pulse, 1};
        if (!draw(early)) return false;
        pulse.age = .59f;
        if (!draw(changed) || !check(early != changed && at(early, 2, 2) == base, "stationary support effect"))
            return false;
        int tint[3]{}, lit = 0;
        for (const auto& pixel : early) {
            for (int c = 0; c < 3; ++c) tint[c] += pixel[c] - base[c];
            lit += pixel[0] > base[0] + 20 || pixel[1] > base[1] + 20 || pixel[2] > base[2] + 20;
        }
        const int dominant = kind == BlastQuad::Heal ? 1 :
            (kind == BlastQuad::Repair || kind == BlastQuad::Construction) ? 0 : 2;
        if (!check(lit > 8 && tint[dominant] > tint[(dominant + 1) % 3] &&
                   tint[dominant] > tint[(dominant + 2) % 3], "missing or incorrectly tinted support effect"))
            return false;
        pulse.age = .28f;
        if (kind == BlastQuad::Heal || kind == BlastQuad::Boost) {
            pulse.sprite_depth = 180.f;
            mask.fill(179);
            if (!draw(clipped)) return false;
            for (const auto& pixel : clipped)
                if (!check(pixel == base, "support light crossed foreground sprite")) return false;
            mask.fill(180);
            if (!draw(clipped) || !check(clipped == early, "support light hidden by its own actor")) return false;
            mask.fill(255);
        }
        if (kind == BlastQuad::Repair) {
            // A hull or any other opaque sprite hides the ring. Even the
            // backmost sprite (254) must cover it, including during shake.
            int hidden = 0, exposed = 0;
            for (int y = 0; y < clip.h; ++y)
                for (int x = 0; x < clip.w / 2; ++x) mask[y * clip.w + x] = y < 24 ? 128 : 254;
            if (!draw(clipped) || !draw(pressure, {view, drawable_height, 3.f, -1.f})) return false;
            for (int y = 2; y < clip.h - 2; ++y) {
                for (int x = 2; x < clip.w - 4; ++x) {
                    if (at(early, x, y)[0] < base[0] + 20) continue;
                    if (x < clip.w / 2) {
                        if (!check(at(clipped, x, y) == base && at(pressure, x + 3, y - 1) == base,
                                   "repair ring painted over a sprite")) return false;
                        ++hidden;
                    } else {
                        if (!check(at(clipped, x, y) == at(early, x, y), "open repair arc missing")) return false;
                        ++exposed;
                    }
                }
            }
            if (!check(hidden > 5 && exposed > 5, "repair occlusion test missed the ring")) return false;
            mask.fill(255);
        }
        terrain[3] = 0;
        for (int y = 0; y < clip.h; ++y) mask[y * clip.w + 23] = 0;
        if (!draw(clipped)) return false;
        for (int y = 0; y < clip.h; ++y) {
            if (!check(at(clipped, 23, y) == base, "support effect crossed UI")) return false;
            if (y < 24)
                for (int x = 24; x < clip.w; ++x)
                    if (!check(at(clipped, x, y) == base, "support effect crossed fog")) return false;
        }
        mask.fill(255);
        terrain[3] = 255;
    }
    const std::array<BlastQuad, 2> abilities{lens, arc};
    overlay.abilities = {};
    overlay.fog = shroud;
    overlay.fog_width = overlay.fog_height = 3;
    if (!draw(shaded)) return false;
    overlay.abilities = abilities;
    if (!draw(clipped) || !check(clipped == shaded, "abilities drew through shroud")) return false;
    overlay.abilities = {};

    // Sample the fog transition without enabling the separate biome weather veil.
    constexpr std::array<std::uint8_t, 18> transition{
        0, 0, 230, 160, 255, 255, 0, 0, 230, 160, 255, 255, 0, 0, 230, 160, 255, 255};
    overlay.fog = transition.data();
    overlay.mist_origin = {70, 112};
    overlay.mist_seconds = 6.5;
    if (!draw(early)) return false;
    overlay.biome = dk::atmosphere::Biome::Alien;
    if (!draw(changed) || !check(early == changed, "fog border changed with biome")) return false;
    if (!check(at(early, 2, 20) == base && at(early, 24, 20)[0] < base[0] &&
               at(early, 46, 20)[0] < at(early, 24, 20)[0], "fog border did not darken into shroud")) return false;

#ifndef DARKREIGN_PORTMASTER
    overlay.fog = clear_fog;
    overlay.fog_width = overlay.fog_height = 1;
    overlay.gameplay = overlay.color_grade = true;
    mask[1 * clip.w + 1] = 0;
    overlay.biome = dk::atmosphere::Biome::Snow;
    if (!draw(early)) return false;
    overlay.biome = dk::atmosphere::Biome::Barren;
    if (!draw(changed) ||
        !check(at(early, 24, 20)[2] > at(changed, 24, 20)[2] + 8 &&
               at(changed, 24, 20)[0] > at(early, 24, 20)[0] + 12 &&
               at(changed, 46, 38)[0] + 12 < at(changed, 24, 20)[0] &&
               at(early, 1, 1) == base && at(changed, 1, 1) == base,
               "biome grade or vignette lacked contrast, or affected the UI")) return false;
    overlay.biome = dk::atmosphere::Biome::None;
    paint_rect(22, 18, 27, 24, marker, 20);
    if (!draw(changed) || !check(at(changed, 24, 20)[0] < 236 && at(changed, 24, 20)[0] > 220,
                                 "filmic shoulder did not roll off highlights")) return false;
    paint_rect(22, 18, 27, 24, color, 19);
    overlay.fog = shroud;
    overlay.fog_width = overlay.fog_height = 3;
    overlay.biome = dk::atmosphere::Biome::Jungle;
    mask.fill(255);
    overlay.color_grade = false;
    if (!draw(shaded)) return false;
    overlay.color_grade = true;
    if (!draw(clipped) || !check(clipped == shaded, "grade changed opaque shroud")) return false;
#endif
    return true;
}

} // namespace blast_overlay_fixture
