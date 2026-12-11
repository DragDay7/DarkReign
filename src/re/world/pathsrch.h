#pragma once

#include "platform/dk_platform.h"

namespace dk {

inline void dump_search_queue() {} // The original entry is a no-op.

struct PATH_FRONTIER;
struct PATH_POINT;
struct UNIT;

std::int32_t TRACEDEBUG_WAITFORSPACE();
std::int32_t Pathsrch_Distance(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                         std::int32_t to_x, std::int32_t to_y, float* inverse_speed);
std::int32_t Pathsrch_Heuristic(UNIT* unit, std::int32_t from_x, std::int32_t from_y,
                                          std::int32_t to_x, std::int32_t to_y, std::uint32_t unused);
std::uint32_t Pathsrch_DistanceBetween(const PATH_POINT* first, const PATH_POINT* second);
std::int32_t Pathsrch_SideOfTraceLine(const PATH_POINT* point);
void Pathsrch_CloseCells();
void Pathsrch_InitCells();
void Pathsrch_AdvanceRowMarks();
std::uint32_t Pathsrch_Init(std::int32_t capacity, std::uint32_t unused, std::uint32_t budget);
void Pathsrch_Shutdown();
void Pathsrch_Reset();
std::int32_t Pathsrch_IsSearchReady();
std::int32_t Pathsrch_UnitsInTheWayOfFoundAStarPath();
std::int32_t Pathsrch_TellUnitToMove(UNIT* unit, std::int32_t depth);
void Pathsrch_DebugShow();

} // namespace dk
