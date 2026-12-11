#pragma once

#include "core/dk_structs.h"

namespace dk {

STRATEGY_MAP* Strategy_Map_New(std::uint32_t a, std::uint32_t b, std::uint32_t c);
void Strategy_Map_Delete(STRATEGY_MAP* map);

} // namespace dk
