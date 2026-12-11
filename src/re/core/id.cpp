#include "core/id.h"
#include "core/dk_globals.h"

#include <bit>

namespace dk {

// 0x0046C160
void Id_Reset() {
    next_id() = 0;
}

// 0x0046C170
std::int32_t Id_New() {
    const auto id = next_id();
    next_id() = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(id) + 1U);
    return id;
}

// 0x0046C190
std::int32_t Id_Claim(std::int32_t id) {
    if (id >= next_id()) {
        next_id() = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(id) + 1U);
    }
    return id;
}

} // namespace dk
