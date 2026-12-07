#pragma once

#include <cstdint>

namespace dk {

struct UNIT;

std::int32_t Pathsrch_TellNextUnitToMove(UNIT* unit, std::int32_t depth);

} // namespace dk
