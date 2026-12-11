#include "render/effects.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/error.h"
#include "save/save.h"
#include "core/tlog.h"

#include "core/genllist.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace dk {
namespace {

using OffenseRow = TERRAIN_OFFENSE[8];
OffenseRow offenses_storage[18]{};
inline auto& offenses() noexcept { return offenses_storage; }
auto& types() noexcept { return movement_effects.types; }
inline auto& type_count() noexcept { return ::dk::g_mobility_type_count; }
auto& overlay_effects() noexcept { return movement_effects.overlays; }
GLL* build_effects_storage{};
inline auto& build_effects() noexcept { return build_effects_storage; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }


template<class... Args>
void error(int severity, const char* file, int line, const char* message, Args... args) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(severity, message, args...);
}

void init_speed_table() {
    for (int i = 0; i < static_cast<int>(std::size(inverse_speed_rows)); ++i) {
        auto& row = inverse_speed_rows[i];
        row[0] = std::bit_cast<float>(0x4E6E6B28U);
        const auto scale = static_cast<float>(17.0 / (17 - i));
        for (int j = 1; j < static_cast<int>(std::size(row)); ++j) {
            row[j] = static_cast<float>(scale / (j * static_cast<double>(0.01F)) * 64.0);
        }
    }
}

int find_type(const char* name, bool name_first) {
    const auto compare = &::_stricmp;
    for (int i = 0; i < type_count(); ++i) {
        const auto* current = types()[i].name;
        if (!(name_first ? compare(name, current) : compare(current, name))) return i;
    }
    return type_count();
}

OVERLAY_EFFECT* find_overlay(const char* name) {
    auto* list = overlay_effects();
    if (!list) return nullptr;
    const auto compare = &::_stricmp;
    GLL_First(list);
    while (list->count && list->count >= list->position) {
        auto* effect = static_cast<OVERLAY_EFFECT*>(GLL_Get(list));
        if (!compare(static_cast<const char*>(effect->name), name)) return effect;
        GLL_Next(list);
    }
    return nullptr;
}

void clear_overlays() {
    if (!overlay_effects()) return;
    GLL_First(overlay_effects());
    while (overlay_effects()->count) {
        void* allocation = GLL_Remove(overlay_effects());
        auto* entry = static_cast<OVERLAY_EFFECT*>(allocation);
        dk_free(&entry->name);
        dk_free(&entry->cells);
        dk_free(&allocation);
    }
}

void clear_builds() {
    if (!build_effects()) return;
    GLL_First(build_effects());
    while (build_effects()->count) {
        void* allocation = GLL_Remove(build_effects());
        dk_free(&static_cast<BUILD_EFFECT*>(allocation)->bits);
        dk_free(&allocation);
    }
}

int terrain_offense(int terrain, int variant, unsigned* strength) {
    if (terrain >= 18) error(4, original_data::str_005C9198, 0x156, original_data::str_005C91BC, terrain, 17);
    const auto& offense = offenses()[terrain][variant];
    *strength = offense.strength;
    return offense.effect;
}

} // namespace

void Effects_InitInvRelSpeedTable() {
    init_speed_table();
}

void Effects_Init() {
    type_count() = 0;
    overlay_effects() = nullptr;
    build_effects() = nullptr;
    for (auto& row : offenses()) std::fill_n(row, 8, TERRAIN_OFFENSE{-1, 0});
    init_speed_table();
}

EFFECT_TYPE* Effects_Create(const char* name, std::uint8_t passable, std::uint8_t speed) {
    if (type_count() >= 16) return nullptr;
    const auto i = find_type(name, false);
    auto& effect = types()[i];
    effect.index = i;
    std::strncpy(effect.name, name, 63);
    for (auto& row : effect.passable) std::fill_n(row, 8, passable);
    for (auto& row : effect.relative_speed) std::fill_n(row, 8, speed);
    effect.minimum_passable = 255;
    effect.maximum_passable = 0;
    if (i == type_count()) ++type_count();
    return &effect;
}

void Effects_Set(EFFECT_TYPE* effect, int terrain, int variant, std::uint8_t passable, std::uint8_t speed) {
    if (variant == -1) {
        std::fill_n(effect->passable[terrain], 8, passable);
        std::fill_n(effect->relative_speed[terrain], 8, speed);
    } else {
        effect->passable[terrain][variant] = passable;
        effect->relative_speed[terrain][variant] = speed;
    }
    effect->minimum_passable = std::min(effect->minimum_passable, passable);
    effect->maximum_passable = std::max(effect->maximum_passable, passable);
}

EFFECT_TYPE* Effects_FindSymbol(const char* name) {
    const auto i = find_type(name, true);
    return i < type_count() ? &types()[i] : nullptr;
}

void Effects_Shutdown() {
    type_count() = 0;
    if (overlay_effects()) {
        clear_overlays();
        GLL_Destroy(overlay_effects(), nullptr);
        overlay_effects() = nullptr;
    }
    if (build_effects()) {
        clear_builds();
        GLL_Destroy(build_effects(), nullptr);
        build_effects() = nullptr;
    }
}

void Effects_Free() {
    type_count() = 0;
}

void Effects_FreeOvlEffects() {
    clear_overlays();
}

OVERLAY_EFFECT* Effects_AddOvlEffect(const char* name, std::int16_t width, std::int16_t height, void* cells) {
    if (!overlay_effects()) overlay_effects() = GLL_Create();
    else if (auto* current = find_overlay(name)) {
        trace_file() = original_data::str_005C9124;
        trace_line() = 0x106;
        ::dk::tlog(4, original_data::str_005C9148, name);
        dk_free(&current->cells);
        current->width = width;
        current->height = height;
        current->cells = cells;
        return current;
    }
    auto* result = static_cast<OVERLAY_EFFECT*>(dk_malloc(sizeof(OVERLAY_EFFECT)));
    if (!result) error(3, original_data::str_005C9168, 0x113, original_data::str_005C918C);
    *result = {::dk::Debug_ReleaseStrdup(name), width, height, cells};
    GLL_Last(overlay_effects());
    GLL_Add(overlay_effects(), result);
    return result;
}

OVERLAY_EFFECT* Effects_FindOvlEffect(const char* name) {
    return find_overlay(name);
}

void Effects_SetTerrainOffense(int terrain, int variant, std::int16_t effect, std::uint16_t strength) {
    const TERRAIN_OFFENSE value{effect, strength};
    if (variant == -1) std::fill_n(offenses()[terrain], 8, value);
    else offenses()[terrain][variant] = value;
}

int Effects_GetTerrainOffense(int terrain, int variant, unsigned* strength) {
    return terrain_offense(terrain, variant, strength);
}

int Effects_GetEffectOffense(int effect, unsigned* strength) {
    return terrain_offense(16 + effect / 8, effect % 8, strength);
}

void Save_GetEffecttypes() {
    const auto save = &::dk::Save_Block_;
    for (int i = 0; i < type_count(); ++i) save(3, &types()[i], 0x2C, sizeof(EFFECT_TYPE));
}

void Effects_FreeBuildEffects() {
    clear_builds();
}

BUILD_EFFECT* Effects_AddBuildEffects(const OVERLAY_EFFECT* source) {
    if (!build_effects()) build_effects() = GLL_Create();
    auto* result = static_cast<BUILD_EFFECT*>(dk_malloc(sizeof(BUILD_EFFECT)));
    if (!result) error(3, original_data::str_005C91DC, 0x198, original_data::str_005C9200);
    result->width = source->width + 2;
    result->height = source->height + 2;
    const auto pitch = (result->width + 7) / 8;
    const auto size = static_cast<unsigned>(pitch) * static_cast<unsigned>(result->height);
    result->bits = dk_malloc(size);
    if (!result->bits) error(3, original_data::str_005C920C, 0x1A5, original_data::str_005C9230);
    std::memset(result->bits, 0, size);
    result->first_x = result->first_y = result->right = result->bottom = -1;
    result->left = result->width;
    result->top = result->height;
    auto* bits = static_cast<std::uint8_t*>(result->bits);
    auto* cells = static_cast<const std::uint8_t*>(source->cells);
    for (int y = 1; y <= source->height; ++y) {
        for (int x = 1; x <= source->width; ++x, cells += 2) {
            if (*cells == 31) continue;
            if (result->first_x == -1) {
                result->first_x = x;
                result->first_y = y;
            }
            result->left = std::min(result->left, x);
            result->top = std::min(result->top, y);
            result->right = std::max(result->right, x);
            result->bottom = std::max(result->bottom, y);
            for (int by = y - 1; by <= y + 1; ++by) {
                for (int bx = x - 1; bx <= x + 1; ++bx) {
                    bits[by * pitch + bx / 8] |= static_cast<std::uint8_t>(1U << (bx & 7));
                }
            }
        }
    }
    if (result->first_x != -1) {
        --result->left;
        --result->top;
        result->right += 2;
        result->bottom += 2;
    }
    GLL_Last(build_effects());
    GLL_Add(build_effects(), result);
    return result;
}

} // namespace dk
