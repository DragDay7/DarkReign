#pragma once

#include <cstdint>

namespace dk {

void PLASMA_gen(std::uint8_t* destination, std::int16_t width, std::int16_t height,
    unsigned roughness, std::uint32_t seed);
void PLASMA_recurse(std::int16_t left, std::int16_t top, std::int16_t right, std::int16_t bottom);
void PLASMA_point(std::int16_t x1, std::int16_t y1, std::int16_t x2, std::int16_t y2,
    std::int16_t x, std::int16_t y);

} // namespace dk
