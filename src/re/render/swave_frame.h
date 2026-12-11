#pragma once

#include "core/dk_numeric.h"

#include <cmath>
#include <cstdint>

namespace dk {
inline void Swave_BuildFrame(std::uint16_t* map, const std::uint8_t* pixels, int side, int frame,
                            std::uint8_t zero_pixel, double radius_step, double radius_base, double rounding) {
    const int folded = frame < 8 ? frame : 15 - frame;
    const int half = side >> 1;
    const int half_square = half * half;
    const double scaled_radius = (folded * radius_step + radius_base) * half;
    const volatile double radius = scaled_radius;
    const volatile double cutoff = half_square - scaled_radius * radius;
    std::uint8_t levels[256];
    for (int i = 0; i < 256; ++i) {
        const int adjust = i < 128 ? (8 - folded) * (128 - i) / 12
                                   : (folded - 9) * (i - 128) / 11;
        levels[i] = static_cast<std::uint8_t>(i + adjust) >> 2;
    }

    unsigned index = 0;
    for (int y = -half; y < half; ++y) {
        for (int x = -half; x < half; ++x, ++index) {
            const int squared = x * x + y * y;
            if (squared < cutoff) {
                const double depth = std::sqrt(static_cast<double>(half_square - squared));
                const int row = ftol_low_word((y / depth) * radius + rounding) + half;
                const int column = ftol_low_word((x / depth) * radius + rounding) + half;
                map[index * 2] = static_cast<std::uint16_t>(row * side + column);
            } else {
                map[index * 2] = static_cast<std::uint16_t>(index);
            }
            // The original indexes backward from the filename slot, just after the lookup.
            const auto pixel = pixels[index];
            map[index * 2 + 1] = pixel ? levels[256 - pixel] : zero_pixel;
        }
    }
}
} // namespace dk
