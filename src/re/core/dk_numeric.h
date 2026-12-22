#pragma once

#include <bit>
#include <cfenv>
#include <cstdint>
#include <limits>

namespace dk {

// The legacy CRT truncates to signed 64 bits. These callers consume EAX only.
inline std::int32_t ftol_low_word(double value) {
    constexpr double limit = 0x1p63;
    if (!(value >= -limit && value < limit)) {
        std::feraiseexcept(FE_INVALID);
        return 0;
    }
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(value)));
}

inline bool SimulationFPEnvironment() noexcept {
    static_assert(std::numeric_limits<float>::is_iec559 && std::numeric_limits<float>::digits == 24);
    static_assert(std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits == 53);
    static_assert(std::numeric_limits<char>::is_signed);
    const volatile double a = 1.0 + 0x1p-27, b = 1.0 - 0x1p-27, one = 1.0;
    const volatile double minimum = std::numeric_limits<double>::min(), half = 0.5;
    const volatile float minimum_f = std::numeric_limits<float>::min(), half_f = 0.5f;
    const double sentinel = a * b - one;
    return std::fegetround() == FE_TONEAREST && std::bit_cast<std::uint64_t>(sentinel) == 0 &&
           std::bit_cast<std::uint64_t>(minimum * half) == 0x0008000000000000ull &&
           std::bit_cast<std::uint32_t>(minimum_f * half_f) == 0x00400000u;
}

} // namespace dk
