#include "render/swave.h"
#include "core/dk_data.h"
#include "core/sim_math.h"
#include <cstdio>
#include "core/debug.h"
#include "core/error.h"
#include "save/save_archive.h"
#include "sim/weapon.h"
#include "sim/world_sync.h"

#include "render/anim.h"
#include "render/backbuf.h"
#include "core/dk_globals.h"
#include "render/enhanced_visuals.h"
#include "world/fog.h"
#include "render/graph.h"
#include "render/graph_blit.h"
#include "core/line.h"
#include "world/map.h"
#include "render/pcx.h"
#include "core/random.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>
#include <unordered_map>

#pragma float_control(precise, on, push)
#include "core/dk_numeric.h"
#pragma float_control(pop)

#pragma intrinsic(sqrt)

namespace dk {

struct SHOCK_WAVE {
    SHOCK_WAVE* next;
    SHOCK_WAVE* previous;
    SHOCK_WAVE_NODE* nodes;
    std::uint32_t unused_0x0c;
    double angle;
    std::uint32_t speed, x, y;
    std::int32_t remaining;
    std::uint32_t dx, dy;
    PROJECTILE* projectile;
    std::int16_t spacing;
    std::uint8_t active_nodes, node_count;
};

namespace {

SHOCK_WAVE* head_storage{};
inline auto& head() noexcept { return head_storage; }
SHOCK_WAVE* tail_storage{};
inline auto& tail() noexcept { return tail_storage; }
struct initial_frames_array_layout { int values[16]; };
inline auto& initial_frames() noexcept {
    static auto value = std::bit_cast<initial_frames_array_layout>(original_data::shock_wave_initial_frames);
    return value.values;
}
TILE_BITMAP source_bitmap_storage{};
inline auto& source_bitmap() noexcept { return source_bitmap_storage; }
std::int16_t bitmap_side_storage{};
inline auto& bitmap_side() noexcept { return bitmap_side_storage; }
std::uint8_t* scratch_storage{};
inline auto& scratch() noexcept { return scratch_storage; }
std::uint8_t* frame_maps_storage[16]{};
inline auto& frame_maps() noexcept { return frame_maps_storage; }
inline int& visible_team() noexcept { return ::dk::g_viewing_team; }
inline int& view_x() noexcept { return ::dk::view_pixel_origin.x; }
inline int& view_y() noexcept { return ::dk::view_pixel_origin.y; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }




template<class... Args>
void error(int code, int line, const char* file, const char* message, Args... args) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(code, message, args...);
}

template<class T>
void release(T*& pointer) {
    dk_free(reinterpret_cast<void**>(&pointer));
}

void destroy(SHOCK_WAVE* wave) {
    if (wave->previous) wave->previous->next = wave->next;
    else head() = wave->next;
    if (wave->next) wave->next->previous = wave->previous;
    else tail() = wave->previous;
    ::dk::Projectile_Unlink(wave->projectile);
    ::dk::Projectile_Free(wave->projectile);
    release(wave->nodes);
    release(wave);
}

void load_pcx(TILE_BITMAP* bitmap, int width, int height, const char* name) {
    if (!Pcx_LoadToBitmap(::dk::tactics_save_state.media_directory, name, bitmap, width, height)) {
        error(4, 0x139, original_data::str_005DA074, original_data::str_005DA098, name);
    }
}

int clip_tile(int tile, int size) {
    return std::min(std::max(tile, 0), size - 1);
}

bool is_nan(float value) {
    return (std::bit_cast<std::uint32_t>(value) & 0x7FFFFFFFU) > 0x7F800000U;
}

void set_minimum(float& value, float minimum) {
    // FCOM's C0 is set for both less-than and unordered.
    const float previous = value;
    value = is_nan(previous) || minimum < previous ? previous : minimum;
}

void set_maximum(float& value, float maximum) {
    // This site applies the cap for equal and unordered comparisons as well.
    const float previous = value;
    value = !is_nan(previous) && maximum > previous ? previous : maximum;
}

std::uint32_t fixed(int pixels) {
    return static_cast<std::uint32_t>(pixels) << 8;
}

} // namespace

void world_sync::CollectWaves(std::vector<WaveView>& out) {
    out.clear();
    const SHOCK_WAVE* previous = nullptr;
    for (auto* wave = head(); wave; wave = wave->next) {
        auto& view = out.emplace_back();
        if (wave->previous != previous || !wave->projectile ||
            wave->active_nodes > wave->node_count || (wave->node_count && !wave->nodes))
            return; // Null projectile signals invalid active storage.
        view.projectile = wave->projectile;
        view.speed = wave->speed;
        view.x = wave->x;
        view.y = wave->y;
        view.remaining = wave->remaining;
        view.dx = wave->dx;
        view.dy = wave->dy;
        view.spacing = wave->spacing;
        view.active_nodes = wave->active_nodes;
        view.node_count = wave->node_count;
        for (unsigned i = 0; i < wave->node_count; ++i) {
            const auto& node = wave->nodes[i];
            view.nodes[i] = {node.lane, node.x, node.y};
        }
        previous = wave;
    }
    if (previous != tail()) out.emplace_back();
}

void Swave_LoadPcx(TILE_BITMAP* bitmap, int width, int height, const char* name) {
    load_pcx(bitmap, width, height, name);
}

void Swave_Construct(PROJECTILE* projectile) {
    Anim_SetupAnimIterator(&projectile->animation);
    auto* wave = static_cast<SHOCK_WAVE*>(dk_malloc(sizeof(SHOCK_WAVE)));
    if (!wave) {
        error(3, 0x1EA, original_data::str_005DA118, original_data::str_005DA13C);
        return;
    }
    wave->next = nullptr;
    wave->previous = nullptr;
    wave->projectile = projectile;
    if (tail()) {
        wave->previous = tail();
        tail()->next = wave;
    } else {
        head() = wave;
    }
    tail() = wave;

    const int start_x = ftol_low_word(projectile->impact_x);
    const int start_y = ftol_low_word(projectile->impact_y);
    const int dx = std::bit_cast<int>(static_cast<unsigned>(ftol_low_word(projectile->x))
        - static_cast<unsigned>(start_x));
    const int dy = std::bit_cast<int>(static_cast<unsigned>(ftol_low_word(projectile->y))
        - static_cast<unsigned>(start_y));
    const double half_pi = original_data::shock_wave_half_pi;
    double angle;
    if (!dx) {
        angle = dy < 0 ? original_data::shock_wave_three_half_pi : half_pi;
    } else {
        angle = sim_math::Atan(static_cast<double>(dy) / dx);
        if (dx < 0) angle += original_data::shock_wave_pi;
    }
    const volatile double stored_angle = angle;
    wave->angle = stored_angle;
    wave->active_nodes = 1;
    wave->x = fixed(start_x);
    wave->y = fixed(start_y);

    auto& type = *projectile->type;
    set_minimum(type.travel_limit, original_data::shock_wave_min_radius);
    set_minimum(type.field_64, original_data::shock_wave_min_lifetime);
    set_maximum(type.field_64, original_data::shock_wave_max_lifetime);
    set_minimum(type.field_68, original_data::shock_wave_min_scale);
    set_maximum(type.field_68, original_data::shock_wave_max_scale);
    set_minimum(type.field_6C, original_data::shock_wave_min_scale);
    set_maximum(type.field_6C, original_data::shock_wave_max_scale);

    wave->spacing = static_cast<std::int16_t>(ftol_low_word(type.field_6C));
    wave->remaining = std::bit_cast<int>(fixed(ftol_low_word(type.travel_limit)));
    wave->speed = fixed(ftol_low_word(type.field_64));
    wave->node_count = static_cast<std::uint8_t>(ftol_low_word(type.field_68));
    wave->dx = static_cast<std::uint32_t>(ftol_low_word(sim_math::Cos(stored_angle) * wave->speed));
    wave->dy = static_cast<std::uint32_t>(ftol_low_word(sim_math::Sin(stored_angle) * wave->speed));

    wave->nodes = static_cast<SHOCK_WAVE_NODE*>(dk_malloc(sizeof(SHOCK_WAVE_NODE) * wave->node_count));
    if (!wave->nodes) {
        error(3, 0x1E5, original_data::str_005DA0E8, original_data::str_005DA10C);
        return;
    }
    for (unsigned i = 0; i < wave->node_count; ++i) {
        auto& node = wave->nodes[i];
        const int lane = i & 1U ? -static_cast<int>((i + 1) / 2) : static_cast<int>(i / 2);
        node.lane = static_cast<std::int16_t>(lane);
        const int offset = node.lane * wave->spacing;
        const double across = stored_angle + half_pi;
        node.x = i == 0 ? 0 : fixed(ftol_low_word(sim_math::Cos(across) * offset));
        node.y = fixed(ftol_low_word(sim_math::Sin(across) * offset));
        node.x += wave->x + fixed(static_cast<int>(Random_Sync(7)) - 3);
        node.y += wave->y + fixed(static_cast<int>(Random_Sync(7)) - 3);
        node.frame = static_cast<std::uint16_t>(initial_frames()[(node.lane + (wave->node_count >> 1)) % 16]);
    }
    if (::dk::enhanced_visuals) {
        wildlife::notify_heavy_blast(start_x, start_y, .75f);
        atmosphere::notify_explosion_light(80, start_x, start_y);
    }
}

void Swaves_Init() {
    head() = nullptr;
    tail() = nullptr;
    bitmap_side() = 32;
    for (int frame = 0; frame < 16; ++frame) {
        const int side = bitmap_side();
        auto* map = static_cast<std::uint16_t*>(dk_malloc(side * side * 4U));
        if (!map) {
            ::dk::Debug_Assert(
                0x147, original_data::str_005DA0B4, original_data::str_005DA0AC);
        }

        char filename[64];
        (std::sprintf)(
            filename, original_data::str_005DA0D8, frame + 'a');
        load_pcx(&source_bitmap(), bitmap_side(), bitmap_side(), filename);

        const int folded_frame = frame < 8 ? frame : 15 - frame;
        const int half = bitmap_side() >> 1;
        const int half_square = half * half;
        const double scaled_radius = (folded_frame * original_data::shock_wave_radius_slope
            + original_data::shock_wave_radius_bias) * half;
        const volatile double radius = scaled_radius;
        const volatile double cutoff = half_square - scaled_radius * radius;
        std::uint8_t levels[256];
        for (int i = 0; i < 256; ++i) {
            const int adjust = i < 128 ? (8 - folded_frame) * (128 - i) / 12
                                       : (folded_frame - 9) * (i - 128) / 11;
            levels[i] = static_cast<std::uint8_t>(i + adjust) >> 2;
        }

        unsigned index = 0;
        for (int y = -half; y < half; ++y) {
            for (int x = -half; x < half; ++x, ++index) {
                const int squared = x * x + y * y;
                if (squared < cutoff) {
                    const double depth = std::sqrt(static_cast<double>(half_square - squared));
                    const double rounding = original_data::shock_wave_rounding;
                    const int row = ftol_low_word((y / depth) * radius + rounding) + half;
                    const int column = ftol_low_word((x / depth) * radius + rounding) + half;
                    map[index * 2] = static_cast<std::uint16_t>(row * bitmap_side() + column);
                } else {
                    map[index * 2] = static_cast<std::uint16_t>(index);
                }
                const auto pixel = source_bitmap().pixels[(y + half) * bitmap_side() + x + half];
                // The original indexes backward from the filename slot, just after the lookup.
                map[index * 2 + 1] = pixel ? levels[256 - pixel] : static_cast<std::uint8_t>(filename[0]);
            }
        }
        Graph_BmpDispose(&source_bitmap());
        frame_maps()[frame] = reinterpret_cast<std::uint8_t*>(map);
    }
    const int side = bitmap_side();
    scratch() = static_cast<std::uint8_t*>(dk_malloc(side * side));
    if (!scratch()) error(3, 0x202, original_data::str_005DA144, original_data::str_005DA168);
}

void Swaves_Shutdown() {
    while (head()) destroy(head());
    for (auto& map : frame_maps()) {
        if (map) release(map);
    }
    if (scratch()) release(scratch());
}

void Swaves_Update() {
    for (auto* wave = head(); wave;) {
        auto* next = wave->next;
        if (wave->remaining > 0) {
            wave->remaining = std::bit_cast<int>(static_cast<unsigned>(wave->remaining) - wave->speed);
            wave->x += wave->dx;
            wave->y += wave->dy;
            if (wave->active_nodes < wave->node_count && (timer_cycles() & 1U)) ++wave->active_nodes;
            for (unsigned i = 0; i < wave->node_count; ++i) {
                auto* node = &wave->nodes[i];
                node->x += wave->dx;
                node->y += wave->dy;
                node->frame = static_cast<std::uint16_t>((node->frame + 1U) % 15U);
                if ((timer_cycles() & 1U) && i < wave->active_nodes && swavenode_isactive(wave, node, 0)) {
                    const int x = clip_tile(static_cast<int>((node->x / 24U) >> 8), map_width());
                    const int y = clip_tile(static_cast<int>((node->y / 24U) >> 8), map_height());
                    wave->projectile->impact_x = static_cast<float>(node->x >> 8);
                    wave->projectile->impact_y = static_cast<float>(node->y >> 8);
                    auto* projectile = wave->projectile;
                    ::dk::Weapon_DoDamage(x, y, projectile->type, projectile->team);
                }
            }
        } else {
            destroy(wave);
        }
        wave = next;
    }
}

int swavenode_isactive(SHOCK_WAVE*, const SHOCK_WAVE_NODE* node, int check_fog) {
    const int x = static_cast<int>(node->x >> 8);
    const int y = static_cast<int>(node->y >> 8);
    const auto* cell = Line_GetElement(clip_tile(x / 24, map_width()), clip_tile(y / 24, map_height()),
        original_data::str_005DA050, 0xDA);
    const bool active = (cell->tile_variants & 0x0F) != 0;
    if (check_fog && !Fog_Visible(clip_tile((x + 12) / 24, map_width()),
            clip_tile((y + 12) / 24, map_height()), visible_team())) return 0;
    return active;
}

std::size_t Swaves_CollectVisuals(ShockWaveVisual* output, std::size_t capacity) {
    if (!map_rows() || map_width() <= 0 || map_height() <= 0) return 0;
    std::size_t count = 0;
    for (auto* wave = head(); wave && count < capacity; wave = wave->next) {
        if (!wave->projectile || !wave->nodes) continue;
        auto& visual = output[count++];
        visual.id = wave->projectile->id;
        visual.remaining = wave->remaining;
        visual.center_x = static_cast<float>(wave->x >> 8);
        visual.center_y = static_cast<float>(wave->y >> 8);
        const auto dx = static_cast<float>(std::bit_cast<std::int32_t>(wave->dx));
        const auto dy = static_cast<float>(std::bit_cast<std::int32_t>(wave->dy));
        const float length = std::hypot(dx, dy);
        visual.direction_x = length ? dx / length : 1.f;
        visual.direction_y = length ? dy / length : 0.f;
        visual.node_count = 0;
        for (std::uint8_t i = 0; i < wave->active_nodes && visual.node_count < visual.nodes.size(); ++i) {
            const auto* node = &wave->nodes[i];
            if (swavenode_isactive(wave, node, 0))
                visual.nodes[visual.node_count++] = {static_cast<float>(node->x >> 8), static_cast<float>(node->y >> 8),
                                                    i, node->lane};
        }
    }
    return count;
}

void Swaves_DrawMini(TILE_BITMAP* bitmap) {
    const GRAPH_CLIP_RECT clip{0, 0, bitmap->width, bitmap->height};
    for (auto* wave = head(); wave; wave = wave->next) {
        const double across = wave->angle + original_data::shock_wave_half_pi;
        const int x = static_cast<int>((wave->x / 24U) >> 8);
        const int y = static_cast<int>((wave->y / 24U) >> 8);
        const double one_third = original_data::shock_wave_one_third;
        const int first_x = x + ftol_low_word((std::cos(across) * wave->active_nodes) * one_third);
        const int first_y = y + ftol_low_word((std::sin(across) * wave->active_nodes) * one_third);
        const double reverse = across - original_data::shock_wave_pi;
        const double one = original_data::shock_wave_one;
        const int last_x = x + ftol_low_word((std::cos(reverse) * wave->active_nodes) * one_third + one);
        const int last_y = y + ftol_low_word((std::sin(reverse) * wave->active_nodes) * one_third + one);
        Graph_BmpLine(bitmap, &clip, nullptr, first_x, first_y, last_x, last_y, 24);
    }
}

void Swaves_Draw() {
    const int right = Map_ViewPixelXSize() - 1;
    const int bottom = 32 + Map_ViewPixelYSize() - 1;
    for (auto* wave = head(); wave; wave = wave->next) {
        for (unsigned i = 0; i < wave->active_nodes; ++i) {
            const auto* node = &wave->nodes[i];
            if (!swavenode_isactive(wave, node, 1)) continue;
            const int side = bitmap_side();
            const int half = side / 2;
            const int x = static_cast<int>(node->x >> 8) - half - view_x();
            const int y = static_cast<int>(node->y >> 8) - half - view_y() + 32;
            const unsigned frame = node->frame;
            if (x >= 0 && x + side < right && y >= 32 && y + side < bottom) {
                if (auto* backbuffer = Backbuf_GetBackbuffer()) {
                    blitshift_pitched(backbuffer->pixels, frame_maps()[frame], scratch(), x, y, side, backbuffer->width);
                }
            }
        }
    }
}

bool Swaves_WriteArchive(SaveWriter& writer) {
    std::vector<const SHOCK_WAVE*> waves;
    std::unordered_map<const SHOCK_WAVE*, bool> seen;
    for (auto* wave = head(); wave; wave = wave->next) {
        if (!seen.emplace(wave, true).second || !wave->projectile ||
            wave->active_nodes > wave->node_count || (wave->node_count && !wave->nodes)) return false;
        waves.push_back(wave);
    }
    if (waves.size() > UINT32_MAX) return false;
    writer.write_u32(static_cast<std::uint32_t>(waves.size()));
    for (const auto* wave : waves) {
        writer.write_i32(wave->projectile->id);
        writer.write_f64(wave->angle);
        for (auto value : {wave->speed, wave->x, wave->y}) writer.write_u32(value);
        writer.write_i32(wave->remaining);
        writer.write_u32(wave->dx);
        writer.write_u32(wave->dy);
        writer.write_u16(std::bit_cast<std::uint16_t>(wave->spacing));
        writer.write_u8(wave->active_nodes);
        writer.write_u8(wave->node_count);
        for (unsigned i = 0; i < wave->node_count; ++i) {
            const auto& node = wave->nodes[i];
            writer.write_u32(node.x);
            writer.write_u32(node.y);
            writer.write_u16(node.frame);
            writer.write_u16(std::bit_cast<std::uint16_t>(node.lane));
        }
    }
    return writer.good();
}

bool Swaves_ReadArchive(SaveReader& reader, ShockWaveSaveState& state) {
    const auto count = reader.read_u32();
    if (!reader.good() || count > reader.remaining_bytes() / 40) return false;
    ShockWaveSaveState decoded;
    decoded.waves.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        auto& wave = decoded.waves.emplace_back();
        wave.projectile_id = reader.read_i32();
        wave.angle = reader.read_f64();
        wave.speed = reader.read_u32();
        wave.x = reader.read_u32();
        wave.y = reader.read_u32();
        wave.remaining = reader.read_i32();
        wave.dx = reader.read_u32();
        wave.dy = reader.read_u32();
        wave.spacing = std::bit_cast<std::int16_t>(reader.read_u16());
        wave.active_nodes = reader.read_u8();
        const auto nodes = reader.read_u8();
        if (!reader.good() || wave.active_nodes > nodes || nodes > reader.remaining_bytes() / 12)
            return false;
        wave.nodes.resize(nodes);
        for (auto& node : wave.nodes) {
            node.x = reader.read_u32();
            node.y = reader.read_u32();
            node.frame = reader.read_u16();
            node.lane = std::bit_cast<std::int16_t>(reader.read_u16());
            if (node.frame >= std::size(frame_maps())) return false;
        }
    }
    if (!reader.at_end()) return false;
    state = std::move(decoded);
    return true;
}

void Swaves_ClearArchiveState() {
    while (head()) {
        auto* wave = head();
        head() = wave->next;
        release(wave->nodes);
        release(wave);
    }
    tail() = nullptr;
}

bool Swaves_ApplyArchive(const ShockWaveSaveState& state) {
    std::unordered_map<int, PROJECTILE*> projectiles;
    if (!state.waves.empty()) {
        for (auto* projectile = projectile_head(); projectile; projectile = projectile->next) {
            if (!projectiles.emplace(projectile->id, projectile).second) return false;
        }
    }
    const auto free_wave = [](SHOCK_WAVE* wave) {
        release(wave->nodes);
        release(wave);
    };
    std::vector<std::unique_ptr<SHOCK_WAVE, decltype(free_wave)>> waves;
    waves.reserve(state.waves.size());
    for (const auto& saved : state.waves) {
        const auto projectile = projectiles.find(saved.projectile_id);
        if (projectile == projectiles.end() || saved.nodes.size() > UINT8_MAX ||
            saved.active_nodes > saved.nodes.size()) return false;
        auto* wave = static_cast<SHOCK_WAVE*>(dk_calloc(1, sizeof(SHOCK_WAVE)));
        if (!wave) return false;
        waves.emplace_back(wave, free_wave);
        *wave = {nullptr, nullptr, nullptr, 0, saved.angle, saved.speed, saved.x, saved.y,
                 saved.remaining, saved.dx, saved.dy, projectile->second, saved.spacing,
                 saved.active_nodes, static_cast<std::uint8_t>(saved.nodes.size())};
        if (!saved.nodes.empty()) {
            wave->nodes = static_cast<SHOCK_WAVE_NODE*>(dk_malloc(saved.nodes.size() * sizeof(SHOCK_WAVE_NODE)));
            if (!wave->nodes) return false;
            std::ranges::copy(saved.nodes, wave->nodes);
        }
    }
    Swaves_ClearArchiveState();
    for (auto& record : waves) {
        auto* wave = record.release();
        wave->previous = tail();
        if (tail()) tail()->next = wave;
        else head() = wave;
        tail() = wave;
    }
    return true;
}

} // namespace dk
