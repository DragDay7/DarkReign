#include "render/plasma.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include "core/error.h"
#include "core/tlog.h"

#include "platform/dk_platform.h"

#include <bit>
#include <cmath>
#include <cstring>

#pragma float_control(precise, on, push)
#include "core/dk_numeric.h"
#pragma float_control(pop)

// With /arch:IA32 /fp:fast /Oi this uses FLDLN2/FYL2X, like the pinned entry.
#pragma intrinsic(log)

namespace dk {
namespace {

std::uint32_t random_seed_storage{};
inline auto& random_seed() noexcept { return random_seed_storage; }
std::int16_t output_width_storage{};
inline auto& output_width() noexcept { return output_width_storage; }
std::uint8_t* plasma_grid_storage{};
inline auto& plasma_grid() noexcept { return plasma_grid_storage; }
std::uint16_t displacement_mask_storage{};
inline auto& displacement_mask() noexcept { return displacement_mask_storage; }
std::int16_t grid_shift_storage{};
inline auto& grid_shift() noexcept { return grid_shift_storage; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }


std::uint32_t random_step() {
    return random_seed() = 2273U * random_seed() + 31U;
}

std::uint8_t& cell(int x, int y) {
    const auto row = static_cast<std::uint32_t>(y) << (static_cast<unsigned>(grid_shift()) & 31U);
    return plasma_grid()[std::bit_cast<int>(row + static_cast<unsigned>(x))];
}

std::uint8_t perturb(int average) {
    const auto noise = static_cast<std::uint8_t>(random_step() & displacement_mask());
    const auto half = static_cast<std::uint8_t>(displacement_mask() >> 1);
    const auto value = static_cast<std::uint8_t>(average + noise - half);
    return value < 1 ? 1 : value > 144 ? 144 : value;
}

std::uint8_t midpoint(int x1, int y1, int x2, int y2, int x, int y) {
    auto& output = cell(x, y);
    if (!output) output = perturb((cell(x1, y1) + cell(x2, y2)) >> 1);
    return output;
}

std::uint8_t corner() {
    return static_cast<std::uint8_t>(random_step() % 143U + 1U);
}

} // namespace

void PLASMA_gen(std::uint8_t* destination, std::int16_t width, std::int16_t height,
    unsigned roughness, std::uint32_t seed) {
    const auto clock = &::timeGetTime;
    const auto start = clock();
    output_width() = width;
    random_seed() = seed;

    const int extent = height > width ? height : width;
    const volatile double base = original_data::plasma_log_base;
    const double log_base = std::log(base);
    const volatile double log_extent = std::log(static_cast<double>(extent));
    const auto shift = static_cast<std::int16_t>(ftol_low_word(log_extent / log_base) + 1);
    // The subsequent _CIpow(2, shift) is exactly a power of two over the
    // signed-16-bit extent domain. _ftol preserves this integer.
    const unsigned side = 1U << static_cast<unsigned>(shift);
    const unsigned size = side * side;
    grid_shift() = shift;
    plasma_grid() = static_cast<std::uint8_t*>(dk_malloc(size));
    if (!plasma_grid()) {
        error_file() = original_data::str_005DEB34;
        error_line() = 0x73;
        ::dk::_error(3, original_data::str_005DEB58);
    }
    std::memset(plasma_grid(), 0, size);
    const auto last = static_cast<std::int16_t>(side - 1);
    cell(0, 0) = corner();
    cell(last, 0) = corner();
    cell(0, last) = corner();
    cell(last, last) = corner();
    displacement_mask() = static_cast<std::uint16_t>(0xFFFFU >> (roughness & 31U));
    PLASMA_recurse(0, 0, last, last);
    for (int row = 0; row < height; ++row) {
        std::memcpy(destination, plasma_grid() + row * side, static_cast<unsigned>(width));
        destination += width;
    }
    dk_free(reinterpret_cast<void**>(&plasma_grid()));

    const auto end = clock();
    trace_file() = original_data::str_005DEB64;
    trace_line() = 0x97;
    ::dk::tlog(
        0x1000, original_data::str_005DEB88, width, height, std::bit_cast<int>(end - start));
}

void PLASMA_recurse(std::int16_t left, std::int16_t top, std::int16_t right, std::int16_t bottom) {
    const auto x = static_cast<std::int16_t>((left + right) >> 1);
    const auto y = static_cast<std::int16_t>((top + bottom) >> 1);
    if (x == left && y == top) return;

    const int top_edge = midpoint(left, top, right, top, x, top);
    const int left_edge = midpoint(left, top, left, bottom, left, y);
    const int bottom_edge = midpoint(left, bottom, right, bottom, x, bottom);
    const int right_edge = midpoint(right, top, right, bottom, right, y);
    cell(x, y) = static_cast<std::uint8_t>((top_edge + left_edge + bottom_edge + right_edge) >> 2);

    const auto previous_mask = displacement_mask();
    displacement_mask() >>= 1;
    PLASMA_recurse(left, top, x, y);
    PLASMA_recurse(x, top, right, y);
    PLASMA_recurse(x, y, right, bottom);
    PLASMA_recurse(left, y, x, bottom);
    displacement_mask() = previous_mask;
}

void PLASMA_point(std::int16_t x1, std::int16_t y1, std::int16_t x2, std::int16_t y2,
    std::int16_t x, std::int16_t y) {
    cell(x, y) = perturb((cell(x2, y2) + cell(x1, y1)) >> 1);
}

} // namespace dk
