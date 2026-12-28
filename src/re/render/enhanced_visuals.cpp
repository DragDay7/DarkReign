#include "render/enhanced_visuals.h"
#include "render/enhanced_hud.h"

#include "core/dk_globals.h"
#include "platform/video_gl.h"
#include "render/expl.h"
#include "render/graph.h"
#include "render/graph_blit.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "render/swave.h"
#include "render/vortex.h"
#include "sim/unitmisc.h"
#include "world/fog.h"
#include "world/map.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <list>
#include <limits>
#include <numbers>
#include <ranges>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dk {
namespace atmosphere {
namespace {
void queue_blast_shake(float power, int x, int y, double now);
void queue_weapon_shockwave(float power, int x, int y, double now);
void spawn_smoke(int x, int y, float power, double now);
struct SpriteMask {
    std::uint8_t* pixels{};
    std::uint8_t depth{};
};
SpriteMask sprite_mask(const TILE_BITMAP& dest);
}
}

namespace {

constexpr std::array<std::uint8_t, 256> permutation{
    151,160,137,91,90,15,131,13,201,95,96,53,194,233,7,225,
    140,36,103,30,69,142,8,99,37,240,21,10,23,190,6,148,
    247,120,234,75,0,26,197,62,94,252,219,203,117,35,11,32,
    57,177,33,88,237,149,56,87,174,20,125,136,171,168,68,175,
    74,165,71,134,139,48,27,166,77,146,158,231,83,111,229,122,
    60,211,133,230,220,105,92,41,55,46,245,40,244,102,143,54,
    65,25,63,161,1,216,80,73,209,76,132,187,208,89,18,169,
    200,196,135,130,116,188,159,86,164,100,109,198,173,186,3,64,
    52,217,226,250,124,123,5,202,38,147,118,126,255,82,85,212,
    207,206,59,227,47,16,58,17,182,189,28,42,223,183,170,213,
    119,248,152,2,44,154,163,70,221,153,101,155,167,43,172,9,
    129,22,39,253,19,98,108,110,79,113,224,232,178,185,112,104,
    218,246,97,228,251,34,242,193,238,210,144,12,191,179,162,241,
    81,51,145,235,249,14,239,107,49,192,214,31,181,199,106,157,
    184,84,204,176,115,121,50,45,127,4,150,254,138,236,205,93,
    222,114,67,29,24,72,243,141,128,195,78,66,215,61,156,180,
};

float fade(float t) { return t * t * t * (t * (6 * t - 15) + 10); }

float perlin(double x, double y) {
    const double cell_x = std::floor(x), cell_y = std::floor(y);
    const int ix = static_cast<int>(cell_x), iy = static_cast<int>(cell_y);
    const float u = static_cast<float>(x - cell_x), v = static_cast<float>(y - cell_y);
    const auto dot = [](int i, int j, float dx, float dy) {
        constexpr float diagonal = 0.70710678f;
        const unsigned hash = permutation[(permutation[i & 255] + j) & 255];
        switch (hash & 7U) {
        case 0: return dx;
        case 1: return -dx;
        case 2: return dy;
        case 3: return -dy;
        case 4: return (dx + dy) * diagonal;
        case 5: return (dx - dy) * diagonal;
        case 6: return (dy - dx) * diagonal;
        default: return (-dx - dy) * diagonal;
        }
    };
    const float fx = fade(u);
    return std::lerp(std::lerp(dot(ix, iy, u, v), dot(ix + 1, iy, u - 1, v), fx),
                     std::lerp(dot(ix, iy + 1, u, v - 1), dot(ix + 1, iy + 1, u - 1, v - 1), fx),
                     fade(v));
}

constexpr unsigned rgb555_key(unsigned r, unsigned g, unsigned b) {
    // The terrain lookup loaded by Palstuff_Init packs red in the high bits.
    return (r << 10U) | (g << 5U) | b;
}

double visual_seconds() {
    using Clock = std::chrono::steady_clock;
    const auto now = Clock::now();
    static const auto origin = now;
    return std::chrono::duration<double>(now - origin).count();
}

constexpr auto srgb_to_linear = [] {
    std::array<float, 256> table{};
    for (unsigned i = 0; i < table.size(); ++i) {
        const float value = i / 255.f;
        table[i] = value * value;
    }
    return table;
}();

void prepare_wildlife(double now);
constexpr float max_foliage_motion = 1.95f, vertical_fraction = .54f;

} // namespace

namespace motion {
namespace {

struct History {
    Position previous, latest;
    GRAPH_CLIP_RECT last_draw{};
    std::uint64_t tick{};
    bool spawned{};
#ifndef DARKREIGN_PORTMASTER
    double last_drive = -1.;
#endif
};
std::unordered_map<const DISPLAY_ELEMENT*, History> history;
Clock::time_point last_tick_time;
double tick_duration{};
std::uint64_t tick{};
double alpha = 1.;
bool capturing{};

Position interpolate(Position raw, const History& entry) {
    if (capturing || alpha >= 1. || entry.tick != tick || entry.spawned ||
        raw.x != entry.latest.x || raw.y != entry.latest.y ||
        std::abs(static_cast<std::int64_t>(raw.x) - entry.previous.x) > max_step ||
        std::abs(static_cast<std::int64_t>(raw.y) - entry.previous.y) > max_step) return raw;
    return {
        static_cast<int>(std::lround(std::lerp(static_cast<double>(entry.previous.x), static_cast<double>(raw.x), alpha))),
        static_cast<int>(std::lround(std::lerp(static_cast<double>(entry.previous.y), static_cast<double>(raw.y), alpha))),
    };
}

void mark_old_position(GRAPH_CLIP_RECT& last, Position world, const DrawRegion& draw) {
    const auto& clip = draw.clip;
    const auto x = static_cast<std::int64_t>(world.x) + draw.screen_offset.x;
    const auto y = static_cast<std::int64_t>(world.y) + draw.screen_offset.y;
    const auto left = std::max<std::int64_t>(clip.x, x);
    const auto top = std::max<std::int64_t>(clip.y, y);
    const auto right = std::min<std::int64_t>(clip.x + clip.width, x + draw.width);
    const auto bottom = std::min<std::int64_t>(clip.y + clip.height, y + draw.height);
    const GRAPH_CLIP_RECT rect = right > left && bottom > top
        ? GRAPH_CLIP_RECT{static_cast<int>(left), static_cast<int>(top),
                          static_cast<int>(right - left), static_cast<int>(bottom - top)}
        : GRAPH_CLIP_RECT{};
    if (last.x == rect.x && last.y == rect.y && last.width == rect.width && last.height == rect.height) return;
    if (last.width && draw.dirty) Graph_DirtyGridFill(draw.dirty, last.x, last.y, last.width, last.height, 2);
    last = rect;
}

} // namespace

void begin_sim_tick(int speed, Clock::time_point now) {
    ++tick;
    last_tick_time = now;
    tick_duration = 1. / std::max(1, speed);
    capturing = true;
}

void end_sim_tick() {
    if (!capturing) return;
    capturing = false;
    alpha = 0.;
}

void begin_frame(bool paused, Clock::time_point now) {
    if (paused || !tick || capturing) {
        alpha = 1.;
        return;
    }
    const double elapsed = std::chrono::duration<double>(now - last_tick_time).count();
    // Resuming within the same tick must not rewind a frame shown while paused.
    alpha = std::max(alpha, std::clamp(elapsed / tick_duration, 0., 1.));
}

void record_spawn(const DISPLAY_ELEMENT* element) {
    if (!capturing) return;
    const Position raw{element->x, element->y};
    history.try_emplace(element, History{raw, raw, {}, tick, true});
}

static bool spawned_this_tick(const DISPLAY_ELEMENT* element) {
    const auto it = history.find(element);
    return it != history.end() && it->second.tick == tick && it->second.spawned;
}

void record_update(const DISPLAY_ELEMENT* element, int x, int y) {
    if (!capturing) {
        // A position set by an editor or between gameplay ticks should snap.
        const auto it = history.find(element);
        if (it != history.end()) it->second.tick = 0;
        return;
    }
    auto& entry = history[element];
    if (entry.tick != tick) {
        // Capture the first pre-write coordinates, even if an element is
        // repositioned several times during this simulation tick.
        entry.previous = {element->x, element->y};
        entry.tick = tick;
        entry.spawned = false;
    }
    entry.latest = {x, y};
}

Position position(const DISPLAY_ELEMENT* element, const DrawRegion* draw) {
    const Position raw{element->x, element->y};
    if (!::dk::enhanced_visuals || history.empty()) return raw;
    const auto it = history.find(element);
    if (it == history.end()) return raw;
    auto& entry = it->second;
    const auto result = interpolate(raw, entry);
    if (draw) mark_old_position(entry.last_draw, result, *draw);
    return result;
}

Position offset(const DISPLAY_ELEMENT* element) {
    const auto rendered = position(element);
    return {rendered.x - element->x, rendered.y - element->y};
}

#ifndef DARKREIGN_PORTMASTER
struct DriveLight { bool moving; float strength; };

// Hold the light throw across short gaps in movement, then ease back to idle.
static DriveLight drive_light(const DISPLAY_ELEMENT* element, double seconds) {
    const auto it = history.find(element);
    if (it == history.end() || it->second.spawned) return {};
    auto& entry = it->second;
    const auto dx = static_cast<std::int64_t>(entry.latest.x) - entry.previous.x;
    const auto dy = static_cast<std::int64_t>(entry.latest.y) - entry.previous.y;
    if (!entry.tick || std::abs(dx) > max_step || std::abs(dy) > max_step) return {};
    const bool moving = entry.tick == tick && (dx != 0 || dy != 0);
    if (moving) entry.last_drive = seconds;
    if (seconds < entry.last_drive) entry.last_drive = -1.;
    return {moving, std::clamp(1.f - static_cast<float>((seconds - entry.last_drive) / .42), 0.f, 1.f)};
}
#endif

void erase(const DISPLAY_ELEMENT* element) {
    if (!history.empty()) history.erase(element);
}

void clear() {
    history.clear();
    tick = 0;
    alpha = 1.;
    capturing = false;
}

} // namespace motion

namespace foliage {
namespace {

constexpr Bend amplitude(Kind kind) {
    constexpr float radians = std::numbers::pi_v<float> / 180.f;
    constexpr float strength = 2.f / 3.f;
    switch (kind) {
    case Kind::Tall: return {5.f * strength, 5.5f * radians * strength};
    case Kind::Low: return {3.25f * strength, 3.75f * radians * strength};
    case Kind::Shadow: return {2.75f * strength, 1.1f * radians * strength};
    case Kind::None: return {};
    }
    return {};
}

int padding(Kind kind, int width, int height, float horizontal, float vertical) {
    const auto [shift, angle] = amplitude(kind);
    // Include the furthest pixel's rotation and the bilinear filter's one-pixel fringe.
    const float translation = shift * std::max(horizontal, vertical);
    const float rotation = horizontal * angle * (width * .5f + height);
    return static_cast<int>(std::ceil(translation + rotation + 2.f));
}

constexpr unsigned linear_steps = 1024;
constexpr auto linear_to_rgb5 = [] {
    std::array<std::uint8_t, linear_steps + 1> table{};
    unsigned channel = 0;
    for (unsigned i = 0; i <= linear_steps; ++i) {
        // Compare i/1024 to the squared half-step between adjacent RGB5 values.
        // This is round(31 * sqrt(i/1024)) without intermediate 8-bit rounding.
        for (; channel < 31; ++channel) {
            const auto midpoint = 2 * channel + 1;
            if (i * 62 * 62 < midpoint * midpoint * linear_steps) break;
        }
        table[i] = static_cast<std::uint8_t>(channel);
    }
    return table;
}();

struct LinearRgbSum {
    float r{}, g{}, b{};

    void add(std::uint8_t index, float weight) {
        const auto color = saved_video_palette[index];
        r += weight * srgb_to_linear[color.red];
        g += weight * srgb_to_linear[color.green];
        b += weight * srgb_to_linear[color.blue];
    }

    std::uint8_t quantize() const {
        const auto channel = [](float value) {
            return linear_to_rgb5[static_cast<unsigned>(std::clamp(value, 0.f, 1.f) * linear_steps + .5f)];
        };
        return rgb555_palette_indices[rgb555_key(channel(r), channel(g), channel(b))];
    }
};

struct Footprint {
    std::array<std::uint16_t, 4> samples;
    std::array<float, 4> weights;
};

void shade_pixel(std::uint8_t& dest, const Footprint& footprint, const std::uint8_t* colors) {
    float alpha = 0.f;
    for (std::size_t i = 0; i < footprint.samples.size(); ++i) {
        if (footprint.samples[i]) alpha += footprint.weights[i];
    }
    if (alpha == 0.f) return;
    LinearRgbSum rgb;
    rgb.add(dest, std::max(0.f, 1.f - alpha));
    rgb.add(colors[dest], alpha);
    dest = rgb.quantize();
}

float color_pixel(std::uint8_t& dest, const Footprint& footprint, const std::uint8_t* colors,
                  const std::uint8_t* blend, int effect, int stipple) {
    float alpha = 0.f;
    LinearRgbSum rgb;
    for (std::size_t i = 0; i < footprint.samples.size(); ++i) {
        const auto sample = footprint.samples[i];
        const auto index = static_cast<std::uint8_t>(sample);
        const float weight = footprint.weights[i];
        if (!index || weight == 0.f) continue;
        auto color = effect == 1 || (sample & 0x200U) ? colors[index] : index;
        if (effect >= 3 && effect <= 6)
            color = blend[(effect & 1) ? (color << 8) | dest : (dest << 8) | color];
        else if (stipple >= 0)
            color = static_cast<std::uint8_t>(stipple);
        alpha += weight;
        rgb.add(color, weight);
    }
    if (alpha == 0.f) return 0.f;
    // Texels already carry their coverage. Composite the uncovered background
    // before applying the same quantization at integer and fractional coordinates.
    rgb.add(dest, std::max(0.f, 1.f - alpha));
    dest = rgb.quantize();
    return alpha;
}

// An exclusive right bound, with two sentinel rows for the bilinear fringe.
struct RowBounds {
    int left{}, right{};
};

constexpr int wind_steps = 12;

struct PoseKey {
    const std::uint8_t* source;
    std::uint64_t remap;
    int width, height, encoding, effect, step;
    Kind kind;

    bool operator==(const PoseKey&) const = default;
};

struct PoseHash {
    std::size_t operator()(const PoseKey& key) const {
        std::size_t hash = std::hash<const std::uint8_t*>{}(key.source);
        const auto mix = [&](std::size_t value) { hash ^= value + 0x9e3779b9U + (hash << 6) + (hash >> 2); };
        mix(std::hash<std::uint64_t>{}(key.remap));
        for (const int value : {key.width, key.height, key.encoding, key.effect, key.step, static_cast<int>(key.kind)})
            mix(static_cast<std::size_t>(value));
        return hash;
    }
};

struct Pose {
    struct Span {
        int first, last;
        std::size_t offset;
#ifndef DARKREIGN_PORTMASTER
        bool opaque;
#endif
    };
    struct Row {
        int y;
        std::size_t first, last;
    };
    std::vector<Row> rows;
    std::vector<Span> spans;
    std::vector<std::uint8_t> indices;
#ifndef DARKREIGN_PORTMASTER
    struct Fringe {
        LinearRgbSum foreground;
        float alpha;
    };
    std::vector<Fringe> fringe;
#endif

    std::size_t bytes() const {
        auto bytes = rows.capacity() * sizeof(Row) + spans.capacity() * sizeof(Span) + indices.capacity();
#ifndef DARKREIGN_PORTMASTER
        bytes += fringe.capacity() * sizeof(Fringe);
#endif
        return bytes;
    }
};

struct Cache {
    using Poses = std::list<std::pair<PoseKey, Pose>>;
    Poses poses; // Most recently used first.
    std::unordered_map<PoseKey, Poses::iterator, PoseHash> pose_lookup;
    std::size_t pose_bytes{};
    std::atomic<bool> poses_dirty{};
    std::unordered_map<const SPRITE*, Kind> sprites;
    std::vector<std::uint16_t> decoded;
    std::vector<RowBounds> rows;
    int type_count = -1;
    int max_padding = 0;

    void clear_poses() {
        pose_lookup.clear();
        poses.clear();
        pose_bytes = 0;
    }
};

Cache& cache() {
    static Cache instance;
    return instance;
}

void rebuild(Cache& state, int count) {
    state.clear_poses();
    state.sprites.clear();
    const auto add = [&](const SPRITE* sprite, Kind kind) {
        if (sprite && sprite->width > 0 && sprite->height > 0) state.sprites.try_emplace(sprite, kind);
    };
    for (int i = 0; i < count; ++i) {
        const auto& type = overlay_types()[i];
        const auto kind = classify(type.lookup_name);
        if (kind == Kind::None) continue;
        add(type.sprite, kind);
        if (type.secondary_animation) add(type.secondary_animation->sprite, Kind::Shadow);
    }
    std::size_t area = 0, rows = 0;
    state.max_padding = 0;
    for (const auto& [sprite, kind] : state.sprites) {
        area = std::max(area, static_cast<std::size_t>(sprite->width) * sprite->height);
        rows = std::max(rows, static_cast<std::size_t>(sprite->height) + 2);
        state.max_padding = std::max(state.max_padding,
            padding(kind, sprite->width, sprite->height, max_foliage_motion, max_foliage_motion * vertical_fraction));
    }
    state.decoded.resize(area);
    state.rows.resize(rows);
    state.type_count = count;
}

int decode_rows(Cache& state, const std::uint8_t* source, int width, int height, bool mask) {
    auto& decoded = state.decoded;
    std::fill_n(decoded.begin(), static_cast<std::size_t>(width) * height, std::uint16_t{});
    graph_decode_foliage_rle(decoded.data(), source, width, height, mask);
    auto* rows = state.rows.data() + 1;
    rows[-1] = rows[height] = {width, 0};
    int base = -1;
    for (int row = 0; row < height; ++row) {
        const auto* pixels = decoded.data() + row * width;
        int first = 0, end = width;
        while (first < width && !pixels[first]) ++first;
        if (first < width) {
            while (!pixels[end - 1]) --end;
            base = row;
        } else {
            end = 0;
        }
        rows[row] = {first, end};
    }
    return base;
}

template<class Pixel>
void rasterize(const Cache& state, int width, int height, int base, Kind kind, float motion_x, float motion_y,
               int left, int top, int right, int bottom, Pixel&& pixel) {
    if (base < 0) return;
    const auto* rows = state.rows.data() + 1;
    const auto* decoded = state.decoded.data();
    // The placement hotspot can be at the top. Anchor the lowest opaque row.
    const float pivot_y = static_cast<float>(base);
    const float pivot_x = width * .5f;
    const float inverse_height = 1.f / std::max(1.f, pivot_y);
    for (int py = top; py < bottom; ++py) {
        const float dy = static_cast<float>(py) - pivot_y;
        const float h = -dy * inverse_height;
        const auto [shift_x, angle] = bend_at(kind, motion_x, h);
        const float shift_y = bend_at(kind, motion_y, h).shift;
        const float sine = std::sin(angle), cosine = std::cos(angle);
        const float dx = -pivot_x - shift_x;
        // The inverse is affine along each scanline. First find every source
        // row the scanline can touch (including the bilinear neighbor).
        const float origin_x = cosine * dx + sine * (dy - shift_y) + pivot_x;
        const float origin_y = -sine * dx + cosine * (dy - shift_y) + pivot_y;
        const float start_y = origin_y - sine * left, end_y = origin_y - sine * (right - 1);
        const int first_row = std::max(0, static_cast<int>(std::floor(std::min(start_y, end_y))));
        const int last_row = std::min(height - 1, static_cast<int>(std::floor(std::max(start_y, end_y))) + 1);
        int first = width, end = 0;
        for (int row = first_row; row <= last_row; ++row) {
            first = std::min(first, rows[row].left);
            end = std::max(end, rows[row].right);
        }
        if (!end) continue;
        // Project the covered source columns back to the destination. Round
        // outwards; the footprint checks below still decide exact coverage.
        const float inverse_cosine = 1.f / cosine;
        const int begin = std::max(left, static_cast<int>(std::floor((first - 1.f - origin_x) * inverse_cosine)));
        const int limit = std::min(right, static_cast<int>(std::ceil((end - origin_x) * inverse_cosine)) + 1);
        for (int px = begin; px < limit; ++px) {
            const float sx = origin_x + cosine * px, sy = origin_y - sine * px;
            if (sx <= -1.f || sy <= -1.f || sx >= width || sy >= height) continue;
            const int x0 = sx < 0.f ? -1 : static_cast<int>(sx);
            const int y0 = sy < 0.f ? -1 : static_cast<int>(sy);
            const auto a = rows[y0], b = rows[y0 + 1];
            const int row_end = std::max(a.right, b.right);
            if (!row_end || x0 + 1 < std::min(a.left, b.left) || x0 >= row_end) continue;
            const auto* upper = y0 >= 0 ? decoded + y0 * width : nullptr;
            const auto* lower = y0 + 1 < height ? decoded + (y0 + 1) * width : nullptr;
            const auto sample = [width](const std::uint16_t* row, int col) {
                return row && col >= 0 && col < width ? row[col] : std::uint16_t{};
            };
            const auto s0 = sample(upper, x0), s1 = sample(upper, x0 + 1);
            const auto s2 = sample(lower, x0), s3 = sample(lower, x0 + 1);
            if (!(s0 | s1 | s2 | s3)) continue;
            pixel(px, py, s0, s1, s2, s3, sx - x0, sy - y0);
        }
    }
}

Footprint footprint(std::uint16_t s0, std::uint16_t s1, std::uint16_t s2, std::uint16_t s3, float u, float v) {
    return {{s0, s1, s2, s3}, {(1.f - u) * (1.f - v), u * (1.f - v), (1.f - u) * v, u * v}};
}

std::uint8_t remap_color(std::uint16_t sample, const std::uint8_t* colors, int effect) {
    const auto index = static_cast<std::uint8_t>(sample);
    return effect == 1 || (sample & 0x200U) ? colors[index] : index;
}

std::uint64_t remap_hash(const std::uint8_t* colors) {
    // The remap can be rewritten in place. Hash its contents, not its address.
    std::uint64_t hash = 14695981039346656037ULL;
    for (int i = 0; i < 256; i += sizeof(std::uint64_t)) {
        std::uint64_t chunk;
        std::memcpy(&chunk, colors + i, sizeof(chunk));
        hash = (hash ^ chunk) * 1099511628211ULL;
    }
    return hash;
}

Pose bake_pose(const Cache& state, const PoseKey& key, const std::uint8_t* colors, int base, int pad) {
    const int width = key.width, height = key.height, effect = key.effect;
    Pose pose;
    rasterize(state, width, height, base, key.kind, static_cast<float>(key.step) / wind_steps, 0.f,
              -pad, -pad, width + pad, height + pad,
              [&](int px, int py, auto s0, auto s1, auto s2, auto s3, float u, float v) {
        const bool uniform = s0 == s1 && s0 == s2 && s0 == s3;
#ifndef DARKREIGN_PORTMASTER
        bool opaque = uniform;
#endif
        float alpha = 0.f;
        LinearRgbSum foreground{};
        std::uint8_t index{};
        if (uniform) {
            if (effect != 2) index = remap_color(s0, colors, effect);
        } else {
            const auto taps = footprint(s0, s1, s2, s3, u, v);
#ifndef DARKREIGN_PORTMASTER
            opaque = true;
#endif
            for (std::size_t i = 0; i < taps.samples.size(); ++i) {
                const float weight = taps.weights[i];
                if (weight == 0.f) continue;
                const auto sample = taps.samples[i];
                const bool covered = effect == 2 ? sample != 0 : static_cast<std::uint8_t>(sample) != 0;
                if (!covered) {
#ifndef DARKREIGN_PORTMASTER
                    opaque = false;
#endif
                    continue;
                }
                alpha += weight;
                if (effect != 2) foreground.add(remap_color(sample, colors, effect), weight);
            }
#ifdef DARKREIGN_PORTMASTER
            // Bake binary coverage so cached draws never blend against terrain.
            if (alpha < .5f) return;
            if (effect != 2) {
                // Preserve foreground brightness when treating partial coverage as solid.
                const float inverse = 1.f / alpha;
                index = LinearRgbSum{foreground.r * inverse, foreground.g * inverse,
                                     foreground.b * inverse}.quantize();
            }
#else
            if (alpha == 0.f) return;
            if (opaque && effect != 2) index = foreground.quantize();
#endif
        }
        if (pose.rows.empty() || pose.rows.back().y != py)
            pose.rows.push_back({py, pose.spans.size(), pose.spans.size()});
        auto& row = pose.rows.back();
#ifdef DARKREIGN_PORTMASTER
        if (row.first == row.last || pose.spans.back().last != px) {
            pose.spans.push_back({px, px, pose.indices.size()});
            ++row.last;
        }
        ++pose.spans.back().last;
        pose.indices.push_back(index);
#else
        if (row.first == row.last || pose.spans.back().last != px || pose.spans.back().opaque != opaque) {
            pose.spans.push_back({px, px, opaque ? pose.indices.size() : pose.fringe.size(), opaque});
            ++row.last;
        }
        ++pose.spans.back().last;
        if (opaque) pose.indices.push_back(index);
        else pose.fringe.push_back({foreground, alpha});
#endif
    });
    return pose;
}

void blit_pose(const Pose& pose, TILE_BITMAP* dest, const std::uint8_t* colors, int effect, int x, int y,
               int left, int top, int right, int bottom, atmosphere::SpriteMask mask) {
    for (const auto& row : pose.rows) {
        const int py = y + row.y;
        if (py < top) continue;
        if (py >= bottom) break;
        auto* output_row = dest->pixels + py * dest->width;
        auto* mask_row = mask.pixels ? mask.pixels + py * dest->width : nullptr;
        for (auto i = row.first; i < row.last; ++i) {
            const auto& span = pose.spans[i];
            const int start = std::max(left, x + span.first), end = std::min(right, x + span.last);
            if (start >= end) continue;
            auto* out = output_row + start;
            const auto offset = span.offset + (start - x - span.first);
#ifndef DARKREIGN_PORTMASTER
            if (!span.opaque) {
                const auto* fringe = pose.fringe.data() + offset;
                for (int px = start; px < end; ++px, ++out, ++fringe) {
                    if (mask_row && fringe->alpha >= .5f) mask_row[px] = mask.depth;
                    auto rgb = fringe->foreground;
                    if (effect == 2) rgb.add(colors[*out], fringe->alpha);
                    rgb.add(*out, std::max(0.f, 1.f - fringe->alpha));
                    *out = rgb.quantize();
                }
                continue;
            }
#endif
            if (effect == 2) {
                for (int px = start; px < end; ++px, ++out) *out = colors[*out];
            } else {
                std::memcpy(out, pose.indices.data() + offset, end - start);
                if (mask_row) std::fill(mask_row + start, mask_row + end, mask.depth);
            }
        }
    }
}

} // namespace

Kind classify(std::string_view name) {
    if (name.size() != 5) return Kind::None;
    std::array<char, 5> lower{};
    std::transform(name.begin(), name.end(), lower.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
    const std::string_view key(lower.data(), lower.size());
    if (key.starts_with("tree") && key.back() >= '1' && key.back() <= '6')
        return key.back() == '5' ? Kind::Low : Kind::Tall;
    if (key.starts_with("plnt") && key.back() >= '1' && key.back() <= '3') return Kind::Low;
    return Kind::None;
}

float wind_at(double world_x, double world_y, double seconds) {
    // A broad travelling wave gives a readable rhythm. Advected Perlin noise
    // varies its timing and strength, with a smaller, faster gust field over it.
    const float broad = perlin((world_x - 29 * seconds) / 420, (world_y - 10 * seconds) / 420);
    const float gust = perlin((world_x - 72 * seconds) / 195 + 31.7, (world_y - 25 * seconds) / 195 - 12.3);
    const double cycle = seconds / 2.4 - (world_x + .35 * world_y) / 440 + .18 * broad;
    const auto wave = static_cast<float>(std::sin(2 * std::numbers::pi * cycle));
    return std::clamp((.82f + .23f * broad) * wave + .24f * gust, -1.f, 1.f);
}

Bend bend_at(Kind kind, float wind, float height_fraction) {
    const auto [shift, angle] = amplitude(kind);
    const float h = std::clamp(height_fraction, 0.f, 1.f);
    const float bend = wind * h * (.35f + .65f * h);
    return {shift * bend, angle * bend};
}

wildlife::Point soft_motion(float wind, wildlife::Point shock) {
    const auto saturate = [](float raw) {
        return max_foliage_motion * std::tanh(raw / max_foliage_motion);
    };
    return {saturate(wind + shock.x), saturate(shock.y) * vertical_fraction};
}

void invalidate_poses() {
    // Palette uploads may come through the movie path. Only the renderer
    // mutates or frees cached poses.
    cache().poses_dirty.store(true, std::memory_order_release);
}

void invalidate_cache() {
    auto& state = cache();
    state.clear_poses();
    state.type_count = -1;
}

void clear_cache() {
    motion::clear();
    wildlife::reset();
    if (::dk::enhanced_visuals) {
        visuals::clear_cache();
        atmosphere::reset();
    }
    auto& state = cache();
    state.clear_poses();
    state.sprites.clear();
    state.decoded.clear();
    state.rows.clear();
    state.type_count = -1;
    state.max_padding = 0;
}

Frame begin_frame() {
    auto& state = cache();
    const int count = overlay_type_count();
    if (state.type_count != count) rebuild(state, count);
    const double now = visual_seconds();
    if (!state.sprites.empty()) prepare_wildlife(now);
    return {now, state.max_padding};
}

Kind sprite_kind(const SPRITE* sprite) {
    const auto& sprites = cache().sprites;
    const auto found = sprites.find(sprite);
    return found == sprites.end() ? Kind::None : found->second;
}

bool draw(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
          int x, int y, const std::uint8_t* source, int width, int height,
          const std::uint8_t* colors, int encoding, int effect, Kind kind, float wind, wildlife::Point shock) {
    if (kind == Kind::None || width <= 0 || height <= 0 ||
        (encoding == 0 ? (effect < 0 || effect > 8 || effect == 7) : (encoding != 1 || effect != 2)))
        return false;

    const auto [motion_x, motion_y] = soft_motion(wind, shock);
    const int pad = padding(kind, width, height, std::max(1.f, std::abs(motion_x)), std::abs(motion_y));
    const int clip_left = clip ? std::max(clip->x, 0) : 0;
    const int clip_top = clip ? std::max(clip->y, 0) : 0;
    const int clip_right = clip ? std::min(dest->width, clip->x + clip->width) : dest->width;
    const int clip_bottom = clip ? std::min(dest->height, clip->y + clip->height) : dest->height;
    const int left = std::max(x - pad, clip_left), right = std::min(x + width + pad, clip_right);
    const int top = std::max(y - pad, clip_top), bottom = std::min(y + height + pad, clip_bottom);
    if (left >= right || top >= bottom) return true;

    auto& state = cache();
    const auto area = static_cast<std::size_t>(width) * height;
    if (area > state.decoded.size() || static_cast<std::size_t>(height) + 2 > state.rows.size()) return false;
    // Terrain is restored before the display lists each frame. Keep the whole swept
    // region dirty for presentation, including pixels the current silhouette vacates.
    if (dirty) Graph_DirtyGridFill(dirty, left, top, right - left, bottom - top, 2);
    // Wind and shock waves move leaves away from the original RLE runs.
    // Stamp the sampled silhouette, including half-covered edge pixels.
    const auto mask = effect <= 1 ? atmosphere::sprite_mask(*dest) : atmosphere::SpriteMask{};
    if (motion_y == 0.f && std::abs(motion_x) <= 1.f && effect <= 2) {
        if (state.poses_dirty.load(std::memory_order_acquire) &&
            state.poses_dirty.exchange(false, std::memory_order_acquire)) state.clear_poses();
        const PoseKey key{source, effect == 2 ? 0 : remap_hash(colors), width, height, encoding,
                          effect, static_cast<int>(std::lround(motion_x * wind_steps)), kind};
        const auto it = state.pose_lookup.find(key);
        if (it != state.pose_lookup.end()) {
            state.poses.splice(state.poses.begin(), state.poses, it->second);
            blit_pose(it->second->second, dest, colors, effect, x, y, left, top, right, bottom, mask);
        } else {
            const auto base = decode_rows(state, source, width, height, encoding == 1);
            auto pose = bake_pose(state, key, colors, base, pad);
            blit_pose(pose, dest, colors, effect, x, y, left, top, right, bottom, mask);
            constexpr std::size_t max_bytes = 24 * 1024 * 1024, max_poses = 2048;
            const auto bytes = pose.bytes();
            if (bytes <= max_bytes) {
                while (state.pose_bytes + bytes > max_bytes || state.poses.size() >= max_poses) {
                    const auto& oldest = state.poses.back();
                    state.pose_bytes -= oldest.second.bytes();
                    state.pose_lookup.erase(oldest.first);
                    state.poses.pop_back();
                }
                state.poses.emplace_front(key, std::move(pose));
                state.pose_lookup.emplace(key, state.poses.begin());
                state.pose_bytes += bytes;
            }
        }
        return true;
    }

    const auto base = decode_rows(state, source, width, height, encoding == 1);
    const auto* blend = effect < 5 ? terrain_blend_low : terrain_blend_high;
    rasterize(state, width, height, base, kind, motion_x, motion_y, left - x, top - y, right - x, bottom - y,
              [&](int px, int py, auto s0, auto s1, auto s2, auto s3, float u, float v) {
            auto* out = dest->pixels + (py + y) * dest->width + (px + x);
            if (effect <= 2 && s0 == s1 && s0 == s2 && s0 == s3) {
                *out = effect == 2 ? colors[*out] : remap_color(s0, colors, effect);
                if (mask.pixels) mask.pixels[out - dest->pixels] = mask.depth;
                return;
            }
            const auto taps = footprint(s0, s1, s2, s3, u, v);
            if (effect == 2) {
                shade_pixel(*out, taps, colors);
            } else {
                const bool stippled = effect == 8 && !((reinterpret_cast<std::uintptr_t>(out) +
                                                       (py + y) + y - std::max(y, clip_top)) & 1U);
                const float alpha = color_pixel(*out, taps, colors, blend, effect,
                                                stippled ? rgb555_palette_indices[0x3DEF] : -1);
                if (mask.pixels && alpha >= .5f) mask.pixels[out - dest->pixels] = mask.depth;
            }
    });
    return true;
}

} // namespace foliage

namespace wildlife {
namespace {

constexpr float ring_half_width = 86.f, recoil_offset = 124.f, recoil_half_width = 46.f;
constexpr float wave_tail = recoil_offset + recoil_half_width;

std::optional<Scene> live_scene;
std::array<Tree, 512> nearby{};
std::size_t nearby_count{};

Scene& scene() {
    if (!live_scene) {
        const auto ticks = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        live_scene.emplace(static_cast<std::uint32_t>(ticks ^ (ticks >> 32U)));
    }
    return *live_scene;
}

Point position(const Tree& tree) { return {static_cast<float>(tree.x), static_cast<float>(tree.y)}; }
Point difference(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
float squared_length(Point delta) { return delta.x * delta.x + delta.y * delta.y; }

float smoothstep(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float pulse(float t) {
    return smoothstep(1.f - std::abs(t));
}

bool visible(int x, int y) {
    const int team = g_viewing_team;
    if (x < 0 || y < 0 || x / 24 >= map_width() || y / 24 >= map_height() || team < 0 || team >= 9)
        return false;
    if (!fog_visibility_enabled && !fog_shroud_enabled) return true;
    return low_fog_grids[team] && Fog_Visible(x / 24, y / 24, team);
}

} // namespace

int explosion_size(const EXPLOSION_TYPE& type) {
    int size = 0;
    for (const auto* entry = type.animations; entry; entry = entry->next) {
        if (entry->animation && entry->animation->sprite) {
            const auto* sprite = entry->animation->sprite;
            size = std::max({size, sprite->width, sprite->height});
        }
    }
    return size;
}

float wave_radius(const Wave& wave, double now) {
    return static_cast<float>(std::max(0., now - wave.start)) * wave.speed;
}

float radial_decay(float distance, float max_radius) {
    return std::pow(std::clamp(1.f - distance / max_radius, 0.f, 1.f), 1.35f);
}

Point wave_impulse(const Wave& wave, Point point, double now) {
    if (wave.strength == 0.f || now <= wave.start) return {};
    const auto delta = difference(point, wave.origin);
    const float squared = squared_length(delta);
    if (squared >= wave.radius * wave.radius) return {};
    const float distance = std::sqrt(squared);
    const float offset = distance - wave_radius(wave, now);
    const float envelope = pulse(offset / ring_half_width) -
        .25f * pulse((offset + recoil_offset) / recoil_half_width);
    if (envelope == 0.f) return {};
    const float launch = smoothstep(static_cast<float>((now - wave.start) / .1));
    const float magnitude = wave.strength * radial_decay(distance, wave.radius) * envelope * launch;
    constexpr float diagonal = 0.70710678f;
    const Point direction = distance < 1.f ? Point{diagonal, diagonal}
                                           : Point{delta.x / distance, delta.y / distance};
    return {magnitude * direction.x, magnitude * direction.y};
}

std::optional<Pose> bird_pose(const Bird& bird, double now) {
    const auto age = now - bird.start;
    if (age < 0. || age >= bird.duration) return std::nullopt;
    const float t = static_cast<float>(age) / bird.duration;
    const float arc = 4.f * t * (1.f - t);
    const auto delta = difference(bird.to, bird.from);
    const float sideways = bird.curve * arc / std::max(1.f, std::sqrt(squared_length(delta)));
    constexpr unsigned flaps[]{0, 1, 2, 1};
    return Pose{{std::lerp(bird.from.x, bird.to.x, t) - sideways * delta.y,
                 std::lerp(bird.from.y, bird.to.y, t) + sideways * delta.x},
                std::lerp(bird.from_height, bird.to_height, t) + bird.lift * arc,
                flaps[static_cast<unsigned>(age * bird.flap_rate) & 3U]};
}

float Scene::random() {
    rng_ ^= rng_ << 13U;
    rng_ ^= rng_ >> 17U;
    rng_ ^= rng_ << 5U;
    return (rng_ >> 8U) * (1.f / 16777216.f);
}

void Scene::blast(Point origin, float power, double now, float radius) {
    if (power < .08f) return;
    const float scale = std::min(power, 1.f);
    waves_[next_wave_] = {origin, now, 3.4f * scale,
                           std::lerp(145.f, 185.f, scale),
                           radius > 0.f ? radius : std::lerp(180.f, 520.f, scale)};
    next_wave_ = (next_wave_ + 1) % waves_.size();
}

void Scene::advance(double now) {
    for (auto& wave : waves_) {
        if (wave.strength && wave_radius(wave, now) > wave.radius + wave_tail) wave = {};
    }
    for (std::size_t i = 0; i < bird_count_;) {
        if (now >= birds_[i].start + birds_[i].duration) birds_[i] = birds_[--bird_count_];
        else ++i;
    }
}

Point Scene::impulse(Point point, double now) const {
    Point result;
    for (const auto& wave : waves_) {
        const auto impulse = wave_impulse(wave, point, now);
        result.x += impulse.x;
        result.y += impulse.y;
    }
    return result;
}

void Scene::flight(const Tree& tree, Point to, float end_height, bool startled, double now) {
    if (bird_count_ == birds_.size()) return;
    const auto from = position(tree);
    const float distance = std::sqrt(squared_length(difference(to, from)));
    const float speed = startled ? std::lerp(90.f, 140.f, random()) : std::lerp(48.f, 68.f, random());
    const float lift = startled ? std::lerp(20.f, 35.f, random()) : std::lerp(8.f, 15.f, random());
    birds_[bird_count_++] = {from, to, tree.canopy, end_height, lift, std::lerp(-17.f, 17.f, random()),
                            distance / speed, startled ? 16.f : 9.f, now};
}

void Scene::ambient(std::span<const Tree> trees, double now) {
    if (trees.size() < 2) return;
    if (ambient_at_ == 0.) ambient_at_ = now + std::lerp(2.5, 5., static_cast<double>(random()));
    if (now < ambient_at_) return;
    ambient_at_ = now + std::lerp(2.5, 5., static_cast<double>(random()));
    const auto pick = [&] { return static_cast<std::size_t>(random() * trees.size()); };
    const auto first = pick(), second = pick();
    for (std::size_t i = 0; i < std::min<std::size_t>(trees.size(), 16); ++i) {
        const auto& from = trees[(first + i) % trees.size()];
        for (std::size_t j = 0; j < trees.size(); ++j) {
            const auto& to = trees[(second + j) % trees.size()];
            const float distance = squared_length(difference(position(to), position(from)));
            if (distance < 120.f * 120.f || distance > 380.f * 380.f) continue;
            flight(from, position(to), to.canopy, false, now);
            if (random() < .5f) flight(from, position(to), to.canopy, false, now + .15);
            return;
        }
    }
}

void Scene::startle(std::span<const Tree> trees, double now) {
    for (const auto& wave : waves_) {
        if (!wave.strength || now < wave.start) continue;
        const float radius = wave_radius(wave, now);
        // Check the swept front, but don't replay missed crossings after a pause.
        const double since = std::max(previous_visit_, now - .16);
        const float prior = wave_radius(wave, since);
        for (const auto& tree : trees) {
            if (birds_.size() - bird_count_ < 2) return;
            const auto from = position(tree);
            const auto delta = difference(from, wave.origin);
            const float squared = squared_length(delta);
            if (squared > wave.radius * wave.radius || squared > radius * radius ||
                squared < prior * prior) continue;
            auto free = cooldowns_.end();
            bool cooling = false;
            for (auto it = cooldowns_.begin(); it != cooldowns_.end(); ++it) {
                if (now >= it->until) free = it;
                else if (it->x == tree.x && it->y == tree.y) {
                    cooling = true;
                    break;
                }
            }
            if (cooling || free == cooldowns_.end()) continue;
            *free = {tree.x, tree.y, now + 5.5};

            const float distance = std::sqrt(squared);
            const Point heading = distance > 0.f ? Point{delta.x / distance, delta.y / distance}
                                                : Point{random() < .5f ? -1.f : 1.f, 0.f};
            const Tree* landing = nullptr;
            float nearest = 380.f * 380.f;
            for (const auto& other : trees) {
                const auto away = difference(position(other), from);
                const float squared_away = squared_length(away);
                const float forward = away.x * heading.x + away.y * heading.y;
                if (squared_away >= 120.f * 120.f && squared_away < nearest &&
                    forward > 0.f && forward * forward > .36f * squared_away) {
                    landing = &other;
                    nearest = squared_away;
                }
            }
            const int count = 2 + static_cast<int>(3.f * random());
            for (int i = 0; i < count; ++i) {
                const float forward = std::lerp(175.f, 245.f, random());
                const float spread = std::lerp(-48.f, 48.f, random());
                const Point escape{from.x + heading.x * forward - heading.y * spread,
                                   from.y + heading.y * forward + heading.x * spread};
                flight(tree, landing ? position(*landing) : escape, landing ? landing->canopy : 24.f,
                       true, now + .045 * i);
            }
        }
    }
}

void Scene::visit_trees(std::span<const Tree> trees, double now) {
    startle(trees, now);
    ambient(trees, now);
    previous_visit_ = now;
}

void reset() {
    live_scene.reset();
    nearby_count = 0;
}

std::span<const Wave> active_waves() {
    return live_scene ? live_scene->waves() : std::span<const Wave>{};
}

float weapon_blast_power(int damage, int blast_radius_px) {
    if (damage < 18 || blast_radius_px < 20) return 0.f;
    // Ease in the radius so a narrow, very high-damage blast (Fortress)
    // can shake the view without making ordinary 20-pixel cannon hits shake.
    const float radius = std::sqrt(std::clamp((blast_radius_px - 16.f) / 84.f, 0.f, 1.f));
    const float strength = .45f + .55f * std::clamp(damage / 120.f, 0.f, 1.f);
    return radius * strength;
}

void notify_heavy_blast(int x, int y, int damage, int blast_radius_px) {
    if (::dk::enhanced_visuals) notify_heavy_blast(x, y, weapon_blast_power(damage, blast_radius_px));
}

void notify_heavy_blast(int x, int y, float power) {
    if (!::dk::enhanced_visuals || power < .08f) return;
    const double now = visual_seconds();
    scene().blast(position({x, y, 0.f}), power, now);
    if (visible(x, y)) {
        atmosphere::spawn_smoke(x, y, power, now);
        if (power >= .35f) {
            atmosphere::queue_blast_shake(power, x, y, now);
            atmosphere::queue_weapon_shockwave(power, x, y, now);
        }
    }
}

void notify_heavy_blast(int x, int y, float power, float radius, bool shake) {
    if (!::dk::enhanced_visuals || !visible(x, y)) return;
    const double now = visual_seconds();
    scene().blast({static_cast<float>(x), static_cast<float>(y)}, power, now, radius);
    if (shake) atmosphere::queue_blast_shake(power, x, y, now);
}

void observe_tree(int x, int y, float canopy) {
    if (nearby_count < nearby.size() && visible(x, y)) nearby[nearby_count++] = {x, y, canopy};
}

Point foliage_impulse(int x, int y, double now) {
    return live_scene ? live_scene->impulse(position({x, y, 0.f}), now) : Point{};
}

void draw_birds(TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip, GRAPH_DIRTY_GRID* dirty,
                int camera_x, int camera_y, double now) {
    if (!live_scene) return;
    live_scene->visit_trees({nearby.data(), nearby_count}, now);
    const auto mask = atmosphere::sprite_mask(dest);
    const auto on_screen = [&](int x, int y) {
        return x >= std::max(0, clip.x) && x < std::min(dest.width, clip.x + clip.width) &&
               y >= std::max(0, clip.y) && y < std::min(dest.height, clip.y + clip.height);
    };
    for (const auto& bird : live_scene->birds()) {
        const auto pose = bird_pose(bird, now);
        if (!pose) continue;
        const int wx = static_cast<int>(std::lround(pose->ground.x));
        const int wy = static_cast<int>(std::lround(pose->ground.y));
        if (!visible(wx, wy)) continue;
        const int air = static_cast<int>(std::lround(pose->altitude));
        const int x = wx - camera_x, y = wy - camera_y + 32;
        const int sx = x + 1 + air / 7, sy = y + 1 + air / 12;
        if (on_screen(sx, sy) && visible(sx + camera_x, sy + camera_y - 32) &&
            (!mask.pixels || mask.pixels[sy * dest.width + sx] == video_gl::ground_depth)) {
            auto& out = dest.pixels[sy * dest.width + sx];
            const auto base = saved_video_palette[out];
            out = rgb555_palette_indices[rgb555_key(base.red * 3U / 32U,
                base.green * 3U / 32U, base.blue * 3U / 32U)];
            if (dirty) Graph_DirtyGridFill(dirty, sx, sy, 1, 1, 2);
        }
        const auto pixel = [&](int px, int py) {
            if (!on_screen(px, py) || !visible(px + camera_x, py + camera_y - 32)) return;
            auto& out = dest.pixels[py * dest.width + px];
            const auto base = saved_video_palette[out];
            out = rgb555_palette_indices[base.red + base.green + base.blue < 210
                                         ? rgb555_key(23, 21, 17) : rgb555_key(6, 5, 4)];
            if (dirty) Graph_DirtyGridFill(dirty, px, py, 1, 1, 2);
        };
        const int head_y = y - air;
        const int wing_y = head_y + static_cast<int>(pose->flap) - 1;
        pixel(x, head_y);
        pixel(x - 1, wing_y);
        pixel(x + 1, wing_y);
    }
}

} // namespace wildlife

namespace atmosphere {
namespace {

constexpr std::size_t light_capacity = 24, projectile_capacity = 12;
constexpr std::size_t blast_pulse_capacity = 16, cooling_pulse_capacity = 4;
using video_gl::completion_capacity;
constexpr double shake_duration = .28;
std::array<LightPulse, light_capacity> pulses{};
std::array<LightPulse, 6> vehicle_flashes{};
std::array<LightPulse, 2> vehicle_embers{};
std::size_t next_vehicle_flash{}, next_vehicle_ember{};
std::array<ShakeImpulse, 8> shakes{};
constexpr std::size_t mote_capacity = 40;
std::array<video_gl::LightQuad, light_capacity + mote_capacity> light_quads{};
std::array<SmokePuff, smoke_capacity> smoke_puffs{};
std::array<SmokePuff, 8> vehicle_smoke{};
std::array<video_gl::SmokeQuad, smoke_capacity> smoke_quads{};
std::size_t next_smoke{}, next_vehicle_smoke{};

bool visible(float x, float y, int team);
float source_depth(const DISPLAY_ELEMENT* source);

void add_smoke(const SmokePuff& puff) {
    smoke_puffs[next_smoke] = puff;
    next_smoke = (next_smoke + 1) % smoke_capacity;
}

void spawn_smoke(int x, int y, float power, double now) {
    const int count = 3 + static_cast<int>(std::clamp(power, 0.f, 1.f) * 3.f);
    const float wind = foliage::wind_at(x, y, now);
    for (int i = 0; i < count; ++i) {
        // A fixed spread and different drift speeds avoid involving either game RNG.
        const float spread = 2.f * i / (count - 1) - 1.f;
        const float variation = ((next_smoke * 17) % smoke_capacity) / static_cast<float>(smoke_capacity - 1);
        add_smoke({{x + spread * 11.f, y - variation * 9.f},
                   {wind * 12.f + spread * 4.f, -9.f - variation * 5.f},
                   now, std::lerp(2.2, 3.5, static_cast<double>(variation)),
                   std::lerp(.32f, .42f, variation), variation});
    }
}

std::span<const video_gl::SmokeQuad> collect_smoke(int team, int world_x, int world_y, int width, int height,
                                                   double now) {
    std::size_t count = 0;
    const auto collect = [&](const auto& pool, std::size_t next) {
        for (std::size_t i = 0; i < pool.size() && count < smoke_quads.size(); ++i) {
            const auto& puff = pool[(next + i) % pool.size()];
            const auto pose = smoke_pose(puff, now);
            if (!pose) continue;
            const auto [center, radius, opacity] = *pose;
            const bool strict = puff.viewer >= 0;
            if (strict && (puff.viewer != team || !visible(puff.emitter.x, puff.emitter.y, team) ||
                           !visible(center.x, center.y, team))) continue;
            const float x = center.x - world_x, y = center.y - world_y;
            if (x + radius <= 0.f || x - radius >= width || y + radius <= 0.f || y - radius >= height) continue;
            smoke_quads[count++] = {x, y, radius, opacity, puff.phase + static_cast<float>(now - puff.start) * .04f,
                                    strict, source_depth(puff.source)};
        }
    };
    collect(smoke_puffs, next_smoke);
    collect(vehicle_smoke, next_vehicle_smoke);
    return {smoke_quads.data(), count};
}
std::size_t next_pulse{}, next_cooling{}, next_local{}, next_shake{};
Weather weather;
std::array<Light, mote_capacity> mote_glows{};
std::size_t mote_count{};
int mote_viewer = -1;
std::optional<Biome> active_biome;

struct WeatherStyle {
    std::size_t count;
    float dx, dy, wind, opacity;
    int r, g, b;
};
constexpr WeatherStyle styles[]{
    {},
    {40,  7.f, 19.f, 13.f, .67f, 232, 247, 255}, // Snow
    {32, 27.f,  2.f, 18.f, .34f, 214, 174, 117}, // Sand
    {32,  3.f, -3.f,  6.f, .50f, 222, 237, 129}, // Pollen
    {36,  5.f, -4.f,  8.f, .47f, 139, 227, 231}, // Spores
};

float wrap(float value, float origin, float extent) {
    if (value >= origin && value < origin + extent) return value;
    const float relative = std::fmod(value - origin, extent);
    const float wrapped = origin + (relative < 0.f ? relative + extent : relative);
    return wrapped < origin + extent ? wrapped : origin;
}

float weather_sample(std::uint32_t seed) {
    seed ^= seed >> 16;
    seed *= 0x7feb352dU;
    seed ^= seed >> 15;
    seed *= 0x846ca68bU;
    seed ^= seed >> 16;
    return (seed >> 8) * (1.f / 16777216.f);
}

bool visible(float x, float y, int team) {
    if (team < 0 || team >= 9 || !(x >= 0.f && y >= 0.f && x < map_width() * 24.f && y < map_height() * 24.f))
        return false;
    return (!fog_visibility_enabled && !fog_shroud_enabled) ||
        (low_fog_grids[team] && Fog_Visible(static_cast<int>(x) / 24, static_cast<int>(y) / 24, team));
}

bool starts_with_ascii(std::string_view name, std::string_view prefix) {
    return name.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), name.begin(),
        [](char lower, char c) { return lower == (c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
}

bool same_name(std::string_view name, std::string_view expected) {
    return name.size() == expected.size() && starts_with_ascii(name, expected);
}

bool excluded_weapon(std::string_view name) {
    for (const std::string_view weapon : {"claws", "contaminator", "medicheal", "amperamp", "mechanicrepair",
                                          "chaff", "polyacid", "shredder", "noweapon", "noweapon2", "suicidenuke"})
        if (same_name(name, weapon)) return true;
    return false;
}

bool suppress_in_flight(std::string_view weapon, std::string_view animation) {
    if (excluded_weapon(weapon)) return true;
    // Stock beam, rail and rapid-fire art, including the shared Neutron animation.
    for (const std::string_view prefix : {"eoncnpr", "eorgnpr", "eolaspr", "eoorbpr", "eolgtpr",
                                         "eochfpr", "eorfgpr", "eotacpr"})
        if (starts_with_ascii(animation, prefix)) return true;
    // Match canonical names even if a mission or mod substitutes the animation.
    // Keep the Plasma Tank's stock shot without adding a trail or glow.
    // ElectroBlast shares art with the travelling TankHunterGun.
    for (const std::string_view name : {"neutronass", "cyclonecannon", "huntergun", "railgun", "doublerailgun",
                                       "triplerailgun", "sniperrifle", "radec", "laserrifle", "laserpistol",
                                       "civilianpistol", "phasetankcannon", "lasercannon", "fixedgroundtoairlaser",
                                       "impfixedgroundtoairlaser", "fixedlaserplat", "groundtoairlaser",
                                       "gatlaser", "gatplasma", "plasmacannon", "furygun2", "geminifull", "geminihalf",
                                       "electroblast", "temporalrift", "seismicwave", "selfdestruct1", "tachyoncannon"})
        if (same_name(weapon, name)) return true;
    return false;
}

bool has_travel_time(const PROJECTILE& projectile) {
    const auto* weapon = projectile.type;
    if (!weapon || (weapon->kind != 0 && weapon->kind != 1) || projectile.persistent_count ||
        !(projectile.distance > 0.f)) return false;

    // Match the native linear/homing speed update for the first two ticks.
    const float initial = weapon->field_64;
    float second = initial;
    if (weapon->field_6C > initial) {
        second += weapon->field_68;
        if (weapon->kind == 1) second = std::min(second, weapon->field_6C);
    }
    if (!(weapon->travel_limit > std::max(initial, initial + second))) return false;

    // A close shot may spend only one more tick in flight after its launch tick.
    // Don't drop the final samples of a shot which has already travelled.
    if (!motion::spawned_this_tick(projectile.element)) return true;
    if (projectile.distance <= projectile.speed) return false;
    if (weapon->kind == 0) return true;
    const float dx = projectile.x - projectile.impact_x, dy = projectile.y - projectile.impact_y;
    return dx * dx + dy * dy > projectile.speed * projectile.speed;
}

template<std::size_t N>
std::string_view name_view(const char (&name)[N]) {
    return {name, static_cast<std::size_t>(std::find(std::begin(name), std::end(name), '\0') - std::begin(name))};
}

constexpr std::size_t trail_capacity = 64, trail_point_capacity = 14, destruction_debris_draw_cap = 36;
constexpr double trail_lifetime(TrailKind kind) {
    if (kind == TrailKind::Tracer) return .085;
    return kind == TrailKind::Energy ? .14 : kind == TrailKind::FierySmoke ? 1.2 : 1.1;
}

constexpr bool trail_drifts(TrailKind kind) {
    return kind == TrailKind::Smoke || kind == TrailKind::FierySmoke;
}

struct TrailPoint {
    Point position;
    double seconds{};
    float wind{};
};
struct ProjectileTrail {
    const PROJECTILE* projectile{};
    int id{};
    TrailKind kind{};
    ProjectileGlow glow{};
    std::array<TrailPoint, trail_point_capacity> points{};
    std::size_t count{};
    bool visited{};
};

// Check each crossed terrain cell before joining two samples. In particular,
// never bridge an invisible gap between two otherwise visible endpoints.
bool visible_segment(Point from, Point to, int team) {
    if (!fog_visibility_enabled && !fog_shroud_enabled) return true;
    int x = static_cast<int>(from.x) / 24, y = static_cast<int>(from.y) / 24;
    const int end_x = static_cast<int>(to.x) / 24, end_y = static_cast<int>(to.y) / 24;
    const float dx = to.x - from.x, dy = to.y - from.y;
    const int sx = dx > 0.f ? 1 : -1, sy = dy > 0.f ? 1 : -1;
    while (true) {
        if (!visible(x * 24.f + 12.f, y * 24.f + 12.f, team)) return false;
        if (x == end_x && y == end_y) return true;
        if (y == end_y || (x != end_x &&
            std::abs((x + (sx > 0)) * 24.f - from.x) * std::abs(dy) <=
            std::abs((y + (sy > 0)) * 24.f - from.y) * std::abs(dx))) x += sx;
        else y += sy;
    }
}

struct Trails {
    std::array<ProjectileTrail, trail_capacity> pool{};
    std::array<std::array<video_gl::TrailVertex, 2 * trail_point_capacity>, trail_capacity> vertices{};
    std::array<video_gl::TrailRibbon, trail_capacity + destruction_debris_draw_cap> ribbons{};
    int team = -1;
    double now{};

    void capture(int viewer, double seconds, const GRAPH_CLIP_RECT& view) {
        if (team != viewer || seconds < now) *this = {};
        team = viewer;
        now = seconds;
        for (auto& trail : pool) {
            trail.visited = false;
            if (!trail.count) continue;
            const double cutoff = now - trail_lifetime(trail.kind);
            if (trail.points[trail.count - 1].seconds <= cutoff) {
                trail = {};
                continue;
            }
            // Keep the first expired point for a soft, interpolated tail.
            std::size_t first = 0;
            while (first + 1 < trail.count && trail.points[first + 1].seconds <= cutoff) ++first;
            if (first) {
                std::move(trail.points.begin() + first, trail.points.begin() + trail.count, trail.points.begin());
                trail.count -= first;
            }
        }
        for (auto* projectile = projectile_head_storage; projectile; projectile = projectile->next) {
            const auto* element = projectile->element;
            if (!projectile->animation.type || !element || !Sortdisp_CheckOn(element) || !has_travel_time(*projectile) ||
                !visible(static_cast<float>(element->x), static_cast<float>(element->y), team)) continue;
            const auto [x, y] = motion::position(element);
            constexpr int margin = 96;
            if (x < view.x - margin || x >= view.x + view.width + margin ||
                y < view.y - margin || y >= view.y + view.height + margin ||
                !visible(static_cast<float>(x), static_cast<float>(y), team)) continue;
            const auto weapon = name_view(projectile->type->name), anim = name_view(projectile->animation.type->name);
            const auto kind = projectile_trail(weapon, anim);
            if (kind == TrailKind::None) continue;
            const Point position{static_cast<float>(x), static_cast<float>(y)};
            auto it = std::ranges::find_if(pool, [&](const ProjectileTrail& trail) {
                return trail.projectile == projectile && trail.id == projectile->id && trail.kind == kind;
            });
            if (it != pool.end()) {
                const auto& tip = it->points[it->count - 1];
                const float dx = position.x - tip.position.x, dy = position.y - tip.position.y;
                if (dx * dx + dy * dy > margin * margin || !visible_segment(tip.position, position, team)) {
                    it->projectile = nullptr;
                    it = pool.end();
                } else if (dx == 0.f && dy == 0.f) {
                    it->visited = true;
                    continue;
                }
            }
            if (it == pool.end()) {
                it = std::ranges::find_if(pool, [](const ProjectileTrail& trail) { return !trail.count; });
                // A ballistic streak can yield its slot, but never displaces a plume or energy trail.
                if (it == pool.end() && kind != TrailKind::Tracer)
                    it = std::ranges::find_if(pool, [](const ProjectileTrail& trail) {
                        return trail.kind == TrailKind::Tracer;
                    });
                if (it == pool.end()) continue;
                *it = {};
                it->projectile = projectile;
                it->id = projectile->id;
                it->kind = kind;
                if (kind == TrailKind::Energy) it->glow = *projectile_glow(weapon, anim);
            }
            it->visited = true;
            const TrailPoint sample{position, now, trail_drifts(kind) ? foliage::wind_at(x, y, now) : 0.f};
            // The final sample follows the head every frame; older ones are
            // spaced in time so 14 points cover the full fade even at high FPS.
            const double spacing = trail_lifetime(kind) / (trail_point_capacity - 2);
            if (it->count >= 2 && it->points[it->count - 1].seconds - it->points[it->count - 2].seconds < spacing &&
                visible_segment(it->points[it->count - 2].position, position, team)) {
                it->points[it->count - 1] = sample;
            } else {
                if (it->count == it->points.size()) {
                    std::move(it->points.begin() + 1, it->points.end(), it->points.begin());
                    --it->count;
                }
                it->points[it->count++] = sample;
            }
        }
        for (auto& trail : pool) if (!trail.visited) trail.projectile = nullptr;
    }

    std::span<const video_gl::TrailRibbon> collect(int viewer, int world_x, int world_y,
                                                  std::span<const video_gl::TrailRibbon> debris) {
        if (team != viewer) return debris;
        std::size_t count = 0;
        for (const auto& trail : pool) {
            if (trail.count < 2) continue;
            const bool energy = trail.kind == TrailKind::Energy;
            const bool fiery = trail.kind == TrailKind::FierySmoke;
            const bool tracer = trail.kind == TrailKind::Tracer;
            const bool additive = energy || tracer;
            std::array<Point, trail_point_capacity> positions{};
            for (std::size_t i = 0; i < trail.count; ++i) {
                const auto& p = trail.points[i];
                const auto age = static_cast<float>(now - p.seconds);
                positions[i] = {p.position.x - world_x + p.wind * age * 5.f,
                                p.position.y - world_y - (trail_drifts(trail.kind) ? age * 2.f : 0.f)};
            }
            auto& out = vertices[count];
            for (std::size_t i = 0; i < trail.count; ++i) {
                const auto before = positions[i ? i - 1 : i];
                const auto after = positions[std::min(i + 1, trail.count - 1)];
                const float dx = after.x - before.x, dy = after.y - before.y;
                const float t = std::clamp(static_cast<float>((now - trail.points[i].seconds) / trail_lifetime(trail.kind)),
                                           0.f, 1.f);
                const float tail = additive && i == 0 ? 0.f : 1.f - t;
                float width = std::lerp(1.f, 2.75f, t);
                float r = .78f, g = .76f, b = .72f, alpha = .36f * tail * tail;
                if (energy) {
                    width = 1.2f * tail;
                    r = trail.glow.r;
                    g = trail.glow.g;
                    b = trail.glow.b;
                    alpha = .65f * tail * tail;
                } else if (tracer) {
                    width = .95f * tail;
                    r = 1.f;
                    g = .88f;
                    b = .62f;
                    alpha = .42f * tail * tail;
                } else if (fiery) {
                    const float heat = std::max(0.f, 1.f - 6.5f * t);
                    width = std::lerp(1.4f, 3.8f, t);
                    r = std::lerp(.14f, 1.f, heat);
                    g = std::lerp(.12f, .52f, heat);
                    b = std::lerp(.11f, .16f, heat);
                    alpha = .54f * std::pow(tail, 1.35f);
                }
                const float scale = width / std::max(.01f, std::sqrt(dx * dx + dy * dy));
                const float ox = -dy * scale, oy = dx * scale;
                const auto [x, y] = positions[i];
                out[i * 2] = {x, y, ox, oy, r, g, b, alpha, -1.f};
                out[i * 2 + 1] = {x, y, -ox, -oy, r, g, b, alpha, 1.f};
            }
            ribbons[count++] = {{out.data(), 2 * trail.count}, additive};
        }
        std::ranges::copy(debris, ribbons.begin() + count);
        count += debris.size();
        return {ribbons.data(), count};
    }
};

Trails trails;

// Build_Business uses 5 for unpacking, 3 for selling and 13 for cancelling
// an upgrade. Only the first of those should get a completion sweep.
bool constructing(int category) { return category == 2 || category == 5; }
bool upgrading(int category) { return category == 7; }
bool welding(const BUILDING& building) {
    return constructing(building.category) ||
           (building.hp > 0 && (upgrading(building.category) || (building.category == 0 && building.repairing)));
}

struct SpriteBounds {
    Point center;
    float half_width, half_height;
};

std::optional<SpriteBounds> sprite_bounds(const DISPLAY_ELEMENT* element, bool interpolated = false) {
    if (!element || !element->sprite || (interpolated && Sortdisp_GetRenderType(element) == 7)) return std::nullopt;
    int left{}, top{}, right{}, bottom{};
    Sortdisp_GetExtent(element, &left, &top, &right, &bottom);
    if (right <= left || bottom <= top) return std::nullopt;
    const auto offset = interpolated ? motion::offset(element) : motion::Position{};
    return SpriteBounds{{left + (right - left) * .5f + offset.x, top + (bottom - top) * .5f + offset.y},
                        (right - left) * .5f, (bottom - top) * .5f};
}

std::optional<SpriteBounds> building_sprite_bounds(const BUILDING& building, bool on_screen = false) {
    // The body is on overlay 1. Overlay 0 may be all that's available.
    for (const auto* overlay : {building.overlays[1], building.overlays[0]}) {
        const auto* element = overlay ? overlay->element : nullptr;
        if (on_screen && (!element || !Sortdisp_CheckOn(element))) continue;
        if (auto bounds = sprite_bounds(element, on_screen)) return bounds;
    }
    return std::nullopt;
}

SpriteBounds building_bounds(const BUILDING& building) {
    if (const auto bounds = building_sprite_bounds(building)) return *bounds;
    // Without a sprite, keep the footprint estimate centered on the hotspot.
    const auto* footprint = building.type->footprint;
    const float w = footprint ? std::max<int>(1, footprint->width) * 12.f : 12.f;
    const float h = footprint ? std::max<int>(1, footprint->height) * 12.f : 12.f;
    return {{building.tile_x * 24.f, building.tile_y * 24.f}, w, h};
}

// Building frames often have transparent margins. Cache solid runs in sprite
// coordinates so repeated masts and welds need neither a decode nor a full scan.
struct BuildingSurface {
    struct Run { int y, left, right; };
    const std::uint8_t* source{};
    int width{}, height{}, left{}, right{}, peak{};
    std::vector<Run> runs;

    void decode(const std::uint8_t* data, int w, int h) {
        source = data;
        width = left = w;
        height = h;
        right = peak = 0;
        runs.clear();
        static std::vector<std::uint16_t> pixels;
        pixels.assign(static_cast<std::size_t>(w) * h, 0);
        graph_decode_foliage_rle(pixels.data(), source, w, h, false);
        for (int y = 0; y < h; ++y) {
            const auto* row = pixels.data() + y * w;
            for (int x = 0; x < w;) {
                while (x < w && !row[x]) ++x;
                if (x == w) break;
                const int start = x;
                while (x < w && row[x]) ++x;
                left = std::min(left, start);
                right = std::max(right, x);
                const int tip = std::clamp(w / 2, start, x - 1);
                if (runs.empty() || (y == runs.front().y && std::abs(tip - w / 2) < std::abs(peak - w / 2)))
                    peak = tip;
                runs.push_back({y, start, x});
            }
        }
    }
};

struct BuildingSurfaces {
    std::array<BuildingSurface, 16> frames{};
    std::size_t next{};

    const BuildingSurface* get(const OVERLAY* layer, const SpriteBounds& bounds) {
        const auto* element = layer ? layer->element : nullptr;
        const auto* sprite = element ? element->sprite : nullptr;
        if (!sprite || !sprite->pixels || sprite->caps != 0 || sprite->width != 2.f * bounds.half_width ||
            sprite->height != 2.f * bounds.half_height || sprite->width > 512 || sprite->height > 512)
            return nullptr;
        const auto* data = Sprite_Pixmap(sprite, Sortdisp_GetFrame(element), Sortdisp_GetOrientation(element));
        for (const auto& frame : frames)
            if (frame.source == data && frame.width == sprite->width && frame.height == sprite->height)
                return frame.runs.empty() ? nullptr : &frame;
        auto& frame = frames[next];
        next = (next + 1) % frames.size();
        frame.decode(data, sprite->width, sprite->height);
        return frame.runs.empty() ? nullptr : &frame;
    }
};

BuildingSurfaces building_surfaces;

SpriteBounds painted_building_bounds(const BUILDING& building, const SpriteBounds& bounds) {
    const auto* surface = building_surfaces.get(building.overlays[1], bounds);
    if (!surface) return bounds;
    const int top = surface->runs.front().y, bottom = surface->runs.back().y + 1;
    const float w = .5f * (surface->right - surface->left), h = .5f * (bottom - top);
    if (w < 4.f || h < 4.f) return bounds;
    return {{bounds.center.x - bounds.half_width + surface->left + w,
             bounds.center.y - bounds.half_height + top + h}, w, h};
}

Point welding_contact(const BUILDING& building, const SpriteBounds& bounds, Point torch) {
    const auto [center, w, h] = bounds;
    Point contact{center.x + w * torch.x, center.y + h * torch.y};
    const auto* surface = building_surfaces.get(building.overlays[1], bounds);
    if (!surface) return contact;
    const int tx = static_cast<int>(w * (1.f + torch.x)), ty = static_cast<int>(h * (1.f + torch.y));
    int best = std::numeric_limits<int>::max();
    for (const auto& [y, left, right] : surface->runs) {
        const int x = std::clamp(tx, left, right - 1);
        const int distance = (y - ty) * (y - ty) + (x - tx) * (x - tx);
        if (distance >= best) continue;
        best = distance;
        contact = {center.x - w + x + .5f, center.y - h + y + .5f};
        if (!distance) break;
    }
    return contact;
}

#ifndef DARKREIGN_PORTMASTER
struct SearchlightMount {
    Point tip;
    int side; // -1 and +1 keep each tower's sweep independent. Zero is a single radar mast.
};

using SearchlightMounts = std::array<std::optional<SearchlightMount>, 2>;

SearchlightMounts searchlight_origins(const BUILDING& building, const SpriteBounds& bounds) {
    // The two factions put their antennas on different static layers.
    std::optional<Point> lamp;
    for (const auto* layer : building.overlays) {
        if (!layer || !layer->element || !Sortdisp_CheckOn(layer->element)) continue;
        const auto box = sprite_bounds(layer->element, true);
        const auto* surface = box ? building_surfaces.get(layer, *box) : nullptr;
        if (!surface) continue;
        const auto point = [&](int x, int y) {
            return Point{box->center.x - box->half_width + x + .5f, box->center.y - box->half_height + y + .5f};
        };
        const auto path = name_view(layer->element->sprite->name);
        const auto file = path.substr(path.find_last_of("/\\") + 1);
        if (starts_with_ascii(file, "tihqt")) {
            // Imperium HQ: the second level has staggered masts and the
            // third has two broad towers. A damaged frame can lose a mast.
            SearchlightMounts mounts{};
            for (const auto& run : surface->runs) {
                if (run.y > surface->height * 3 / 10) break; // Ignore the main roof.
                const int x = (run.left + run.right - 1) / 2;
                if (x < surface->width * 2 / 5 && !mounts[0])
                    mounts[0] = SearchlightMount{point(x, run.y), -1};
                else if (x > surface->width * 3 / 5 && !mounts[1])
                    mounts[1] = SearchlightMount{point(x, run.y), 1};
                if (mounts[0] && mounts[1]) break;
            }
            return mounts;
        }
        const Point tip = point(surface->peak, surface->runs.front().y);
        if (!lamp || tip.y < lamp->y) lamp = tip;
    }
    const Point fallback{bounds.center.x, bounds.center.y - .82f * bounds.half_height};
    return {SearchlightMount{lamp.value_or(fallback), 0}, std::nullopt};
}
#endif

const DISPLAY_ELEMENT* unit_element(const UNIT& unit) {
    return unit.primary_part ? unit.primary_part->element : nullptr;
}

// Respect the actor's own detection and camouflage as well as terrain fog.
// Tunnel, decoy and cloaked render modes must not sprout opaque accessories.
const DISPLAY_ELEMENT* visible_unit_element(const UNIT& unit, int viewer) {
    if (viewer < 0 || viewer >= 9 || (unit.flags & 8U) || unit.category == 4 ||
        (unit.team != viewer && !unit.visibility[viewer])) return nullptr;
    const auto* element = unit_element(unit);
    if (!element || !Sortdisp_CheckOn(element) || Sortdisp_GetRenderType(element) != 0) return nullptr;
    return element;
}

// Units_AddToMap moves actors out of TEAM::unit_head and into these lists.
auto active_unit_lists() {
    return teams() | std::views::transform(&TEAM::unit_heads_by_category) | std::views::join;
}

bool water_surface(std::uint32_t tile) {
    // Texture zero is water. Tile IDs pack four terrain corners, including shore transitions.
    int corners = 0;
    for (unsigned shift = 0; shift < 16; shift += 4) corners += ((tile >> shift) & 15U) == 0;
    return corners >= 2;
}

bool water_tile(int x, int y) {
    return map_rows() && x >= 0 && y >= 0 && x < map_width() && y < map_height() && water_surface(Map_TileId(x, y));
}

bool intersects(Point center, float rx, float ry, const GRAPH_CLIP_RECT& view) {
    return center.x + rx > view.x && center.x - rx < view.x + view.width &&
           center.y + ry > view.y && center.y - ry < view.y + view.height;
}

bool intersects(Point center, float radius, const GRAPH_CLIP_RECT& view) {
    return intersects(center, radius, radius, view);
}

struct DestructionBlast {
    Point emitter, origin;
    double start{}, duration{};
    float initial_radius{}, final_radius{}, rise{}, seed{}, intensity{};
    video_gl::BlastQuad::Kind kind{};
    int viewer = -1;
};

template<std::size_t BlastCapacity, std::size_t DebrisCapacity>
struct DetonationLayer {
    struct Debris { WeldingSpark arc; int viewer = -1; };
    std::array<DestructionBlast, BlastCapacity> pool{};
    std::array<Debris, DebrisCapacity> debris{};
    std::size_t next_blast{}, next_debris{};

    void add(DestructionBlast blast) {
        blast.seed = weather_sample(static_cast<std::uint32_t>(next_blast) + 311 + BlastCapacity);
        pool[next_blast] = blast;
        next_blast = (next_blast + 1) % pool.size();
    }

    void burst(Point center, int count, float speed, float lift, double duration, double now, int viewer) {
        for (int i = 0; i < count; ++i) {
            const float phase = weather_sample(static_cast<std::uint32_t>(next_debris) + 143);
            const float angle = 2.f * std::numbers::pi_v<float> * (i + phase * .6f) / count;
            const float speed_at_phase = speed * std::lerp(.60f, 1.f, phase);
            const Point velocity{std::cos(angle) * speed_at_phase, std::sin(angle) * speed_at_phase * .50f - lift};
            debris[next_debris] = {{center, center, velocity, now, duration * (.66 + phase * .34)}, viewer};
            next_debris = (next_debris + 1) % debris.size();
        }
    }
};

struct Detonations {
    // Reserve the entire original building budget. A vehicle burst can never overwrite it.
    static constexpr std::size_t vehicle_capacity = 8;
    DetonationLayer<video_gl::blast_capacity - vehicle_capacity, 64> buildings;
    DetonationLayer<vehicle_capacity, 36> vehicles;
    std::array<video_gl::BlastQuad, video_gl::blast_capacity> quads{};
    std::array<video_gl::EarthParticle, 64> wreckage{};
    std::array<std::array<video_gl::TrailVertex, 4>, destruction_debris_draw_cap> streaks{};
    std::array<video_gl::TrailRibbon, destruction_debris_draw_cap> ribbons{};

    std::span<const video_gl::BlastQuad> collect(const GRAPH_CLIP_RECT& view, int viewer, double now) {
        std::size_t count = 0;
        const auto collect_layer = [&](const auto& layer, bool emission) {
            const auto& pool = layer.pool;
            for (std::size_t i = 0; i < pool.size() && count < quads.size(); ++i) {
                const auto& blast = pool[(layer.next_blast + i) % pool.size()];
                const double seconds = now - blast.start;
                const bool dome = blast.kind == video_gl::BlastQuad::Dome;
                if ((dome || blast.kind == video_gl::BlastQuad::Headquarters) != emission ||
                    blast.viewer != viewer || seconds < 0. || seconds >= blast.duration ||
                    !visible(blast.emitter.x, blast.emitter.y, viewer)) continue;
                const float age = static_cast<float>(seconds / blast.duration);
                const float growth = 1.f - (1.f - age) * (1.f - age);
                const float rx = std::lerp(blast.initial_radius, blast.final_radius, growth);
                const float aspect = dome ? .78f : blast.kind == video_gl::BlastQuad::HeatHaze ? 1.35f :
                                     blast.kind == video_gl::BlastQuad::Headquarters ? 1.f : .65f;
                const float ry = rx * aspect;
                const Point center{blast.origin.x, blast.origin.y - blast.rise * age};
                if (!intersects(center, 1.16f * rx, 1.16f * ry, view)) continue;
                quads[count++] = {center.x - view.x, center.y - view.y, rx, ry,
                                  age, blast.seed, blast.kind, blast.intensity};
            }
        };
        for (const bool emission : {false, true}) {
            collect_layer(buildings, emission);
            collect_layer(vehicles, emission);
        }
        return {quads.data(), count};
    }

    // Sample the projected rim at launch, then integrate each fragment from
    // its original position. A moving camera never drags the pieces along.
    std::span<const video_gl::EarthParticle> collect_wreckage(std::span<const video_gl::BlastQuad> blasts) {
        std::size_t count = 0;
        for (const auto& blast : blasts) {
            if (blast.kind != video_gl::BlastQuad::Headquarters || blast.age < .40f) continue;
            auto seed = static_cast<std::uint32_t>(blast.seed * 16777216.f);
            const auto random = [&] { return weather_sample(++seed); };
            for (int i = 0; i < 32 && count < wreckage.size(); ++i) {
                const bool early = i % 3 == 0;
                const float start = (early ? .40f : .50f) + .048f * random();
                const float flight = .23f + .20f * random();
                const float angle = 2.f * std::numbers::pi_v<float> * (i + random()) / 32.f;
                const float reach = std::lerp(.43f, 1.07f, random());
                const float size = std::lerp(2.f, 5.f, random());
                const float spin = std::lerp(-8.f, 8.f, random());
                const float t = (blast.age - start) / flight;
                if (t <= 0.f || t >= 1.f) continue;
                const float r = blast.radius_x * std::lerp(early ? .16f : .26f, reach, t);
                const float rise = blast.radius_y * 3.8f * flight * flight * t * (1.f - t);
                const float x = blast.x + std::cos(angle) * r;
                const float y = blast.y + .70f * blast.radius_y + std::sin(angle) * r * .34f - rise;
                wreckage[count++] = {x, y, size, std::min(1.f, (1.f - t) * 7.f), angle + spin * t, 1.f - t};
            }
        }
        return {wreckage.data(), count};
    }

    std::span<const video_gl::TrailRibbon> collect_debris(const GRAPH_CLIP_RECT& view, int viewer, double now) {
        std::size_t count = 0;
        const auto collect_layer = [&](const auto& layer) {
            const auto& debris = layer.debris;
            for (std::size_t i = 0; i < debris.size() && count < streaks.size(); ++i) {
                const auto& spark = debris[(layer.next_debris + debris.size() - 1 - i) % debris.size()];
                const auto& arc = spark.arc;
                if (spark.viewer != viewer || !visible(arc.emitter.x, arc.emitter.y, viewer)) continue;
                const auto pose = welding_spark_pose(arc, now);
                if (!pose || !visible(pose->center.x, pose->center.y, viewer) ||
                    !intersects(pose->center, 15.f, view)) continue;
                // Differentiate the welding arc (y = vy*t + 130*t²) to align each streak with its motion.
                const float vx = arc.velocity.x, vy = arc.velocity.y + 260.f * static_cast<float>(now - arc.start);
                const float speed = std::hypot(vx, vy);
                if (speed < 1.f) continue;
                const float len = std::clamp(speed * .075f, 4.f, 12.f);
                const float dx = vx / speed, dy = vy / speed;
                const float width = .65f + .4f * pose->opacity;
                const float ox = -dy * width, oy = dx * width;
                const Point head{pose->center.x - view.x, pose->center.y - view.y};
                const Point tail{head.x - len * dx, head.y - len * dy};
                const float r = pose->r / 255.f, g = pose->g / 255.f, b = pose->b / 255.f;
                auto& out = streaks[count];
                out = {{
                    {tail.x, tail.y, ox * .5f, oy * .5f, .85f, .19f, .035f, 0.f, -1.f},
                    {tail.x, tail.y, -ox * .5f, -oy * .5f, .85f, .19f, .035f, 0.f, 1.f},
                    {head.x, head.y, ox, oy, r, g, b, pose->opacity, -1.f},
                    {head.x, head.y, -ox, -oy, r, g, b, pose->opacity, 1.f}
                }};
                ribbons[count++] = {out, true, true};
            }
        };
        collect_layer(buildings);
        collect_layer(vehicles);
        return {ribbons.data(), count};
    }
};

Detonations detonations;

float actor_depth(const DISPLAY_ELEMENT* element);

struct AbilityEffects {
    using Quad = video_gl::BlastQuad;
    struct Arc { Point center; float radius; double start, duration; int viewer; };
    struct Support {
        const UNIT* actor;
        int id, viewer;
        double start;
        Quad::Kind kind;
        SpriteBounds bounds;
        bool seen;
        float depth{};
    };
    std::array<Arc, video_gl::electric_arc_capacity> arcs{};
    std::array<Support, video_gl::support_capacity> support{};
    std::array<Quad, video_gl::ability_capacity> quads{};
    std::size_t next{}, support_count{};
    static constexpr double support_duration = .62;

    void start_support(const UNIT& unit, Quad::Kind kind, double now) {
        Support* slot = nullptr;
        for (auto& pulse : std::span(support).first(support_count)) {
            if (pulse.actor != &unit || pulse.id != unit.id || pulse.viewer != g_viewing_team) continue;
            // A rapid repair stream shouldn't keep restarting the sweep at ground level.
            if (pulse.kind == kind && now - pulse.start < .45) return;
            slot = &pulse;
            break;
        }
        if (!slot) {
            slot = support_count < support.size() ? &support[support_count++] :
                &*std::ranges::min_element(support, {}, &Support::start);
        }
        *slot = {&unit, unit.id, g_viewing_team, now, kind, {}, false};
    }

    // Resolve only against live actors in the existing battlefield walk. Never
    // dereference a stored pointer after a unit dies or its slot gets recycled.
    void follow(const UNIT& unit, int viewer) {
        for (auto& pulse : std::span(support).first(support_count)) {
            if (pulse.actor != &unit || pulse.id != unit.id || pulse.viewer != viewer) continue;
            const auto* element = visible_unit_element(unit, viewer);
            const auto bounds = sprite_bounds(element, true);
            if (!bounds || !visible(bounds->center.x, bounds->center.y, viewer)) return;
            pulse.bounds = *bounds;
            pulse.depth = actor_depth(element);
            pulse.seen = true;
        }
    }

    void arc(Point center, float radius, double now, double duration) {
        arcs[next] = {center, radius, now, duration, g_viewing_team};
        next = (next + 1) % arcs.size();
    }

    std::span<const video_gl::BlastQuad> collect(const GRAPH_CLIP_RECT& view, int team, double now,
                                                std::span<const VortexVisual> vortices,
                                                std::span<const Quad> completions) {
        std::size_t count = 0;
        for (const auto& vortex : vortices) {
            const float radius = std::clamp(128.f * vortex.scale, 20.f, 132.f);
            const Point center{vortex.x, vortex.y};
            if (!visible(center.x, center.y, team) || !intersects(center, radius, radius * .78f, view)) continue;
            const float turn = std::isfinite(vortex.angle)
                ? std::remainder(vortex.angle, 2.f * std::numbers::pi_v<float>) : 0.f;
            const float strength = std::min(vortex.remaining / 22.f, 1.f);
            quads[count++] = {center.x - view.x, center.y - view.y, radius, radius * .78f,
                              turn, static_cast<float>(std::fmod(now * .36, 1.)),
                              video_gl::BlastQuad::VortexLens, strength};
        }
        for (std::size_t i = 0; i < arcs.size(); ++i) {
            const auto slot = (next + i) % arcs.size();
            const auto& arc = arcs[slot];
            const double elapsed = now - arc.start;
            if (arc.viewer != team || elapsed < 0. || elapsed >= arc.duration ||
                !visible(arc.center.x, arc.center.y, team) || !intersects(arc.center, arc.radius, view)) continue;
            quads[count++] = {arc.center.x - view.x, arc.center.y - view.y, arc.radius, arc.radius * .78f,
                              static_cast<float>(elapsed / arc.duration), weather_sample(static_cast<unsigned>(slot) + 781),
                              video_gl::BlastQuad::ElectricArc, static_cast<float>(arc.duration)};
        }
        for (const auto& pulse : std::span(support).first(support_count)) {
            const double elapsed = now - pulse.start;
            if (!pulse.seen || pulse.viewer != team || elapsed < 0. || elapsed >= support_duration) continue;
            const auto [center, w, h] = pulse.bounds;
            const float rx = std::clamp(w + 5.f, 10.f, 29.f), ry = std::clamp(h + 7.f, 13.f, 34.f);
            if (!intersects(center, rx, ry, view) || !visible(center.x, center.y, team)) continue;
            quads[count++] = {center.x - view.x, center.y - view.y, rx, ry,
                              static_cast<float>(elapsed / support_duration),
                              weather_sample(static_cast<unsigned>(pulse.id)), pulse.kind, 1.f, pulse.depth};
        }
        std::ranges::copy(completions, quads.begin() + count);
        return {quads.data(), count + completions.size()};
    }
};

AbilityEffects abilities;

// Pack draw order into the high half of the existing HUD mask. We only need
// a new depth value after a light source, not for every sprite in a crowd.
// Layer 1 is the building foundation. Give it a dedicated value so even
// units without a light source, including layer 0, cover the bay lamps.
struct SpriteCoverage {
    std::vector<std::uint8_t> pixels;
    std::unordered_map<const DISPLAY_ELEMENT*, std::uint8_t> sources;
    std::array<const SPRITE*, std::size(crater_types)> craters{};
    std::size_t crater_count{};
    GRAPH_CLIP_RECT clip{};
    const DISPLAY_ELEMENT* previous{};
    const std::uint8_t* target{};
    int pitch{}, viewer{};
    std::uint8_t depth{}, next{}, airborne_depth{};
    bool captured{};

    static const DISPLAY_ELEMENT* root(const DISPLAY_ELEMENT* part) {
        while (part->connected_previous) part = part->connected_previous;
        return part;
    }

    bool matches(const TILE_BITMAP& dest) const {
        return target && target == dest.pixels && pitch == dest.width &&
               pixels.size() == static_cast<std::size_t>(pitch) * dest.height;
    }

    void begin(const TILE_BITMAP& dest, const GRAPH_CLIP_RECT& rect, int team) {
        captured = false;
        target = nullptr;
        if (team < 0 || team >= 9 || !dest.pixels || rect.width <= 0 || rect.height <= 0) return;
        // Keep the map nodes for actors that persist between frames. A source
        // starts at zero until drawn. Remove any left over from the last frame.
        constexpr std::uint8_t stale = 255;
        for (auto& entry : sources) entry.second = stale;
        // A gun can belong to a smaller unit with no permanent lights.
        const double now = visual_seconds();
        for (const auto& pulse : pulses)
            if (pulse.source && pulse.viewer == team && now < pulse.start + pulse.duration)
                sources[pulse.source] = 0;
        const auto support = std::span(abilities.support).first(abilities.support_count);
        for (const auto* first : active_unit_lists()) {
            for (const auto* u = first; u; u = u->next) {
                if (!u->type || u->hp <= 0) continue;
                const bool vehicle = !(u->type->flags & 0x400U) &&
                    (Units_IsFlyUnit(u) || (u->map_level == 1 && u->type->mass >= 10));
                if (!vehicle && std::ranges::none_of(support, [&](const auto& effect) {
                    return effect.actor == u && effect.id == u->id;
                })) continue;
                if (const auto* element = visible_unit_element(*u, team)) sources[root(element)] = 0;
            }
        }
        std::erase_if(sources, [](const auto& entry) { return entry.second == stale; });
        crater_count = 0;
        for (const auto* type : crater_types)
            if (type && type->sprite) craters[crater_count++] = type->sprite;
        clip = rect;
        viewer = team;
        pitch = dest.width;
        target = dest.pixels;
        previous = nullptr;
        next = video_gl::foundation_depth - 1;
        airborne_depth = 0;
        pixels.assign(static_cast<std::size_t>(pitch) * dest.height, 255);
    }

    void record(const DISPLAY_ELEMENT* head, int x, int y, const std::uint8_t* data, int w, int h) {
        if (!target) return;
        const int l = std::max(x, clip.x), t = std::max(y, clip.y);
        const int r = std::min(x + w, clip.x + clip.width), b = std::min(y + h, clip.y + clip.height);
        if (l >= r || t >= b) return;
        if (previous != head) {
            previous = head;
            const int layer = Sortdisp_GetLayer(head);
            if (layer == 0 && std::find(craters.data(), craters.data() + crater_count, head->sprite) !=
                                  craters.data() + crater_count) {
                depth = video_gl::crater_depth;
            } else if (layer == 1) {
                depth = video_gl::foundation_depth;
            } else {
                // Layers 0..4 include terrain props, roofs and hover units.
                // Reserve a step before the first aircraft or projectile,
                // even if all the ground sprites share one depth.
                if (layer >= 5 && !airborne_depth) airborne_depth = next--;
                depth = next;
                const auto found = sources.find(head);
                if (found != sources.end() && next > (airborne_depth ? 128 : 129)) found->second = next--;
            }
        }
        graph_stamp_sprite(pixels.data() + t * pitch + l, pitch, data, w, l - x, t - y, r - l, b - t, depth);
    }

    float threshold(const DISPLAY_ELEMENT* head) const {
        if (!captured) return 0.f;
        const auto it = sources.find(head);
        // Off-screen or overflow sources can still illuminate the ground.
        return it == sources.end() || !it->second ? 255.f : it->second;
    }

    bool covered(Point local, float threshold) const {
        if (!captured || local.x < 0 || local.y < 0 || local.x >= clip.width || local.y >= clip.height) return false;
        const int x = clip.x + static_cast<int>(local.x), y = clip.y + static_cast<int>(local.y);
        return pixels[y * pitch + x] < threshold;
    }
};

SpriteCoverage sprite_coverage;

SpriteMask sprite_mask(const TILE_BITMAP& dest) {
    auto& sprites = sprite_coverage;
    if (!sprites.matches(dest)) return {};
    // Foliage is never a light source, so it shares the next sprite's depth.
    return {sprites.pixels.data(), sprites.next};
}

float source_depth(const DISPLAY_ELEMENT* source) {
    // Effects may outlive their emitter. Look up the original draw-list head
    // in the current frame without walking any of its old connections.
    return source ? sprite_coverage.threshold(source) : 0.f;
}

float actor_depth(const DISPLAY_ELEMENT* element) {
    return sprite_coverage.threshold(SpriteCoverage::root(element));
}

using Tint = std::array<float, 3>;

// Sample in world space with a phase per patch of terrain. Moving the
// camera or redrawing a paused frame cannot re-seed an event. No game RNG.
std::span<const video_gl::AmbientDetail> ambient_details(const GRAPH_CLIP_RECT& view, int team, Biome biome,
                                                         double seconds, float darkness) {
    using Detail = video_gl::AmbientDetail;
    static std::array<Detail, 96> details{};
    if (!map_rows() || biome == Biome::None) return {};
    std::size_t count = 0;
    const auto add = [&](Detail::Kind kind, Point p, float rx, float ry, Tint color, float alpha, float phase) {
        if (count == details.size() || alpha <= .01f || !intersects(p, rx, ry, view) || !visible(p.x, p.y, team)) return;
        const float light = 1.f - .8f * darkness;
        details[count++] = {kind, p.x - view.x, p.y - view.y, rx, ry,
                            color[0] * light, color[1] * light, color[2] * light, alpha, phase};
    };
    const auto seed_at = [](int x, int y) {
        return static_cast<unsigned>(x) * 0x9e3779b9U ^ static_cast<unsigned>(y) * 0x85ebca6bU;
    };
    const bool dry = biome == Biome::Barren || biome == Biome::Snow;
    constexpr int spacing = 168, margin = 180;
    for (int y = std::max(0, view.y - margin) / spacing; y * spacing < view.y + view.height + margin; ++y) {
        for (int x = std::max(0, view.x - margin) / spacing; x * spacing < view.x + view.width + margin; ++x) {
            const auto key = seed_at(x, y) + 381;
            const double period = 7. + 5. * weather_sample(key);
            const double clock = seconds / period + weather_sample(key + 1);
            const float age = static_cast<float>((clock - std::floor(clock)) * period);
            if (age >= 3.9f) continue;
            const auto seed = key + 97U * static_cast<unsigned>(std::floor(clock));
            const Point origin{(x + weather_sample(seed + 2)) * spacing, (y + weather_sample(seed + 3)) * spacing};
            if (!visible(origin.x, origin.y, team)) continue;
            if (water_tile(int(origin.x / 24), int(origin.y / 24))) {
                // A tiny surface break and a lagging second ring. Keep both
                // centered on the same spot even as the shore scrolls past.
                for (int i = 0; i < 2; ++i) {
                    const float t = (age - i * .38f) / 2.15f;
                    if (t <= 0.f || t >= 1.f) continue;
                    const float r = 1.6f + (14.f + weather_sample(seed + 4) * 8.f) * t * (2.f - t);
                    const float fade = std::min(1.f, t * 9.f) * (1.f - t) * (i ? .30f : .52f);
                    add(Detail::Ripple, origin, r, .59f * r, {.73f, .93f, 1.f}, fade, 2.4f / r);
                }
            } else if (dry) {
                const float t = age / 3.9f, lift = 4.f * t * (1.f - t);
                const float drift = (t - .5f) * 168.f;
                const Point p{origin.x + drift, origin.y + .15f * drift + 5.f * std::sin(.1f * age + origin.y)};
                const bool snow = biome == Biome::Snow;
                add(Detail::Drift, p, 43.f + 45.f * t, 8.f + 9.f * lift,
                    snow ? Tint{.86f, .94f, 1.f} : Tint{1.f, .83f, .57f},
                    lift * lift * (snow ? .46f : .38f), weather_sample(seed + 5) + .42f * t);
            }
        }
    }

    // Use real canopy positions. Leaves sweep out from behind the tree,
    // twist in flight and settle. Alien seed husks drift upward instead.
    if (biome == Biome::Jungle || biome == Biome::Alien) {
        const bool alien = biome == Biome::Alien;
        for (const auto& tree : std::span(wildlife::nearby).first(wildlife::nearby_count)) {
            const auto seed = seed_at(tree.x, tree.y);
            const float age = static_cast<float>(std::fmod(seconds + weather_sample(seed) * 16., 16.));
            if (age >= 4.5f || !visible(float(tree.x), float(tree.y), team)) continue;
            const float wind = foliage::wind_at(tree.x, tree.y, seconds - age);
            for (int i = 0; i < 3; ++i) {
                const float t = (age - i * .31f) / 3.8f;
                if (t <= 0.f || t >= 1.f) continue;
                const float f = std::min(1.f, 1.18f * t);
                const float roll = 15.f * f + 6.28f * weather_sample(seed + i + 1);
                const float sway = (wind < 0.f ? -1.f : 1.f) * (10.f + f * (26.f + i * 6.f));
                const Point p{tree.x + sway + 6.f * std::sin(roll),
                              tree.y - tree.canopy + (alien ? -28.f : tree.canopy + 6.f) * f + 2.f * std::cos(roll)};
                const float fade = std::min({1.f, 8.f * t, 5.f * (1.f - t)});
                const auto tint = alien ? Tint{.45f, .98f, .91f} : i == 1 ? Tint{.96f, .73f, .22f} : Tint{.59f, .84f, .26f};
                const float size = 1.7f + std::abs(std::cos(roll));
                add(Detail::Leaf, p, size, size, tint, .91f * fade, roll);
            }
        }
    }
    return {details.data(), count};
}

// Append small local lights to the existing particle batch. Their own fixed
// allowance keeps a busy base from displacing weapon impacts and water spray.
struct BattlefieldLights {
    // Three two-part cargo glints and a pair of three-puff pressure vents.
    static constexpr std::size_t transfer_capacity = 8, accent_capacity = 96 + transfer_capacity * 12;
#ifndef DARKREIGN_PORTMASTER
    static constexpr std::size_t bay_capacity = 16;
#else
    static constexpr std::size_t bay_capacity = 0;
#endif
    std::span<video_gl::LightQuad> quads;
    std::size_t count;
    GRAPH_CLIP_RECT view;
    int viewer;

    void add(Point center, float radius, Tint tint, float intensity, float radius_y = 0.f, float depth = 0.f) {
        if (count == quads.size() || intensity <= 0.f || !intersects(center, radius, view) ||
            !visible(center.x, center.y, viewer)) return;
        quads[count++] = {center.x - view.x, center.y - view.y, radius, tint[0], tint[1], tint[2],
                          intensity, true, 0.f, true, radius_y, false, depth};
    }
};

#ifndef DARKREIGN_PORTMASTER
std::optional<double> daylight_start;

video_gl::AmbientTint ambient_at(double seconds) {
    if (!daylight_start || seconds < *daylight_start) daylight_start = seconds;
    const float phase = static_cast<float>(std::fmod((seconds - *daylight_start) / 360. + .35, 1.));
    struct Key { float phase; video_gl::AmbientTint light; };
    constexpr Key keys[]{
        {.42f, {}}, {.50f, {1.f, .72f, .44f, .14f}}, {.58f, {1.f, .72f, .44f, .14f}},
        {.68f, {.20f, .30f, .54f, .43f}}, {.85f, {.20f, .30f, .54f, .43f}},
        {.94f, {1.f, .64f, .59f, .12f}}, {1.f, {}},
    };
    for (std::size_t i = 1; i < std::size(keys); ++i) {
        const auto& [end, b] = keys[i];
        if (phase > end) continue;
        const auto& [start, a] = keys[i - 1];
        const float t = std::clamp((phase - start) / (end - start), 0.f, 1.f);
        const float s = t * t * (3.f - 2.f * t);
        return {std::lerp(a.r, b.r, s), std::lerp(a.g, b.g, s), std::lerp(a.b, b.b, s),
                std::lerp(a.darkness, b.darkness, s)};
    }
    return {};
}

struct InterferencePulse {
    Point center;
    double start{}, duration{};
    float strength{}, kind{};
    int viewer = -1;

    video_gl::ScreenPulse collect(const GRAPH_CLIP_RECT& view, int team, double now) const {
        const double elapsed = now - start;
        if (viewer != team || elapsed < 0. || elapsed >= duration || !visible(center.x, center.y, team)) return {};
        return {(center.x - view.x) / view.width, (center.y - view.y) / view.height,
                static_cast<float>(elapsed / duration), strength, kind};
    }
};

InterferencePulse interference;


struct ActorLighting {
    std::vector<video_gl::LightQuad> shadows;
    // Two lamps, each split along its axis to keep the brightest line centered
    // as the cone widens. Join the strips with degenerate triangles for one draw.
    static constexpr std::size_t headlight_capacity = 48, searchlight_capacity = 8, vertices_per_cone = 2 * (8 + 2);
    std::array<video_gl::TrailVertex, (2 * headlight_capacity + searchlight_capacity) * vertices_per_cone> beams{};
    video_gl::TrailRibbon headlights{};

    void cone(std::size_t& count, Point origin, Point forward, float reach, float intensity, bool searchlight,
              float depth) {
        if (!searchlight && depth && sprite_coverage.covered(origin, depth)) return;
        const Point normal{-forward.y, forward.x};
        const Tint color = searchlight ? Tint{.62f, .84f, 1.f} : Tint{1.f, .87f, .61f};
        for (const float edge : {-1.f, 1.f}) {
            const auto section = [&](float distance, float width, float alpha) {
                const float x = origin.x + forward.x * distance, y = origin.y + forward.y * distance;
                // Only vehicle headlights fall to ground level. A mast's beam
                // stays above roofs for its full length, even at the far end.
                const float layer = !searchlight && distance > 2.f ? video_gl::foundation_depth : depth;
                const video_gl::TrailVertex first{x, y, 0.f, 0.f, color[0], color[1], color[2], alpha * intensity, 0.f, layer};
                if (distance == 0.f && count) {
                    beams[count] = beams[count - 1];
                    beams[count + 1] = first;
                    count += 2;
                }
                beams[count++] = first;
                beams[count++] = {x, y, edge * normal.x * width, edge * normal.y * width,
                                  first.r, first.g, first.b, first.alpha, edge, layer};
            };
            section(0.f, 1.55f, .74f);
            section(2.f, 2.1f, searchlight ? .35f : .28f);
            section(reach * .45f, reach * (searchlight ? .082f : .19f), searchlight ? .19f : .14f);
            section(reach, reach * (searchlight ? .16f : .34f), 0.f);
        }
    }

    void illuminate(std::size_t& count, const SpriteBounds& bounds, Point forward, BattlefieldLights& lights,
                    float brightness, bool moving, float drive, float depth) {
        const auto& view = lights.view;
        const auto [center, w, h] = bounds;
        const float reach = std::clamp(std::max(w, h) * 2.1f, 18.f, 36.f) * std::lerp(.55f, 1.f, drive);
        // Most hulls rotate inside a square frame. Keep lamps on the hull
        // when it faces diagonally, away from the transparent corners.
        const float nose = .65f * std::hypot(forward.x * w, forward.y * h);
        const float spacing = std::clamp(.32f * w, 2.5f, 5.f);
        const Point normal{-forward.y, forward.x};
        for (const int side : {-1, 1}) {
            const Point lamp{center.x - view.x + forward.x * nose + normal.x * side * spacing,
                             center.y - view.y + forward.y * nose + normal.y * side * spacing};
            const Point aim{forward.x + normal.x * side * .08f, forward.y + normal.y * side * .08f};
            cone(count, lamp, aim, reach, brightness * std::lerp(.56f, 1.f, drive), false, depth);
            if (drive > 0.f) {
                const Point rear{center.x - forward.x * nose * .88f + normal.x * side * spacing,
                                 center.y - forward.y * nose * .88f + normal.y * side * spacing};
                lights.add(rear, 2.25f, {1.f, .13f, .045f}, brightness * drive * (moving ? .42f : .85f), 0.f, depth);
            }
        }
    }

    void searchlight(std::size_t& count, BattlefieldLights& lights, const BUILDING& base,
                     const SpriteBounds& bounds, Point lamp, int side, float night, double seconds, float depth) {
        const auto [center, w, h] = bounds;
        if (!visible(lamp.x, lamp.y, lights.viewer)) return;
        const double phase = weather_sample(static_cast<unsigned>(base.id)) * 6.28 + side * .84;
        const float sweep = static_cast<float>(std::sin(seconds * (.54 + side * .04) + phase));
        const float angle = side ? side * .68f + .49f * sweep : 1.18f * sweep;
        const float radius = std::clamp(2.35f * w, 86.f, 136.f);
        const Point target{center.x + std::sin(angle) * radius, center.y + std::cos(angle) * radius * .72f};
        const float dx = target.x - lamp.x, dy = target.y - lamp.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length < 1.f) return;
        const Point origin{lamp.x - lights.view.x, lamp.y - lights.view.y};
        // Let aircraft hide only the pixels they cross, never the entire sweep.
        cone(count, origin, {dx / length, dy / length}, length, night, true, depth);
        lights.add(lamp, 6.f, {.60f, .83f, 1.f}, .55f * night, 0.f, depth);
        if (visible_segment(lamp, target, lights.viewer)) {
            lights.add(target, 23.f, {.48f, .77f, 1.f}, .23f * night, 13.f, depth);
            lights.add(target, 14.f, {.78f, .92f, 1.f}, .16f * night, 8.f, depth);
        }
        const float blink = static_cast<float>(std::abs(std::remainder(seconds + phase, 2.4)));
        const float pulse = std::max(0.f, 1.f - blink * 4.f);
        lights.add({lamp.x, lamp.y - 3.f}, 2.6f, {1.f, .12f, .04f}, (.14f + .86f * pulse) * night, 0.f, depth);
    }

    static bool light_bay(BattlefieldLights& lights, const BUILDING& building, const SpriteBounds& bounds,
                          float night, double seconds) {
        const auto& type = *building.type;
        // Build_BuildingWithBayAt uses two signed nibbles. A negative
        // coordinate means this structure has no usable bay.
        if ((type.bay & 0x88U) || (!(type.flags & 0xF8U) && !type.resources[0].capacity &&
                                  !type.resources[1].capacity)) return false;
        Point pad{24.f * (building.tile_x + int(type.bay & 15U)),
                  24.f * (building.tile_y + int((type.bay >> 4) & 15U))};
        if (!intersects(pad, 16.f, lights.view) || !visible(pad.x, pad.y, lights.viewer)) return false;
        // A unit can spawn under a factory roof. Start the guide lights at
        // the lip of the door so they never shine through that roof.
        if (const auto* body = building_surfaces.get(building.overlays[1], bounds)) {
            const int column = static_cast<int>(pad.x - bounds.center.x + bounds.half_width);
            for (const auto& run : body->runs | std::views::reverse) {
                if (column < run.left || column >= run.right) continue;
                pad.y = std::max(pad.y, bounds.center.y - bounds.half_height + run.y + 2.f);
                break;
            }
        }
        if (!visible(pad.x, pad.y, lights.viewer)) return false;
        const bool active = building.category == 6 && !building.production_paused;
        const Tint color = active ? Tint{.24f, .88f, 1.f} : Tint{1.f, .59f, .19f};
        const float pulse = active ? .5f + .5f * static_cast<float>(std::sin(seconds * 5.2 + building.id)) : 0.f;
        constexpr float depth = video_gl::foundation_depth;
        lights.add({pad.x, pad.y + 4.f}, 17.f, color, night * (active ? .22f : .14f), 9.f, depth);
        for (const float side : {-10.f, 10.f}) {
            lights.add({pad.x + side, pad.y}, 2.6f, color, night * (.66f - .42f * pulse), 0.f, depth);
            lights.add({pad.x + side, pad.y + 8.f}, 2.25f, color, night * (.32f + .52f * pulse), 0.f, depth);
        }
        return true;
    }

    void collect(video_gl::EnhancedOverlay& overlay, BattlefieldLights& lights) {
        shadows.clear();
        const auto& view = lights.view;
        const int viewer = lights.viewer;
        std::size_t beam_count = 0, headlight_count = 0, bay_count = 0;
        const float night = std::clamp((overlay.ambient_tint.darkness - .09f) / .34f, 0.f, 1.f);
        const auto shadow = [&](Point center, float rx, float ry, float opacity) {
            if (intersects(center, rx, ry, view))
                shadows.push_back({center.x - view.x, center.y - view.y, rx,
                                   .02f, .04f, .09f, opacity, true, 0.f, false, ry});
        };
        for (const auto* building = building_head(); building; building = building->next) {
            if (!building->type || building->hp <= 0) continue;
            const auto bounds = building_sprite_bounds(*building, true);
            if (!bounds || !visible(bounds->center.x, bounds->center.y, viewer)) continue;
            const auto [center, half_w, half_h] = *bounds;
            shadow({center.x, center.y + .88f * half_h}, 1.04f * half_w, .38f * half_w, .27f);
            // Both idle and producing buildings are operational. Never
            // disclose another team's power state or production activity.
            if (night <= 0.f || building->team != viewer || (building->operational_flags & 2U) ||
                (building->category != 0 && building->category != 6)) continue;
            if ((building->type->flags & 0x800U) && intersects(bounds->center, 150.f + bounds->half_height, view)) {
                for (const auto& mount : searchlight_origins(*building, *bounds)) {
                    if (!mount) continue;
                    if (beam_count + vertices_per_cone > searchlight_capacity * vertices_per_cone) break;
                    searchlight(beam_count, lights, *building, *bounds, mount->tip, mount->side, night,
                                overlay.cloud_seconds, overlay.airborne_depth);
                }
            }
            if (bay_count < BattlefieldLights::bay_capacity &&
                light_bay(lights, *building, *bounds, night, overlay.cloud_seconds)) ++bay_count;
        }
        overlay.shadows = shadows;
        if (night <= 0.f) return;
        for (const auto* head : active_unit_lists()) {
            for (const auto* unit = head; unit; unit = unit->next) {
                if (!unit->type || unit->hp <= 0 || (unit->flags & 8U) || (unit->type->flags & 0x400U)) continue;
                if (headlight_count == headlight_capacity || unit->map_level != 1 || unit->type->mass < 10 ||
                    (unit->category != 1 && unit->category != 3)) continue;
                const auto* element = visible_unit_element(*unit, viewer);
                const auto bounds = sprite_bounds(element, true);
                if (!bounds || !visible(bounds->center.x, bounds->center.y, viewer)) continue;
                const auto [center, half_w, half_h] = *bounds;
                const float size = std::max(half_w, half_h);
                if (size < 6.f || !intersects(center, size + 40.f, view)) continue;
                const float angle = (unit->primary_part->angle & 0xFFFFFFU) *
                                    (2.f * std::numbers::pi_v<float> / 16777216.f);
                const Point forward{std::cos(angle), -std::sin(angle)};
                const auto [moving, drive] = motion::drive_light(element, overlay.cloud_seconds);
                illuminate(beam_count, *bounds, forward, lights, night, moving, drive, actor_depth(element));
                ++headlight_count;
            }
        }
        headlights = {std::span(beams).first(beam_count), true, true};
        if (beam_count) overlay.headlights = {&headlights, 1};
    }
};

ActorLighting actor_lighting;
#endif

constexpr std::size_t ring_capacity = 8, particle_capacity = 112, particle_draw_cap = 64;
constexpr std::size_t damage_emitter_cap = 14, vehicle_emitter_cap = 16;
constexpr std::size_t surface_capacity = 64;
constexpr Tint ember_tint{1.f, .56f, .22f}, electric{.48f, .83f, 1.f};

Tint dust_color() {
    return active_biome == Biome::Snow ? Tint{.86f, .93f, 1.f} :
           active_biome == Biome::Barren ? Tint{.76f, .61f, .43f} : Tint{.59f, .53f, .43f};
}

struct TimedQuad {
    Point origin;
    Tint color;
    double start{}, duration{};
    float initial_radius{}, final_radius{}, opacity{};
    float ring_width{}; // Logical pixels.
    int viewer = -1;
};

struct BattlefieldParticle {
    enum Kind { Dust, Ripple, Droplet, Spark, ChargedSpark };
    WeldingSpark arc;
    TimedQuad quad;
    Kind kind = Dust;
    const DISPLAY_ELEMENT* source{};
};

template<typename T, std::size_t N, typename Less>
void shortlist(std::array<T, N>& items, std::size_t& count, const T& candidate, Less less) {
    const auto end = items.begin() + count;
    const auto at = std::upper_bound(items.begin(), end, candidate, less);
    if (at == items.end()) return;
    if (count < N) ++count;
    std::move_backward(at, items.begin() + count - 1, items.begin() + count);
    *at = candidate;
}

struct EmitterKey {
    const void* actor{};
    int id{};
    bool operator==(const EmitterKey&) const = default;
};

struct Treads {
    struct Mark {
        Point center, normal;
        float gauge{};
        double start{};
    };
    std::array<Mark, 640> marks{};
    std::size_t next{}, count{};

    // Sample by distance, independent of both display refresh and dust emission.
    void advance(Point& anchor, Point position, const SpriteBounds& bounds, int viewer, double now) {
        constexpr float spacing = 3.5f;
        const float dx = position.x - anchor.x, dy = position.y - anchor.y;
        const float distance = std::hypot(dx, dy);
        if (distance < spacing) return;
        const Point direction{dx / distance, dy / distance};
        const float gauge = std::clamp(bounds.half_width * .47f, 3.f, 8.f);
        for (float left = distance; left >= spacing; left -= spacing) {
            anchor.x += direction.x * spacing;
            anchor.y += direction.y * spacing;
            const Point center{bounds.center.x + (anchor.x - position.x),
                               bounds.center.y + (anchor.y - position.y) + std::min(bounds.half_height * .5f, 6.f)};
            if (!visible(center.x, center.y, viewer) ||
                water_tile(static_cast<int>(center.x) / 24, static_cast<int>(center.y) / 24)) continue;
            marks[next] = {center, {-direction.y, direction.x}, gauge, now};
            next = (next + 1) % marks.size();
            count = std::min(count + 1, marks.size());
        }
    }
};

struct ScorchMarks {
    struct Mark {
        Point center;
        double start{};
        float radius{}, seed{};
        int viewer = -1;

        double lifetime() const { return 4. + .32 * radius; }
    };
    std::array<Mark, 32> marks{};
    std::array<video_gl::ScorchQuad, 32> quads{};
    std::size_t next{};

    void imprint(Point center, float radius, double now, int viewer) {
        if (!visible(center.x, center.y, viewer) ||
            water_tile(static_cast<int>(center.x) / 24, static_cast<int>(center.y) / 24)) return;
        // Reheat a crater under sustained fire without stacking black decals
        // or changing its pattern with every hit.
        auto mark = std::ranges::find_if(marks, [&](const Mark& other) {
            if (other.viewer != viewer || now - other.start >= other.lifetime()) return false;
            const float dx = center.x - other.center.x, dy = center.y - other.center.y;
            return dx * dx + dy * dy < .09f * other.radius * other.radius;
        });
        if (mark == marks.end()) {
            mark = marks.begin() + next;
            *mark = {center, now, radius, weather_sample(static_cast<unsigned>(next) + 723), viewer};
            next = (next + 1) % marks.size();
        } else {
            mark->start = now;
            mark->radius = std::max(mark->radius, radius);
        }
    }

    std::span<const video_gl::ScorchQuad> collect(const GRAPH_CLIP_RECT& view, int viewer, double now) {
        std::size_t count = 0;
        for (const auto& mark : marks) {
            const double age = now - mark.start;
            if (mark.viewer != viewer || age < 0. || age >= mark.lifetime() ||
                !intersects(mark.center, mark.radius, view) || !visible(mark.center.x, mark.center.y, viewer)) continue;
            const float fade = std::clamp(static_cast<float>(age / mark.lifetime()) * 1.65f - .65f, 0.f, 1.f);
            const float heat = std::max(0.f, 1.f - static_cast<float>(age) / (.80f + .065f * mark.radius));
            quads[count++] = {mark.center.x - view.x, mark.center.y - view.y, mark.radius,
                              .85f * (1.f - fade * fade * (3.f - 2.f * fade)), heat, mark.seed};
        }
        return {quads.data(), count};
    }
};

struct Battlefield {
    struct Transfer {
        Point from, to;
        double start{};
        int viewer = -1;
        int unit_id{}, resource{};
        bool unloading{};
        float port_offset{};
    };
    struct DamageEmitter {
        EmitterKey key;
        double smoke_at{}, spark_at{};
    };
    struct VehicleHistory {
        EmitterKey key;
        motion::Position position;
        std::uint64_t frame{};
        double next_emit{};
        Point tread_anchor{};
        bool leaving_tracks{};
    };
    // Keep motion effects separate so a convoy cannot displace impact sparks.
    struct SurfaceTrace {
        Point origin, direction;
        double start = -1.;
        float gauge{}, wind{}, seed{};
        bool water{};
    };

    std::array<TimedQuad, ring_capacity> rings{};
    std::array<BattlefieldParticle, particle_capacity> particles{};
    std::array<SurfaceTrace, surface_capacity> surface{};
    std::array<video_gl::LightQuad, ring_capacity + particle_draw_cap + 3 * surface_capacity + BattlefieldLights::accent_capacity +
                                     5 * BattlefieldLights::bay_capacity> quads{};
    std::array<DamageEmitter, damage_emitter_cap> damaged{};
    std::array<VehicleHistory, 256> vehicles{};
    std::array<Transfer, BattlefieldLights::transfer_capacity> transfers{};
    Treads treads;
    ScorchMarks scorches;
    std::size_t next_ring{}, next_particle{}, next_transfer{}, next_surface{};
    std::uint64_t frame{};
    int team = -1;

    void ring(const TimedQuad& quad) {
        rings[next_ring] = quad;
        next_ring = (next_ring + 1) % rings.size();
    }

    void particle(const BattlefieldParticle& particle) {
        particles[next_particle] = particle;
        next_particle = (next_particle + 1) % particles.size();
    }

    void sparks(Point center, int count, float speed, double duration, double now, int viewer, bool charged = false,
                const DISPLAY_ELEMENT* source = nullptr) {
        for (int i = 0; i < count; ++i) {
            // Evenly spaced directions with independent, fixed visual variation.
            const float variation = weather_sample(static_cast<std::uint32_t>(next_particle) + 71);
            const float angle = 2.f * std::numbers::pi_v<float> * (i + .4f * variation) / count;
            const float velocity = speed * std::lerp(.55f, 1.f, variation);
            const WeldingSpark arc{center, center, {std::cos(angle) * velocity, std::sin(angle) * velocity - speed * .42f},
                                   now, duration * std::lerp(.55, 1., static_cast<double>(variation))};
            particle({arc, {center, electric, now, duration, 0.f, 0.f, 1.f, 0.f, viewer},
                      charged ? BattlefieldParticle::ChargedSpark : BattlefieldParticle::Spark, source});
        }
    }

    void dust(Point origin, Point velocity, double now, double duration, float initial_radius, float final_radius,
              float opacity, int viewer) {
        particle({{origin, origin, velocity},
                  {origin, dust_color(), now, duration, initial_radius, final_radius, opacity, 0.f, viewer}});
    }

    void ripple(Point origin, double now, float radius, float opacity, int viewer) {
        particle({{origin, origin, {}}, {origin, {.77f, .92f, 1.f}, now, .6, 3.f, radius, opacity, 1.8f, viewer},
                  BattlefieldParticle::Ripple});
    }

    void splash(Point origin, int count, float power, double now, int viewer) {
        // The spray falls back through the surface as the second crest spreads out.
        const float radius = std::lerp(14.f, 28.f, power);
        ripple(origin, now, radius, .48f, viewer);
        ripple(origin, now + .12, radius * .76f, .28f, viewer);
        for (int i = 0; i < count; ++i) {
            const float seed = weather_sample(static_cast<std::uint32_t>(next_particle) + 109);
            const float spread = 2.f * (i + seed) / count - 1.f;
            const float lift = (36.f + 24.f * power) * (1.1f - .4f * std::abs(spread) + .25f * seed);
            const Point velocity{spread * (23.f + 15.f * power), -lift};
            const WeldingSpark arc{origin, origin, velocity, now, lift / 130.};
            particle({arc, {origin, {.64f, .88f, 1.f}, now, arc.duration, 0.f, 0.f, .8f, 0.f, viewer},
                      BattlefieldParticle::Droplet});
        }
    }

    void advance(const GRAPH_CLIP_RECT& view, int viewer, double now);

    BattlefieldLights collect(const GRAPH_CLIP_RECT& view, int viewer, double now) {
        BattlefieldLights lights{quads, 0, view, viewer};
        auto& count = lights.count;
        // All surface particles and rings start below sprites. Only an
        // attached effect (sparks or bay vents) supplies its own depth.
        const auto add = [&](Point center, float radius, Tint color, float alpha, float ring_width,
                             bool additive, bool water = false, float depth = video_gl::ground_depth, float phase = -1.f) {
            if (count == quads.size() || alpha <= 0.f || !visible(center.x, center.y, viewer) ||
                !intersects(center, radius, view)) return;
            auto& out = quads[count++];
            out = {center.x - view.x, center.y - view.y, radius,
                   color[0], color[1], color[2], alpha, true, ring_width / radius, additive};
            out.water_only = water;
            out.sprite_depth = depth;
            out.billow_phase = phase;
        };
        const auto draw = [&](const TimedQuad& quad, Point center, bool additive, bool water = false) {
            const double age = now - quad.start;
            if (age < 0. || age >= quad.duration) return;
            const float t = static_cast<float>(age / quad.duration);
            const float growth = quad.ring_width > 0.f ? 1.f - (1.f - t) * (1.f - t) : t;
            add(center, std::lerp(quad.initial_radius, quad.final_radius, growth), quad.color,
                quad.opacity * (1.f - t) * (1.f - t), quad.ring_width, additive, water);
        };
        // The two banks follow the hull's direction at emission, so a turn
        // leaves a curved V in water and a wind-blown pair of tracks on land.
        for (const auto& trace : surface) {
            const float age = static_cast<float>(now - trace.start);
            const float t = age / (trace.water ? .83f : .65f);
            if (t < 0.f || t >= 1.f || !visible(trace.origin.x, trace.origin.y, viewer)) continue;
            const auto [dx, dy] = trace.direction;
            const float fade = (1.f - t) * (1.f - .45f * t);
            if (trace.water)
                add(trace.origin, 3.f + 11.f * t * (2.f - t), {.72f, .92f, 1.f}, .25f * fade, 1.6f, false, true);
            for (const float side : {-1.f, 1.f}) {
                const float seed = side < 0.f ? trace.seed : 1.f - trace.seed;
                const float spread = side * (trace.gauge + t * (trace.water ? 14.f : 3.f + 3.f * seed));
                const float drag = t * (trace.water ? 7.f : 3.f);
                Point p{trace.origin.x - dy * spread - dx * drag, trace.origin.y + dx * spread - dy * drag};
                if (trace.water) {
                    add(p, 3.5f + 2.5f * t, {.74f, .94f, 1.f}, (.46f + .28f * seed) * fade, 0.f, false, true);
                } else {
                    p.x += trace.wind * 8.f * t;
                    p.y -= (3.f + seed * 3.f) * t;
                    add(p, 4.f + t * (6.f + 2.f * seed), dust_color(), (.42f + .16f * seed) * fade,
                        0.f, false, false, video_gl::ground_depth, seed + .08f * t);
                }
            }
        }
        for (const auto& ring : rings)
            if (ring.viewer == viewer) draw(ring, ring.origin, true);
        const auto limit = count + particle_draw_cap;
        for (std::size_t i = 0; i < particles.size() && count < limit; ++i) {
            const auto& p = particles[(next_particle + particles.size() - 1 - i) % particles.size()];
            if (p.quad.viewer != viewer || !visible(p.arc.emitter.x, p.arc.emitter.y, viewer)) continue;
            if (p.kind == BattlefieldParticle::Droplet) {
                if (const auto pose = welding_spark_pose(p.arc, now)) {
                    const float t = static_cast<float>((now - p.arc.start) / p.arc.duration);
                    add(pose->center, 1.9f - .6f * t, p.quad.color, p.quad.opacity * (1.f - t * t), 0.f, false);
                }
            } else if (p.kind == BattlefieldParticle::Spark || p.kind == BattlefieldParticle::ChargedSpark) {
                if (const auto pose = welding_spark_pose(p.arc, now)) {
                    const Tint color = p.kind == BattlefieldParticle::ChargedSpark ? electric :
                        Tint{pose->r / 255.f, pose->g / 255.f, pose->b / 255.f};
                    add(pose->center, pose->size + .2f, color, pose->opacity * .9f, 0.f, true, false,
                        source_depth(p.source));
                }
            } else {
                const float age = static_cast<float>(now - p.quad.start);
                draw(p.quad, {p.quad.origin.x + age * p.arc.velocity.x, p.quad.origin.y + age * p.arc.velocity.y},
                     false, p.kind == BattlefieldParticle::Ripple);
            }
        }
        for (const auto& transfer : transfers) {
            const float age = static_cast<float>(now - transfer.start);
            if (transfer.viewer != viewer || age < 0.f || age >= .53f ||
                !intersects(transfer.from, 96.f, view) || !visible_segment(transfer.from, transfer.to, viewer)) continue;
            const auto [x, y] = transfer.from;
            constexpr float depth = video_gl::foundation_depth;
            const Tint color = transfer.resource == 0 ? Tint{.15f, .78f, 1.f} : Tint{.47f, 1.f, .22f};
            // Stagger three glints over the bay. Loading and unloading trace
            // the same arc in opposite directions, even at a shared hotspot.
            for (int i = 0; i < 3; ++i) {
                const float t = (age + .03f - .10f * i) / .36f;
                if (t <= 0.f || t >= 1.f) continue;
                const float arc = 4.f * t * (1.f - t);
                const Point p{std::lerp(x, transfer.to.x, t), std::lerp(y, transfer.to.y, t) - 13.f * arc};
                lights.add(p, 5.f, color, .30f * arc, 0.f, depth);
                lights.add(p, 2.25f, color, .95f * arc, 0.f, depth);
            }
            // A short pressure release at the two couplings. Leave the
            // clouds at the bay when the freighter pulls away.
            if (!transfer.unloading) continue;
            const Tint vapor = transfer.resource == 0 ? Tint{.38f, .83f, 1.f} : Tint{.68f, .96f, .40f};
            for (const float side : {-1.f, 1.f}) {
                for (int i = 0; i < 3; ++i) {
                    const float t = (age - .055f * i) / .42f;
                    if (t <= 0.f || t >= 1.f) continue;
                    const float seed = weather_sample(static_cast<unsigned>(transfer.unit_id) + 2 * i + (side > 0.f));
                    const float spread = transfer.port_offset + (15.f + seed * 6.f) * t * (2.f - t);
                    const Point plume{x + side * spread, y + 4.f - (12.f + 9.f * seed) * t * t};
                    const float fade = std::min(1.f, t * 9.f) * (1.f - t);
                    add(plume, 3.8f + 9.f * t, vapor, .84f * fade, 0.f, false, false, depth, seed + .08f * t);
                }
            }
        }
        return lights;
    }
};

Battlefield battlefield;

enum class PulsePriority { Blast, Cooling, Local };

void add_pulse(LightPulse pulse, PulsePriority priority) {
    switch (priority) {
    case PulsePriority::Blast:
        pulses[next_pulse++ % blast_pulse_capacity] = pulse;
        break;
    case PulsePriority::Cooling:
        pulses[blast_pulse_capacity + next_cooling++ % cooling_pulse_capacity] = pulse;
        break;
    case PulsePriority::Local:
        constexpr auto offset = blast_pulse_capacity + cooling_pulse_capacity;
        pulses[offset + next_local++ % (light_capacity - offset)] = pulse;
        break;
    }
}

constexpr std::size_t shock_wave_visual_capacity = 8;

struct SkyLightning {
#ifdef DARKREIGN_PORTMASTER
    static constexpr std::size_t bolt_capacity = 1, fork_capacity = 2;
#else
    static constexpr std::size_t bolt_capacity = 3, fork_capacity = 4;
#endif
    static constexpr int trunk_segments = 16;
    static constexpr std::size_t ribbon_capacity = bolt_capacity * (1 + fork_capacity) * 2;

    struct Path {
        std::array<Point, trunk_segments + 1> points{};
        int segments{}, root{}; // Forks share the jitter of this trunk joint.
    };
    struct Target {
        EmitterKey key;
        bool building{};
        bool operator==(const Target&) const = default;
    };
    struct Hit {
        Target target;
        int projectile{}, viewer = -1;
        double time{};
    };
    struct Anchor {
        Target target;
        Point tip;
    };
    struct Bolt {
        std::array<Path, 1 + fork_capacity> paths{};
        std::size_t forks{};
        int id{};
        double start{}, duration{};
        std::uint32_t seed{};
        bool hero{};
        Anchor anchor{};
    };
    struct Opening { int id{}, viewer = -1; double time{}; };
    struct Cadence { int id{}, burst{}; double next{}; bool active{}, seek_target = true; };

    std::array<Bolt, bolt_capacity> bolts{};
    std::array<Cadence, video_gl::vortex_lens_capacity> cadence{};
    std::array<Opening, video_gl::vortex_lens_capacity> openings{};
    std::array<Hit, 32> hits{};
    std::array<std::array<video_gl::TrailVertex, 2 * (trunk_segments + 1)>, ribbon_capacity> vertices{};
    std::array<video_gl::TrailRibbon, ribbon_capacity> ribbons{};
    std::size_t next_opening{}, next_hit{}, next_target{};
    std::uint32_t sequence{};
    int team = -1;
    double next_rumble{};

    void reset() {
        bolts = {};
        cadence = {};
        openings = {};
        hits = {};
        next_opening = next_hit = next_target = sequence = 0;
        team = -1;
        next_rumble = 0.;
    }

    void open_vortex(int id, int viewer, double now) {
        openings[next_opening++ % openings.size()] = {id, viewer, now};
    }

    void record_hit(int projectile, Target target, int viewer, double now) {
        // A large building can be hit through several tiles in the same tick.
        for (auto& hit : hits) {
            if (hit.projectile == projectile && hit.viewer == viewer && hit.target == target) {
                hit.time = now;
                return;
            }
        }
        hits[next_hit++ % hits.size()] = {target, projectile, viewer, now};
    }

    // The damage hook stores identity only. Reacquire from the live lists
    // each frame so a dead, cloaked or fogged target immediately loses its arc.
    std::optional<Point> aim(Target target, Point eye, const GRAPH_CLIP_RECT& view) const {
        std::optional<SpriteBounds> bounds;
        if (target.building) {
            for (const auto* b = building_head(); b; b = b->next) {
                if (b != target.key.actor || b->id != target.key.id || b->hp <= 0) continue;
                bounds = building_sprite_bounds(*b, true);
                break;
            }
        } else {
            for (const auto* first : active_unit_lists()) {
                for (const auto* u = first; u; u = u->next) {
                    if (u != target.key.actor || u->id != target.key.id || u->hp <= 0) continue;
                    bounds = sprite_bounds(visible_unit_element(*u, team), true);
                    break;
                }
                if (bounds) break;
            }
        }
        if (!bounds || !intersects(bounds->center, 0.f, view) || !visible_segment(eye, bounds->center, team))
            return std::nullopt;
        return bounds->center;
    }

    Anchor pick_target(int id, Point eye, const GRAPH_CLIP_RECT& view) {
        for (std::size_t i = 0; i < hits.size(); ++i) {
            const auto& hit = hits[next_target++ % hits.size()];
            if (hit.projectile != id || hit.viewer != team) continue;
            if (auto tip = aim(hit.target, eye, view)) return {hit.target, *tip};
        }
        return {};
    }

    static Point unit_vector(Point from, Point to) {
        const float dx = to.x - from.x, dy = to.y - from.y;
        const float length = std::max(.001f, std::hypot(dx, dy));
        return {dx / length, dy / length};
    }

    static void displace(Path& path, Point start, Point end, float amplitude, std::uint32_t& seed) {
        path.points[0] = start;
        path.points[path.segments] = end;
        // Fill middles of progressively smaller segments. Keep both anchors fixed.
        for (int step = path.segments; step > 1; step /= 2) {
            for (int left = 0; left < path.segments; left += step) {
                const int mid = left + step / 2;
                const auto a = path.points[left], b = path.points[left + step];
                const auto dir = unit_vector(a, b);
                const float taper = std::sqrt(1.f - static_cast<float>(mid) / path.segments);
                const float limit = .40f * std::hypot(b.x - a.x, b.y - a.y);
                const float offset = (2.f * weather_sample(++seed) - 1.f) * std::min(limit, amplitude * taper);
                path.points[mid] = {(a.x + b.x) * .5f - dir.y * offset,
                                    (a.y + b.y) * .5f + dir.x * offset};
            }
            amplitude *= .50f + .08f * weather_sample(++seed);
        }
    }

    static void build_paths(Bolt& bolt, Point center, Point eye, const GRAPH_CLIP_RECT& view,
                            std::uint32_t& cursor) {
        const auto random = [&] { return weather_sample(++cursor); };
        const Point sky{center.x + std::lerp(-95.f, 95.f, random()),
                        std::min(center.y - 260.f, view.y - 24.f)};
        auto& trunk = bolt.paths[0];
        trunk.segments = trunk_segments;
        const float displacement = std::lerp(28.f, 42.f, random());
        displace(trunk, sky, eye, displacement, cursor);
        for (std::size_t i = 0; i < bolt.forks; ++i) {
            auto& fork = bolt.paths[i + 1];
            // Spread the junctions over the middle of the trunk and alternate sides.
            fork.root = 5 + static_cast<int>(7.f * (static_cast<float>(i) + random()) / bolt.forks);
            fork.segments = random() < .5f ? 4 : 8;
            const auto root = trunk.points[fork.root];
            const float sign = ((bolt.seed + i) & 1U) ? -1.f : 1.f;
            const float angle = sign * std::lerp(22.f, 48.f, random()) * (std::numbers::pi_v<float> / 180.f);
            const float drop = std::max(16.f, eye.y - root.y) * std::lerp(.28f, .55f, random());
            const Point tip{root.x + std::tan(angle) * drop, root.y + drop};
            const float amplitude = std::min(.34f * drop, 18.f);
            displace(fork, root, tip, amplitude, cursor);
        }
    }

    bool strike_vortex(const VortexVisual& vortex, const GRAPH_CLIP_RECT& view, double now, Cadence* track = nullptr) {
        const bool hero = !track;
        auto out = std::ranges::find_if(bolts, [](const Bolt& bolt) { return bolt.duration == 0.; });
        if (out == bolts.end()) {
            if (!hero) return false;
            out = std::ranges::min_element(bolts, {}, &Bolt::start);
        }
        const auto seed = ++sequence * 0x9E3779B9U;
        auto cursor = seed;
        const auto random = [&] { return weather_sample(++cursor); };
        auto& bolt = *out;
        bolt.id = vortex.projectile_id;
        bolt.start = now;
        bolt.duration = hero ? .32 : std::lerp(.20, .30, static_cast<double>(random()));
        bolt.seed = seed;
        bolt.hero = hero;
        bolt.forks = hero ? fork_capacity : 2 + static_cast<unsigned>(random() * (fork_capacity - 1));
        const Point center{vortex.x, vortex.y};
        bolt.anchor = track && track->seek_target ? pick_target(bolt.id, center, view) : Anchor{};
        const bool targeted = bolt.anchor.target.key.actor != nullptr;
        if (track) track->seek_target = !targeted;
        const Point eye{center.x + (hero ? 0.f : std::lerp(-5.f, 5.f, random())),
                        center.y + (hero ? 0.f : std::lerp(-5.f, 5.f, random()))};
        build_paths(bolt, center, targeted ? bolt.anchor.tip : eye, view, cursor);
        if (targeted) return true; // Its contact flare follows the victim in collect().

        const float scale = std::clamp(vortex.scale, 0.f, 1.f);
        const float radius = hero ? std::max(55.f, 95.f * scale) : std::lerp(55.f, 95.f, scale) * scale;
        const float intensity = hero ? .95f : std::lerp(.65f, .88f, scale);
        add_pulse({{center, radius, .54f, .87f, 1.f, intensity}, now, .14, team}, PulsePriority::Blast);
        battlefield.sparks(center, 4 + static_cast<int>(seed % 4), 108.f, .26, now, team, true);
        battlefield.ring({center, {.36f, .83f, 1.f}, now, .18, 5.f, 28.f, .47f, 1.8f, team});
        if (hero && now >= next_rumble && intersects(center, 0.f, view)) {
            // Reuse the blast envelope, but keep the rumble below the normal weapon threshold.
            auto impulse = blast_shake(.35f, center, view, now);
            impulse.amplitude *= .20f / .35f;
            shakes[next_shake] = impulse;
            next_shake = (next_shake + 1) % shakes.size();
            next_rumble = now + .75;
        }
        return true;
    }

    void advance_vortices(std::span<const VortexVisual> vortices, const GRAPH_CLIP_RECT& view, int viewer, double now) {
        const auto in_scene = [&](const VortexVisual& v) {
            return visible(v.x, v.y, viewer) && intersects({v.x, v.y}, 160.f, view);
        };
        for (auto& bolt : bolts) {
            const auto vortex = std::ranges::find(vortices, bolt.id, &VortexVisual::projectile_id);
            if (now - bolt.start >= bolt.duration || vortex == vortices.end() || !in_scene(*vortex)) {
                bolt.duration = 0.;
            } else if (bolt.anchor.target.key.actor) {
                const auto tip = aim(bolt.anchor.target, {vortex->x, vortex->y}, view);
                if (tip) bolt.anchor.tip = *tip;
                else bolt.duration = 0.;
            }
        }
        for (auto& track : cadence)
            if (track.active && std::ranges::find(vortices, track.id, &VortexVisual::projectile_id) == vortices.end())
                track = {};
        for (auto& opening : openings) {
            if (opening.viewer != viewer) continue;
            const auto vortex = std::ranges::find(vortices, opening.id, &VortexVisual::projectile_id);
            if (now - opening.time >= .32) {
                opening.viewer = -1;
            } else if (vortex != vortices.end()) {
                if (vortex->remaining > 28 && in_scene(*vortex)) strike_vortex(*vortex, view, now);
                opening.viewer = -1;
            }
        }
        for (const auto& vortex : vortices) {
            auto track = std::ranges::find_if(cadence, [&](const Cadence& entry) {
                return entry.active && entry.id == vortex.projectile_id;
            });
            if (track == cadence.end()) {
                track = std::ranges::find_if(cadence, [](const Cadence& entry) { return !entry.active; });
                if (track == cadence.end()) continue;
                const bool just_opened = std::ranges::any_of(bolts, [&](const Bolt& bolt) {
                    return bolt.duration > 0. && bolt.hero && bolt.id == vortex.projectile_id;
                });
                *track = {vortex.projectile_id, 0, now + (just_opened ? .32 : 0.), true};
            }
            if (vortex.remaining <= 28 || !in_scene(vortex)) {
                track->burst = 0;
                track->next = now + .16;
                continue;
            }
            if (vortex.scale < .35f || now < track->next) continue;
            if (!strike_vortex(vortex, view, now, &*track)) continue;
            const float size = std::clamp((vortex.scale - .35f) / .65f, 0.f, 1.f);
            const float roll = weather_sample(sequence + 851U);
            if (!track->burst && bolt_capacity > 1) {
                if (roll < size * .85f) track->burst = size >= .65f && roll < size * .42f ? 2 : 1;
            } else if (track->burst) {
                --track->burst;
            }
            track->next = now + (track->burst ? std::lerp(.055f, .10f, roll)
                : std::lerp(.38f, .18f, size) + std::lerp(-.02f, .04f, roll));
        }
    }

    void advance(std::span<const VortexVisual> vortices, const GRAPH_CLIP_RECT& view, int viewer, double now) {
        if (team != viewer) {
            bolts = {};
            cadence = {};
            next_rumble = 0.;
            team = viewer;
        }
        for (auto& hit : hits) {
            if (hit.viewer != viewer || now - hit.time > .35 ||
                std::ranges::find(vortices, hit.projectile, &VortexVisual::projectile_id) == vortices.end())
                hit = {};
        }
        advance_vortices(vortices, view, viewer, now);
    }

    static float envelope(double elapsed, double duration) {
        const auto ease = [](double x) {
            const float t = static_cast<float>(std::clamp(x, 0., 1.));
            return t * t * (3.f - 2.f * t);
        };
        if (elapsed < .03) return 1.f;
        if (elapsed < .08) return std::lerp(1.f, .23f, ease((elapsed - .03) / .05));
        if (elapsed < .12) return std::lerp(.23f, .86f, ease((elapsed - .08) / .04));
        const float tail = 1.f - ease((elapsed - .12) / (duration - .12));
        return .86f * tail * tail;
    }

    std::span<const video_gl::TrailRibbon> collect(BattlefieldLights& lights, double now) {
        const auto& view = lights.view;
        std::size_t count = 0;
        const auto draw_bolt = [&](const Bolt& bolt) {
            const double elapsed = now - bolt.start;
            if (elapsed < 0. || elapsed >= bolt.duration) return;
            const float fade = envelope(elapsed, bolt.duration) * (bolt.hero ? 1.f : .88f);
            const bool targeted = bolt.anchor.target.key.actor != nullptr;
            const auto tip = bolt.anchor.tip;
            const auto origin = bolt.paths[0].points[trunk_segments];
            const Point motion{tip.x - origin.x, tip.y - origin.y};
            if (targeted) {
                lights.add(tip, 18.f, {.32f, .66f, 1.f}, .60f * fade);
                lights.add(tip, 5.f, {.86f, .96f, 1.f}, .96f * fade);
            }
            const auto tick = static_cast<std::uint32_t>(elapsed * 62.);
            const auto jitter = [&](int joint) {
                if (joint == 0 || joint == trunk_segments) return 0.f;
                const float strength = elapsed >= .09 && elapsed <= .16 ? 1.8f : .65f;
                return strength * (1.f - static_cast<float>(joint) / trunk_segments) *
                       (2.f * weather_sample(bolt.seed + tick * 31U + joint) - 1.f);
            };
            for (std::size_t p = 0; p <= bolt.forks; ++p) {
                const auto& path = bolt.paths[p];
                const bool trunk = p == 0;
                auto points = path.points;
                for (int i = 0; i <= path.segments; ++i) {
                    const float t = static_cast<float>(i) / path.segments;
                    points[i].x += trunk ? jitter(i) : (1.f - t) * jitter(path.root);
                    if (targeted) {
                        // Keep the cloud end fixed while the trunk and forks follow the moving victim.
                        const float trunk_t = trunk ? t : static_cast<float>(path.root) / trunk_segments;
                        const float follow = trunk_t * trunk_t * (3.f - 2.f * trunk_t);
                        points[i].x += motion.x * follow;
                        points[i].y += motion.y * follow;
                    }
                }
                auto& sheath = vertices[count];
                auto& core = vertices[count + 1];
                for (int i = 0; i <= path.segments; ++i) {
                    const float t = static_cast<float>(i) / path.segments;
                    const float taper = trunk ? 1.f : std::pow(1.f - t, .75f);
                    const auto here = points[i];
                    const auto before = unit_vector(points[i > 0 ? i - 1 : i], points[i > 0 ? i : 1]);
                    const auto after = unit_vector(points[i < path.segments ? i : i - 1],
                                                   points[i < path.segments ? i + 1 : i]);
                    const auto bisector = unit_vector({}, {-before.y - after.y, before.x + after.x});
                    const float dot = -bisector.x * after.y + bisector.y * after.x;
                    const Point miter = dot > .4f ? Point{bisector.x / std::max(.80f, dot),
                                                          bisector.y / std::max(.80f, dot)}
                                                  : Point{-after.y, after.x};
                    const auto write = [&](auto& out, float width, Tint color, float alpha) {
                        const float ox = miter.x * width * taper, oy = miter.y * width * taper;
                        const float x = here.x - view.x, y = here.y - view.y;
                        const auto [r, g, b] = color;
                        out[i * 2] = {x, y, ox, oy, r, g, b, alpha * fade * taper, -1.f};
                        out[i * 2 + 1] = {x, y, -ox, -oy, r, g, b, alpha * fade * taper, 1.f};
                    };
                    const float eye = trunk ? t * t : 0.f;
                    const float sheath_width = targeted ? (trunk ? std::lerp(3.8f, 5.8f, eye) : 2.8f)
                                                       : (trunk ? std::lerp(4.2f, 6.5f, eye) : 3.4f);
                    const float core_width = targeted ? (trunk ? std::lerp(.9f, 1.35f, eye) : .7f)
                                                     : (trunk ? std::lerp(.95f, 1.45f, eye) : .75f);
                    write(sheath, sheath_width,
                          {std::lerp(.36f, .24f, eye), std::lerp(.56f, .86f, eye), 1.f}, trunk ? .50f : .42f);
                    write(core, core_width, {.94f, .99f, 1.f}, trunk ? 1.f : .90f);
                }
                const auto length = 2U * (path.segments + 1);
                ribbons[count++] = {{sheath.data(), length}, true, false};
                ribbons[count++] = {{core.data(), length}, true, false};
            }
        };
        for (const auto& bolt : bolts) draw_bolt(bolt);
        return {ribbons.data(), count};
    }
};

SkyLightning sky_lightning;

struct ShockWaveEarthquake {
    struct Fracture {
        Point origin, direction;
        float seed{};
        double start = -2.;
    };
    struct Lane {
        Point last;
        float spacing{};
    };
    struct Track {
        int id{};
        std::uint32_t seed{};
        std::uint64_t seen{};
        double refraction_at{}, dust_at{}, foliage_at{};
        std::array<Lane, ShockWaveVisual::node_capacity> lanes{};
    };

    static constexpr std::size_t fracture_capacity = 5 * ShockWaveVisual::node_capacity;
    static constexpr double fracture_lifetime = 1.18;
    std::array<Fracture, fracture_capacity> fractures{};
    std::array<video_gl::FractureQuad, fracture_capacity> quads{};
    std::array<video_gl::SeismicFront, shock_wave_visual_capacity * ShockWaveVisual::node_capacity> fronts{};
    static constexpr int pieces_per_break = 3;
    std::array<video_gl::EarthParticle, fracture_capacity * pieces_per_break> particles{};
    std::size_t front_count{}, particle_count{};
    std::size_t next_fracture{};
    std::array<Track, shock_wave_visual_capacity> tracks{};
    std::optional<double> last_frame;
    std::uint64_t frame{};
    int team = -1;
    float strength{};

    void rupture(Track& track, const ShockWaveVisual& wave, const ShockWaveVisual::Node& node, double now) {
        // Native lanes spread out from the center and can disappear at a
        // shoreline. Sample by distance in each lane, never by frame rate.
        if (node.index >= track.lanes.size()) return;
        auto& lane = track.lanes[node.index];
        const float dx = node.x - lane.last.x, dy = node.y - lane.last.y;
        if (dx * dx + dy * dy < lane.spacing * lane.spacing) return;
        // Stagger the scars instead of leaving parallel rows behind the crest.
        const float phase = weather_sample(static_cast<unsigned>(wave.id) * 37U + static_cast<unsigned>(next_fracture));
        lane = {{node.x, node.y}, std::lerp(12.f, 21.f, phase)};
        fractures[next_fracture] = {lane.last, {wave.direction_x, wave.direction_y}, phase, now};
        next_fracture = (next_fracture + 1) % fractures.size();
    }

    // Reconstruct each burst from the original break, independent of frame
    // rate. A heavy clod tumbles upward and finer chips scatter farther.
    void eject(const Fracture& fault, float seconds, const GRAPH_CLIP_RECT& view) {
        std::uint32_t seed = static_cast<std::uint32_t>(fault.seed * 16777216.f);
        const auto random = [&] { return weather_sample(++seed); };
        for (int i = 0; i < pieces_per_break; ++i) {
            const float age = seconds - i * .023f;
            if (age < 0.f) break;
            const bool clod = i == 0;
            const float flight = .31f + .23f * random();
            const float spread = (random() - .5f) * (clod ? 16.f : 39.f);
            const float push = (clod ? 7.f : 15.f) * (1.45f * random() - .35f);
            const float size = clod ? 2.45f + 2.05f * random() : 1.05f + 1.05f * random();
            const float spin = (random() - .5f) * 16.f;
            const float shade = random();
            const float t = std::min(age / flight, 1.f);
            const auto [dx, dy] = fault.direction;
            const float x = fault.origin.x - view.x + (dx * push - dy * spread) * t;
            const float y = fault.origin.y - view.y + (dy * push + dx * spread) * t;
            if (age < flight) {
                const float rise = 380.f * age * (flight - age);
                particles[particle_count++] = {x, y - rise, size, std::min(1.f, (flight - age) * 30.f),
                                               shade * 6.f + spin * t, shade};
            } else if (clod && age < flight + .26f) {
                const float settle = (age - flight) / .26f;
                particles[particle_count++] = {x, y - 2.f * settle, 4.f + 7.f * settle,
                                               .58f * (1.f - settle), 0.f, shade + .12f * settle, true};
            }
        }
    }

    void collect(video_gl::EnhancedOverlay& overlay, const GRAPH_CLIP_RECT& view, double now) {
        std::size_t count = 0;
        particle_count = 0;
        for (std::size_t i = 0; i < fractures.size(); ++i) {
            const auto& fault = fractures[(next_fracture + i) % fractures.size()];
            const double elapsed = now - fault.start;
            if (elapsed < 0. || elapsed >= fracture_lifetime || !intersects(fault.origin, 54.f, view) ||
                !visible(fault.origin.x, fault.origin.y, team)) continue;
            if (elapsed < .81) eject(fault, static_cast<float>(elapsed), view);
            if (!intersects(fault.origin, video_gl::FractureQuad::radius, view)) continue;
            quads[count++] = {fault.origin.x - view.x, fault.origin.y - view.y, fault.direction.x, fault.direction.y,
                              static_cast<float>(elapsed / fracture_lifetime), fault.seed};
        }
        overlay.fractures = {quads.data(), count};
        overlay.seismic_fronts = {fronts.data(), front_count};
        overlay.earth_particles = {particles.data(), particle_count};
    }

    // The active ridge is one moving edge per continuous run of visible
    // land. A missing lane (fog or water) must split it, an actor must not.
    void crest(const ShockWaveVisual& wave, std::span<const ShockWaveVisual::Node*> nodes,
               const GRAPH_CLIP_RECT& view, double now) {
        std::ranges::sort(nodes, {}, &ShockWaveVisual::Node::lane);
        const float dx = wave.direction_x, dy = wave.direction_y;
        const float phase = static_cast<float>(std::fmod(now, 8.)) + 8.f * weather_sample(wave.id);
        while (!nodes.empty()) {
            std::size_t n = 1;
            while (n < nodes.size() && nodes[n]->lane == nodes[n - 1]->lane + 1) ++n;
            const auto across = [&](const ShockWaveVisual::Node* p) {
                return (p->y - wave.center_y) * dx - (p->x - wave.center_x) * dy;
            };
            const float lo = across(nodes.front()), hi = across(nodes[n - 1]);
            const float mid = (lo + hi) * .5f;
            // Average the small random forward displacement of native nodes.
            float shift = 0.f;
            for (const auto* p : nodes.first(n))
                shift += (p->x - wave.center_x) * dx + (p->y - wave.center_y) * dy;
            shift /= n;
            fronts[front_count++] = {wave.center_x - view.x - dy * mid + dx * shift,
                                     wave.center_y - view.y + dx * mid + dy * shift,
                                     dx, dy, 7.f + .5f * std::abs(hi - lo), mid, phase};
            nodes = nodes.subspan(n);
        }
    }

    void advance(std::span<const ShockWaveVisual> waves, const GRAPH_CLIP_RECT& view, int viewer, double now) {
        if (team != viewer) {
            *this = {};
            team = viewer;
        }
        const float dt = static_cast<float>(std::clamp(now - last_frame.value_or(now), 0., .1));
        last_frame = now;
        ++frame;
        for (auto& track : tracks) {
            if (track.seen && std::ranges::none_of(waves, [&](const auto& wave) {
                    return wave.id == track.id && wave.remaining > 0;
                })) track = {};
        }

        front_count = 0;
        const float half_w = view.width * .5f, half_h = view.height * .5f;
        const Point center{view.x + half_w, view.y + half_h};
        float target_strength = 0.f;
        for (const auto& wave : waves) {
            if (wave.remaining <= 0) continue;
            std::array<const ShockWaveVisual::Node*, ShockWaveVisual::node_capacity> candidates{};
            std::size_t count = 0;
            float closest_distance = std::numeric_limits<float>::max();
            Point closest{};
            for (const auto& node : std::span(wave.nodes).first(wave.node_count)) {
                if (!visible(node.x, node.y, viewer)) continue;
                if (node.x >= view.x && node.x < view.x + view.width &&
                    node.y >= view.y && node.y < view.y + view.height)
                    candidates[count++] = &node;
                const Point delta{node.x - center.x, node.y - center.y};
                const float distance = delta.x * delta.x + delta.y * delta.y;
                if (distance < closest_distance) {
                    closest_distance = distance;
                    closest = delta;
                }
            }
            // A wave with no visible node inside the gameplay viewport cannot rumble or add debris.
            if (!count) continue;
            const float edge = std::max(std::abs(closest.x) / (half_w + 120.f),
                                        std::abs(closest.y) / (half_h + 120.f));
            const float coverage = std::clamp(wave.node_count / 5.f, .45f, 1.f);
            target_strength = std::max(target_strength, std::clamp(1.f - edge, 0.f, 1.f) * coverage);

            auto track = std::ranges::find_if(tracks, [&](const Track& entry) {
                return entry.seen && entry.id == wave.id;
            });
            if (track == tracks.end()) {
                track = std::ranges::find_if(tracks, [](const Track& entry) { return !entry.seen; });
                if (track == tracks.end()) continue;
                track->id = wave.id;
                track->seed = static_cast<std::uint32_t>(wave.id) * 0x9E3779B9U;
            }
            const auto random = [&] { return weather_sample(++track->seed); };
            const auto pick = [&] { return static_cast<std::size_t>(random() * count); };
            const auto position = [&](std::size_t i) { return Point{candidates[i]->x, candidates[i]->y}; };
            if (!track->seen || track->seen + 1 != frame) {
                // Offset the channels independently when waves enter view together.
                track->lanes = {};
                track->refraction_at = now + .08 * random();
                track->dust_at = now + .04 * random();
                track->foliage_at = now + .07 * random();
            }
            track->seen = frame;
            crest(wave, std::span(candidates).first(count), view, now);
            for (std::size_t i = 0; i < count; ++i) rupture(*track, wave, *candidates[i], now);
            if (now >= track->refraction_at) {
                const auto origin = position(pick());
                const double duration = std::lerp(.42, .52, static_cast<double>(random()));
                const float radius = std::lerp(64.f, 88.f, random());
                const float intensity = std::lerp(.65f, .85f, random());
                detonations.vehicles.add({origin, origin, now, duration, 12.f, radius, 0.f, 0.f,
                                          intensity, video_gl::BlastQuad::Shockwave, viewer});
                track->refraction_at = now + std::lerp(.20, .26, static_cast<double>(random()));
            }
            if (now >= track->dust_at) {
                const auto emit = [&](Point origin) {
                    const Point velocity{std::lerp(-12.f, 12.f, random()), std::lerp(-10.f, -18.f, random())};
                    battlefield.dust(origin, velocity, now, .55, 3.5f, 9.f, .24f, viewer);
                };
                const auto first = pick();
                emit(position(first));
                if (count > 1 && random() < .5f) {
                    const auto next = static_cast<std::size_t>(random() * (count - 1));
                    emit(position(next + (next >= first)));
                }
                track->dust_at = now + std::lerp(.08, .11, static_cast<double>(random()));
            }
            if (now >= track->foliage_at) {
                const auto origin = position(pick());
                wildlife::notify_heavy_blast(static_cast<int>(origin.x), static_cast<int>(origin.y), .45f, 135.f, false);
                track->foliage_at = now + std::lerp(.16, .20, static_cast<double>(random()));
            }
        }
        const float rate = target_strength > strength ? 10.f : 7.f;
        strength = std::lerp(strength, target_strength, 1.f - std::exp(-rate * dt));
    }

    Point offset(double now) const {
        if (strength <= .015f) return {};
        // Ease the subpixel tail to exactly zero rather than carrying an endless exponential.
        const float tail = std::clamp((strength - .015f) / .12f, 0.f, 1.f);
        const float gain = strength * tail * tail * (3.f - 2.f * tail);
        const auto axis = [now](double low, double mid, double high, double phase) {
            return static_cast<float>(.44 * std::sin(low * now + phase) +
                                      .31 * std::sin(mid * now + phase + 1.7) +
                                      .25 * std::sin(high * now + phase + 3.9));
        };
        return {2.35f * gain * axis(13.0, 29.7, 63.5, 0.),
                2.00f * gain * axis(11.3, 34.1, 57.9, .8)};
    }
};

ShockWaveEarthquake shock_wave_earthquake;

void damage_smoke(Point center, float size, float opacity, double now, int team, int ordinal = 0,
                  double duration = 0., bool vehicle = false, const DISPLAY_ELEMENT* source = nullptr) {
    const float phase = weather_sample(static_cast<std::uint32_t>(vehicle ? next_vehicle_smoke : next_smoke) + 13);
    const float wind = foliage::wind_at(center.x, center.y, now);
    const Point origin{center.x + (phase - .5f) * size, center.y - ordinal * size * .5f};
    const SmokePuff puff{origin, {wind * 7.f, -5.f - ordinal * 2.f}, now,
                         duration > 0. ? duration : (ordinal ? 3.2 : 2.4),
                         opacity, phase, size * .55f, size * 1.45f, center, team, source};
    if (vehicle) vehicle_smoke[next_vehicle_smoke++ % vehicle_smoke.size()] = puff;
    else add_smoke(puff);
}

void Battlefield::advance(const GRAPH_CLIP_RECT& view, int viewer, double now) {
    if (!::dk::enhanced_visuals) return;
    if (team != viewer) {
        team = viewer;
        damaged = {};
        vehicles = {};
        surface = {};
        treads = {};
    }
    ++frame;
    struct DamageCandidate { EmitterKey key; Point center; float hp, distance; const DISPLAY_ELEMENT* source; };
    struct VehicleCandidate {
        VehicleHistory* history;
        EmitterKey key;
        Point center, delta;
        float distance, gauge;
        bool water;
    };
    std::array<DamageCandidate, damage_emitter_cap> damage_candidates{};
    std::array<VehicleCandidate, vehicle_emitter_cap> vehicle_candidates{};
    std::size_t damage_count = 0, vehicle_count = 0;
    const auto distance = [&](Point p) {
        const float dx = p.x - (view.x + view.width * .5f), dy = p.y - (view.y + view.height * .5f);
        return dx * dx + dy * dy;
    };
    const auto candidate = [&](const SpriteBounds& bounds) {
        return intersects(bounds.center, 0.f, view) && visible(bounds.center.x, bounds.center.y, viewer);
    };
    const auto damage = [&](EmitterKey key, Point center, int hp, int maximum, const DISPLAY_ELEMENT* source = nullptr) {
        shortlist(damage_candidates, damage_count, {key, center, static_cast<float>(hp) / maximum, distance(center), source},
                  [](const auto& a, const auto& b) { return a.hp < b.hp || (a.hp == b.hp && a.distance < b.distance); });
    };
    for (const auto* building = building_head(); building; building = building->next) {
        if (!building->type || building->hp <= 0 || building->hp * 2LL >= building->type->max_hp) continue;
        if (const auto bounds = building_sprite_bounds(*building, true); bounds && candidate(*bounds))
            damage({building, building->id}, bounds->center, building->hp, building->type->max_hp);
    }
    for (auto& pulse : std::span(abilities.support).first(abilities.support_count)) pulse.seen = false;
    for (const auto* head : active_unit_lists()) {
        for (const auto* unit = head; unit; unit = unit->next) {
            if (!unit->type || unit->hp <= 0 || (unit->flags & 8U)) continue;
            if (abilities.support_count) abilities.follow(*unit, viewer);
            if (unit->type->flags & 0x400U) continue;
            // Native movement modes: hover (1), fixed (2), and ground (3).
            const bool moves_on_surface = unit->category == 1 || unit->category == 3;
            if (!moves_on_surface && unit->category != 2) continue;
            const auto* element = visible_unit_element(*unit, viewer);
            const auto bounds = sprite_bounds(element, true);
            if (!bounds || !candidate(*bounds)) continue;
            const auto center = bounds->center;
            // Stock infantry mass is 1; vehicle-class mass starts at 10.
            if (unit->type->mass >= 10 && unit->hp * 2LL < unit->type->max_hp)
                damage({unit, unit->id}, center, unit->hp, unit->type->max_hp, SpriteCoverage::root(element));
            if (!moves_on_surface) continue;
            const EmitterKey key{unit, unit->id};
            const auto position = motion::position(element);
            auto& history = vehicles[static_cast<unsigned>(unit->id) % vehicles.size()];
            const bool tracked = history.key == key && history.frame == frame - 1;
            const Point delta{static_cast<float>(position.x) - history.position.x,
                              static_cast<float>(position.y) - history.position.y};
            const double next_emit = tracked ? history.next_emit : now;
            const float step = tracked && (delta.x != 0.f || delta.y != 0.f) ? std::hypot(delta.x, delta.y) : 0.f;
            const bool continuous = tracked && step <= motion::max_step;
            const bool ground = unit->category == 3 && unit->type->mass >= 10;
            const Point current{static_cast<float>(position.x), static_cast<float>(position.y)};
            auto anchor = continuous && history.leaving_tracks ? history.tread_anchor : current;
            if (ground && continuous && step > 0.f) treads.advance(anchor, current, *bounds, viewer, now);
            history = {key, position, frame, next_emit, anchor, ground};
            if (!continuous || now < next_emit || step == 0.f) continue;
            shortlist(vehicle_candidates, vehicle_count,
                      {&history, key, center, {delta.x / step, delta.y / step}, distance(center),
                       std::clamp(bounds->half_width * .47f, 3.f, 8.f),
                       water_tile(unit->tile_x, unit->tile_y)},
                      [](const auto& a, const auto& b) { return a.distance < b.distance; });
        }
    }
    auto& support = abilities.support;
    const auto end = std::remove_if(support.begin(), support.begin() + abilities.support_count, [&](const auto& pulse) {
        return !pulse.seen || now - pulse.start >= AbilityEffects::support_duration;
    });
    abilities.support_count = static_cast<std::size_t>(end - support.begin());
    const auto previous = damaged;
    damaged = {};
    for (std::size_t i = 0; i < damage_count; ++i) {
        const auto& target = damage_candidates[i];
        auto& emitter = damaged[i];
        const auto found = std::ranges::find(previous, target.key, &DamageEmitter::key);
        emitter = found == previous.end() ? DamageEmitter{target.key} : *found;
        const float phase = weather_sample(static_cast<std::uint32_t>(target.key.id));
        if (now >= emitter.smoke_at) {
            damage_smoke(target.center, 6.f, .19f, now, viewer, 0, 0., false, target.source);
            emitter.smoke_at = now + .65 + .45 * phase;
        }
        if (target.hp < .25f && now >= emitter.spark_at) {
            sparks(target.center, 2, 28.f, .28, now, viewer, false, target.source);
            add_pulse({{target.center, 13.f, ember_tint[0], ember_tint[1], ember_tint[2], .16f},
                       now, .11, viewer, target.source},
                      PulsePriority::Local);
            emitter.spark_at = now + .5 + .55 * phase;
        }
    }
    for (std::size_t i = 0; i < vehicle_count; ++i) {
        const auto& [history, key, center, delta, score, gauge, water] = vehicle_candidates[i];
        const float rear = 1.55f * gauge;
        const Point origin{center.x - delta.x * rear, center.y - delta.y * rear + gauge * .55f};
        if (!visible(origin.x, origin.y, viewer) ||
            water != water_tile(static_cast<int>(origin.x) / 24, static_cast<int>(origin.y) / 24)) continue;
        if (history->key == key) history->next_emit = now + (water ? .085 : .105);
        const float seed = weather_sample(static_cast<unsigned>(next_surface) + 37);
        surface[next_surface] = {origin, delta, now, gauge, water ? 0.f : foliage::wind_at(origin.x, origin.y, now),
                                 seed, water};
        next_surface = (next_surface + 1) % surface.size();
    }
}

struct BuildingVisualState {
    int id{}, last_category{};
    std::uint64_t frame{};
    double next_weld{};
};

struct Assembly {
    struct Torch {
        Point emitter, origin;
        double start = -1.;
        bool repair;
    };
    struct Completion {
        LightPulse flash;
        SpriteBounds bounds;
        bool upgrade{};
    };
    std::unordered_map<const BUILDING*, BuildingVisualState> tracked;
    std::array<WeldingSpark, welding_spark_capacity> sparks{};
    std::array<Torch, welding_spark_capacity / 2> torches{};
    std::array<Completion, completion_capacity> completions{};
    std::array<video_gl::BlastQuad, completion_capacity> sweeps{};
    std::size_t spark_count{}, next_flash{}, next_torch{};
    std::uint64_t frame{};
    std::uint32_t rng = 0x79B9D2A5U;
    double now{};
    int team = -1;

    std::span<const video_gl::BlastQuad> collect(BattlefieldLights& lights) {
        if (lights.viewer != team) return {};
        for (const auto& torch : torches) {
            const float age = static_cast<float>((now - torch.start) / .16);
            if (age < 0.f || age >= 1.f || !visible(torch.emitter.x, torch.emitter.y, team)) continue;
            const float fade = (1.f - age) * (1.f - age);
            const Tint glow = torch.repair ? Tint{1.f, .56f, .17f} : Tint{.32f, .71f, 1.f};
            lights.add(torch.origin, 12.f + 4.f * age, glow, .40f * fade);
            lights.add(torch.origin, 3.f, {.91f, .98f, 1.f}, .95f * fade);
        }
        std::size_t count = 0;
        const auto& view = lights.view;
        for (const auto& completion : completions) {
            const auto& [flash, bounds, upgrade] = completion;
            const auto [center, w, h] = bounds;
            const double age = (now - flash.start) / .72;
            if (!flash.duration || age < 0. || age >= 1. || !intersects(center, w, h, view) ||
                !visible(center.x, center.y, team)) continue;
            sweeps[count++] = {center.x - view.x, center.y - view.y, w, h, static_cast<float>(age), 0.f,
                               upgrade ? video_gl::BlastQuad::Upgrade : video_gl::BlastQuad::Construction, 1.f};
        }
        return {sweeps.data(), count};
    }

    float random() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return (rng >> 8U) * (1.f / 16777216.f);
    }

    void weld(const BUILDING& building, const SpriteBounds& bounds) {
        if (spark_count == sparks.size()) return;
        const float dx = std::lerp(-.76f, .76f, random());
        const Point origin = welding_contact(building, bounds, {dx, std::lerp(-.64f, .72f, random())});
        if (!visible(origin.x, origin.y, team)) return;
        torches[next_torch] = {bounds.center, origin, now, building.category == 0};
        next_torch = (next_torch + 1) % torches.size();
        // A single white-hot contact throws a fan of cooling flecks outwards.
        const int count = 2 + static_cast<int>(random() * 3.f);
        for (int i = 0; i < count && spark_count < sparks.size(); ++i) {
            const float vx = 24.f * dx + std::lerp(-39.f, 39.f, (i + random()) / count);
            const float vy = -std::lerp(40.f, 64.f, random());
            const double duration = std::lerp(.25, .45, static_cast<double>(random()));
            sparks[spark_count++] = {bounds.center, origin, {vx, vy}, now, duration};
        }
    }

    void advance(const GRAPH_CLIP_RECT& view, int viewer, double seconds) {
        if (team != viewer) *this = {};
        team = viewer;
        now = seconds;
        ++frame;
        auto* end = sparks.data() + spark_count;
        spark_count = static_cast<std::size_t>(std::remove_if(sparks.data(), end, [&](const WeldingSpark& spark) {
            return now >= spark.start + spark.duration;
        }) - sparks.data());

        for (const auto* building = building_head(); building; building = building->next) {
            auto& state = tracked[building];
            const int category = building->category;
            if (!state.frame || state.id != building->id)
                state = {building->id, category, frame, now};
            const int previous = state.last_category;
            state.last_category = category;
            state.frame = frame;

            const bool working = welding(*building);
            const bool completed = category == 0 && building->hp > 0 &&
                (constructing(previous) || upgrading(previous));
            if (!building->type || (!working && !completed)) continue;
            const auto bounds = building_bounds(*building);
            const auto [center, w, h] = bounds;
            if (!visible(center.x, center.y, team)) continue;

            if (completed) {
                const float radius = 2.f * std::max(w, h);
                const auto light = upgrading(previous) ? Light{center, radius, .55f, .92f, 1.f, .55f}
                                                        : Light{center, radius, 1.f, .92f, .72f, .55f};
                completions[next_flash] = {{light, now, .35}, painted_building_bounds(*building, bounds),
                                           upgrading(previous)};
                next_flash = (next_flash + 1) % completions.size();
            }
            constexpr float margin = 32.f;
            if (working && now >= state.next_weld &&
                center.x + w + margin > view.x && center.x - w - margin < view.x + view.width &&
                center.y + h + margin > view.y && center.y - h - margin < view.y + view.height) {
                weld(*building, bounds);
                state.next_weld = now + std::lerp(.18, .32, static_cast<double>(random()));
            }
        }
        std::erase_if(tracked, [&](const auto& entry) { return entry.second.frame != frame; });
    }
};

Assembly assembly;

bool spring_overlay(const OVERLAY& overlay) {
    if (overlay.type < 0 || static_cast<std::size_t>(overlay.type) >= std::size(overlay_types()) ||
        overlay.hidden || overlay.pending_delete)
        return false;
    const std::string_view name = overlay_types()[overlay.type].lookup_name;
    return name == "water1" || name == "water2" || name == "water3";
}

std::span<const video_gl::LightQuad> collect_lights(int team, int world_x, int world_y, int width, int height,
                                                   double now, float darkness) {
    std::size_t count = 0;
    const auto emit = [&](const Light& light, float intensity, bool strict = false, float depth = 0.f) {
        const float x = light.origin.x - world_x, y = light.origin.y - world_y;
        if (x + light.radius <= 0.f || x - light.radius >= width ||
            y + light.radius <= 0.f || y - light.radius >= height ||
            !visible(light.origin.x, light.origin.y, team)) return;
        auto& quad = light_quads[count++];
        quad = {x, y, light.radius, light.r, light.g, light.b, intensity, strict};
        quad.sprite_depth = depth;
    };
    const auto draw_pulse = [&](const LightPulse& pulse, bool cooling = false) {
        if (pulse.viewer >= 0 && pulse.viewer != team) return;
        const double age = now - pulse.start;
        const float intensity = cooling && age >= 0. && age < pulse.duration
            ? pulse.light.intensity * static_cast<float>(1. - age / pulse.duration) : pulse.intensity_at(now);
        if (intensity > 0.f)
            emit(pulse.light, intensity, pulse.viewer >= 0, cooling ? video_gl::ground_depth : source_depth(pulse.source));
    };
    // Reserve room for moving glows without allowing them to replace blast pulses.
    constexpr auto blast_limit = light_capacity - projectile_capacity;
    for (std::size_t i = 0; i < blast_pulse_capacity && count < blast_limit; ++i)
        draw_pulse(pulses[(next_pulse + blast_pulse_capacity - 1 - i) % blast_pulse_capacity]);
    for (std::size_t i = 0; i < cooling_pulse_capacity && count < blast_limit; ++i)
        draw_pulse(pulses[blast_pulse_capacity + i], true);

    const auto limit = count + projectile_capacity;
    for (const auto* projectile = projectile_head_storage; projectile && count < limit; projectile = projectile->next) {
        if (!projectile->animation.type || !projectile->element ||
            !Sortdisp_CheckOn(projectile->element) || !has_travel_time(*projectile)) continue;
        const auto* element = projectile->element;
        if (!visible(static_cast<float>(element->x), static_cast<float>(element->y), team)) continue;
        const auto [x, y] = motion::position(element);
        if (x < world_x || x >= world_x + width || y < world_y || y >= world_y + height) continue;
        const auto glow = projectile_glow(name_view(projectile->type->name), name_view(projectile->animation.type->name));
        if (glow) {
            const auto [radius, r, g, b, intensity] = *glow;
            emit({{static_cast<float>(x), static_cast<float>(y)}, radius, r, g, b, intensity}, intensity);
        }
    }

    // Completion flashes only use slots left over after combat lights.
    if (assembly.team == team) {
        for (std::size_t i = 0; i < completion_capacity && count < light_capacity; ++i) {
            const auto& flash = assembly.completions[(assembly.next_flash + completion_capacity - 1 - i) %
                                                     completion_capacity].flash;
            const float intensity = flash.intensity_at(assembly.now);
            if (intensity > 0.f) emit(flash.light, intensity);
        }
    }
    for (std::size_t i = blast_pulse_capacity + cooling_pulse_capacity;
         i < pulses.size() && count < light_capacity; ++i)
        draw_pulse(pulses[i]);
    // Keep the existing light budget and give buildings and weapon effects first claim.
    for (std::size_t i = 0; i < vehicle_flashes.size() && count < light_capacity; ++i)
        draw_pulse(vehicle_flashes[(next_vehicle_flash + vehicle_flashes.size() - 1 - i) % vehicle_flashes.size()]);
    for (std::size_t i = 0; i < vehicle_embers.size() && count < light_capacity; ++i)
        draw_pulse(vehicle_embers[i], true);
    // Keep the firefly budget separate from gameplay flashes and projectile glows.
    if (mote_viewer == team) {
        const float strength = .12f + .62f * darkness;
        for (const auto& mote : std::span(mote_glows).first(mote_count))
            emit(mote, mote.intensity * strength, true);
    }
    return {light_quads.data(), count};
}

// Shared palette only: muzzle flashes still use the weapon's original tint.
std::optional<ProjectileGlow> shot_light_style(std::string_view anim_name) {
    const auto has_prefix = [&](std::initializer_list<std::string_view> prefixes) {
        return std::ranges::any_of(prefixes, [&](auto prefix) { return starts_with_ascii(anim_name, prefix); });
    };
    if (has_prefix({"eomispr", "eofarpr", "eorgnpr", "eochfpr", "eorfgpr"})) return std::nullopt;
    if (starts_with_ascii(anim_name, "eoiarpr")) return ProjectileGlow{34.f, 1.f, .52f, .16f, .22f};
    if (has_prefix({"eolaspr", "eoorbpr"})) return ProjectileGlow{30.f, 1.f, .42f, .22f, .24f};
    if (has_prefix({"eoplspr", "eoncnpr", "eoskypr"})) return ProjectileGlow{34.f, 1.f, .68f, .25f, .26f};
    if (has_prefix({"eotacpr", "eolgtpr", "eothnpr"}) ||
        same_name(anim_name, "twint_animation"))
        return ProjectileGlow{32.f, .30f, .78f, 1.f, .25f};
    return std::nullopt;
}

} // namespace

std::optional<ProjectileGlow> projectile_glow(std::string_view weapon_name, std::string_view anim_name) {
    if (suppress_in_flight(weapon_name, anim_name)) return std::nullopt;
    return shot_light_style(anim_name);
}

TrailKind projectile_trail(std::string_view weapon_name, std::string_view anim_name) {
    if (suppress_in_flight(weapon_name, anim_name)) return TrailKind::None;
    if (starts_with_ascii(anim_name, "eofarpr") || starts_with_ascii(anim_name, "eomispr")) return TrailKind::Smoke;
    if (starts_with_ascii(anim_name, "eoiarpr")) return TrailKind::FierySmoke;
    return shot_light_style(anim_name) ? TrailKind::Energy : TrailKind::Tracer;
}

std::optional<SmokePose> smoke_pose(const SmokePuff& puff, double now) {
    const double age = now - puff.start;
    if (age < 0. || age >= puff.duration) return std::nullopt;
    const float seconds = static_cast<float>(age);
    const float t = static_cast<float>(age / puff.duration);
    // Let the initial flash read before the plume builds, then keep the soft tail.
    const float ramp = std::clamp((seconds - .15f) / .35f, 0.f, 1.f);
    const float fade_in = ramp * ramp * (3.f - 2.f * ramp);
    return SmokePose{{puff.origin.x + puff.velocity.x * seconds, puff.origin.y + puff.velocity.y * seconds},
                     std::lerp(puff.initial_radius, puff.final_radius, t), puff.peak * fade_in * (1.f - t) * (1.f - t)};
}

std::optional<WeldingSparkPose> welding_spark_pose(const WeldingSpark& spark, double now) {
    const double age = now - spark.start;
    if (age < 0. || age >= spark.duration) return std::nullopt;
    const float seconds = static_cast<float>(age);
    const float t = static_cast<float>(age / spark.duration);
    const Point center{spark.origin.x + spark.velocity.x * seconds,
                       spark.origin.y + (spark.velocity.y + 130.f * seconds) * seconds};
    const float heat = std::min(t * 2.f, 1.f), ember = std::max(0.f, 2.f * t - 1.f);
    return WeldingSparkPose{center, std::lerp(255.f, 214.f, ember), std::lerp(250.f, 136.f, heat),
                           std::lerp(186.f, 44.f, heat), (1.f - t) * (1.f - t), t < .32f ? 2 : 1};
}

std::span<const WeldingSpark> welding_sparks() {
    if (!::dk::enhanced_visuals) return {};
    return {assembly.sparks.data(), assembly.spark_count};
}

void draw_assembly(TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip, GRAPH_DIRTY_GRID* dirty,
                   int world_origin_x, int world_origin_y, int team, double now) {
    if (!::dk::enhanced_visuals || team < 0 || team >= 9) return;
    assembly.advance({clip.x + world_origin_x, clip.y + world_origin_y, clip.width, clip.height}, team, now);
    const int left = std::max(0, clip.x), top = std::max(0, clip.y);
    const int right = std::min(dest.width, clip.x + clip.width);
    const int bottom = std::min(dest.height, clip.y + clip.height);
    for (const auto& spark : welding_sparks()) {
        const auto pose = welding_spark_pose(spark, now);
        if (!pose || !visible(spark.emitter.x, spark.emitter.y, team) || !visible(spark.origin.x, spark.origin.y, team))
            continue;
        const int x = static_cast<int>(std::lround(pose->center.x)) - world_origin_x;
        const int y = static_cast<int>(std::lround(pose->center.y)) - world_origin_y;
        const auto blend = [&](int base, float light) {
            return static_cast<unsigned>(std::lerp(static_cast<float>(base), light, pose->opacity) * (31.f / 255.f) + .5f);
        };
        bool drawn = false;
        for (int py = std::max(y, top); py < std::min(y + pose->size, bottom); ++py) {
            for (int px = std::max(x, left); px < std::min(x + pose->size, right); ++px) {
                if (!visible(static_cast<float>(px + world_origin_x), static_cast<float>(py + world_origin_y), team)) continue;
                auto& pixel = dest.pixels[py * dest.width + px];
                const auto base = saved_video_palette[pixel];
                pixel = rgb555_palette_indices[rgb555_key(blend(base.red, pose->r), blend(base.green, pose->g),
                                                           blend(base.blue, pose->b))];
                drawn = true;
            }
        }
        if (drawn && dirty) {
            const int l = std::max(x, left), t = std::max(y, top);
            Graph_DirtyGridFill(dirty, l, t, std::min(x + 2, right) - l, std::min(y + 2, bottom) - t, 2);
        }
    }
}

float LightPulse::intensity_at(double now) const {
    const double age = now - start;
    if (age < 0. || age >= duration) return 0.f;
    const float t = static_cast<float>(age / duration);
    // Exponential afterglow with a zero-slope tail at expiration.
    return light.intensity * std::exp(-3.f * t) * (1.f - t) * (1.f - t);
}

std::optional<LightPulse> explosion_light(int size, Point origin, double now) {
    if (size < 24) return std::nullopt;
    const float scale = std::clamp((size - 24) / 104.f, 0.f, 1.f);
    return LightPulse{{origin, std::lerp(42.f, 120.f, scale), 1.f, .58f, .20f,
                       std::lerp(.28f, .52f, scale)}, now, std::lerp(.25, .50, static_cast<double>(scale))};
}

ShakeImpulse blast_shake(float power, Point origin, const GRAPH_CLIP_RECT& view, double now) {
    if (power < .35f || view.width <= 0 || view.height <= 0) return {};
    const float x = (origin.x - (view.x + view.width * .5f)) / (view.width * .5f + 96.f);
    const float y = (origin.y - (view.y + view.height * .5f)) / (view.height * .5f + 96.f);
    const float proximity = std::clamp(1.f - std::max(std::abs(x), std::abs(y)), 0.f, 1.f);
    const float scale = (std::min(power, 1.f) - .35f) / .65f;
    return {std::lerp(.85f, shake_cap, scale) * proximity, now};
}

Point ShakeImpulse::offset_at(double now) const {
    const double age = now - start;
    if (amplitude <= 0.f || age < 0. || age >= shake_duration) return {};
    const float t = static_cast<float>(age / shake_duration);
    const float envelope = amplitude * std::exp(-3.f * t) * (1.f - t);
    const float phase = t * (7.f * std::numbers::pi_v<float>);
    return {envelope * std::sin(phase), .7f * envelope * std::sin(phase * 1.24f)};
}

Point shake_offset(std::span<const ShakeImpulse> impulses, double now) {
    Point total;
    for (const auto& impulse : impulses) {
        const auto offset = impulse.offset_at(now);
        total.x += offset.x;
        total.y += offset.y;
    }
    const float length_squared = total.x * total.x + total.y * total.y;
    if (length_squared > shake_cap * shake_cap) {
        const float scale = shake_cap / std::sqrt(length_squared);
        total.x *= scale;
        total.y *= scale;
    }
    return total;
}

Point presentation_shake() {
    if (!::dk::enhanced_visuals) return {};
    const double now = visual_seconds();
    const auto blast = shake_offset(shakes, now);
    const auto seismic = shock_wave_earthquake.offset(now);
    const float knee = std::min(.20f * shake_cap, std::hypot(seismic.x, seismic.y));
    if (knee == 0.f) return blast;
    Point total{blast.x + seismic.x, blast.y + seismic.y};
    const float length = std::hypot(total.x, total.y);
    if (const float excess = length - (shake_cap - knee); excess > 0.f) {
        // A quadratic knee meets the unchanged region and the cap with continuous slope.
        const float limited = excess >= 2.f * knee ? shake_cap : length - excess * excess / (4.f * knee);
        total.x *= limited / length;
        total.y *= limited / length;
    }
    return total;
}

Biome detect_biome(std::string_view terrain, std::string_view palette) {
    constexpr std::string_view names[]{"snow", "barren", "jungle", "alien"};
    for (const auto source : {terrain, palette}) {
        for (std::size_t i = 0; i < std::size(names); ++i) {
            const auto match = std::search(source.begin(), source.end(), names[i].begin(), names[i].end(),
                [](char c, char lower) { return (c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c) == lower; });
            if (match != source.end()) return static_cast<Biome>(i + 1);
        }
    }
    return Biome::None;
}

void Weather::advance(Biome biome, const GRAPH_CLIP_RECT& view, double now) {
    if (biome == Biome::None || view.width <= 0 || view.height <= 0) {
        biome_ = Biome::None;
        count_ = 0;
        return;
    }
    const auto& style = styles[static_cast<unsigned>(biome)];
    const float left = static_cast<float>(view.x), top = static_cast<float>(view.y);
    const float width = static_cast<float>(view.width), height = static_cast<float>(view.height);
    // Preserve the original minimum on small viewports. Add independent layers
    // on larger maps without reseeding existing particles on window resize.
    const float layers = std::clamp(width * height / (640.f * 480.f), 1.f, 6.f);
    const auto target = std::min(particles_.size(), static_cast<std::size_t>(style.count * layers + .5f));
    if (biome_ != biome) {
        biome_ = biome;
        count_ = 0;
        last_ = now;
    }
    if (count_ < target) {
        for (std::size_t i = count_; i < target; ++i) {
            const auto layer = static_cast<std::uint32_t>(i / style.count);
            const float u = ((i * 7) % style.count + .5f) / style.count + weather_sample(layer * 2);
            const float v = ((i * 13) % style.count + .5f) / style.count + weather_sample(layer * 3);
            const auto seed = static_cast<std::uint32_t>(i) * 8U;
            constexpr float turn = 2.f * std::numbers::pi_v<float>;
            particles_[i] = {
                {left + u * width, top + v * height},
                weather_sample(seed + 1), turn * weather_sample(seed + 2), turn * weather_sample(seed + 3),
                std::lerp(.8f, 2.1f, weather_sample(seed + 4)),
                std::lerp(.45f, .75f, weather_sample(seed + 5)),
                weather_sample(seed + 6), std::lerp(.4f, 1.2f, weather_sample(seed + 7))
            };
        }
    }
    count_ = target;
    const float dt = static_cast<float>(std::clamp(now - last_, 0., .1));
    last_ = now;
    for (std::size_t i = 0; i < count_; ++i) {
        auto& particle = particles_[i];
        auto& [x, y] = particle.position;
        // A camera move can put particles outside the new view without a lifecycle wrap.
        x = wrap(x, left, width);
        y = wrap(y, top, height);
        if (dt == 0.f) continue;

        const float depth = particle.depth, drift = particle.drift;
        const float wind = foliage::wind_at(x, y, now) * style.wind * particle.wind_response;
        const float flutter = static_cast<float>(std::sin(now * particle.flutter_speed + particle.phase));
        const float bob = static_cast<float>(std::sin(now * particle.bob_speed + particle.vertical_phase));
        float dx = style.dx * std::lerp(.65f, 1.35f, drift) + wind;
        float dy = style.dy;
        switch (biome) {
            case Biome::Snow:
                dx += std::lerp(5.f, 13.f, depth) * flutter;
                dy = dy * std::lerp(.6f, 1.25f, depth) + 2.f * bob;
                break;
            case Biome::Barren:
                dx += 4.f * flutter;
                dy += std::lerp(-4.f, 3.f, depth) + 3.f * bob;
                break;
            case Biome::Jungle:
            case Biome::Alien:
                dx += std::lerp(4.f, 10.f, depth) * flutter;
                dy = dy * std::lerp(.65f, 1.2f, depth) + std::lerp(4.f, 7.f, drift) * bob;
                break;
            case Biome::None:
                break;
        }

        const float next_x = x + dx * dt, next_y = y + dy * dt;
        x = wrap(next_x, left, width);
        y = wrap(next_y, top, height);
        if (next_x != x || next_y != y) {
            const float entry = weather_sample(++particle.wraps * 0x9e3779b9U + static_cast<std::uint32_t>(i));
            if (next_y != y) x = wrap(left + entry * width, left, width);
            else y = wrap(top + entry * height, top, height);
        }
    }
}

void notify_explosion_light(int size, int x, int y) {
    if (size < 24) return;
    const Point origin{static_cast<float>(x), static_cast<float>(y)};
    const double now = visual_seconds();
    const auto pulse = explosion_light(size, origin, now);
    if (!pulse) return;
    // Coalesce overlapping volley impacts so grouped tank fire doesn't blow out to white.
    for (std::size_t i = 0; i < blast_pulse_capacity; ++i) {
        auto& existing = pulses[i];
        const float live = existing.intensity_at(now);
        if (live <= 0.f || existing.viewer != pulse->viewer) continue;
        const float dx = existing.light.origin.x - origin.x;
        const float dy = existing.light.origin.y - origin.y;
        if (dx * dx + dy * dy > 56.f * 56.f) continue;
        existing.light.origin = {(existing.light.origin.x + origin.x) * .5f,
                                 (existing.light.origin.y + origin.y) * .5f};
        existing.light.radius = std::max(existing.light.radius, pulse->light.radius);
        existing.light.intensity = std::min(.58f, std::max(live, pulse->light.intensity) + .08f);
        existing.start = now;
        existing.duration = std::max(existing.duration, pulse->duration);
        return;
    }
    add_pulse(*pulse, PulsePriority::Blast);
}

namespace {
bool accepts_battlefield(Point origin) {
    return ::dk::enhanced_visuals && visible(origin.x, origin.y, g_viewing_team);
}

struct BlastRange {
    float low, high;
    float at(float t) const { return std::lerp(low, high, t); }
};

struct DestructionTier {
    float upper, initial_radius;
    BlastRange radius, rise, duration;
    float intensity, ring_start;
    BlastRange ring_radius;
    float ring_duration, ring_intensity;
    BlastRange streaks, foliage_power, foliage_radius;
};

constexpr DestructionTier building_tiers[]{
    {.upper = .15f, .initial_radius = 10.f, .radius = {24.f, 32.f}, .rise = {5.f, 7.f}, .duration = {.48f, .58f},
     .intensity = .85f, .ring_start = 8.f, .ring_radius = {35.f, 50.f}, .ring_duration = .46f, .ring_intensity = .55f,
     .streaks = {5.f, 7.f}, .foliage_power = {.25f, .35f}, .foliage_radius = {120.f, 170.f}},
    {.upper = .40f, .initial_radius = 12.f, .radius = {34.f, 52.f}, .rise = {7.f, 11.f}, .duration = {.62f, .78f},
     .intensity = .93f, .ring_start = 9.f, .ring_radius = {55.f, 95.f}, .ring_duration = .58f, .ring_intensity = .72f,
     .streaks = {8.f, 11.f}, .foliage_power = {.45f, .65f}, .foliage_radius = {200.f, 300.f}},
    {.upper = .75f, .initial_radius = 14.f, .radius = {54.f, 76.f}, .rise = {11.f, 16.f}, .duration = {.80f, 1.f},
     .intensity = 1.f, .ring_start = 10.f, .ring_radius = {100.f, 150.f}, .ring_duration = .68f, .ring_intensity = .90f,
     .streaks = {12.f, 15.f}, .foliage_power = {.68f, .88f}, .foliage_radius = {320.f, 450.f}},
    {.upper = 1.f, .initial_radius = 14.f, .radius = {78.f, 98.f}, .rise = {16.f, 22.f}, .duration = {1.f, 1.25f},
     .intensity = 1.f, .ring_start = 10.f, .ring_radius = {155.f, 200.f}, .ring_duration = .76f, .ring_intensity = 1.f,
     .streaks = {15.f, 18.f}, .foliage_power = {.90f, 1.f}, .foliage_radius = {460.f, 580.f}},
};

constexpr DestructionTier vehicle_tiers[]{
    {.upper = .30f, .initial_radius = 8.f, .radius = {16.f, 26.f}, .rise = {4.f, 6.f}, .duration = {.38f, .50f},
     .intensity = .78f, .ring_start = 0.f, .ring_radius = {}, .ring_duration = 0.f, .ring_intensity = 0.f,
     .streaks = {4.f, 6.f}, .foliage_power = {}, .foliage_radius = {}},
    {.upper = .65f, .initial_radius = 10.f, .radius = {26.f, 38.f}, .rise = {6.f, 10.f}, .duration = {.50f, .65f},
     .intensity = .88f, .ring_start = 8.f, .ring_radius = {36.f, 62.f}, .ring_duration = .32f, .ring_intensity = .48f,
     .streaks = {6.f, 9.f}, .foliage_power = {.18f, .34f}, .foliage_radius = {95.f, 165.f}},
    {.upper = 1.f, .initial_radius = 12.f, .radius = {38.f, 52.f}, .rise = {10.f, 13.f}, .duration = {.65f, .80f},
     .intensity = .95f, .ring_start = 10.f, .ring_radius = {62.f, 92.f}, .ring_duration = .38f, .ring_intensity = .65f,
     .streaks = {9.f, 12.f}, .foliage_power = {.36f, .56f}, .foliage_radius = {165.f, 245.f}},
};

float normalized_scale(float value, float minimum, float range) {
    return std::clamp((value - minimum) / range, 0.f, 1.f);
}

template<std::size_t N>
std::size_t tier_index(const DestructionTier (&tiers)[N], float scale) {
    for (std::size_t i = 0; i < N - 1; ++i)
        if (scale < tiers[i].upper) return i;
    return N - 1;
}

void emit_primary_blast(auto& layer, Point emitter, Point center, const DestructionTier& tier, float t,
                        double now, int viewer, bool ring) {
    if (ring)
        layer.add({emitter, center, now, tier.ring_duration, tier.ring_start, tier.ring_radius.at(t), 0.f, 0.f,
                   tier.ring_intensity, video_gl::BlastQuad::Shockwave, viewer});
    layer.add({emitter, center, now, tier.duration.at(t), tier.initial_radius, tier.radius.at(t), tier.rise.at(t),
               0.f, tier.intensity, video_gl::BlastQuad::Dome, viewer});
}

Point headquarters_foot(const BUILDING& building, const SpriteBounds& bounds, float span) {
    // Fit the fully widened beam to the front of the pad. Match the ellipse
    // just before impact in video_gl.cpp's headquarters_burst shader.
    constexpr float ground_aspect = .44f;
    const float radius = (.075f + .23f) * span;
    // Both layers can reach the front of the pad. Look only under the
    // column so a projecting side wall cannot pull it off the foundation.
    const float x = bounds.center.x;
    std::optional<float> bottom;
    for (const auto* layer : building.overlays) {
        const auto box = sprite_bounds(layer ? layer->element : nullptr);
        if (!box) continue;
        const auto* surface = building_surfaces.get(layer, *box);
        if (!surface) continue;
        const float local_x = x - box->center.x + box->half_width;
        for (const auto& run : surface->runs | std::views::reverse) {
            if (run.right <= local_x - radius || run.left >= local_x + radius) continue;
            const float edge = box->center.y - box->half_height + run.y + 1.f;
            if (!bottom || edge > *bottom) bottom = edge;
            break;
        }
    }
    const float inset = std::min(ground_aspect * radius, bounds.half_height * .5f);
    return {x, bottom.value_or(bounds.center.y + bounds.half_height) - inset};
}

void headquarters_burst(Point emitter, Point center, float span, double now, int viewer) {
    auto& layer = detonations.buildings;
    // The orb lifts from y = .70 on a square quad. The expanding shaft
    // detonates halfway through the shader animation, back at the wreck.
    constexpr double duration = 1.20;
    const double impact = now + duration * .5;
    const Point origin{center.x, center.y - .70f * span};
    layer.add({emitter, origin, now, duration, span, span, 0.f, 0.f, 1.f, video_gl::BlastQuad::Headquarters, viewer});
    layer.add({emitter, center, impact, .52, .23f * span, 1.46f * span, 0.f, 0.f, 1.f,
               video_gl::BlastQuad::Shockwave, viewer});
    add_pulse({{center, span * 1.18f, 1.f, .68f, .28f, .82f}, impact, .44, viewer}, PulsePriority::Blast);
    queue_blast_shake(1.f, static_cast<int>(center.x), static_cast<int>(center.y), impact);
    layer.burst(center, 12, 1.46f * span, 120.f, .52, now + duration * .37, viewer);
    layer.burst(center, 24, 2.75f * span, 136.f, .70, impact, viewer);
}

bool combat_projectile(const WEAPON_TYPE& weapon) {
    return (weapon.kind == 0 || weapon.kind == 1) &&
           (weapon.offense.base > 0 || weapon.alternate_damage > 0) && !excluded_weapon(name_view(weapon.name));
}

void ability_pulse(Point center, Tint color, float radius, float intensity, double duration, double now) {
    add_pulse({{center, radius, color[0], color[1], color[2], intensity}, now, duration, g_viewing_team},
              PulsePriority::Blast);
}

void emp_effect(Point center, float arc_radius, double arc_duration) {
    if (!accepts_battlefield(center)) return;
    const double now = visual_seconds();
#ifndef DARKREIGN_PORTMASTER
    interference = {center, now, .65, .85f, 1.f, g_viewing_team};
#endif
    ability_pulse(center, electric, 25.f, .42f, .22, now);
    battlefield.ring({center, electric, now, .46, 6.f, 53.f, .46f, 2.2f, g_viewing_team});
    abilities.arc(center, arc_radius, now, arc_duration);
}
} // namespace

void notify_building_destroyed(const BUILDING& building) {
    if (!::dk::enhanced_visuals || !building.type) return;
    const auto bounds = building_sprite_bounds(building);
    if (!bounds || !accepts_battlefield(bounds->center)) return;
    const auto [emitter, w, h] = *bounds;
    const auto& type = *building.type;
    const auto* footprint = type.footprint;
    const float area = footprint ? static_cast<float>(footprint->width) * footprint->height : 1.f;
    const float size_t = .5f * (normalized_scale(2.f * std::max(w, h), 24.f, 108.f) +
                               normalized_scale(area, 1.f, 15.f));
    const float tier_t = .5f * (normalized_scale(static_cast<float>(type.max_hp), 150.f, 1850.f) +
                               normalized_scale(static_cast<float>(type.cost), 150.f, 2350.f));
    const float scale = std::clamp(.55f * size_t + .45f * tier_t, 0.f, 1.f);
    // SetSpyType(HQ) follows both factions through upgrades. Visibility
    // stays tied to the building even if the front of the pad is in fog.
    const bool headquarters = type.spy_effect == 1;
    const float span = headquarters ? std::lerp(119.f, 164.f, scale) : 0.f;
    const Point center = headquarters ? headquarters_foot(building, *bounds, span) : emitter;
    const auto index = tier_index(building_tiers, scale);
    const auto& tier = building_tiers[index];
    const float low = index ? building_tiers[index - 1].upper : 0.f;
    const float t = normalized_scale(scale, low, tier.upper - low);
    const double now = visual_seconds();
    const int viewer = g_viewing_team;
    const float radius = tier.radius.at(t), rise = tier.rise.at(t);
    const double duration = tier.duration.at(t);
#ifndef DARKREIGN_PORTMASTER
    if (index == 3) interference = {center, now, .85, .95f, 0.f, viewer};
#endif
    const auto name = name_view(type.name);
    const bool wall = starts_with_ascii(name, "smallwall") || starts_with_ascii(name, "largewall") ||
                      starts_with_ascii(name, "wall");
    auto& layer = detonations.buildings;
    emit_primary_blast(layer, emitter, center, tier, t, now, viewer, index != 0 || !wall);
    layer.add({emitter, {center.x, center.y - std::max(7.f, h * .55f)}, now, 3.5,
               radius * .44f, radius * .67f, rise * .75f, 0.f,
               std::lerp(.72f, 1.f, scale), video_gl::BlastQuad::HeatHaze, viewer});
    if (scale >= .30f) {
        const float body_y = (emitter.y + center.y) * .5f;
        layer.add({emitter, {center.x - .42f * w, body_y + .22f * h}, now + .08, duration * .83,
                   10.f, radius * .67f, rise * .75f, 0.f, .84f, video_gl::BlastQuad::Dome, viewer});
        if (index == 3 || (index == 2 && t >= .5f))
            layer.add({emitter, {center.x + .46f * w, body_y - .30f * h}, now + .17, duration * .75,
                       9.f, radius * .57f, rise * .65f, 0.f, .78f, video_gl::BlastQuad::Dome, viewer});
    }
    ability_pulse(center, {1.f, .84f, .54f}, radius * 1.22f, std::lerp(.32f, .75f, scale),
                  std::lerp(.28, .55, static_cast<double>(scale)), now);
    if (index >= 2)
        add_pulse({{emitter, std::lerp(16.f, 47.f, scale), 1.f, .29f, .10f, .19f}, now, index == 3 ? 3.5 : 2.4, viewer},
                  PulsePriority::Cooling);
    const int smoke_count = index < 2 ? 1 : index == 3 && t >= .45f ? 3 : 2;
    for (int i = 0; i < smoke_count; ++i)
        damage_smoke(emitter, std::lerp(7.f, 24.f, scale), std::lerp(.26f, .42f, scale),
                     now + .28 + i * .23, viewer, i, std::lerp(1.2, 3.2, static_cast<double>(scale)));
    layer.burst(center, static_cast<int>(std::lround(tier.streaks.at(t))), std::lerp(58.f, 155.f, scale),
                std::lerp(22.f, 43.f, scale), std::lerp(.43, .86, static_cast<double>(scale)), now, viewer);
    if (headquarters) headquarters_burst(emitter, center, span, now + .02, viewer);
    wildlife::notify_heavy_blast(static_cast<int>(center.x), static_cast<int>(center.y),
                                 tier.foliage_power.at(t), tier.foliage_radius.at(t), index == 3);
}

void notify_unit_destroyed(const UNIT& unit) {
    if (!::dk::enhanced_visuals || !unit.type || (unit.type->flags & 0x400U) || unit.type->mass < 5) return;
    const auto [center, w, h] = sprite_bounds(unit_element(unit)).value_or(
        SpriteBounds{{static_cast<float>(unit.pixel_x), static_cast<float>(unit.pixel_y)}, 10.f, 10.f});
    if (!accepts_battlefield(center)) return;
    const auto& type = *unit.type;
    const float size_t = normalized_scale(2.f * std::max(w, h), 20.f, 48.f);
    const float tier_t = .5f * (normalized_scale(static_cast<float>(type.max_hp), 100.f, 1100.f) +
                               normalized_scale(static_cast<float>(type.material_cost), 200.f, 1800.f));
    const float scale = std::clamp(.45f * size_t + .55f * tier_t, 0.f, 1.f);
    const auto index = tier_index(vehicle_tiers, scale);
    const auto& tier = vehicle_tiers[index];
    const float low = index ? vehicle_tiers[index - 1].upper : 0.f;
    const float t = normalized_scale(scale, low, tier.upper - low);
    const double now = visual_seconds();
    const int viewer = g_viewing_team;
    if (!Units_IsFlyUnit(&unit) && !Units_IsTunnelUnit(&unit))
        battlefield.scorches.imprint({center.x, center.y + std::min(h * .5f, 6.f)},
                                     std::lerp(14.f, 30.f, scale), now, viewer);
    auto& layer = detonations.vehicles;
    emit_primary_blast(layer, center, center, tier, t, now, viewer, index != 0);
    if (index == 2) {
        layer.add({center, {center.x + .35f * w, center.y - .35f * h}, now + .07, tier.duration.at(t) * .79,
                   8.f, tier.radius.at(t) * .62f, tier.rise.at(t) * .70f, 0.f, .78f, video_gl::BlastQuad::Dome, viewer});
        vehicle_embers[next_vehicle_ember++ % vehicle_embers.size()] =
            {{center, 18.f + 8.f * t, 1.f, .29f, .10f, .12f}, now, 1.6, viewer};
    }

    constexpr BlastRange light_radii[]{{24.f, 34.f}, {34.f, 52.f}, {52.f, 70.f}};
    constexpr BlastRange light_levels[]{{.32f, .42f}, {.42f, .55f}, {.55f, .65f}};
    constexpr double light_durations[]{.28, .35, .42};
    vehicle_flashes[next_vehicle_flash++ % vehicle_flashes.size()] =
        {{center, light_radii[index].at(t), 1.f, .78f, .49f, light_levels[index].at(t)},
         now, light_durations[index], viewer};

    constexpr float smoke_opacity[]{.22f, .30f, .34f};
    constexpr double smoke_durations[]{.90, 1.4, 1.9};
    const int smoke_count = index == 2 && t >= .5f ? 2 : 1;
    for (int i = 0; i < smoke_count; ++i)
        damage_smoke(center, std::lerp(4.f, 12.f, scale), smoke_opacity[index],
                     now + .13 + i * .18, viewer, i, smoke_durations[index], true);
    layer.burst(center, static_cast<int>(std::lround(tier.streaks.at(t))), std::lerp(46.f, 110.f, scale),
                std::lerp(22.f, 34.f, scale), std::lerp(.32, .62, static_cast<double>(scale)), now, viewer);
    if (index != 0)
        wildlife::notify_heavy_blast(static_cast<int>(center.x), static_cast<int>(center.y),
                                     tier.foliage_power.at(t), tier.foliage_radius.at(t), index == 2);
}

void notify_support(const UNIT& unit, bool boosted) {
    if (!::dk::enhanced_visuals || !unit.type || unit.hp <= 0) return;
    const auto bounds = sprite_bounds(visible_unit_element(unit, g_viewing_team), true);
    if (!bounds || !accepts_battlefield(bounds->center)) return;
    using Quad = video_gl::BlastQuad;
    abilities.start_support(unit, boosted ? Quad::Boost : (unit.type->flags & 0x400U) ? Quad::Heal : Quad::Repair,
                            visual_seconds());
}

void notify_transfer(const UNIT& unit, const BUILDING& building, int resource, bool unloading) {
    if (!::dk::enhanced_visuals || unit.team != g_viewing_team ||
        (resource != 0 && resource != 1)) return;
    const auto truck = sprite_bounds(visible_unit_element(unit, g_viewing_team), true);
    const auto dock = building_sprite_bounds(building, true);
    if (!truck || !dock || !accepts_battlefield(truck->center) || !accepts_battlefield(dock->center)) return;
    const double now = visual_seconds();
    for (const auto& other : battlefield.transfers)
        if (other.viewer == g_viewing_team && other.unit_id == unit.id && other.resource == resource &&
            other.unloading == unloading && now - other.start < .29) return;
    const auto [x, y] = truck->center;
    const Point bay{std::lerp(x, dock->center.x, .68f), std::lerp(y, dock->center.y, .68f)};
    if (!visible_segment(truck->center, bay, g_viewing_team)) return;
    auto& transfer = battlefield.transfers[battlefield.next_transfer];
    transfer = {truck->center, bay, now, g_viewing_team, unit.id, resource, unloading,
                std::clamp(.65f * truck->half_width, 7.f, 13.f)};
    if (!unloading) std::swap(transfer.from, transfer.to);
    battlefield.next_transfer = (battlefield.next_transfer + 1) % battlefield.transfers.size();
}

void notify_muzzle(float x, float y, const WEAPON_TYPE& weapon, const DISPLAY_ELEMENT* source) {
    const Point origin{x, y};
    if (!accepts_battlefield(origin) || !combat_projectile(weapon)) return;
    const auto anim = weapon.animation ? name_view(weapon.animation->name) : std::string_view{};
    const auto glow = shot_light_style(anim);
    const auto color = glow ? Tint{glow->r, glow->g, glow->b} : Tint{1.f, .69f, .35f};
    const double now = visual_seconds();
    const LightPulse flash{{origin, 10.f, color[0], color[1], color[2], .36f}, now, .085, g_viewing_team,
                           source ? SpriteCoverage::root(source) : nullptr};
    add_pulse(flash, PulsePriority::Local);
}

void notify_impact(const PROJECTILE& projectile, bool actor_hit) {
    if (!::dk::enhanced_visuals || !projectile.type || !combat_projectile(*projectile.type)) return;
    const Point impact{projectile.impact_x, projectile.impact_y};
    if (!accepts_battlefield(impact)) return;
    const double now = visual_seconds();
    const int count = 3 + static_cast<unsigned>(projectile.id) % 4;
    const int damage = std::max(projectile.type->offense.base, projectile.type->alternate_damage);
    if (actor_hit) {
        battlefield.sparks(impact, count, 35.f, .26, now, g_viewing_team);
    } else if (water_tile(static_cast<int>(impact.x) / 24, static_cast<int>(impact.y) / 24)) {
        battlefield.splash(impact, count, std::clamp(damage / 120.f, 0.f, 1.f), now, g_viewing_team);
    } else {
        if (damage >= 20)
            battlefield.scorches.imprint(impact, std::min(24.f, 8.f + .10f * damage), now, g_viewing_team);
        const float wind = foliage::wind_at(impact.x, impact.y, now);
        for (int i = 0; i < count; ++i) {
            const float dx = i - (count - 1) * .5f;
            battlefield.dust(impact, {dx * 10.f + wind * 5.f, -4.f - std::abs(dx) * 2.f},
                             now, .32, 2.2f, 4.f, .19f, g_viewing_team);
        }
    }
}

void notify_vortex(float x, float y, std::optional<int> projectile_id) {
    const Point center{x, y};
    if (!accepts_battlefield(center)) return;
    const double now = visual_seconds();
    if (projectile_id) sky_lightning.open_vortex(*projectile_id, g_viewing_team, now);
#ifndef DARKREIGN_PORTMASTER
    interference = {center, now, .95, 1.f, 1.f, g_viewing_team};
#endif
    ability_pulse(center, {.45f, .71f, 1.f}, 83.f, 1.5f, .36, now);
    detonations.buildings.add({center, center, now, .72, 9.f, 112.f, 0.f, 0.f, 1.f,
                               video_gl::BlastQuad::VortexShockwave, g_viewing_team});
    battlefield.sparks(center, 12, 72.f, .48, now, g_viewing_team, true);
    wildlife::notify_heavy_blast(static_cast<int>(x), static_cast<int>(y), .85f, 300.f);
}

void notify_vortex_hit(int projectile_id, const UNIT& unit) {
    if (!::dk::enhanced_visuals || !unit.type || unit.hp <= 0) return;
    const auto box = sprite_bounds(visible_unit_element(unit, g_viewing_team), true);
    if (box && accepts_battlefield(box->center))
        sky_lightning.record_hit(projectile_id, {{&unit, unit.id}, false}, g_viewing_team, visual_seconds());
}

void notify_vortex_hit(int projectile_id, const BUILDING& building) {
    if (!::dk::enhanced_visuals || building.hp <= 0) return;
    const auto box = building_sprite_bounds(building, true);
    if (box && accepts_battlefield(box->center))
        sky_lightning.record_hit(projectile_id, {{&building, building.id}, true}, g_viewing_team, visual_seconds());
}

void notify_phase(const UNIT& unit) {
    if (!::dk::enhanced_visuals) return;
    const auto bounds = sprite_bounds(unit_element(unit));
    if (!bounds || !accepts_battlefield(bounds->center)) return;
    const double now = visual_seconds();
    ability_pulse(bounds->center, electric, 22.f, .65f, .22, now);
    abilities.arc(bounds->center, 36.f, now, .45);
    battlefield.sparks(bounds->center, 4 + static_cast<unsigned>(unit.id) % 3, 32.f, .31, now, g_viewing_team, true);
}

void notify_emp(const UNIT& unit) {
    if (!::dk::enhanced_visuals) return;
    if (const auto bounds = sprite_bounds(unit_element(unit))) emp_effect(bounds->center, 55.f, .55);
}

void notify_power_spike(const BUILDING& building) {
    if (!::dk::enhanced_visuals) return;
    if (const auto bounds = building_sprite_bounds(building)) emp_effect(bounds->center, 63.f, .65);
}

namespace {
void queue_weapon_shockwave(float power, int x, int y, double now) {
    const Point center{static_cast<float>(x), static_cast<float>(y)};
    if (!accepts_battlefield(center)) return;
    detonations.vehicles.add({center, center, now, .58, 8.f, std::lerp(40.f, 100.f, power),
                              0.f, 0.f, power, video_gl::BlastQuad::Shockwave, g_viewing_team});
}

void queue_blast_shake(float power, int x, int y, double now) {
    if (!map_clip_rectangle) return;
    const auto& clip = *map_clip_rectangle;
    const GRAPH_CLIP_RECT view{view_tile_coordinates.x * 24 + view_subtile_offset.x + clip.x,
                               view_tile_coordinates.y * 24 + view_subtile_offset.y + clip.y - 32,
                               clip.width, clip.height};
    const auto impulse = blast_shake(power, {static_cast<float>(x), static_cast<float>(y)}, view, now);
    if (impulse.amplitude > 0.f) {
        shakes[next_shake] = impulse;
        next_shake = (next_shake + 1) % shakes.size();
    }
}
} // namespace

Biome presentation_biome() {
    const auto bounded = [](const auto& text) {
        return std::string_view(text, std::find(std::begin(text), std::end(text), '\0') - std::begin(text));
    };
    if (!active_biome)
        active_biome = detect_biome(bounded(scenario_paths.terrain_directory), bounded(tactics_save_state.map_palette));
    return *active_biome;
}

void draw_treads(TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip, GRAPH_DIRTY_GRID* dirty,
                 int world_origin_x, int world_origin_y, int team, double now) {
    if (!::dk::enhanced_visuals || battlefield.team != team || !map_rows()) return;
    const auto& tracks = battlefield.treads;
    if (!tracks.count) return;
    const auto biome = presentation_biome();
    const double lifetime = biome == Biome::Snow ? 5. : biome == Biome::Jungle ? 2. : 3.5;
    const float contrast = biome == Biome::Snow ? .30f : biome == Biome::Barren ? .26f : .21f;
    const int left = std::max(0, clip.x), right = std::min(dest.width, clip.x + clip.width);
    const int top = std::max(0, clip.y), bottom = std::min(dest.height, clip.y + clip.height);
    const GRAPH_CLIP_RECT view{left + world_origin_x, top + world_origin_y, right - left, bottom - top};
    for (std::size_t i = 0; i < tracks.count; ++i) {
        const auto& mark = tracks.marks[(tracks.next + tracks.marks.size() - 1 - i) % tracks.marks.size()];
        const double age = now - mark.start;
        if (age >= lifetime) break;
        if (age < 0. || !intersects(mark.center, mark.gauge + 2.f, view) ||
            !visible(mark.center.x, mark.center.y, team)) continue;
        const float fade = 1.f - static_cast<float>(age / lifetime);
        const float shade = (1.f - contrast * fade) * (31.f / 255.f);
        const auto channel = [shade](unsigned c) { return static_cast<unsigned>(c * shade + .5f); };
        // Most pairs lie inside one tile. Recheck terrain and visibility only when crossing a tile edge.
        int tile_x = -1, tile_y = -1;
        bool dry = false;
        for (const int side : {-1, 1}) {
            int previous_x = -1, previous_y = -1;
            for (int tooth = -1; tooth <= 1; ++tooth) {
                const float offset = side * mark.gauge + tooth;
                const int wx = static_cast<int>(std::round(mark.center.x + mark.normal.x * offset));
                const int wy = static_cast<int>(std::round(mark.center.y + mark.normal.y * offset));
                const int x = wx - world_origin_x, y = wy - world_origin_y;
                if (x < left || x >= right || y < top || y >= bottom || wx < 0 || wy < 0 ||
                    (wx == previous_x && wy == previous_y)) continue;
                previous_x = wx;
                previous_y = wy;
                if (tile_x != wx / 24 || tile_y != wy / 24) {
                    tile_x = wx / 24;
                    tile_y = wy / 24;
                    dry = visible(static_cast<float>(wx), static_cast<float>(wy), team) && !water_tile(tile_x, tile_y);
                }
                if (!dry) continue;
                auto& pixel = dest.pixels[y * dest.width + x];
                const auto color = saved_video_palette[pixel];
                pixel = rgb555_palette_indices[rgb555_key(channel(color.red), channel(color.green), channel(color.blue))];
                if (dirty) Graph_DirtyGridFill(dirty, x, y, 1, 1, 2);
            }
        }
    }
}

void draw_weather(TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip, GRAPH_DIRTY_GRID* dirty,
                  int world_origin_x, int world_origin_y, int team, double now) {
    mote_count = 0;
    mote_viewer = team;
    const auto biome = presentation_biome();
    if (biome == Biome::None) return;
    const int left = std::max(0, clip.x), top = std::max(0, clip.y);
    const int right = std::min(dest.width, clip.x + clip.width);
    const int bottom = std::min(dest.height, clip.y + clip.height);
    weather.advance(biome, {world_origin_x + left, world_origin_y + top, right - left, bottom - top}, now);
    const auto& style = styles[static_cast<unsigned>(biome)];
    const auto point = [&](int x, int y, float alpha) {
        if (x < left || x >= right || y < top || y >= bottom ||
            !visible(static_cast<float>(x + world_origin_x), static_cast<float>(y + world_origin_y), team)) return;
        auto& pixel = dest.pixels[y * dest.width + x];
        const auto color = saved_video_palette[pixel];
        const auto blend = [alpha](int from, int to) {
            return static_cast<unsigned>(std::lerp(static_cast<float>(from), static_cast<float>(to), alpha)
                                         * (31.f / 255.f) + .5f);
        };
        pixel = rgb555_palette_indices[rgb555_key(blend(color.red, style.r), blend(color.green, style.g),
                                                 blend(color.blue, style.b))];
        if (dirty) Graph_DirtyGridFill(dirty, x, y, 1, 1, 2);
    };
    const bool pulsing = biome == Biome::Jungle || biome == Biome::Alien;
    for (const auto& particle : weather.particles()) {
        const int x = static_cast<int>(particle.position.x - world_origin_x);
        const int y = static_cast<int>(particle.position.y - world_origin_y);
        const float pulse = pulsing ? .5f + .5f * static_cast<float>(
            std::sin(now * (1.3 + particle.drift * 1.6) + particle.phase)) : 1.f;
        if (pulse < .12f) continue;
        const float edge = std::min({particle.position.x - (world_origin_x + left),
                                     world_origin_x + right - particle.position.x,
                                     particle.position.y - (world_origin_y + top),
                                     world_origin_y + bottom - particle.position.y});
        const float alpha = style.opacity * pulse * std::lerp(.55f, 1.f, particle.depth) *
                            std::min(1.f, edge / 3.f);
        if (alpha <= 0.f) continue;
        if (pulsing && particle.depth > .52f && pulse > .45f && mote_count < mote_glows.size() &&
            visible(particle.position.x, particle.position.y, team)) {
            const float glow = (pulse - .45f) * alpha * 3.f;
            mote_glows[mote_count++] = {particle.position, 3.f + 5.f * particle.depth,
                                       style.r / 255.f, style.g / 255.f, style.b / 255.f, glow};
        }
        point(x, y, alpha);
        if (particle.depth > .86f) {
            if (biome == Biome::Barren) point(x - 1, y, alpha * .65f);
            else point(x, y + 1, alpha * .65f);
        }
    }
}

void reset() {
    hud::reset();
    pulses = {};
    vehicle_flashes = {};
    vehicle_embers = {};
    shakes = {};
    light_quads = {};
    smoke_puffs = {};
    vehicle_smoke = {};
    smoke_quads = {};
    battlefield = {};
    detonations = {};
    abilities = {};
    sky_lightning.reset();
    shock_wave_earthquake = {};
#ifndef DARKREIGN_PORTMASTER
    daylight_start.reset();
    interference = {};
#endif
    assembly = {};
    building_surfaces = {};
    sprite_coverage = {};
    weather = {};
    mote_count = 0;
    mote_viewer = -1;
    active_biome.reset();
    next_pulse = next_cooling = next_local = next_shake = next_smoke = 0;
    next_vehicle_flash = next_vehicle_ember = next_vehicle_smoke = 0;
}

} // namespace atmosphere

namespace {
void prepare_wildlife(double now) {
    wildlife::nearby_count = 0;
    wildlife::scene().advance(now);
}

GRAPH_CLIP_RECT intersect(const GRAPH_CLIP_RECT& a, const GRAPH_CLIP_RECT& b) {
    const int left = std::max(a.x, b.x), top = std::max(a.y, b.y);
    return {left, top, std::min(a.x + a.width, b.x + b.width) - left,
                       std::min(a.y + a.height, b.y + b.height) - top};
}

struct ArgbTarget {
    std::uint32_t* pixels;
    const std::uint8_t* indexed;
    const std::uint8_t* snapshot;
    int width, pitch, snapshot_pitch;
    GRAPH_CLIP_RECT clip;

    struct Row {
        std::uint32_t* pixels;
        const std::uint8_t* indexed;
        const std::uint8_t* snapshot;
        int snapshot_x;

        bool is_world(int x) const { return indexed[x] == snapshot[x - snapshot_x]; }
    };

    Row row(int y) const {
        return {pixels + static_cast<std::size_t>(y) * width, indexed + static_cast<std::size_t>(y) * pitch,
                snapshot + static_cast<std::size_t>(y - clip.y) * snapshot_pitch, clip.x};
    }
};

std::uint32_t pack_rgb(std::uint32_t source, unsigned r, unsigned g, unsigned b) {
    return (source & 0xFF000000U) | (r << 16U) | (g << 8U) | b;
}
} // namespace

namespace sky {
namespace {

constexpr double drift_x = 18., drift_y = 7.;
constexpr double sun_dir_x = .8, sun_dir_y = .6;
constexpr double shadow_cast = 48.;

float smooth_range(float low, float high, float value) {
    const float t = std::clamp((value - low) / (high - low), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

} // namespace

float cloud_density(double world_x, double world_y, double seconds) {
    const double x = world_x - drift_x * seconds, y = world_y - drift_y * seconds;
    const float broad = perlin(x / 240. + 53.8, y / 240. - 19.4);
    const float detail = perlin(x / 110. - 37.2, y / 110. + 71.6);
    return 1.15f * (broad + .35f * detail);
}

float sample(double world_x, double world_y, double seconds) {
    // Project the shadow down and right from its cloud.
    const double x = world_x - shadow_cast * sun_dir_x, y = world_y - shadow_cast * sun_dir_y;
    return smooth_range(.06f, .34f, cloud_density(x, y, seconds));
}

} // namespace sky

namespace mist {
namespace {

bool contains(Region region, int x, int y) {
    return x >= region.x && y >= region.y && x < region.x + region.width && y < region.y + region.height;
}

Amount interpolate(Amount a, Amount b, float t) {
    return {std::lerp(a.dim, b.dim, t), std::lerp(a.shroud, b.shroud, t)};
}

float cloud(int x, int y, double t) {
    const float broad = perlin((x - 6 * t) / 132, (y - 2 * t) / 132);
    const float fine = perlin((x - 10 * t) / 61 + 17.4, (y - 3 * t) / 61 - 9.2);
    return std::clamp(1.45f * (broad + .35f * fine), -1.f, 1.f);
}

using Clock = std::chrono::steady_clock;
struct RenderState {
    FadeGrid fog;
    Clock::time_point last{};
    double seconds{};
    int team = -1;
};
RenderState state;

} // namespace

void FadeGrid::update(int map_width, int map_height, Region region, std::span<const std::uint8_t> targets, float dt) {
    if (map_width != width_ || map_height != height_) {
        width_ = map_width;
        height_ = map_height;
        amounts_.resize(static_cast<std::size_t>(width_) * height_);
        sampled_ = {};
    }
    const float alpha = 1.f - std::exp(-std::clamp(dt, 0.f, .1f) / .11f);
    for (int y = 0; y < region.height; ++y) {
        for (int x = 0; x < region.width; ++x) {
            const auto code = targets[y * region.width + x];
            const Amount target{code == 1 ? 1.f : 0.f, code == 2 ? 1.f : 0.f};
            const int mx = region.x + x, my = region.y + y;
            auto& current = amounts_[static_cast<std::size_t>(my) * width_ + mx];
            // Corners newly in view have no recent history. Snap instead of
            // showing stale visibility or fading up from an uninitialized clear value.
            current = contains(sampled_, mx, my) ? interpolate(current, target, alpha) : target;
        }
    }
    sampled_ = region;
}

Amount FadeGrid::at(int x, int y) const {
    if (sampled_.width <= 0 || sampled_.height <= 0) return {};
    // Repeat the last sampled corner at the map edge, as legacy fog does.
    x = std::clamp(x, sampled_.x, sampled_.x + sampled_.width - 1);
    y = std::clamp(y, sampled_.y, sampled_.y + sampled_.height - 1);
    return amounts_[static_cast<std::size_t>(y) * width_ + x];
}

bool FadeGrid::opaque_or_unsampled(int x, int y) const {
    return !contains(sampled_, x, y) || at(x, y).shroud >= .98f;
}

bool shroud_opaque_or_unsampled(int team, int x, int y) {
    return state.team != team || state.fog.opaque_or_unsampled(x, y);
}

void reset() {
    visuals::clear_cache();
    state = {};
}

void capture(const TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip,
            const View& view, int map_width, int map_height, int team, Region region,
            std::span<const std::uint8_t> targets) {
    if (state.team != team) {
        state = {};
        state.team = team;
    }
    const auto now = Clock::now();
    const float dt = state.last == Clock::time_point{} ? 0.f :
        std::clamp(std::chrono::duration<float>(now - state.last).count(), 0.f, .1f);
    state.last = now;
    state.seconds += dt;
    state.fog.update(map_width, map_height, region, targets, dt);
    visuals::capture_world(dest, clip, view, &state.fog, state.seconds);
}

} // namespace mist

namespace visuals {
namespace {

struct SkyFrame {
    GRAPH_CLIP_RECT clip;
    int origin_x, origin_y, map_width, map_height;
    double seconds;
};

struct EnhancedCompositeFrame {
    std::vector<std::uint8_t> world_snapshot;
    GRAPH_CLIP_RECT clip{};
    int pitch{}, height{};
    std::optional<SkyFrame> sky;
    std::array<VortexVisual, video_gl::vortex_lens_capacity> vortices{};
    std::size_t vortex_count{};
    std::array<ShockWaveVisual, atmosphere::shock_wave_visual_capacity> shock_waves{};
    std::size_t shock_wave_count{};
    mist::View view{};
    const mist::FadeGrid* fog{};
    double mist_seconds{};
    int gameplay_team = -1;
    bool active{};
    bool battlefield_sampled{};
};

// Gameplay capture and frame publication run on the window thread.
EnhancedCompositeFrame frame;
std::optional<SkyFrame> next_sky;
int next_gameplay_team = -1;
std::vector<std::uint8_t> ui_mask, fog_texels, terrain_texels;

GRAPH_CLIP_RECT target_clip(int width, int height, int pitch) {
    if (!has_composite_frame() || width <= 0 || height != frame.height || pitch != frame.pitch) return {};
    return intersect(frame.clip, {0, 0, width, height});
}

constexpr int tile_size = 24, unity = 256;
constexpr auto feather = [] {
    std::array<int, unity + 1> amounts{};
    for (int i = 0; i <= unity; ++i) {
        const float t = std::clamp((i / 256.f - .15f) / .55f, 0.f, 1.f);
        amounts[i] = static_cast<int>(t * t * (3.f - 2.f * t) * 256.f + .5f);
    }
    return amounts;
}();

int cell_start(int screen, int origin, int step) {
    const int remainder = (screen + origin) % step;
    return screen - (remainder < 0 ? remainder + step : remainder);
}

void collect_water_and_lights(video_gl::EnhancedOverlay& overlay) {
    const auto [world_x, world_y] = overlay.world_origin;
    const int width = overlay.clip.w, height = overlay.clip.h, team = frame.gameplay_team;
    const int left = (world_x + cell_start(0, world_x, tile_size)) / tile_size - 1;
    const int top = (world_y + cell_start(0, world_y, tile_size)) / tile_size - 1;
    const int right = (world_x + cell_start(width - 1, world_x, tile_size)) / tile_size + 2;
    const int bottom = (world_y + cell_start(height - 1, world_y, tile_size)) / tile_size + 2;
    const int columns = right - left, rows = bottom - top;
    terrain_texels.assign(static_cast<std::size_t>(columns) * rows * 2, 0);
    const auto texel = [&](int x, int y) {
        return terrain_texels.data() + 2 * (static_cast<std::size_t>(y - top) * columns + x - left);
    };
    const auto mark_water = [&](int x, int y) {
        texel(x, y)[0] = 255;
        overlay.water_shimmer = true;
    };

    for (int y = std::max(0, top); y < std::min(bottom, map_height()); ++y) {
        for (int x = std::max(0, left); x < std::min(right, map_width()); ++x) {
            const bool visible = atmosphere::visible(x * 24.f, y * 24.f, team);
            texel(x, y)[1] = visible ? 255 : 0;
            if (!map_rows() || (!visible && (!low_fog_grids[team] || !Fog_Seen(x, y, team)))) continue;
            const auto tile = visible ? Map_TileId(x, y) : Map_SeenTileId(x, y);
            if (atmosphere::water_surface(tile)) mark_water(x, y);
        }
    }

    for (auto* object = overlay_head(); object; object = object->next) {
        const int x = object->tile_x, y = object->tile_y;
        if (x < left || x >= right || y < top || y >= bottom || !atmosphere::spring_overlay(*object)) continue;
        const atmosphere::Point origin{x * 24.f + 12.f, y * 24.f + 12.f};
        if (!atmosphere::visible(origin.x, origin.y, team)) continue;
        mark_water(x, y);
    }
    overlay.terrain = terrain_texels.data();
    overlay.water_width = columns;
    overlay.water_height = rows;
    overlay.water_origin = {left * tile_size - world_x, top * tile_size - world_y};
    const double now = visual_seconds();
    const GRAPH_CLIP_RECT view{world_x, world_y, width, height};
    const auto vortices = std::span(frame.vortices).first(frame.vortex_count);
    if (!frame.battlefield_sampled) {
        atmosphere::battlefield.advance(view, team, now);
        const auto waves = std::span(frame.shock_waves).first(frame.shock_wave_count);
        atmosphere::sky_lightning.advance(vortices, view, team, now);
        atmosphere::shock_wave_earthquake.advance(waves, view, team, now);
        frame.battlefield_sampled = true;
    }
    float darkness = 0.f;
#ifndef DARKREIGN_PORTMASTER
    darkness = overlay.ambient_tint.darkness;
#endif
    overlay.lights = atmosphere::collect_lights(team, world_x, world_y, width, height, now, darkness);
    overlay.ambient = atmosphere::ambient_details(view, team, overlay.biome, overlay.cloud_seconds, darkness);
    overlay.scorches = atmosphere::battlefield.scorches.collect(view, team, now);
    atmosphere::shock_wave_earthquake.collect(overlay, view, now);
    overlay.smoke = atmosphere::collect_smoke(team, world_x, world_y, width, height, now);
    auto lights = atmosphere::battlefield.collect(view, team, now);
    overlay.blasts = atmosphere::detonations.collect(view, team, now);
    overlay.wreckage = atmosphere::detonations.collect_wreckage(overlay.blasts);
    overlay.abilities = atmosphere::abilities.collect(view, team, now, vortices, atmosphere::assembly.collect(lights));
    overlay.vortex_lightning = atmosphere::sky_lightning.collect(lights, now);
#ifndef DARKREIGN_PORTMASTER
    overlay.screen_pulse = atmosphere::interference.collect(view, team, now);
    atmosphere::actor_lighting.collect(overlay, lights);
#endif
    overlay.battlefield = lights.quads.first(lights.count);
    overlay.trails = atmosphere::trails.collect(team, world_x, world_y,
                                               atmosphere::detonations.collect_debris(view, team, now));
}

template<int Step>
class NoiseGrid {
public:
    template<class Sample>
    void build(const GRAPH_CLIP_RECT& clip, int origin_x, int origin_y, Sample sample) {
        left_ = cell_start(clip.x, origin_x, Step);
        top_ = cell_start(clip.y, origin_y, Step);
        columns_ = (clip.x + clip.width - 1 - left_) / Step + 2;
        const int rows = (clip.y + clip.height - 1 - top_) / Step + 2;
        values_.resize(static_cast<std::size_t>(columns_) * rows);
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < columns_; ++x)
                values_[static_cast<std::size_t>(y) * columns_ + x] =
                    static_cast<std::uint16_t>(sample(left_ + origin_x + x * Step, top_ + origin_y + y * Step));
    }

    int at(int x, int y) const {
        x -= left_;
        y -= top_;
        const auto* tl = values_.data() + static_cast<std::size_t>(y / Step) * columns_ + x / Step;
        const int u = x % Step, v = y % Step;
        const int a = tl[0] * (Step - u) + tl[1] * u;
        const int b = tl[columns_] * (Step - u) + tl[columns_ + 1] * u;
        return (a * (Step - v) + b * v + Step * Step / 2) / (Step * Step);
    }

    bool any(const GRAPH_CLIP_RECT& area) const {
        const int first = (area.x - left_) / Step, last = (area.x + area.width - 1 - left_) / Step + 1;
        const int top = (area.y - top_) / Step, bottom = (area.y + area.height - 1 - top_) / Step + 1;
        for (int y = top; y <= bottom; ++y)
            for (int x = first; x <= last; ++x)
                if (values_[static_cast<std::size_t>(y) * columns_ + x]) return true;
        return false;
    }

private:
    std::vector<std::uint16_t> values_;
    int left_{}, top_{}, columns_{};
};

struct FogAmount {
    int dim{}, shroud{};
};

FogAmount interpolate(FogAmount a, FogAmount b, int fraction) {
    const auto mix = [fraction](int lo, int hi) {
        return (lo * (tile_size - fraction) + hi * fraction + tile_size / 2) / tile_size;
    };
    return {mix(a.dim, b.dim), mix(a.shroud, b.shroud)};
}

unsigned mist_dark(int noise) { return static_cast<unsigned>(9 + (noise - 128) * 5 / 256); }

std::uint32_t opaque_shroud(int noise) {
    const unsigned dark = mist_dark(noise);
    return pack_rgb(0xFF000000U, dark - 2, dark, dark + 4);
}

std::uint32_t shade(std::uint32_t source, int shadow, int dim, int shroud, int noise) {
    const int light = unity - ((dim * (156 - (noise - 128) * 18 / 128) + 128) >> 8);
    const auto scale = [shadow, light](int loss) {
        return (light * (unity - ((shadow * loss + 128) >> 8)) + 128) >> 8;
    };
    const int rg = scale(92), blue = scale(77);
    const auto channel = [shroud](unsigned value, int intensity, int tint, unsigned dark) {
        const unsigned lit = ((value * intensity + 128) >> 8) + tint;
        return (lit * (unity - shroud) + dark * shroud + 128) >> 8;
    };
    const unsigned dark = mist_dark(noise);
    return pack_rgb(source, channel((source >> 16U) & 255U, rg, 0, dark - 2),
                    channel((source >> 8U) & 255U, rg, dim >> 8, dark),
                    channel(source & 255U, blue, dim >> 6, dark + 4));
}

void apply_cpu(const ArgbTarget& target) {
    const auto& clip = target.clip;
    const auto& view = frame.view;
    const int mist_x = view.tiles.x * tile_size - view.screen_x;
    const int mist_y = view.tiles.y * tile_size - view.screen_y;
    GRAPH_CLIP_RECT sky_bounds{};
    if (frame.sky) {
        const auto& sky = *frame.sky;
        sky_bounds = intersect(intersect(clip, sky.clip), {-sky.origin_x, -sky.origin_y, sky.map_width, sky.map_height});
    }
    static NoiseGrid<12> shadows;
    static NoiseGrid<16> wisps;
    bool shadows_ready = false, wisps_ready = false;
    const int first_x = cell_start(clip.x, -view.screen_x, tile_size);
    const int first_y = cell_start(clip.y, -view.screen_y, tile_size);
    for (int y = first_y; y < clip.y + clip.height; y += tile_size) {
        const int row = (y - view.screen_y) / tile_size;
        for (int x = first_x; x < clip.x + clip.width; x += tile_size) {
            const int col = (x - view.screen_x) / tile_size;
            const auto tile = intersect(clip, {x, y, tile_size, tile_size});
            std::array<FogAmount, 4> corners{};
            bool foggy = false, opaque = false;
            if (frame.fog && col >= 0 && col < view.tiles.width && row >= 0 && row < view.tiles.height) {
                opaque = true;
                for (int i = 0; i < 4; ++i) {
                    const auto amount = frame.fog->at(view.tiles.x + col + i % 2, view.tiles.y + row + i / 2);
                    corners[i] = {static_cast<int>(amount.dim * unity + .5f),
                                  static_cast<int>(amount.shroud * unity + .5f)};
                    foggy |= feather[corners[i].dim] > 0 || feather[corners[i].shroud] > 0;
                    opaque &= amount.shroud >= .98f;
                }
            }
            if (foggy && !wisps_ready) {
                wisps.build(clip, mist_x, mist_y, [](int wx, int wy) {
                    return static_cast<int>(mist::cloud(wx, wy, frame.mist_seconds) * 128.f + 128.5f);
                });
                wisps_ready = true;
            }
            if (opaque) {
                // No shadow samples or source color reads are needed for an opaque tile.
                for (int py = tile.y; py < tile.y + tile.height; ++py) {
                    const auto scan = target.row(py);
                    for (int px = tile.x; px < tile.x + tile.width; ++px)
                        if (scan.is_world(px)) scan.pixels[px] = opaque_shroud(wisps.at(px, py));
                }
                continue;
            }

            const auto shadow_area = intersect(tile, sky_bounds);
            bool shadowed = shadow_area.width > 0 && shadow_area.height > 0;
            if (shadowed) {
                if (!shadows_ready) {
                    shadows.build(sky_bounds, frame.sky->origin_x, frame.sky->origin_y, [](int wx, int wy) {
                        return static_cast<int>(sky::sample(wx, wy, frame.sky->seconds) * unity + .5f);
                    });
                    shadows_ready = true;
                }
                shadowed = shadows.any(shadow_area);
            }
            if (!foggy && !shadowed) continue;

            for (int py = tile.y; py < tile.y + tile.height; ++py) {
                const auto a = interpolate(corners[0], corners[2], py - y);
                const auto b = interpolate(corners[1], corners[3], py - y);
                const auto scan = target.row(py);
                const bool clouds_on_row = shadowed && py >= shadow_area.y && py < shadow_area.y + shadow_area.height;
                for (int px = tile.x; px < tile.x + tile.width; ++px) {
                    if (!scan.is_world(px)) continue;
                    const auto amount = interpolate(a, b, px - x);
                    const int dim = feather[amount.dim], shroud = feather[amount.shroud];
                    const int noise = dim || shroud ? wisps.at(px, py) : 128;
                    if (shroud >= 251) {
                        scan.pixels[px] = opaque_shroud(noise);
                        continue;
                    }
                    const int shadow = clouds_on_row && px >= shadow_area.x && px < shadow_area.x + shadow_area.width
                        ? shadows.at(px, py) : 0;
                    if (shadow || dim || shroud) scan.pixels[px] = shade(scan.pixels[px], shadow, dim, shroud, noise);
                }
            }
        }
    }
}

} // namespace

void record_sky(const GRAPH_CLIP_RECT& clip, int origin_x, int origin_y,
                int map_width, int map_height, double seconds) {
    if (!::dk::enhanced_visuals) return;
    next_sky = SkyFrame{clip, origin_x, origin_y, map_width, map_height, seconds};
}

void begin_sprites(const TILE_BITMAP& target, const GRAPH_CLIP_RECT& clip, int team) {
    // Surface effects (including water, rain and the first frame of a
    // seismic strike) need coverage even when there are no live particles.
    atmosphere::sprite_coverage.begin(target, intersect(clip, {0, 0, target.width, target.height}), team);
}

void record_sprite(const DISPLAY_ELEMENT* head, int x, int y, const std::uint8_t* pixels, int width, int height) {
    atmosphere::sprite_coverage.record(head, x, y, pixels, width, height);
}

void record_gameplay(int team) { next_gameplay_team = team; }

bool has_gameplay_frame() { return has_composite_frame() && frame.gameplay_team >= 0; }

void capture_world(const TILE_BITMAP& world, const GRAPH_CLIP_RECT& clip,
                   mist::View view, const mist::FadeGrid* fog, double mist_seconds) {
    if (!::dk::enhanced_visuals) return;
    frame.active = false;
    frame.battlefield_sampled = false;
    frame.sky = next_sky;
    next_sky.reset();
    frame.gameplay_team = std::exchange(next_gameplay_team, -1);
    auto& sprites = atmosphere::sprite_coverage;
    sprites.captured = sprites.matches(world) && sprites.viewer == frame.gameplay_team;
    sprites.target = nullptr;
    frame.vortex_count = frame.gameplay_team >= 0 ? VORTEX_CollectVisuals(frame.vortices) : 0;
    frame.shock_wave_count = frame.gameplay_team >= 0
        ? Swaves_CollectVisuals(frame.shock_waves.data(), frame.shock_waves.size()) : 0;
    const auto bounds = intersect(clip, {0, 0, world.width, world.height});
    if ((!frame.sky && !fog) || bounds.width <= 0 || bounds.height <= 0) return;
    // Lamp positions are local to the composite, which may crop the sprite pass.
    if (sprites.captured) sprites.clip = bounds;
    frame.world_snapshot.resize(static_cast<std::size_t>(bounds.width) * bounds.height);
    for (int row = 0; row < bounds.height; ++row) {
        std::memcpy(frame.world_snapshot.data() + static_cast<std::size_t>(row) * bounds.width,
                    world.pixels + static_cast<std::size_t>(bounds.y + row) * world.width + bounds.x, bounds.width);
    }
    frame.clip = bounds;
    frame.pitch = world.width;
    frame.height = world.height;
    frame.view = view;
    frame.fog = fog;
    frame.mist_seconds = mist_seconds;
    frame.active = true;
    if (frame.sky && frame.gameplay_team >= 0 && frame.gameplay_team < 9) {
        const auto& sky = *frame.sky;
        atmosphere::trails.capture(frame.gameplay_team, sky.seconds,
            {sky.origin_x + bounds.x, sky.origin_y + bounds.y, bounds.width, bounds.height});
    }
}

bool has_composite_frame() { return ::dk::enhanced_visuals && frame.active; }

void discard_frame() {
    frame.active = false;
    frame.sky.reset();
    frame.fog = nullptr;
    next_sky.reset();
    next_gameplay_team = -1;
}

void clear_cache() {
    discard_frame();
    terrain_texels.clear();
    atmosphere::trails = {};
    atmosphere::shock_wave_earthquake = {};
}

video_gl::EnhancedOverlay prepare_overlay(const std::uint8_t* indexed, int width, int height, int pitch) {
    const auto clip = target_clip(width, height, pitch);
    if (clip.width <= 0 || clip.height <= 0) return {};
    ui_mask.resize(static_cast<std::size_t>(clip.width) * clip.height);
    const auto& sprites = atmosphere::sprite_coverage;
    for (int y = 0; y < clip.height; ++y) {
        const auto offset = static_cast<std::size_t>(clip.y + y) * pitch + clip.x;
        const auto* src = indexed + offset;
        const auto* captured = frame.world_snapshot.data() + static_cast<std::size_t>(y) * frame.clip.width;
        auto* mask = ui_mask.data() + static_cast<std::size_t>(y) * clip.width;
        if (sprites.captured) {
            const auto* depth = sprites.pixels.data() + offset;
            for (int x = 0; x < clip.width; ++x) mask[x] = src[x] == captured[x] ? depth[x] : 0;
        } else {
            for (int x = 0; x < clip.width; ++x) mask[x] = src[x] == captured[x] ? 255 : 0;
        }
    }

    video_gl::EnhancedOverlay overlay{};
    overlay.clip = {clip.x, clip.y, clip.width, clip.height};
    overlay.mask = ui_mask.data();
    overlay.airborne_depth = sprites.captured ? sprites.airborne_depth : 0.f;
    overlay.gameplay = frame.gameplay_team >= 0 && frame.gameplay_team < 9;
    if (overlay.gameplay) {
        overlay.biome = atmosphere::presentation_biome();
        overlay.color_grade = true;
    }
    overlay.fog_width = overlay.fog_height = 1;
    static constexpr std::uint8_t clear_fog[]{0, 0};
    overlay.fog = clear_fog;
    if (frame.sky) {
        const auto& sky = *frame.sky;
        const auto cloud_clip = intersect(clip, sky.clip);
        overlay.world_origin = {sky.origin_x + clip.x, sky.origin_y + clip.y};
        overlay.map_size = {sky.map_width, sky.map_height};
        overlay.sky_clip = {cloud_clip.x - clip.x, cloud_clip.y - clip.y, cloud_clip.width, cloud_clip.height};
        overlay.cloud_seconds = sky.seconds;
#ifndef DARKREIGN_PORTMASTER
        overlay.weather_seconds = sky.seconds;
        if (overlay.gameplay) overlay.ambient_tint = atmosphere::ambient_at(sky.seconds);
#endif
        if (overlay.gameplay)
            collect_water_and_lights(overlay);
    }
    if (frame.fog) {
        const auto& view = frame.view;
        const auto& tiles = view.tiles;
        overlay.fog_width = tiles.width + 1;
        overlay.fog_height = tiles.height + 1;
        overlay.fog_origin = {view.screen_x - clip.x, view.screen_y - clip.y};
        overlay.mist_origin = {tiles.x * 24 - overlay.fog_origin.x, tiles.y * 24 - overlay.fog_origin.y};
        overlay.mist_seconds = frame.mist_seconds;
        fog_texels.resize(static_cast<std::size_t>(overlay.fog_width) * overlay.fog_height * 2);
        auto* out = fog_texels.data();
        for (int y = 0; y < overlay.fog_height; ++y) {
            for (int x = 0; x < overlay.fog_width; ++x) {
                const auto amount = frame.fog->at(tiles.x + x, tiles.y + y);
                *out++ = static_cast<std::uint8_t>(amount.dim * 255.f + .5f);
                *out++ = static_cast<std::uint8_t>(amount.shroud * 255.f + .5f);
            }
        }
        overlay.fog = fog_texels.data();
    }
    return overlay;
}

void composite_argb(std::uint32_t* argb, const std::uint8_t* indexed, int width, int height, int pitch) {
    if (pitch == 0) pitch = width;
    const auto clip = target_clip(width, height, pitch);
    if (clip.width <= 0 || clip.height <= 0) return;
    // Keep the captured origin/stride even if the visible frame is narrower than its pitch.
    const auto* snapshot = frame.world_snapshot.data();
    apply_cpu({argb, indexed, snapshot, width, pitch, frame.clip.width, clip});
}

} // namespace visuals

void SetEnhancedVisuals(bool enabled) {
    if (enhanced_visuals == enabled) return;
    mist::reset();
    wildlife::reset();
    atmosphere::reset();
    if (!enabled) motion::clear();
    enhanced_visuals = enabled;
}

} // namespace dk
