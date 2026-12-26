#include "render/expl.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/error.h"
#include "sim/partid.h"
#include "sim/parts.h"
#include "save/save.h"
#include "save/saveget.h"

#include "render/anim.h"
#include "render/enhanced_visuals.h"
#include "world/fog.h"
#include "core/geom.h"
#include "core/random.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "core/str.h"

#include <bit>
#include <cstring>

namespace dk {

namespace {

EXPLOSION_TYPE* types_storage{};
inline auto& types() noexcept { return types_storage; }
int type_count_storage{};
inline auto& type_count() noexcept { return type_count_storage; }
EXPLOSION* active_storage{};
inline auto& active() noexcept { return active_storage; }
EXPLOSION* recycled_storage{};
inline auto& recycled() noexcept { return recycled_storage; }
int explosion_serial_storage{};
inline auto& explosion_serial() noexcept { return explosion_serial_storage; }
inline int& visible_team() noexcept { return ::dk::g_viewing_team; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }



void debug_assert(int line, const char* file, const char* condition) {
    ::dk::Debug_Assert(
        line, file, condition);
}

int add(int left, int right) {
    return std::bit_cast<int>(static_cast<unsigned>(left) + static_cast<unsigned>(right));
}

int subtract(int left, int right) {
    return std::bit_cast<int>(static_cast<unsigned>(left) - static_cast<unsigned>(right));
}

DISPLAY_ELEMENT* part_display(PART* part) {
    return part->element;
}

unsigned part_angle(PART* part) {
    return part->angle;
}

template<class T>
void release(T*& pointer) {
    dk_free(reinterpret_cast<void**>(&pointer));
}

void free_type(EXPLOSION_TYPE* type) {
    while (type->animations) {
        auto* next = type->animations->next;
        release(type->animations);
        type->animations = next;
    }
    type->animations = nullptr;
}

void free_animation(EXPLOSION* explosion, EXPLOSION_ANIMATION* animation) {
    if (animation->previous) animation->previous->next = animation->next;
    else explosion->animations = animation->next;
    if (animation->next) animation->next->previous = animation->previous;
    Sortdisp_DeleteElement(animation->display);
    release(animation);
}

void recycle(EXPLOSION* explosion) {
    if (explosion->previous) explosion->previous->next = explosion->next;
    else active() = explosion->next;
    if (explosion->next) explosion->next->previous = explosion->previous;
    while (explosion->animations) free_animation(explosion, explosion->animations);
    explosion->id = -1;
    explosion->previous = nullptr;
    explosion->next = recycled();
    if (recycled()) recycled()->previous = explosion;
    recycled() = explosion;
}

void copy_part_position(EXPLOSION* explosion, PART* part) {
    ExplPosition position;
    ::dk::Parts_GetDisplayPos(part, reinterpret_cast<int*>(&position));
    explosion->frame = ::dk::Parts_GetDisplayFrame(part);
    explosion->orientation = ::dk::Parts_GetDisplayOrientation(part);
    explosion->position = position;
    explosion->sprite = ::dk::Parts_GetDisplaySprite(part);
}

template<class Count>
int clamp_sprite_index(int value, const SPRITE* sprite, Count count) {
    int candidate = value;
    if (subtract(count(sprite), 1) <= value) candidate = subtract(count(sprite), 1);
    if (candidate < 0) return 0;
    return subtract(count(sprite), 1) <= value ? subtract(count(sprite), 1) : value;
}

int offset_hotspot(SPRITE* sprite, int frame, int orientation, int hotspot, ExplPosition& position) {
    int x, y, base_x, base_y;
    const int kind = Sprite_Hotspot(sprite, hotspot, frame, orientation, &x, &y);
    Sprite_Hotspot(sprite, 0, frame, orientation, &base_x, &base_y);
    position.x = add(subtract(position.x, base_x), x);
    position.y = add(subtract(position.y, base_y), y);
    return kind;
}

void update_visibility(EXPLOSION_ANIMATION* animation) {
    const int team = visible_team();
    int x, y;
    Sortdisp_GetXY(animation->display, &x, &y);
    x /= 24;
    y /= 24;
    if (Fog_Visible(x, y, team) || Fog_Visible(x + 1, y, team)
            || Fog_Visible(x, y + 1, team) || Fog_Visible(x + 1, y + 1, team)) {
        Sortdisp_TurnOn(animation->display);
    } else {
        Sortdisp_TurnOff(animation->display);
    }
}

bool valid(EXPLOSION_REF* reference) {
    if (!reference || !reference->pointer) return false;
    if (reference->id == reference->pointer->id) return true;
    reference->id = -1;
    reference->pointer = nullptr;
    return false;
}

void save_animation_types(EXPLOSION_ANIMATION_TYPE* animation) {
    for (; animation; animation = animation->next) {
        ::dk::Save_Block_(3, animation, 0x31, sizeof(*animation));
    }
}

void save_animations(EXPLOSION_ANIMATION* animation) {
    for (; animation; animation = animation->next) {
        ::dk::Save_Block_(0, animation, 0x32, sizeof(*animation));
    }
}

} // namespace

void Expl_FreeType(EXPLOSION_TYPE* type) {
    free_type(type);
}

void Expl_Init() {
    while (types()) {
        auto* next = types()->next;
        free_type(types());
        release(types());
        types() = next;
    }
    while (active()) recycle(active());
    while (recycled()) {
        auto* next = recycled()->next;
        release(recycled());
        recycled() = next;
    }
    type_count() = 0;
    explosion_serial() = 0;
}

EXPLOSION_TYPE* Expl_FindType(const char* name) {
    auto* type = types();
    if (!type) return nullptr;
    const auto compare = &::_stricmp;
    while (type && compare(name, type->name) != 0) type = type->next;
    return type;
}

EXPLOSION_TYPE* Expl_AddType(const char* name) {
    auto* type = static_cast<EXPLOSION_TYPE*>(dk_malloc(sizeof(EXPLOSION_TYPE)));
    if (type) {
        strmcpy(type->name, name, sizeof(type->name));
        type->index = type_count();
        type_count() = add(type_count(), 1);
        type->animations = nullptr;
        type->next = types();
        types() = type;
    }
    return type;
}

int Expl_AddAnimationToType(EXPLOSION_TYPE* type, int delay, int first_hotspot, int last_hotspot,
    ANIM* animation, int render_type) {
    if (!type) debug_assert(0xBE, original_data::str_005D9D8C, original_data::str_005D9D80);
    if (!animation) debug_assert(0xBF, original_data::str_005D9DBC, original_data::str_005D9DB0);
    auto* entry = static_cast<EXPLOSION_ANIMATION_TYPE*>(dk_malloc(sizeof(EXPLOSION_ANIMATION_TYPE)));
    if (entry) {
        if (last_hotspot < first_hotspot) {
            const int temp = first_hotspot;
            first_hotspot = last_hotspot;
            last_hotspot = temp;
        }
        entry->delay = delay;
        entry->first_hotspot = first_hotspot;
        entry->last_hotspot = last_hotspot;
        entry->render_type = render_type;
        entry->animation = animation;
        auto** slot = &type->animations;
        while (*slot && (*slot)->delay < delay) slot = &(*slot)->next;
        entry->next = *slot;
        *slot = entry;
    } else {
        error_file() = original_data::str_005D9DE0;
        error_line() = 0xE2;
        ::dk::_error(3, original_data::str_005D9E04);
    }
    return 1;
}

int Expl_MakeExplosion(EXPLOSION_REF* reference, EXPLOSION_TYPE* type, PART* part,
    unsigned team, int frame, int orientation, int x, int y, SPRITE* sprite) {
    if (!type) debug_assert(0x253, original_data::str_005D9E20, original_data::str_005D9E14);
    reference->id = -1;
    reference->pointer = nullptr;
    auto* explosion = recycled();
    if (explosion) {
        recycled() = explosion->next;
        if (recycled()) recycled()->previous = nullptr;
    } else {
        explosion = static_cast<EXPLOSION*>(dk_malloc(sizeof(EXPLOSION)));
    }
    if (!explosion) return 0;
    reference->pointer = explosion;
    reference->id = explosion_serial();
    explosion->id = explosion_serial();
    explosion_serial() = add(explosion_serial(), 1);
    explosion->type = type;
    explosion->terminate = 0;
    explosion->pending = type->animations;
    explosion->age = -1;
    explosion->animations = nullptr;
    if (part) {
        ::dk::PartId_Setup(reinterpret_cast<dk::PART_ID*>(&explosion->part), part);
        explosion->attached = 1;
        if (auto* target = ::dk::PartId_Ptr(reinterpret_cast<dk::PART_ID*>(&explosion->part))) copy_part_position(explosion, target);
    } else {
        ::dk::PartId_Clear(reinterpret_cast<dk::PART_ID*>(&explosion->part));
        explosion->attached = 0;
    }
    explosion->team = team;
    explosion->frame = frame;
    explosion->orientation = orientation;
    explosion->position = {x, y};
    explosion->sprite = sprite;
    explosion->previous = nullptr;
    explosion->next = active();
    if (active()) active()->previous = explosion;
    active() = explosion;
    Expl_UpdateExplosion(explosion);
    // The update resolves attached parts after the caller's coordinates were
    // written above. Don't use those coordinates if the attachment was lost.
    if (::dk::enhanced_visuals && type && (!part || !explosion->terminate)) {
        const auto origin = explosion->position;
        wildlife::notify_explosion(*type, origin.x, origin.y);
        atmosphere::notify_explosion(wildlife::explosion_size(*type), origin.x, origin.y);
    }
    valid(reference);
    return 1;
}

void Expl_UpdateExplosion(EXPLOSION* explosion) {
    explosion->age = add(explosion->age, 1);
    if (!explosion->terminate) {
        if (explosion->attached) {
            if (!::dk::PartId_Valid(reinterpret_cast<dk::PART_ID*>(&explosion->part))) {
                explosion->terminate = 1;
            } else if (auto* part = ::dk::PartId_Ptr(reinterpret_cast<dk::PART_ID*>(&explosion->part))) {
                copy_part_position(explosion, part);
            }
        }
        if (!explosion->terminate) {
            while (explosion->pending && explosion->pending->delay <= explosion->age) {
                Expl_AddExplAnim(explosion);
                explosion->pending = explosion->pending->next;
            }
        }
    }

    for (auto* animation = explosion->animations; animation;) {
        auto* next = animation->next;
        auto& iterator = animation->iterator;
        if (!Anim_IteratorUpdate(&iterator)
                || (explosion->terminate == 1 && iterator.loops && iterator.type_changed)) {
            Expl_FreeExplAnim(explosion, animation);
        } else {
            if (explosion->attached && ::dk::PartId_Valid(reinterpret_cast<dk::PART_ID*>(&explosion->part))) {
                auto* part = explosion->part.pointer;
                ExplPosition position;
                ::dk::Parts_GetDisplayPos(part, reinterpret_cast<int*>(&position));
                int frame = ::dk::Parts_GetDisplayFrame(part);
                int orientation = ::dk::Parts_GetDisplayOrientation(part);
                auto* base = ::dk::Parts_GetDisplaySprite(part);
                auto* sprite = iterator.sprite;
                int rotation = Geom_OrientationScale(part_angle(part), Sprite_Frames(sprite));
                frame = clamp_sprite_index(frame, base, Sprite_Frames);
                orientation = clamp_sprite_index(orientation, base, Sprite_Rotations);
                const int kind = offset_hotspot(base, frame, orientation, animation->hotspot, position);
                rotation = clamp_sprite_index(rotation, sprite, Sprite_Rotations);
                Sortdisp_UpdateXY(animation->display, position.x, position.y);
                Sortdisp_UpdateOrientation(animation->display, static_cast<unsigned>(rotation));
                auto* related = part_display(part);
                if (kind) Sortdisp_ShiftAfter(animation->display, related);
                else Sortdisp_ShiftBefore(animation->display, related);
            }
            if (iterator.frame_changed) {
                const int frame = clamp_sprite_index(iterator.display_frame, iterator.sprite, Sprite_Frames);
                Sortdisp_UpdateFrame(animation->display, static_cast<unsigned>(frame));
            }
            if (iterator.type_changed) Sortdisp_UpdateSprite(animation->display, iterator.sprite);
            Expl_UpdateExplAnimVisible(animation, explosion);
        }
        animation = next;
    }
    if ((explosion->terminate == 1 || !explosion->pending) && !explosion->animations) recycle(explosion);
}

void Expl_FreeExplAnim(EXPLOSION* explosion, EXPLOSION_ANIMATION* animation) {
    free_animation(explosion, animation);
}

void Expl_UpdateExplAnimVisible(EXPLOSION_ANIMATION* animation, EXPLOSION*) {
    update_visibility(animation);
}

void Expl_AddExplAnim(EXPLOSION* explosion) {
    auto* animation = static_cast<EXPLOSION_ANIMATION*>(dk_malloc(sizeof(EXPLOSION_ANIMATION)));
    if (!animation) return;
    auto& iterator = animation->iterator;
    if (!Anim_IteratorStart(&iterator, explosion->pending->animation)) {
        release(animation);
        return;
    }
    const int first = explosion->pending->first_hotspot;
    const int range = add(subtract(explosion->pending->last_hotspot, first), 1);
    animation->hotspot = add(first, std::bit_cast<int>(Random_Sync(static_cast<unsigned>(range))));

    SPRITE* base;
    SPRITE* sprite;
    ExplPosition position;
    int base_frame, base_orientation, frame, rotation;
    DISPLAY_ELEMENT* related;
    unsigned layer, height;
    if (explosion->attached && ::dk::PartId_Valid(reinterpret_cast<dk::PART_ID*>(&explosion->part))) {
        auto* part = ::dk::PartId_Ptr(reinterpret_cast<dk::PART_ID*>(&explosion->part));
        ::dk::Parts_GetDisplayPos(part, reinterpret_cast<int*>(&position));
        base = ::dk::Parts_GetDisplaySprite(part);
        related = part_display(part);
        sprite = iterator.sprite;
        base_frame = ::dk::Parts_GetDisplayFrame(part);
        base_orientation = ::dk::Parts_GetDisplayOrientation(part);
        frame = iterator.display_frame;
        rotation = Geom_OrientationScale(part_angle(part), Sprite_Frames(sprite));
        layer = Sortdisp_GetLayer(part_display(part));
        height = Sortdisp_GetHeight(part_display(part));
    } else {
        base = explosion->sprite;
        sprite = iterator.sprite;
        position = explosion->position;
        base_frame = explosion->frame;
        base_orientation = explosion->orientation;
        frame = iterator.display_frame;
        rotation = base_orientation;
        related = nullptr;
        layer = 6;
        height = 0;
    }
    int kind = 1;
    if (base) {
        base_frame = clamp_sprite_index(base_frame, base, Sprite_Frames);
        base_orientation = clamp_sprite_index(base_orientation, base, Sprite_Rotations);
        kind = offset_hotspot(base, base_frame, base_orientation, animation->hotspot, position);
    }
    frame = clamp_sprite_index(frame, sprite, Sprite_Frames);
    rotation = clamp_sprite_index(rotation, sprite, Sprite_Rotations);
    const auto insert = kind ? Sortdisp_AddElementAfter : Sortdisp_AddElementBefore;
    animation->display = insert(sprite, related, explosion->team, static_cast<unsigned>(frame),
        static_cast<unsigned>(rotation), position.x, position.y, layer, height, 0);
    Sortdisp_UpdateRenderType(animation->display, static_cast<unsigned>(explosion->pending->render_type));
    const int render_type = explosion->pending->render_type;
    if (render_type == 9 || render_type == 2) Sortdisp_UpdateTeam(animation->display, 32);
    update_visibility(animation);

    animation->previous = nullptr;
    animation->next = explosion->animations;
    if (explosion->animations) explosion->animations->previous = animation;
    explosion->animations = animation;
}

void Expl_UpdateExplosions() {
    for (auto* explosion = active(); explosion;) {
        auto* next = explosion->next;
        Expl_UpdateExplosion(explosion);
        explosion = next;
    }
}

int Expl_ValidExpl(EXPLOSION_REF* reference) {
    return valid(reference);
}

void Expl_TerminateExpl(EXPLOSION_REF* reference) {
    if (valid(reference)) reference->pointer->terminate = 1;
}

void Save_GetExplAnimtypes(EXPLOSION_ANIMATION_TYPE* animation) {
    save_animation_types(animation);
}

void Save_GetExplAnimations(EXPLOSION_ANIMATION* animation) {
    save_animations(animation);
}

void Save_GetExplosions() {
    ::dk::Save_Block_(1, &type_count(), scalar_save_tag, sizeof(type_count()));
    ::dk::Save_Block_(1, &explosion_serial(), scalar_save_tag, sizeof(explosion_serial()));
    for (auto* type = types(); type; type = type->next) {
        ::dk::Save_Block_(3, type, 0x0E, sizeof(*type));
        save_animation_types(type->animations);
    }
    auto* explosion = active();
    ::dk::Save_Block_(1, &active(), explosion_root_save_tag, sizeof(active()));
    for (; explosion; explosion = explosion->next) {
        ::dk::Save_Block_(0, explosion, 0x0C, sizeof(*explosion));
        save_animations(explosion->animations);
    }
}

} // namespace dk
