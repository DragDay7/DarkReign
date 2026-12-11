#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_layers.h"

#include <array>

namespace dk { struct MeMiniMap; }

namespace dk::me_brush {

using mm_instant::NativePoint;
using mm_instant::NativeRect;
using mm_instant_ui::Mouse;

struct ObjectNode {
    const std::uintptr_t* table;
    ObjectNode* next;
    ObjectNode* previous;
    int x, y;
    unsigned flags;
};

struct ObjectList {
    ObjectNode* head;
    ObjectNode* tail;
    int count;
};
inline ObjectList pending_editor_selection{};
inline ObjectList pending_editor_removal{};
inline ObjectList editor_selection{};

template<class Fn, class T>
Fn slot(const T* object, unsigned offset) {
    return reinterpret_cast<Fn>(object->table[offset / 4]);
}

template<class T, class... Args>
void call(T* object, unsigned offset, Args... args) {
    slot<void (*)(T*, void*, Args...)>(object, offset)(object, nullptr, args...);
}

using NodeTable = std::array<std::uintptr_t, 27>;
template<class Fn>
void assign(NodeTable& table, unsigned offset, Fn fn) {
    table[offset / 4] = reinterpret_cast<std::uintptr_t>(fn);
}

const NodeTable& BaseNodeTable();
void ConstructNode(ObjectNode*, const NodeTable&);
void DestroyObjectNode(ObjectNode*, void*);
ObjectNode* DeleteNode(ObjectNode*, unsigned flags);
NativeRect* SpriteBounds(NativeRect*, const DISPLAY_ELEMENT*, int x, int y);
int IsNodeVisible(ObjectNode*);
void DrawFootprint(int x, int y, int width, int height, const std::uint8_t* status);
void DrawTeamText(int x, int y, int id, int team, const char* id_shadow, const char* id_text,
                  const char* team_shadow, const char* team_text);
void CountUnit(const UNIT*, int team, int delta);
void ApplyEditorUnitDefaults(UNIT*);
MeMiniMap* EditorMinimap();

struct ClipRegion {
    GRAPH_CLIP_RECT bounds;
    unsigned flags;
};
static_assert(sizeof(ClipRegion) == 0x14);

void InitializeSelectedList();
void DestroySelectedList();
void InitializePendingSelection();
void DestroyPendingSelection();
void InitializePendingRemoval();
void DestroyPendingRemoval();
void ObjectBrushNewState(ME_OBJECT_BRUSH*, void*, int state);
void ObjectBrushDisplay(ME_OBJECT_BRUSH*, void*, const Mouse*);
void ObjectBrushSight(ME_OBJECT_BRUSH*, void*);
void ObjectBrushTeam(ME_OBJECT_BRUSH*, void*);
void ObjectBrushSetAI(ME_OBJECT_BRUSH*, void*, int, int, int, int);
void ObjectBrushPaint(ME_OBJECT_BRUSH*, void*, const Mouse*);
void ObjectBrushRelease(ME_OBJECT_BRUSH*, void*);
void ObjectBrushSelect(ME_OBJECT_BRUSH*, void*);
void ObjectBrushUnselect(ME_OBJECT_BRUSH*, void*, int);
void ObjectBrushPick(ME_OBJECT_BRUSH*, void*, Mouse*);
void ObjectBrushReset(ME_OBJECT_BRUSH*, void*);
void ObjectBrushDeleteSelection(ME_OBJECT_BRUSH*, void*);
void ObjectBrushUpdateSelection(ME_OBJECT_BRUSH*, void*);
int ObjectBrushIsSelected(ME_OBJECT_BRUSH*, void*, ObjectNode*);
int ObjectBrushSelectionAction(ME_OBJECT_BRUSH*, void*, ObjectNode*);
void ObjectBrushMoveSelection(ME_OBJECT_BRUSH*, void*, const NativePoint*, const NativePoint*);
int ObjectBrushIsSelectedAt(ME_OBJECT_BRUSH*, void*, const Mouse*);
void ObjectBrushLostControl(ME_OBJECT_BRUSH*, void*);
void ObjectBrushGotControl(ME_OBJECT_BRUSH*, void*);
void ObjectBrushOverlayRange(ME_OBJECT_BRUSH*, void*);
void ObjectBrushBuildingRange(ME_OBJECT_BRUSH*, void*);
void ObjectBrushUnitRange(ME_OBJECT_BRUSH*, void*);
void ObjectBrushRegionRange(ME_OBJECT_BRUSH*, void*);
void ObjectBrushStartRange(ME_OBJECT_BRUSH*, void*);
void ObjectBrushSelectRange(ME_OBJECT_BRUSH*, void*);
int ObjectNodeAt(ME_OBJECT_BRUSH*, void*, ObjectNode*, const NativePoint*);
ObjectNode* ObjectBrushUnitAt(ME_OBJECT_BRUSH*, void*, const NativePoint*);
ObjectNode* ObjectBrushBuildingAt(ME_OBJECT_BRUSH*, void*, const NativePoint*);
ObjectNode* ObjectBrushOverlayAt(ME_OBJECT_BRUSH*, void*, const NativePoint*);
ObjectNode* ObjectBrushRegionAt(ME_OBJECT_BRUSH*, void*, const NativePoint*);
ObjectNode* ObjectBrushStartAt(ME_OBJECT_BRUSH*, void*, const NativePoint*);
void ObjectBrushNextTeam(ME_OBJECT_BRUSH*, void*);
void ObjectBrushSelectTeamBuildings(ME_OBJECT_BRUSH*, void*, int team);
void ObjectBrushSelectTeamUnits(ME_OBJECT_BRUSH*, void*, int team);
void ObjectBrushSelectAllOverlays(ME_OBJECT_BRUSH*, void*);
void ObjectBrushResetSelected(ME_OBJECT_BRUSH*, void*);
void ObjectBrushRemoveDuplicateOverlays(ME_OBJECT_BRUSH*, void*);
void ObjectBrushUpdateMenus(ME_OBJECT_BRUSH*, void*);
void ObjectBrushDuplicateSelection(ME_OBJECT_BRUSH*, void*);
void ObjectBrushDrawAfterMap(ME_OBJECT_BRUSH*, void*);
void ObjectBrushShutdown(ME_OBJECT_BRUSH*, void*);
ClipRegion* ConstructClipRegion(ClipRegion*, void*, const NativeRect*);

} // namespace dk::me_brush

// Use the vtable and SEH-prologue entries; some map correlations start inside them.
// The four derived probe destructors below only delegate to the base destructor.
