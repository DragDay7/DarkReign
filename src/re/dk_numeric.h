#pragma once

#include <bit>
#include <cfenv>
#include <cstdint>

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

} // namespace dk
