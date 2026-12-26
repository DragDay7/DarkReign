#pragma once

#include "platform/video_gl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace world_shake_fixture {

template<class ReadPixels, class GetError>
bool verify(dk::video_gl::Presenter& presenter, dk::video_gl::FrameFormat format, int drawable_height,
            ReadPixels read, GetError get_error) {
    using namespace dk::video_gl;
    constexpr int width = 16, height = 12, scale = 3;
    constexpr Viewport view{3, 5, width * scale, height * scale}, clip{3, 2, 10, 8};
    constexpr Point ui{5, 5};
    constexpr WorldShake motion{view, 0, 2.f, -1.f};
    auto shake = motion;
    shake.drawable_height = drawable_height;
    std::array<std::uint32_t, 256> palette{};
    std::array<std::uint8_t, width * height> indices{};
    for (unsigned i = 0; i < indices.size(); ++i) {
        indices[i] = static_cast<std::uint8_t>(i);
        palette[i] = 0xFF000000U | (i << 16U) | (((i * 3U) & 255U) << 8U) | ((i * 7U) & 255U);
    }
    std::array<std::uint8_t, clip.w * clip.h> mask{};
    mask.fill(255);
    mask[(ui.y - clip.y) * clip.w + ui.x - clip.x] = 0;
    constexpr std::uint8_t fog[]{0, 0, 255, 0, 0, 0, 255, 0};
    constexpr LightQuad light{6.f, 4.f, 2.5f, .8f, .3f, .2f, .5f};
    EnhancedOverlay overlay{};
    overlay.clip = clip;
    overlay.mask = mask.data();
    overlay.fog = fog;
    overlay.fog_width = overlay.fog_height = 2;
    overlay.fog_origin = {-8, -8};
    overlay.lights = {&light, 1};
    std::string error;
    if (!presenter.SetScalingFilter(dk::sdl_video::ScalingFilter::Off, error) ||
        !presenter.AllocateFrame(width, height, false, error, format) ||
        !presenter.PrepareOverlay(overlay, error, true)) {
        std::fprintf(stderr, "World-shake setup: %s\n", error.c_str());
        return false;
    }
    using Image = std::array<std::array<std::uint8_t, 4>, view.w * view.h>;
    const auto capture = [&](Image& image, const WorldShake& offset) {
        const auto drawn = format == FrameFormat::Indexed8
            ? presenter.DrawIndexed(indices.data(), palette.data(), true, view, drawable_height, &error)
            : presenter.Draw(palette.data(), view, drawable_height, &error);
        if (!drawn) return false;
        presenter.DrawOverlay(overlay, offset);
        read(view.x, drawable_height - view.y - view.h, view.w, view.h,
             GL_RGBA, GL_UNSIGNED_BYTE, image.data());
        return get_error() == GL_NO_ERROR;
    };
    Image stable{}, moved{}, settled{};
    if (!capture(stable, {}) || !capture(moved, shake) || !capture(settled, {})) return false;
    if (stable != settled) return false; // Uniforms and scissor reset after the impulse.

    const auto at = [&](const Image& image, int x, int y) -> const auto& {
        return image[(view.h - 1 - y) * view.w + x];
    };
    const auto inside = [&](int x, int y) {
        return x >= clip.x && x < clip.x + clip.w && y >= clip.y && y < clip.y + clip.h;
    };
    for (int y = 0; y < view.h; ++y) {
        for (int x = 0; x < view.w; ++x) {
            if ((!inside(x / scale, y / scale) || (x / scale == ui.x && y / scale == ui.y)) &&
                at(stable, x, y) != at(moved, x, y)) {
                std::fprintf(stderr, "Stationary UI moved at drawable (%d, %d)\n", x, y);
                return false;
            }
        }
    }
    bool changed = false;
    for (int y = clip.y; y < clip.y + clip.h; ++y) {
        for (int x = clip.x; x < clip.x + clip.w; ++x) {
            int sx = std::clamp(x - 2, clip.x, clip.x + clip.w - 1);
            int sy = std::clamp(y + 1, clip.y, clip.y + clip.h - 1);
            if ((sx == ui.x && sy == ui.y) || (x == ui.x && y == ui.y)) { sx = x; sy = y; }
            const auto& expected = at(stable, sx * scale + 1, sy * scale + 1);
            const auto& actual = at(moved, x * scale + 1, y * scale + 1);
            changed |= actual != at(stable, x * scale + 1, y * scale + 1);
            for (int c = 0; c < 3; ++c) {
                if (std::abs(static_cast<int>(expected[c]) - actual[c]) > 1) {
                    std::fprintf(stderr, "World at (%d, %d) did not follow its clamped source (%d, %d)\n", x, y, sx, sy);
                    return false;
                }
            }
        }
    }
    return changed;
}

} // namespace world_shake_fixture
