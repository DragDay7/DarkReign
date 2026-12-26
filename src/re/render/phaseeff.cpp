#include "render/phaseeff.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/error.h"

#include "render/backbuf.h"
#include "core/dk_numeric.h"
#include "render/enhanced_visuals.h"
#include "render/graph.h"
#include "render/graph_blit.h"
#include "world/map.h"
#include "render/pcx.h"
#include "sim/team.h"

#include <bit>
#include <cmath>

#pragma intrinsic(sqrt)

namespace dk {

struct PHASE_EFFECT {
    int x, y;
    std::uint32_t id;
    int team, large;
    PHASE_EFFECT* next;
};

namespace {

PHASE_EFFECT* effects_storage{};
inline auto& effects() noexcept { return effects_storage; }
std::uint8_t* small_map_storage{};
inline auto& small_map() noexcept { return small_map_storage; }
std::uint8_t* large_map_storage{};
inline auto& large_map() noexcept { return large_map_storage; }
std::uint8_t* scratch_storage{};
inline auto& scratch() noexcept { return scratch_storage; }
std::int16_t large_side_storage{};
inline auto& large_side() noexcept { return large_side_storage; }
std::int16_t small_side_storage{};
inline auto& small_side() noexcept { return small_side_storage; }
inline int& visible_team() noexcept { return ::dk::g_viewing_team; }
inline int& view_x() noexcept { return ::dk::view_pixel_origin.x; }
inline int& view_y() noexcept { return ::dk::view_pixel_origin.y; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


template<class... Args>
void error(int level, int line, const char* file, const char* message, Args... args) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(level, message, args...);
}

template<class T>
void release(T*& pointer) {
    dk_free(reinterpret_cast<void**>(&pointer));
}

void load_pcx(TILE_BITMAP* bitmap, int width, int height, const char* name) {
    if (!Pcx_LoadToBitmap(::dk::tactics_save_state.media_directory, name, bitmap, width, height)) {
        error(0, 0xEE, original_data::str_005EFD60, original_data::str_005EFD88, name);
    }
}

void draw_node(const PHASE_EFFECT* effect) {
    const bool large = effect->large != 0;
    const int side = large ? large_side() : small_side();
    const auto* map = large ? large_map() : small_map();
    const int x = std::bit_cast<int>(static_cast<unsigned>(effect->x) - side / 2 - view_x());
    const int y = std::bit_cast<int>(static_cast<unsigned>(effect->y) - side / 2 - view_y() + 32U);
    if (auto* backbuffer = Backbuf_GetBackbuffer()) {
        blitshiftclip_pitched(backbuffer->pixels, map, scratch(), x, y, side, 0, 32,
            Map_ViewPixelXSize() - 1, 32 + Map_ViewPixelYSize() - 1, backbuffer->width);
    }
}

} // namespace

void PhaseEff_Init() {
    effects() = nullptr;
    small_side() = 32;
    large_side() = 64;
    small_map() = PhaseEff_InitLens(0);
    auto* large = PhaseEff_InitLens(1);
    const int side = large_side();
    large_map() = large;
    scratch() = static_cast<std::uint8_t*>(dk_malloc(static_cast<unsigned>(side * side)));
    if (!scratch()) error(3, 0x2E, original_data::str_005EFC94, original_data::str_005EFCBC);
}

std::uint8_t* PhaseEff_InitLens(int large) {
    const int side = large ? large_side() : small_side();
    const char* name = large ? original_data::str_005EFCE8 : original_data::str_005EFCDC;
    auto* map = static_cast<std::uint16_t*>(dk_malloc(static_cast<unsigned>(side * side) * 4U));
    if (!map) error(3, 0x4B, original_data::str_005EFCF4, original_data::str_005EFD1C);
    auto* output = map;
    TILE_BITMAP bitmap;
    load_pcx(&bitmap, side, side, name);

    const int half = side >> 1;
    const int half_square = half * half;
    const double scaled_radius = half * original_data::phase_effect_radius_factor;
    const volatile double radius = scaled_radius;
    const volatile double cutoff = half_square - scaled_radius * radius;
    std::uint8_t levels[256];
    for (int i = 0; i < 256; ++i) {
        const int adjust = i < 128 ? (128 - i) / 12 : 2 * (128 - i) / 11;
        levels[i] = static_cast<std::uint8_t>(i + adjust) >> 2;
    }
    const double rounding = original_data::phase_effect_rounding;
    unsigned index = 0;
    for (int y = -half; y < half; ++y) {
        for (int x = -half; x < half; ++x, ++index) {
            const int distance = x * x + y * y;
            std::uint16_t offset = static_cast<std::uint16_t>(index);
            if (distance < cutoff) {
                const double depth = std::sqrt(static_cast<double>(half_square - distance));
                const int row = ftol_low_word(y / depth * radius + rounding) + half;
                const int column = ftol_low_word(x / depth * radius + rounding) + half;
                offset = static_cast<std::uint16_t>(row * side + column);
            }
            *output++ = offset;
            const unsigned pixel = bitmap.pixels[(y + half) * side + x + half];
            // The native lookup uses (&bitmap - pixel) in bytes. Pixel zero
            // reads the low byte of the adjacent bitmap's pixel pointer.
            *output++ = pixel ? levels[256U - pixel]
                : static_cast<std::uint8_t>(reinterpret_cast<std::uintptr_t>(bitmap.pixels) & 0xFFU);
        }
    }
    Graph_BmpDispose(&bitmap);
    return reinterpret_cast<std::uint8_t*>(map);
}

// 00490C7C is after the prologue, field load, and TEST used by 00490C7F.
void PhaseEff_DrawNode(const PHASE_EFFECT* effect) {
    draw_node(effect);
}

void PhaseEff_Shutdown() {
    while (effects()) {
        auto* next = effects()->next;
        release(effects());
        effects() = next;
    }
    if (scratch()) release(scratch());
    if (small_map()) release(small_map());
    if (large_map()) release(large_map());
}

void PhaseEff_Draw() {
    for (auto* effect = effects(); effect; effect = effect->next) {
        const int local_team = visible_team();
        if (effect->team == local_team || Team_AgreedRelation(effect->team, local_team, 4)) {
            draw_node(effect);
        }
    }
}

void PhaseEff_Add(const UNIT* unit) {
    if (::dk::enhanced_visuals) atmosphere::notify_phase(*unit);
    auto* effect = static_cast<PHASE_EFFECT*>(dk_malloc(sizeof(PHASE_EFFECT)));
    if (!effect) {
        error(3, 0xCA, original_data::str_005EFD2C, original_data::str_005EFD54);
        return;
    }
    effect->next = effects();
    effects() = effect;
    effect->id = static_cast<std::uint32_t>(unit->id);
    effect->team = unit->team;
    effect->large = (unit->type->flags & 0x400U) == 0;
    effect->x = std::bit_cast<int>(static_cast<unsigned>(unit->tile_x) * 24U);
    effect->y = std::bit_cast<int>(static_cast<unsigned>(unit->tile_y) * 24U);
}

void PhaseEff_Delete(std::uint32_t id) {
    auto** slot = &effects();
    while (*slot && (*slot)->id != id) slot = &(*slot)->next;
    if (auto* effect = *slot) {
        *slot = effect->next;
        release(effect);
    }
}

void PhaseEff_LoadPcx(TILE_BITMAP* bitmap, int width, int height, const char* name) {
    load_pcx(bitmap, width, height, name);
}

} // namespace dk
