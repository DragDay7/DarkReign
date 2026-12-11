#pragma once

#include "core/dk_structs.h"

namespace dk {

struct EXPLOSION_ANIMATION_TYPE {
    int delay, first_hotspot, last_hotspot, render_type;
    ANIM* animation;
    EXPLOSION_ANIMATION_TYPE* next;
};

struct EXPLOSION_ANIMATION {
    DISPLAY_ELEMENT* display;
    ANIM_ITERATOR iterator;
    int hotspot;
    EXPLOSION_ANIMATION* previous;
    EXPLOSION_ANIMATION* next;
};

struct ExplPosition { int x, y; };

struct EXPLOSION {
    int id;
    EXPLOSION_TYPE* type;
    int terminate;
    EXPLOSION_ANIMATION_TYPE* pending;
    int age;
    EXPLOSION_ANIMATION* animations;
    ENTITY_ID<PART> part;
    int attached;
    unsigned team;
    int frame, orientation;
    ExplPosition position;
    SPRITE* sprite;
    EXPLOSION* previous;
    EXPLOSION* next;
};

inline constexpr int explosion_root_save_tag = 0x9B;
inline constexpr int overlay_root_save_tag = 0x9C;
inline constexpr int scalar_save_tag = 0x9D;

void Expl_FreeType(EXPLOSION_TYPE* type);
void Expl_Init();
EXPLOSION_TYPE* Expl_FindType(const char* name);
EXPLOSION_TYPE* Expl_AddType(const char* name);
int Expl_AddAnimationToType(EXPLOSION_TYPE* type, int delay, int first_hotspot, int last_hotspot,
    ANIM* animation, int render_type);
int Expl_MakeExplosion(EXPLOSION_REF* reference, EXPLOSION_TYPE* type, PART* part,
    unsigned team, int frame, int orientation, int x, int y, SPRITE* sprite);
void Expl_UpdateExplosion(EXPLOSION* explosion);
void Expl_FreeExplAnim(EXPLOSION* explosion, EXPLOSION_ANIMATION* animation);
void Expl_UpdateExplAnimVisible(EXPLOSION_ANIMATION* animation, EXPLOSION* explosion);
void Expl_AddExplAnim(EXPLOSION* explosion);
void Expl_UpdateExplosions();
int Expl_ValidExpl(EXPLOSION_REF* reference);
void Expl_TerminateExpl(EXPLOSION_REF* reference);
void Save_GetExplAnimtypes(EXPLOSION_ANIMATION_TYPE* animation);
void Save_GetExplAnimations(EXPLOSION_ANIMATION* animation);
void Save_GetExplosions();

} // namespace dk
