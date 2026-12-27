#include "render/vortex.h"
#include "render/vortex_spin_clock.h"
#include "core/dk_data.h"
#include "core/error.h"
#include "sim/weapon.h"
#include "sim/world_sync.h"

#include "render/anim.h"
#include "render/backbuf.h"
#include "render/enhanced_visuals.h"
#include "core/dk_globals.h"
#include "audio/gamemsg.h"
#include "core/genllist.h"
#include "render/graph.h"
#include "render/graph_blit.h"
#include "world/map.h"
#include "render/pcx.h"
#include "save/save_archive.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <memory>
#include <unordered_map>

#pragma float_control(precise, on, push)
#include "core/dk_numeric.h"
#pragma float_control(pop)

namespace dk {

struct VORTEX_EFFECT {
    PROJECTILE* projectile;
    int x, y, remaining;
    float rotation, maximum_scale, angle, scale;
};

namespace {

TILE_BITMAP texture_storage{};
VortexSpinClock spin_clock;
inline auto& texture() noexcept { return texture_storage; }
auto& effects() noexcept { return active_vortices; }
inline auto& arrival_message() noexcept { return ::dk::game_message_slots[87]; }
inline auto& attack_message() noexcept { return ::dk::game_message_slots[88]; }
inline int& view_x() noexcept { return ::dk::view_pixel_origin.x; }
inline int& view_y() noexcept { return ::dk::view_pixel_origin.y; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }




int add(int first, int second) {
    return std::bit_cast<int>(static_cast<unsigned>(first) + static_cast<unsigned>(second));
}

int subtract(int first, int second) {
    return std::bit_cast<int>(static_cast<unsigned>(first) - static_cast<unsigned>(second));
}

int multiply(int first, int second) {
    return std::bit_cast<int>(static_cast<unsigned>(first) * static_cast<unsigned>(second));
}

bool is_nan(float value) {
    return (std::bit_cast<std::uint32_t>(value) & 0x7FFFFFFFU) > 0x7F800000U;
}

bool have_effect() {
    auto* list = effects();
    return list->count >= list->position && list->count != 0;
}

int minimize_position(int coordinate) {
    return ftol_low_word((static_cast<double>(coordinate) + original_data::vortex_center)
        * original_data::vortex_tile_reciprocal - original_data::vortex_tile_offset);
}

} // namespace

void world_sync::CollectVortices(std::vector<VortexView>& out) {
    out.clear();
    const auto* list = effects();
    if (!list) return;
    auto* node = list->head;
    for (int i = 0; i < list->count; ++i) {
        const auto* vortex = node ? static_cast<const VORTEX_EFFECT*>(node->data) : nullptr;
        if (!vortex || !vortex->projectile) {
            out.emplace_back();
            return;
        }
        out.push_back({vortex->projectile, vortex->x, vortex->y, vortex->remaining,
                       vortex->maximum_scale, vortex->scale});
        node = node->next;
    }
    if (node || list->count < 0) out.emplace_back();
}

bool VORTEX_WriteArchive(SaveWriter& writer) {
    const auto* list = effects();
    const int count = list ? list->count : 0;
    const int position = list ? list->position : 0;
    if (count < 0 || count == (std::numeric_limits<int>::max)() ||
        position < 0 || position > count + 1) return false;
    writer.write_i32(count);
    writer.write_i32(position);
    int seen{};
    for (auto* node = list ? list->head : nullptr; node; node = node->next) {
        const auto* vortex = static_cast<const VORTEX_EFFECT*>(node->data);
        if (++seen > count || !vortex || !vortex->projectile) return false;
        writer.write_i32(vortex->projectile->id);
        writer.write_i32(vortex->x);
        writer.write_i32(vortex->y);
        writer.write_i32(vortex->remaining);
        writer.write_f32(vortex->rotation);
        writer.write_f32(vortex->maximum_scale);
        writer.write_f32(vortex->angle);
        writer.write_f32(vortex->scale);
    }
    return writer.good() && seen == count;
}

bool VORTEX_ReadArchive(SaveReader& reader, VortexSaveState& state) {
    constexpr auto encoded_entry_bytes = 8U * 4U;
    const auto count = reader.read_i32();
    const auto position = reader.read_i32();
    if (!reader.good() || count < 0 || count == (std::numeric_limits<int>::max)() ||
        position < 0 || position > count + 1 ||
        static_cast<std::size_t>(count) > reader.remaining_bytes() / encoded_entry_bytes) return false;
    VortexSaveState decoded;
    decoded.position = position;
    decoded.entries.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        decoded.entries.push_back({
            reader.read_i32(), reader.read_i32(), reader.read_i32(), reader.read_i32(),
            reader.read_f32(), reader.read_f32(), reader.read_f32(), reader.read_f32()
        });
    }
    if (!reader.at_end()) return false;
    state = std::move(decoded);
    return true;
}

bool VORTEX_ApplyArchive(const VortexSaveState& state) {
    if (state.position < 0 || static_cast<std::size_t>(state.position) > state.entries.size() + 1)
        return false;
    std::unordered_map<std::int32_t, PROJECTILE*> projectiles;
    if (!state.entries.empty()) {
        for (auto* projectile = projectile_head(); projectile; projectile = projectile->next) {
            if (!projectiles.emplace(projectile->id, projectile).second) return false;
        }
    }

    const auto destroy_list = [](GLL* list) { GLL_Destroy(list, VORTEX_free); };
    std::unique_ptr<GLL, decltype(destroy_list)> restored(GLL_Create(), destroy_list);
    if (!restored) return false;
    GLL_NODE* current{};
    for (const auto& entry : state.entries) {
        const auto projectile = projectiles.find(entry.projectile_id);
        if (projectile == projectiles.end()) return false;
        auto* vortex = static_cast<VORTEX_EFFECT*>(dk_malloc(sizeof(VORTEX_EFFECT)));
        if (!vortex) return false;
        *vortex = {projectile->second, entry.x, entry.y, entry.remaining,
                   entry.rotation, entry.maximum_scale, entry.angle, entry.scale};
        GLL_Last(restored.get());
        if (GLL_Add(restored.get(), vortex)) {
            VORTEX_free(vortex);
            return false;
        }
        if (restored->count == state.position) current = restored->tail;
    }
    restored->current = current;
    restored->position = state.position;
    destroy_list(effects());
    effects() = restored.release();
    return true;
}

void VORTEX_ClearArchiveState() {
    spin_clock.reset();
    auto* list = effects();
    if (!list) return;
    while (list->count) {
        GLL_First(list);
        VORTEX_free(GLL_Remove(list));
    }
}

void VORTEX_Init() {
    spin_clock.reset();
    if (!Pcx_LoadToBitmap(::dk::tactics_save_state.media_directory, original_data::str_005ED700, &texture(), 256, 256)) {
        error_file() = original_data::str_005ED70C;
        error_line() = 0x4B;
        ::dk::_error(0, original_data::str_005ED730);
    }
    effects() = GLL_Create();
}

void VORTEX_Done() {
    spin_clock.reset();
    Graph_BmpDispose(&texture());
    GLL_Destroy(effects(), VORTEX_free);
    effects() = nullptr;
}

void VORTEX_free(void* allocation) {
    dk_free(&allocation);
}

int VORTEX_Create(PROJECTILE* projectile) {
    if (::dk::enhanced_visuals) atmosphere::notify_vortex(projectile->x, projectile->y, projectile->id);
    Anim_SetupAnimIterator(&projectile->animation);
    auto* vortex = static_cast<VORTEX_EFFECT*>(dk_malloc(sizeof(VORTEX_EFFECT)));
    vortex->projectile = projectile;
    const float center = original_data::vortex_center;
    vortex->x = ftol_low_word(static_cast<double>(projectile->x) - center);
    vortex->y = ftol_low_word(static_cast<double>(projectile->y) - center);
    vortex->remaining = add(ftol_low_word(projectile->type->field_64), 400);
    vortex->angle = 0;
    vortex->scale = 0.1f;
    const auto angle = (0U - 2U * static_cast<unsigned>(projectile->type->field_70)) & 0x1FFFFFEU;
    vortex->rotation = static_cast<float>(static_cast<double>(angle)
        * original_data::vortex_pi * original_data::vortex_angle_unit);
    const double scale = static_cast<double>(projectile->type->offense.radius)
        * original_data::vortex_speed_factor;
    const float maximum = original_data::vortex_maximum;
    vortex->maximum_scale = maximum > scale ? static_cast<float>(scale) : maximum;
    if (effects()->count == 0) spin_clock.reset();
    return GLL_Insert(effects(), vortex);
}

void VORTEX_UpdateDisplay() {
    if (!effects() || effects()->count == 0) {
        spin_clock.reset();
        return;
    }
    GLL_First(effects());
    const bool paused = ::dk::g_video_state == 4 || ::dk::tactics_run_options.paused;
    const double rotation_steps = spin_clock.advance(VortexSpinClock::Clock::now(), paused);
    while (have_effect()) {
        auto* vortex = static_cast<VORTEX_EFFECT*>(GLL_Get(effects()));
        VORTEX_apply_effect(vortex, static_cast<float>(
            VortexSpinDelta(vortex->rotation, rotation_steps, original_data::vortex_pi)));
        GLL_Next(effects());
    }
}

std::size_t VORTEX_CollectVisuals(std::span<VortexVisual> output) {
    const auto* list = effects();
    if (!list) return 0;
    std::size_t count = 0;
    // Presentation does not change the simulation's list cursor or spin state.
    for (auto* node = list->head; node && count < output.size(); node = node->next) {
        const auto* vortex = static_cast<const VORTEX_EFFECT*>(node->data);
        if (!vortex || vortex->remaining <= 0 || !std::isfinite(vortex->scale) || vortex->scale <= 0.f) continue;
        const float center = original_data::vortex_center;
        output[count++] = {vortex->x + center, vortex->y + center, vortex->scale,
                           vortex->angle, vortex->remaining, vortex->projectile->id};
    }
    return count;
}

void VORTEX_UpdateDamage() {
    GLL_First(effects());
    while (have_effect()) {
        auto* vortex = static_cast<VORTEX_EFFECT*>(GLL_Get(effects()));
        const int remaining = vortex->remaining;
        const float duration = vortex->projectile->type->field_64;
        const double initial = static_cast<double>(duration) + original_data::vortex_duration_bias;
        // The x87 C3 bit is also set for an unordered comparison.
        if (is_nan(duration) || remaining == initial) {
            GameMsg_TriggerStdXY(arrival_message(), vortex->x / 24, vortex->y / 24);
        } else if (remaining == 380) {
            GameMsg_TriggerStdXY(attack_message(), vortex->x / 24, vortex->y / 24);
        }

        const int ticks = vortex->remaining;
        if (ticks > 380) {
            vortex->scale = 0.1f;
        } else if (ticks > 200) {
            const double growth = (static_cast<double>(original_data::vortex_growth_duration) - ticks)
                * original_data::vortex_growth_rate + original_data::vortex_growth_bias;
            const float maximum = vortex->maximum_scale;
            vortex->scale = maximum > growth ? static_cast<float>(growth) : maximum;
        } else if (ticks > 50) {
            vortex->scale = vortex->maximum_scale;
        } else if (ticks > 0) {
            vortex->scale = static_cast<float>(static_cast<double>(ticks)
                * original_data::vortex_shrink_rate * vortex->maximum_scale);
        }
        if (vortex->remaining < 380) VORTEX_damage(vortex);
        vortex->remaining = subtract(vortex->remaining, 1);
        if (!vortex->remaining) {
            GLL_Remove(effects());
            void* allocation = vortex;
            dk_free(&allocation);
        } else {
            GLL_Next(effects());
        }
    }
}

void VORTEX_UpdateMinimap(TILE_BITMAP* bitmap) {
    const GRAPH_CLIP_RECT clip{0, 0, bitmap->width, bitmap->height};
    GLL_First(effects());
    while (have_effect()) {
        const auto* vortex = static_cast<const VORTEX_EFFECT*>(GLL_Get(effects()));
        const int color = vortex->remaining >= 370 ? 26 : 22;
        const int y = minimize_position(vortex->y);
        const int x = minimize_position(vortex->x);
        Graph_BmpFilledBox(bitmap, &clip, nullptr, x, y, 4, 4, color);
        GLL_Next(effects());
    }
}

void VORTEX_damage(VORTEX_EFFECT* vortex) {
    const double radius = static_cast<double>(vortex->scale) * original_data::vortex_radius_factor;
    const int radius_square = ftol_low_word(radius * radius);
    const float center = original_data::vortex_center;
    const int world_x = ftol_low_word(static_cast<double>(vortex->x) + center);
    const int world_y = ftol_low_word(static_cast<double>(vortex->y) + center);
    const int first_x = world_x / 24 - 5;
    const int first_y = world_y / 24 - 5;
    for (int y = first_y; y < first_y + 10; ++y) {
        const int dy = subtract(subtract(world_y, multiply(y, 24)), 12);
        for (int x = first_x; x < first_x + 10; ++x) {
            const int dx = subtract(subtract(world_x, multiply(x, 24)), 12);
            if (x < 1 || x >= map_width() || y < 1 || y >= map_height()) continue;
            if (add(multiply(dy, dy), multiply(dx, dx)) > radius_square) continue;
            auto* projectile = vortex->projectile;
            ::dk::Weapon_DoDamage(x, y, projectile->type, projectile->team,
                                  ::dk::enhanced_visuals ? projectile : nullptr);
        }
    }
}

// Old MSVC fastcall passes the floating argument on the stack, unlike a second
// integer argument. The sole direct caller pushes its bits at 0048CB45.
void VORTEX_apply_effect(VORTEX_EFFECT* vortex, float rotation) {
    const int x = subtract(vortex->x, view_x());
    const int y = add(subtract(vortex->y, view_y()), 32);
    const double angle = vortex->angle;
    const double sine = std::sin(angle);
    const double cosine = std::cos(angle);
    const double scale = vortex->scale;
    const double inverse = original_data::vortex_unit_inverse / scale;
    vortex->angle = static_cast<float>(angle + rotation);

    const double center = original_data::vortex_positive_center;
    const volatile double step_u = inverse * cosine;
    const volatile double step_v = inverse * sine;
    const double left_x = original_data::vortex_negative_center * cosine;
    const double left_y = center * sine;
    const double sum = left_x + left_y;
    const double difference = left_x - left_y;
    const volatile double start_u = sum * inverse + center;
    const volatile double start_v = difference * inverse + center;
    const double sum_scale = sum * scale;
    const double difference_scale = difference * scale;
    const int sum_max = ftol_low_word(center + sum_scale);
    const int diff_max = ftol_low_word(center + difference_scale);
    const int diff_min = ftol_low_word(center - difference_scale);
    const int sum_min = ftol_low_word(center - sum_scale);
    const int lower = std::min(std::min(diff_min, sum_max), std::min(diff_max, sum_min));
    const int upper = std::max(std::max(diff_min, sum_max), std::max(diff_max, sum_min));
    const int view_right = Map_ViewPixelXSize();
    const int view_bottom = 32 + Map_ViewPixelYSize();
    const int left = std::max(lower, std::max(subtract(0, x), 0));
    const int right = std::min(upper, std::min(subtract(view_right, x), 256));
    const int top = std::max(lower, std::max(subtract(32, y), 0));
    const int bottom = std::min(upper, std::min(subtract(view_bottom, y), 256));
    const int screen_top = add(y, top);
    if (add(x, right) < 0 || add(y, bottom) < 32 || add(x, left) >= view_right - 1
            || screen_top >= view_bottom - 1 || right <= left || bottom <= top) return;

    const double fixed_scale = original_data::vortex_fixed_scale;
    const int du = ftol_low_word(step_u * fixed_scale);
    const int dv = ftol_low_word(step_v * fixed_scale);
    const int u = ftol_low_word(start_u * fixed_scale + subtract(0, multiply(top, dv)));
    const int v = ftol_low_word(start_v * fixed_scale + multiply(top, du));
    const auto* source = texture().pixels;
    auto* backbuffer = Backbuf_GetBackbuffer();
    if (!backbuffer) return;
    auto* destination = backbuffer->pixels + add(multiply(backbuffer->width, screen_top), x);
    VORTEX_apply_pitched(destination, source, static_cast<unsigned>(u), static_cast<unsigned>(v),
        static_cast<unsigned>(du), static_cast<unsigned>(dv), top, bottom, left, right, backbuffer->width);
}

} // namespace dk
