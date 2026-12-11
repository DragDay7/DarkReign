#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct UNIT;

std::int32_t Pathsrch_UnitCanRunOver(const UNIT* unit, const UNIT* other);
std::int32_t Pathsrch_UnitCanBoard(const UNIT* unit, const UNIT* other);
std::int32_t Pathsrch_UnitAllowedByUnit(UNIT* unit, std::int32_t x, std::int32_t y);
std::int32_t Pathsrch_UnitCanOccupyUnitSpace(UNIT* unit, std::int32_t x, std::int32_t y);
bool path_can_occupy_unit_space(UNIT* unit, std::int32_t x, std::int32_t y);
std::int32_t Pathsrch_UnitAllowedByTerrain(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                                   std::int32_t to_x, std::int32_t to_y);
std::int32_t Pathsrch_UnitAllowed(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                          std::int32_t to_x, std::int32_t to_y);
std::int32_t Pathsrch_CloseEnoughRadius(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                                std::int32_t to_x, std::int32_t to_y);

} // namespace dk
