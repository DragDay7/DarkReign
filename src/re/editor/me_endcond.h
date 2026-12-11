#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_layers.h"

namespace dk::me_endcond {

struct DescriptionControls;
void InitLayer(ME_EDITOR_PREFIX*, void*);
using mm_instant_ui::Mouse;
using mm_instant_ui::Object;
int NewRegion(Object*, int, Mouse*);
int SelectEndCondition(Object*, int, Mouse*);
int SelectFsm(Object*, int, Mouse*);
int EditorNewRegion(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
int EditorSelectEndCondition(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
int EditorSelectFsm(ME_EDITOR_PREFIX*, void*, Object*, int, Mouse*);
void UpdateFsmDescription(DescriptionControls*, void*, int, mm_instant::InterfaceFont*);
void UpdateEndConditionDescription(DescriptionControls*, void*, int, mm_instant::InterfaceFont*);

} // namespace dk::me_endcond

// The index's 005004B0 is inside InitLayer; its entry is 004FEB30.
