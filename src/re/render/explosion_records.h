#pragma once

#include "render/anim_records.h"

namespace dk {

struct EXPLOSION_ANIMATION_TYPE {
    std::int32_t delay, first_hotspot, last_hotspot, render_type;
    StoredData<ANIM> animation;
    StoredData<EXPLOSION_ANIMATION_TYPE> next;
};
DK_ASSERT_SIZE(EXPLOSION_ANIMATION_TYPE, 0x18);
DK_ASSERT_OFFSET(EXPLOSION_ANIMATION_TYPE, delay, 0);
DK_ASSERT_OFFSET(EXPLOSION_ANIMATION_TYPE, render_type, 0x0C);
DK_ASSERT_OFFSET(EXPLOSION_ANIMATION_TYPE, animation, 0x10);
DK_ASSERT_OFFSET(EXPLOSION_ANIMATION_TYPE, next, 0x14);

struct EXPLOSION_TYPE {
    char name[64];
    std::int32_t index;
    StoredData<EXPLOSION_ANIMATION_TYPE> animations;
    StoredData<EXPLOSION_TYPE> next;
};
DK_ASSERT_SIZE(EXPLOSION_TYPE, 0x4C);
DK_ASSERT_OFFSET(EXPLOSION_TYPE, index, 0x40);
DK_ASSERT_OFFSET(EXPLOSION_TYPE, animations, 0x44);
DK_ASSERT_OFFSET(EXPLOSION_TYPE, next, 0x48);

struct DISPLAY_ELEMENT;
struct EXPLOSION;
struct PART;

struct EXPLOSION_REF {
    StoredData<EXPLOSION> pointer;
    std::int32_t id;
};
DK_ASSERT_SIZE(EXPLOSION_REF, 8);
DK_ASSERT_OFFSET(EXPLOSION_REF, pointer, 0);
DK_ASSERT_OFFSET(EXPLOSION_REF, id, 4);

struct EXPLOSION_PART_REF {
    StoredData<PART> pointer;
    std::int32_t id;
};
DK_ASSERT_SIZE(EXPLOSION_PART_REF, 8);
DK_ASSERT_OFFSET(EXPLOSION_PART_REF, pointer, 0);
DK_ASSERT_OFFSET(EXPLOSION_PART_REF, id, 4);

struct EXPLOSION_ANIMATION {
    StoredData<DISPLAY_ELEMENT> display;
    ANIM_ITERATOR iterator;
    std::int32_t hotspot;
    StoredData<EXPLOSION_ANIMATION> previous, next;
};
DK_ASSERT_SIZE(EXPLOSION_ANIMATION, 0x30);
DK_ASSERT_OFFSET(EXPLOSION_ANIMATION, iterator, 0x04);
DK_ASSERT_OFFSET(EXPLOSION_ANIMATION, hotspot, 0x24);
DK_ASSERT_OFFSET(EXPLOSION_ANIMATION, previous, 0x28);
DK_ASSERT_OFFSET(EXPLOSION_ANIMATION, next, 0x2C);

struct ExplPosition {
    int x, y;
};

struct EXPLOSION {
    std::int32_t id;
    StoredData<EXPLOSION_TYPE> type;
    std::int32_t terminate;
    StoredData<EXPLOSION_ANIMATION_TYPE> pending;
    std::int32_t age;
    StoredData<EXPLOSION_ANIMATION> animations;
    EXPLOSION_PART_REF part;
    std::int32_t attached;
    std::uint32_t team;
    std::int32_t frame, orientation;
    ExplPosition position;
    StoredData<SPRITE> sprite;
    StoredData<EXPLOSION> previous, next;
};
DK_ASSERT_SIZE(EXPLOSION, 0x44);
DK_ASSERT_OFFSET(EXPLOSION, terminate, 0x08);
DK_ASSERT_OFFSET(EXPLOSION, part, 0x18);
DK_ASSERT_OFFSET(EXPLOSION, attached, 0x20);
DK_ASSERT_OFFSET(EXPLOSION, position, 0x30);
DK_ASSERT_OFFSET(EXPLOSION, previous, 0x3C);
DK_ASSERT_OFFSET(EXPLOSION, next, 0x40);

} // namespace dk
