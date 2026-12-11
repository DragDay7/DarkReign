#pragma once

#include "platform/dk_platform.h"

namespace dk {
struct SPRITE;

#pragma pack(push, 1)
struct ANIM_FRAME_RANGE {
    std::int32_t first, last, duration;
    StoredData<ANIM_FRAME_RANGE> next;
};
DK_ASSERT_SIZE(ANIM_FRAME_RANGE, 0x10);
DK_ASSERT_OFFSET(ANIM_FRAME_RANGE, first, 0x00);
DK_ASSERT_OFFSET(ANIM_FRAME_RANGE, last, 0x04);
DK_ASSERT_OFFSET(ANIM_FRAME_RANGE, duration, 0x08);
DK_ASSERT_OFFSET(ANIM_FRAME_RANGE, next, 0x0C);

struct ANIM {
    char name[64];
    std::int32_t id;
    StoredData<SPRITE> sprite;
    StoredData<ANIM_FRAME_RANGE> head;
    StoredData<ANIM_FRAME_RANGE> tail;
    StoredData<ANIM> link;
    std::uint8_t loops;
    std::uint8_t padding[3];
    StoredData<ANIM> next;
};
DK_ASSERT_SIZE(ANIM, 0x5C);
DK_ASSERT_OFFSET(ANIM, id, 0x40);
DK_ASSERT_OFFSET(ANIM, sprite, 0x44);
DK_ASSERT_OFFSET(ANIM, head, 0x48);
DK_ASSERT_OFFSET(ANIM, tail, 0x4C);
DK_ASSERT_OFFSET(ANIM, link, 0x50);
DK_ASSERT_OFFSET(ANIM, loops, 0x54);
DK_ASSERT_OFFSET(ANIM, next, 0x58);

struct ANIM_ITERATOR {
    StoredData<ANIM> type;
    StoredData<ANIM_FRAME_RANGE> range;
    std::int32_t frame, step, remaining;
    StoredData<SPRITE> sprite;
    std::int32_t display_frame;
    std::uint8_t finished, frame_changed, type_changed, loops;
};
#pragma pack(pop)
DK_ASSERT_SIZE(ANIM_ITERATOR, 0x20);
DK_ASSERT_OFFSET(ANIM_ITERATOR, type, 0x00);
DK_ASSERT_OFFSET(ANIM_ITERATOR, range, 0x04);
DK_ASSERT_OFFSET(ANIM_ITERATOR, frame, 0x08);
DK_ASSERT_OFFSET(ANIM_ITERATOR, step, 0x0C);
DK_ASSERT_OFFSET(ANIM_ITERATOR, remaining, 0x10);
DK_ASSERT_OFFSET(ANIM_ITERATOR, sprite, 0x14);
DK_ASSERT_OFFSET(ANIM_ITERATOR, display_frame, 0x18);
DK_ASSERT_OFFSET(ANIM_ITERATOR, finished, 0x1C);
DK_ASSERT_OFFSET(ANIM_ITERATOR, frame_changed, 0x1D);
DK_ASSERT_OFFSET(ANIM_ITERATOR, type_changed, 0x1E);
DK_ASSERT_OFFSET(ANIM_ITERATOR, loops, 0x1F);
} // namespace dk
