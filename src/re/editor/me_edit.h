#pragma once

#include "menus/mm_instant_ui.h"

namespace dk {
struct ME_EDITOR_PREFIX;
namespace mm_instant { struct String; }

namespace me_edit {
using mm_instant_ui::Mouse;
using mm_instant_ui::Object;

enum class Action { Delete, IncrementTeam, AllBuildings, TeamBuildings, AllUnits, TeamUnits, AllOverlays, Copy, RemoveDuplicates };

template<Action action> int EditEvent(Object*, int event, Mouse*);
template<Action action> int EditMember(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*);
enum EntityList { UnitList, BuildingList, OverlayList };
template<EntityList list> int SelectEntity(Object*, int event, Mouse*);
void ObjectBrushSizeText(mm_instant::String*);
void InitUnitLayer(ME_EDITOR_PREFIX*, void*);
void InitBuildingLayer(ME_EDITOR_PREFIX*, void*);
void InitOverlayLayer(ME_EDITOR_PREFIX*, void*);
void InitPlayerLayer(ME_EDITOR_PREFIX*, void*);
}
}

// The symbol index points the three initializers at interior instructions
// (00510650/00512230/00514530). Register the callable v1.4 entry points.
