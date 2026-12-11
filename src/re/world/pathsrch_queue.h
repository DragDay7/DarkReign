#pragma once

#include "core/dk_structs.h"

namespace dk {

void PathsrchUnitQ_Init(PATH_UNIT_QUEUE* queue);
std::int32_t PathsrchUnitQ_Full(const PATH_UNIT_QUEUE* queue);
std::int32_t PathsrchUnitQ_Empty(const PATH_UNIT_QUEUE* queue);
std::int32_t PathsrchUnitQ_Contains(const PATH_UNIT_QUEUE* queue, UNIT* unit);
std::int32_t PathsrchUnitQ_Delete(PATH_UNIT_QUEUE* queue, UNIT* unit);
void PathsrchUnitQ_Put(PATH_UNIT_QUEUE* queue, UNIT* unit);
UNIT* PathsrchUnitQ_Get(PATH_UNIT_QUEUE* queue);

std::int32_t Pathsrch_IsQueued(UNIT* unit);
void Pathsrch_DeleteUnitFromQueue(UNIT* unit);
std::uint8_t Pathsrch_PrepareLine(UNIT* unit);

std::int32_t PQ_Put(PATH_FRONTIER* frontier, std::uint32_t packed_xy);
void Pathsrch_Clobber(PATH_FRONTIER* frontier, std::uint32_t packed_xy);
void PQ_ShiftDown(PATH_FRONTIER* frontier, std::uint32_t index);
std::int32_t PQ_Valid(const PATH_FRONTIER* frontier, std::uint32_t index);

} // namespace dk
