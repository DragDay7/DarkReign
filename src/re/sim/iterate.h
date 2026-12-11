#pragma once

#include "core/dk_structs.h"

namespace dk {

void Iterate_UnitInitAll(ITERATOR* iterator);
void Iterate_UnitInit(ITERATOR* iterator, int team, int relation, int category);
void Iterate_UnitFirst(ITERATOR* iterator);
UNIT* Iterate_UnitNext(ITERATOR* iterator);
void Iterate_UnitInitList(ITERATOR* iterator, const UNIT_LIST* list);
UNIT* Iterate_UnitNextList(ITERATOR* iterator);
void Iterate_UnitInitMapGrid(ITERATOR* iterator, int team, int relation, int category,
                                      int left, int top, int right, int bottom);
void Iterate_UnitFirstMapGrid(ITERATOR* iterator);
UNIT* Iterate_UnitNextMapGrid(ITERATOR* iterator);
void Iterate_BuildInitMapGrid(ITERATOR* iterator, int team, int relation,
                                       int left, int top, int right, int bottom);
void Iterate_BuildFirstMapGrid(ITERATOR* iterator);
BUILDING* Iterate_BuildNextMapGrid(ITERATOR* iterator);
void Iterate_BuildInit(ITERATOR* iterator, int team, int relation);
void Iterate_BuildFirst(ITERATOR* iterator);
BUILDING* Iterate_BuildNext(ITERATOR* iterator);

} // namespace dk
