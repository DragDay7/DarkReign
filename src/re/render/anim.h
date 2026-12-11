#pragma once

#include "core/dk_structs.h"

namespace dk {

using AnimReloadProgress = void (*)(const char*);

void Anim_FreeType(ANIM* type);
void Anim_Init();
ANIM* Anim_FindType(const char* name);
ANIM* Anim_AddType(const char* name);
// These status functions return a full 32-bit EAX value in v1.4.
int Anim_AddSpriteToType(ANIM* type, SPRITE* sprite);
int Anim_AddFramesToType(ANIM* type, int first, int last, int duration);
int Anim_AddLinkToType(ANIM* type, ANIM* link);
int Anim_IteratorStart(ANIM_ITERATOR* iterator, ANIM* type);
int Anim_IteratorUpdate(ANIM_ITERATOR* iterator);
void Anim_ReloadAnimationSprites(AnimReloadProgress progress);
void Save_GetAnimframes(ANIM_FRAME_RANGE* range);
void Save_GetAnimtypes();
void Anim_SetupAnimIterator(ANIM_ITERATOR* iterator);
int Anim_AnimTypeCount();

} // namespace dk
