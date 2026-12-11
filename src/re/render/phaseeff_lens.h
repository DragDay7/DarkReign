#pragma once

#include "core/dk_numeric.h"

#include <cmath>
#include <cstdint>

namespace dk {
inline void PhaseEff_BuildLens(std::uint16_t* output, const std::uint8_t* pixels, int side,
                              unsigned zero_pixel, double radius_ratio, double rounding) {
    const int half = side >> 1;
    const int half_square = half * half;
    const double scaled_radius = half * radius_ratio;
    const volatile double radius = scaled_radius;
    const volatile double cutoff = half_square - scaled_radius * radius;
    std::uint8_t levels[256];
    for (int i = 0; i < 256; ++i) {
        const int adjust = i < 128 ? (128 - i) / 12 : 2 * (128 - i) / 11;
        levels[i] = static_cast<std::uint8_t>(i + adjust) >> 2;
    }

    unsigned index = 0;
    for (int y = -half; y < half; ++y) {
        for (int x = -half; x < half; ++x, ++index) {
            const int distance = x * x + y * y;
            auto offset = static_cast<std::uint16_t>(index);
            if (distance < cutoff) {
                const double depth = std::sqrt(static_cast<double>(half_square - distance));
                const int row = ftol_low_word(y / depth * radius + rounding) + half;
                const int column = ftol_low_word(x / depth * radius + rounding) + half;
                offset = static_cast<std::uint16_t>(row * side + column);
            }
            *output++ = offset;
            // The adjacent bitmap pixel-pointer word supplies index zero.
            const unsigned pixel = pixels[index];
            *output++ = static_cast<std::uint16_t>(pixel ? levels[256U - pixel] : zero_pixel);
        }
    }
}
} // namespace dk
