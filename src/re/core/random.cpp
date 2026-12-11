#include "core/random.h"
#include "core/dk_globals.h"

namespace dk {
namespace {

constexpr std::uint32_t next_seed(std::uint32_t seed) {
    // The dividend wraps to 32 bits before the native unsigned division.
    return (seed * 2273U + 31U) % 0x19981595U;
}

} // namespace

// 0x00494640
std::uint32_t Random_Rand(std::uint32_t seed) {
    return next_seed(seed);
}

// 0x00494670
void Random_NonSyncInit(std::uint32_t seed) {
    random_non_sync_seed() = seed;
}

// 0x00494680
void Random_SyncInit(std::uint32_t seed) {
    random_sync_seed() = seed;
}

// 0x00494690
std::uint32_t Random_Sync(std::uint32_t bound) {
    auto& seed = random_sync_seed();
    seed = next_seed(seed);
    return bound == 0 ? 0 : seed % bound;
}

// 0x004946D0
std::uint32_t Random_NonSync(std::uint32_t bound) {
    auto& seed = random_non_sync_seed();
    seed = next_seed(seed);
    return bound == 0 ? 0 : seed % bound;
}

} // namespace dk
