#pragma once

#include "core/dk_structs.h"

namespace dk {

void Units_FlushUnitIdAvailList();
void Units_ListInit(UNIT_LIST* list);
void Units_ListClose(UNIT_LIST* list);
void Units_ListAdd(UNIT_LIST* list, UNIT* unit, int id, int team);
void Units_ListDelete(UNIT_LIST* list, int id);
int Units_ListRemoveFirst(UNIT_LIST* list, UNIT** unit, int* id);
int Units_ListEmpty(const UNIT_LIST* list);
void Units_ListAppend(UNIT_LIST* list, UNIT* unit, int id);
int Units_ListSize(const UNIT_LIST* list);
int Units_ListAppendList(UNIT_LIST* target, const UNIT_LIST* source);
void Units_ListValidate(UNIT_LIST* list);
void Units_ListValidateTeam(UNIT_LIST* list, int team);
void Units_ListValidateTeamOnMap(UNIT_LIST* list, int team);
UNIT_LIST_NODE* Units_ListFind(const UNIT_LIST* list, int id);
void Units_ListClear(UNIT_LIST* list);
int Units_ListAreSame(const UNIT_LIST* first, const UNIT_LIST* second);
void Units_ListDump(const UNIT_LIST* list);
UNIT* Units_ListGetFirst(const UNIT_LIST* list);
void Units_ListUpdatePtrs(UNIT_LIST* list, int team);

// Units_ListSize at 00453E10 has a three-byte body (mov eax,[ecx]; ret).

} // namespace dk
