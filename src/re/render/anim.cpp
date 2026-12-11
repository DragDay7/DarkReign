#include "render/anim.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstring>
#include "core/debug.h"
#include "core/error.h"
#include "save/save.h"

#include "render/sprite.h"
#include "core/str.h"
#include "io/textfile.h"

#include <bit>

namespace dk {
namespace {

ANIM* types_storage{};
inline auto& types() noexcept { return types_storage; }
int next_animation_id_storage{};
inline auto& next_animation_id() noexcept { return next_animation_id_storage; }
int type_count_storage{};
inline auto& type_count() noexcept { return type_count_storage; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


std::int32_t add(std::int32_t value, std::int32_t delta) {
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(value) + static_cast<std::uint32_t>(delta));
}


void assert_type(const ANIM* type, int line, const char* file, const char* condition) {
    if (type) return;
    ::dk::Debug_Assert(line, file, condition);
}

void error(int line, const char* file, const char* format, const ANIM* type) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(4, format, type->name);
}

void save_animation_block(void* address, int block, int size) {
    ::dk::Save_Block_(3, address, block, size);
}

void free_type(ANIM* type) {
    while (auto* range = type->head) {
        const auto next = range->next;
        dk_free(reinterpret_cast<void**>(&type->head));
        type->head = next;
    }
    type->tail = nullptr;
    Sprite_Free(type->sprite);
    type->sprite = nullptr;
    type->head = nullptr;
    type->tail = nullptr;
    type->link = nullptr;
    type->loops = 0;
}

void save_animframes(ANIM_FRAME_RANGE* range) {
    for (; range; range = range->next) save_animation_block(range, 0x30, sizeof(*range));
}

} // namespace

void Anim_FreeType(ANIM* type) {
    free_type(type);
}

void Anim_Init() {
    while (auto* type = types()) {
        const auto next = type->next;
        free_type(type);
        type_count() = add(type_count(), -1);
        dk_free(reinterpret_cast<void**>(&types()));
        types() = next;
    }
    types() = nullptr;
    next_animation_id() = 0;
}

ANIM* Anim_FindType(const char* name) {
    auto* type = types();
    if (!type) return nullptr;
    const auto compare = &::_stricmp;
    for (; type; type = type->next) {
        if (!compare(type->name, name)) return type;
    }
    return nullptr;
}

ANIM* Anim_AddType(const char* name) {
    auto* type = static_cast<ANIM*>(dk_malloc(sizeof(ANIM)));
    if (!type) return nullptr;
    strmcpy(type->name, name, sizeof(type->name));
    type->id = next_animation_id();
    next_animation_id() = add(next_animation_id(), 1);
    type->sprite = nullptr;
    type->head = nullptr;
    type->tail = nullptr;
    type->link = nullptr;
    type->loops = 0;
    type->next = types();
    types() = type;
    type_count() = add(type_count(), 1);
    return type;
}

int Anim_AddSpriteToType(ANIM* type, SPRITE* sprite) {
    assert_type(type, 0x6A, original_data::str_005F2464, original_data::str_005F2458);
    if (type->sprite) error(0x6E, original_data::str_005F2488, original_data::str_005F24AC, type);
    type->sprite = sprite;
    return 1;
}

int Anim_AddFramesToType(ANIM* type, int first, int last, int duration) {
    assert_type(type, 0x7B, original_data::str_005F24F0, original_data::str_005F24E4);
    const auto step = last < first ? -1 : 1;
    if (auto* tail = type->tail; tail && tail->duration == duration &&
        (tail->last < tail->first ? -1 : 1) == step && add(tail->last, step) == first) {
        tail->last = last;
        return 1;
    }
    if (type->link) error(0x94, original_data::str_005F2514, original_data::str_005F2538, type);
    auto* range = static_cast<ANIM_FRAME_RANGE*>(dk_malloc(sizeof(ANIM_FRAME_RANGE)));
    if (!range) return 0;
    *range = {first, last, duration, nullptr};
    if (type->tail) type->tail->next = range;
    if (!type->head) type->head = range;
    type->tail = range;
    return 1;
}

int Anim_AddLinkToType(ANIM* type, ANIM* link) {
    if (type->link) error(0xB1, original_data::str_005F256C, original_data::str_005F2590, type);
    type->link = link;
    if (link == type) type->loops = 1;
    while (!type->loops && link) {
        if (link->loops) type->loops = 1;
        link = link->link;
    }
    return 1;
}

int Anim_IteratorStart(ANIM_ITERATOR* iterator, ANIM* type) {
    *iterator = {type, nullptr, -1, 0, 0, type->sprite, -1, 0, 0, 0, type->loops};
    return Anim_IteratorUpdate(iterator);
}

int Anim_IteratorUpdate(ANIM_ITERATOR* it) {
    if (it->finished) return 0;
    it->frame_changed = 0;
    it->type_changed = 0;
    it->remaining = add(it->remaining, -1);
    if (it->remaining > 0) return 1;
    auto* const original = it->type;
    bool new_range = false;
    if (!it->range) {
        it->range = original->head;
        new_range = true;
    } else {
        it->frame = add(it->frame, it->step);
        if (it->frame == add(it->range->last, it->step)) {
            it->range = it->range->next;
            new_range = true;
        }
    }
    it->frame_changed = 1;
    while (!it->range) {
        it->type = it->type->link;
        if (!it->type) {
            it->finished = 1;
            return 0;
        }
        it->sprite = it->type->sprite;
        it->range = it->type->head;
        it->type_changed = 1;
        if (!it->range && it->type == original) {
            it->finished = 1;
            return 0;
        }
    }
    if (new_range) {
        it->frame = it->range->first;
        it->step = it->range->last < it->frame ? -1 : 1;
    }
    // The native min/max macros reevaluate their selected operand.
    const auto capped_frame = [it] {
        const auto last = add(Sprite_Frames(it->sprite), -1);
        return last > it->frame ? it->frame : add(Sprite_Frames(it->sprite), -1);
    };
    it->display_frame = capped_frame() < 0 ? 0 : capped_frame();
    it->remaining = it->range->duration;
    return 1;
}

void Anim_ReloadAnimationSprites(AnimReloadProgress progress) {
    for (auto* type = types(); type;) {
        ::dk::Textfile_ReloadSprite(reinterpret_cast<TextfileSprite*>(type->sprite));
        type = type->next;
        if (progress) progress(original_data::str_005F25BC);
    }
}

void Save_GetAnimframes(ANIM_FRAME_RANGE* range) {
    save_animframes(range);
}

void Save_GetAnimtypes() {
    for (auto* type = types(); type; type = type->next) {
        save_animation_block(type, 5, sizeof(*type));
        save_animframes(type->head);
    }
}

void Anim_SetupAnimIterator(ANIM_ITERATOR* iterator) {
    iterator->finished = 1;
    iterator->type = nullptr;
    iterator->range = nullptr;
    iterator->sprite = nullptr;
    iterator->frame = 0;
    iterator->step = 0;
    iterator->remaining = 0;
    iterator->display_frame = 0;
    iterator->frame_changed = 0;
    iterator->type_changed = 0;
    iterator->loops = 0;
}

int Anim_AnimTypeCount() {
    return type_count();
}

} // namespace dk
