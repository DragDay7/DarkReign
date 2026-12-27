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

void draw_meters(TILE_BITMAP& target, int left, int bottom, const Meters& meters, std::uint32_t now) {
    // Stay inside the original two glass cutouts. Heights, demand and major
    // ticks all use the same smoothed values as the classic display.
    constexpr int height = 81;
    if (!target.pixels || left < 0 || left + 39 > target.width || bottom < height + 1 ||
        bottom >= target.height || meters.scale <= 0) return;
    const auto level = [=](int value, int capacity) {
        if (value <= 0 || capacity <= 0) return 0;
        return std::clamp(int(std::int64_t(height) * std::min(value, capacity) / capacity), 1, height);
    };
    const int power = level(meters.supply, meters.scale), used = level(meters.demand, meters.scale);
    const int water = level(meters.water, meters.capacity);
    const bool shortage = meters.demand > meters.supply;
    const bool critical = shortage && 10LL * meters.supply <= 7LL * meters.demand;
    const auto at = [&](int x, int h) -> Pixel& {
        return target.pixels[(bottom - h) * target.width + left + x];
    };
    const auto black = rgb(0, 0, 0), tick = rgb(152, 165, 165);
    const int sweep = int(now % 2450) / 18 - 8;
    const int pulse = shortage ? int(20.f + 20.f * std::cos((now % 1000) * .006283185f)) : 0;
    for (int h = 1; h <= height; ++h) {
        const int distance = std::abs(h - sweep);
        const int shine = std::max(0, 6 - distance) * 9;
        const int band = h % 5 == 0 ? -56 : h % 5 == 4 ? 18 : 0;
        for (int x = 0; x < 17; ++x) {
            const int edge = std::min(x, 16 - x);
            if (h > power) {
                at(x, h) = edge == 0 || h % 5 == 0 ? rgb(8, 12, 16) :
                           shortage && h <= used ? rgb(64 + pulse, 26, 22) : rgb(25, 34, 39);
                continue;
            }
            const int bevel = edge == 0 ? -83 : edge == 1 ? -37 : x == 3 ? 31 : 0;
            const int v = std::clamp(182 + band + bevel + pulse + shine, 45, 255);
            at(x, h) = critical ? rgb(v, v / 4, v / 7) :
                       shortage ? rgb(v, 2 * v / 3, v / 9) : rgb(v / 4, v, v / 2);
            if (h == power && edge > 0) at(x, h) = shortage ? rgb(255, 202, 97) : rgb(173, 255, 202);
        }
    }
    if (meters.segments > 1 && height / meters.segments >= 4) {
        for (int i = 1; i < meters.segments; ++i) {
            const int h = i * height / meters.segments;
            for (int x = 0; x < 4; ++x) {
                at(x, h) = tick;
                at(x, h - 1) = black;
            }
        }
    }
    if (used) {
        for (int x = 0; x < 17; ++x) {
            at(x, used) = rgb(255, 255, 255);
            if (used > 1) at(x, used - 1) = black;
        }
    }

    // Water has a quiet meniscus and individual bubbles inside the fill.
    // The animation never paints water above the measured level.
    for (int x = 28; x <= 38; ++x) at(x, 0) = at(x, height + 1) = black;
    for (int h = 1; h <= height; ++h) {
        at(28, h) = at(38, h) = black;
        for (int x = 0; x < 9; ++x) {
            const int edge = std::min(x, 8 - x);
            auto& out = at(29 + x, h);
            if (h > water) {
                out = edge == 0 ? rgb(8, 14, 23) : x == 2 ? rgb(38, 51, 61) : rgb(16, 29, 42);
                continue;
            }
            const int shade = edge == 0 ? -46 : x == 2 ? 39 : edge == 1 ? -12 : 0;
            const int v = 124 + h * 48 / water + shade;
            out = rgb(v / 6, v - 23, std::min(255, v + 66));
            if (h == water) out = rgb(125, 232, 255);
            if (h == water - 1 && (x + (now / 170) % 9) % 9 < 4) out = rgb(61, 190, 245);
        }
        if (h % 16 == 0 && h < height - 1) at(37, h) = at(36, h) = tick;
    }
    for (int i = 0; i < 5; ++i) {
        const int h = 1 + ((now / (41 + 7 * i) + 17 * i) % height);
        if (h + 2 >= water) continue;
        const int x = 30 + (i * 3 + (h / 6) % 2) % 7;
        at(x, h) = rgb(129, 219, 251);
        if (i % 2 == 0) at(x, h + 1) = rgb(58, 158, 218);
    }
}

} // namespace dk::hud
