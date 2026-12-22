#include "core/geom.h"

#include "core/dk_globals.h"
#include "core/sim_math.h"

#include <bit>
#include <cmath>
#include <cstring>

#pragma intrinsic(sqrt)

namespace dk {
namespace {

constexpr std::uint32_t cosine_index(std::int32_t angle) {
    // SAR first, then the signed division correction and the native mask.
    const auto shifted = angle >> 6;
    return static_cast<std::uint32_t>(shifted / 256) & 0x3FFU;
}

constexpr std::uint32_t sine_index(std::uint32_t index) {
    return (0x100U - index) & 0x3FFU;
}

} // namespace

// 0x00455890
double Geom_VectorMagnitude(const VECTOR2* vector) {
    const double x = vector->x;
    const double y = vector->y;
    return std::sqrt(x * x + y * y);
}

// 0x004558A0
std::uint32_t Geom_VectorToAngle(const VECTOR2* vector) {
    static constexpr double angle_scale = 0x1.45F306DBE5BCDp+21;
    const auto angle = sim_math::Atan2(-static_cast<double>(vector->y), static_cast<double>(vector->x));
    // The native x87 conversion's indefinite integer has zero low bits.
    if (std::isnan(angle)) return 0;
    const auto scaled = static_cast<std::int32_t>(angle * angle_scale);
    return static_cast<std::uint32_t>(scaled) & 0xFFFFFFU;
}

// 0x004558C0
float Geom_Sin(std::int32_t angle) {
    return geom_cosines()[sine_index(cosine_index(angle))];
}

// 0x004558F0
float Geom_Cos(std::int32_t angle) {
    return geom_cosines()[cosine_index(angle)];
}

// 0x00455910
void Geom_SinCos(std::int32_t angle, float* sine, float* cosine) {
    const auto index = cosine_index(angle);
    const auto& table = geom_cosines();
    // The native stores copy raw words, cosine first, including when outputs alias.
    std::memmove(cosine, &table[index], sizeof(float));
    std::memmove(sine, &table[sine_index(index)], sizeof(float));
}

// 0x00455960
std::int32_t Geom_OrientationScale(std::uint32_t angle, std::int32_t count) {
    if (count <= 0) {
        return 0;
    }

    const auto sector = (angle >> 16) & 0xFFU;
    const auto biased = static_cast<std::uint32_t>(count) * sector + 0x80U;
    // IMUL and ADD wrap before CDQ and the native signed division by 256.
    const auto scaled = std::bit_cast<std::int32_t>(biased) / 256;
    return scaled < count ? scaled : scaled - count;
}

} // namespace dk
