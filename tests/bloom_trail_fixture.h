#pragma once

#include "platform/video_gl.h"

#include <algorithm>
#include <array>
#include <cstdio>

namespace bloom_trail_fixture {

template<class ReadPixels, class GetError>
bool verify(dk::video_gl::Presenter& presenter, dk::video_gl::FrameFormat format, int drawable_height,
            ReadPixels read, GetError get_error) {
    using namespace dk::video_gl;
    constexpr int width = 60, height = 48;
    constexpr Viewport view{2, 3, width, height}, clip{2, 2, 56, 44};
    constexpr std::array<std::uint32_t, 4> colors{0xFF202830, 0xFFFFA52C, 0xFFF9F9F9, 0xFFFFF873};
    std::array<std::uint8_t, width * height> indices{};
    std::array<std::uint32_t, width * height> argb{};
    std::array<std::uint32_t, 256> palette{};
    std::copy(colors.begin(), colors.end(), palette.begin());
    std::array<std::uint8_t, clip.w * clip.h> mask{};
    mask.fill(255);
    const auto mask_at = [&](int x, int y) -> auto& { return mask[(y - clip.y) * clip.w + x - clip.x]; };
    const auto patch = [&](int x0, int x1, int y0, int y1, std::uint8_t index, bool ui = false) {
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                indices[y * width + x] = index;
                if (ui) mask_at(x, y) = 0;
            }
        }
    };
    patch(8, 16, 6, 14, 1);
    patch(28, 36, 6, 14, 2);
    patch(45, 53, 6, 14, 1, true);
    mask_at(16, 10) = 0;
    constexpr std::uint8_t clear_fog[]{0, 0};
    EnhancedOverlay overlay{};
    overlay.clip = clip;
    overlay.mask = mask.data();
    overlay.fog = clear_fog;
    overlay.fog_width = overlay.fog_height = 1;
    std::string error;
    if (!presenter.SetScalingFilter(dk::sdl_video::ScalingFilter::Off, error) ||
        !presenter.AllocateFrame(width, height, false, error, format)) return false;

    using Image = std::array<std::array<std::uint8_t, 4>, width * height>;
    const auto capture = [&](Image& image, const WorldShake& shake = {}, bool palette_dirty = true) {
        if (!presenter.PrepareOverlay(overlay, error, shake.active())) {
            std::fprintf(stderr, "Bloom/trail setup: %s\n", error.c_str());
            return false;
        }
        std::ranges::transform(indices, argb.begin(), [&](auto i) { return palette[i]; });
        const FrameEffects effects{&overlay, shake};
        const auto drawn = format == FrameFormat::Indexed8
            ? presenter.DrawIndexed(indices.data(), palette.data(), palette_dirty, view, drawable_height, &error, effects)
            : presenter.Draw(argb.data(), view, drawable_height, &error, effects);
        if (!drawn) return false;
        presenter.DrawOverlay(overlay, shake);
        read(view.x, drawable_height - view.y - view.h, view.w, view.h, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
        return get_error() == GL_NO_ERROR;
    };
    const auto at = [](const Image& image, int x, int y) -> const auto& { return image[(height - 1 - y) * width + x]; };
    Image plain{}, enhanced{};
    if (!capture(plain)) return false;
    overlay.gameplay = true;
    if (!capture(enhanced)) return false;
    if (at(enhanced, 17, 10)[0] < at(plain, 17, 10)[0] + 8 ||
        at(enhanced, 16, 10) != at(plain, 16, 10) ||
        at(enhanced, 36, 10) != at(plain, 36, 10) ||
        at(enhanced, 53, 10) != at(plain, 53, 10)) {
        std::fprintf(stderr, "Bloom readback reds (off -> on): fire %u -> %u, masked edge %u -> %u, "
                     "snow %u -> %u, UI %u -> %u\n", at(plain, 17, 10)[0], at(enhanced, 17, 10)[0],
                     at(plain, 16, 10)[0], at(enhanced, 16, 10)[0], at(plain, 36, 10)[0],
                     at(enhanced, 36, 10)[0], at(plain, 53, 10)[0], at(enhanced, 53, 10)[0]);
        return false;
    }
    // The emissive lookup must follow a palette uploaded while bloom is off,
    // even if the next indexed frame doesn't upload the base palette again.
    palette[1] = colors[2];
    overlay.gameplay = false;
    if (!capture(plain)) return false;
    overlay.gameplay = true;
    if (!capture(enhanced, {}, false) || plain != enhanced) {
        std::fprintf(stderr, "Bloom kept a stale emissive palette\n");
        return false;
    }
    palette[1] = colors[1];

    constexpr std::uint8_t shroud[]{0, 255, 0, 255, 0, 0, 0, 255, 0, 255, 0, 0};
    overlay.fog = shroud;
    overlay.fog_width = 3;
    overlay.fog_height = 2;
    overlay.gameplay = false;
    if (!capture(plain)) return false;
    overlay.gameplay = true;
    if (!capture(enhanced) || plain != enhanced) {
        std::fprintf(stderr, "Shrouded fire contributed to bloom\n");
        return false;
    }

    overlay.gameplay = false;
    overlay.fog = clear_fog;
    overlay.fog_width = overlay.fog_height = 1;
    indices.fill(0);
    mask.fill(255);
    patch(26, 29, 22, 27, 3);
    mask_at(32, 24) = 0;
    constexpr auto ribbon = [](float y, float r, float g, float b) {
        return std::array{
            TrailVertex{8.f, y, 0.f, -3.f, r, g, b, .65f, -1.f},
            TrailVertex{8.f, y, 0.f, 3.f, r, g, b, .65f, 1.f},
            TrailVertex{44.f, y, 0.f, -3.f, r, g, b, .65f, -1.f},
            TrailVertex{44.f, y, 0.f, 3.f, r, g, b, .65f, 1.f},
        };
    };
    constexpr auto smoke = ribbon(22.5f, .78f, .76f, .72f), energy = ribbon(34.5f, .3f, .78f, 1.f);
    const TrailRibbon trails[]{{smoke, false}, {energy, true}};
    if (!capture(plain)) return false;
    overlay.trails = trails;
    if (!capture(enhanced) ||
        at(enhanced, 18, 24)[0] < at(plain, 18, 24)[0] + 40 ||
        at(enhanced, 18, 22)[0] >= at(enhanced, 18, 24)[0] ||
        at(enhanced, 27, 24) != at(plain, 27, 24) || at(enhanced, 32, 24) != at(plain, 32, 24) ||
        at(enhanced, 18, 36)[2] < at(plain, 18, 36)[2] + 100) {
        std::fprintf(stderr, "Trail blend, feathering, fire protection, or UI masking failed\n");
        return false;
    }
    if (!capture(enhanced, {view, drawable_height, 0.f, 3.f}) ||
        at(enhanced, 18, 39)[2] < at(plain, 18, 36)[2] + 100 ||
        at(enhanced, 18, 36) != at(plain, 18, 36)) {
        std::fprintf(stderr, "Trail geometry did not follow camera shake\n");
        return false;
    }
    overlay.fog = shroud;
    overlay.fog_width = 3;
    overlay.fog_height = 2;
    // Both ribbons are within the first fog row when this origin is used.
    overlay.fog_origin = {0, 19};
    overlay.trails = {};
    if (!capture(plain)) return false;
    overlay.trails = trails;
    return capture(enhanced) && at(enhanced, 18, 24) == at(plain, 18, 24) &&
        at(enhanced, 18, 36) == at(plain, 18, 36);
}

} // namespace bloom_trail_fixture
