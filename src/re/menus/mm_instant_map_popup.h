#pragma once

#include "menus/mm_instant_layers.h"

namespace dk::mm_instant {

void UpdateMapPickerBriefing(); // 005499B0 followed by 0054BD10
int SelectInstantMap(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);

} // namespace dk::mm_instant
