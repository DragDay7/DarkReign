#include "render/enhanced_hud.h"

#include "core/dk_globals.h"
#include "core/timer.h"
#include "sim/team.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace dk::hud {
namespace {

// Use the current terrain's palette so these pixels go through the normal
// HUD path, including pixel scaling, popups and screenshots.
using Pixel = std::uint8_t;
Pixel rgb(int r, int g, int b) {
    return rgb555_palette_indices[((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)];
}

struct Alert {
    int x, y;
    std::uint32_t time;
};
std::array<Alert, 12> alerts;
std::size_t count{};
int viewer = -1;
constexpr std::uint32_t duration = 4200;

void chevron(TILE_BITMAP& target, int x, int y, float dx, float dy, float pulse, float opacity) {
    // Resolve both arrowheads in the same local coordinates. The black
    // keyline stays legible on snow and the bright tip stands out at night.
    const auto outline = rgb(31, 8, 8), red = rgb(232, 34, 17);
    const auto amber = rgb(255, 104 + int(68 * pulse), 25), hot = rgb(255, 232, 157);
    const float trail = -4.f + 2.5f * pulse;
    for (int j = -11; j <= 11; ++j) {
        for (int i = -11; i <= 11; ++i) {
            const float side = std::abs(j * dx - i * dy);
            const float axis = i * dx + j * dy + side * .82f;
            Pixel color;
            if (side <= 8.f && axis >= 1.5f && axis < 10.f) {
                color = outline;
                if (side <= 6.9f && axis >= 3.f && axis < 8.5f)
                    color = axis < 5.f ? red : side < 2.1f && axis > 6.f ? hot : amber;
            } else if (side < 6.6f && axis >= trail - 1.3f && axis < trail + 3.3f) {
                color = side < 5.5f && axis >= trail && axis < trail + 2.f ? red : outline;
            } else continue;
            auto& out = target.pixels[(y + j) * target.width + x + i];
            if (opacity < 1.f) {
                const auto a = saved_video_palette[out], b = saved_video_palette[color];
                const auto mix = [opacity](int l, int r) { return l + int((r - l) * opacity); };
                color = rgb(mix(a.red, b.red), mix(a.green, b.green), mix(a.blue, b.blue));
            }
            out = color;
        }
    }
}

} // namespace

void reset() {
    count = 0;
    viewer = -1;
}

void notify_attack(int defender, int attacker, int world_x, int world_y) {
    if (!enhanced_visuals || defender != g_viewing_team || defender < 0 || defender >= 8 ||
        attacker < 0 || attacker >= 8 || defender == attacker || Team_AgreedRelation(attacker, defender, 4)) return;
    if (viewer != defender) reset();
    viewer = defender;
    // Keep only the position of our own hit, never the source of the shot.
    // Repeated damage in a small area refreshes one alert at the front.
    const auto end = alerts.begin() + count;
    auto at = std::find_if(alerts.begin(), end, [&](const Alert& hit) {
        const float dx = float(hit.x) - world_x, dy = float(hit.y) - world_y;
        return dx * dx + dy * dy < 60.f * 60.f;
    });
    if (at == alerts.end()) --at;
    else if (at == end) ++count;
    std::move_backward(alerts.begin(), at, at + 1);
    alerts.front() = {world_x, world_y, Timer_get_ms()};
}

void draw_attack_alerts(TILE_BITMAP& target, const GRAPH_CLIP_RECT& clip, int camera_x, int camera_y,
                        std::uint32_t now) {
    if (viewer != g_viewing_team || !enhanced_visuals) return reset();
    if (!count || !target.pixels || clip.width < 32 || clip.height < 32 || clip.x < 0 || clip.y < 0 ||
        clip.x + clip.width > target.width || clip.y + clip.height > target.height) return;

    const float w = clip.width * .5f, h = clip.height * .5f;
    struct Position { int x, y; };
    std::array<Position, 6> drawn{};
    std::size_t n = 0, keep = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const Alert hit = alerts[i];
        const auto age = now - hit.time;
        const float dx = float(hit.x) - camera_x - w, dy = float(hit.y) - camera_y - h;
        // A visit acknowledges the hit. Panning away cannot resurrect it.
        if (age >= duration || (dx >= -w && dx < w && dy >= -h && dy < h)) continue;
        alerts[keep++] = hit;
        if (n == drawn.size()) continue;
        // Intersect the actual bearing with the inset playable rectangle.
        const float k = std::max(std::abs(dx) / (w - 13.f), std::abs(dy) / (h - 13.f));
        const int x = clip.x + int(std::round(w + dx / k));
        const int y = clip.y + int(std::round(h + dy / k));
        if (std::any_of(drawn.begin(), drawn.begin() + n, [&](Position p) {
                return std::abs(x - p.x) < 24 && std::abs(y - p.y) < 24;
            })) continue;
        drawn[n++] = {x, y};
        const float distance = std::hypot(dx, dy);
        const float pulse = .5f + .5f * std::cos((now % 800) * .007853982f);
        chevron(target, x, y, dx / distance, dy / distance, pulse, std::min(1.f, (duration - age) / 650.f));
    }
    count = keep;
}

void animate_meters(TILE_BITMAP& target, int left, int bottom, int power_height,
                    int power_color, std::uint32_t now) {
    constexpr int height = 81, water_left = 29;
    if (!target.pixels || left < 0 || left > target.width - (water_left + 9) ||
        bottom < height || bottom > target.height) return;
    const auto at = [&](int x, int h) -> Pixel& {
        return target.pixels[(bottom - h) * target.width + left + x];
    };

    // Use the fixed HUD palette. Only touch the original fill, leaving the
    // white demand line, its shadow and all scale marks intact.
    constexpr Pixel red = 22, yellow = 24, blue = 26;
    const Pixel shine = power_color == red ? 104 : power_color == yellow ? 109 : 30;
    // Advance a slanted reflection in quarter-pixel steps so it never
    // looks like a second horizontal demand mark.
    const int sweep = int(now % 2450) * 4 / 18 - 32;
    const int pulse = power_color == red || power_color == yellow
        ? int(1.95f + 1.95f * std::cos((now % 1000) * .006283185f)) : 0;
    for (int h = 1; h <= std::min(height, power_height); ++h) {
        const bool warning = h > power_height - pulse;
        const int offset = 4 * h - sweep;
        if (!warning && std::abs(offset) > 11) continue;
        for (int x = 0; x < 17; ++x) {
            auto& out = at(x, h);
            if (out != power_color) continue;
            if (std::abs(offset - (x - 8)) <= 3) out = shine;
            else if (warning) out = power_color == red ? 102 : 107;
        }
    }

    // Follow the actual blue pixels from IGI_VertBar, including its rounding
    // for a nearly empty reservoir. The crest and bubbles stay below the rim.
    int water = 0;
    while (water < height && at(water_left, water + 1) == blue) ++water;
    if (!water) return;
    for (int x = 0; x < 9; ++x) {
        const int phase = (x + (now / 170) % 9) % 9;
        if (phase < 4) at(water_left + x, water) = phase == 1 ? 71 : 157;
        if (water > 1 && phase == 5) at(water_left + x, water - 1) = 157;
    }
    for (int i = 0; i < 5; ++i) {
        const int h = 1 + ((now / (41 + 7 * i) + 17 * i) % height);
        if (h + 2 >= water) continue;
        const int x = water_left + 1 + (i * 3 + (h / 6) % 2) % 7;
        at(x, h) = 158;
        if (i % 2 == 0) at(x, h + 1) = 157;
    }
}

} // namespace dk::hud
