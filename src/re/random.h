#pragma once

#include <cstdint>

namespace dk {

std::uint32_t Random_Rand(std::uint32_t seed);
void Random_NonSyncInit(std::uint32_t seed);
void Random_SyncInit(std::uint32_t seed);
std::uint32_t Random_Sync(std::uint32_t bound);
std::uint32_t Random_NonSync(std::uint32_t bound);

} // namespace dk
