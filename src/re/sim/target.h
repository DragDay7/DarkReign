#pragma once

#include "core/dk_structs.h"

namespace dk {

struct TARGET_POSITION {
    std::int32_t x, y;
};

void Target_Setup(TARGET* target, int kind, UNIT* unit, BUILDING* building, int x, int y);
void Target_Clear(TARGET* target);
int Target_Valid(TARGET* target);
void Target_GetPosition(TARGET* target, TARGET_POSITION* position);
void Target_GetTilePosition(TARGET* target, TARGET_POSITION* position);
int Target_GetAltitude(TARGET* target);
int Target_Visible(TARGET* target, int team);

#define DK_TARGET_HOOKS(DK_HOOK) \
    DK_HOOK(0x004C0980U, Target_Setup, "Target.obj") \
    DK_HOOK(0x004C0A90U, Target_Clear, "Target.obj") \
    DK_HOOK(0x004C0AA0U, Target_Valid, "Target.obj") \
    DK_HOOK(0x004C0B40U, Target_GetPosition, "Target.obj") \
    DK_HOOK(0x004C0CA0U, Target_GetTilePosition, "Target.obj") \
    DK_HOOK(0x004C0DE0U, Target_GetAltitude, "Target.obj") \
    DK_HOOK(0x004C0F00U, Target_Visible, "Target.obj")

} // namespace dk
