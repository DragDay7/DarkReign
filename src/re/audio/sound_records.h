#pragma once

#include "platform/dk_platform.h"

namespace dk {
struct SOUND_ASSET;

struct SOUND_EFFECT {
    std::int32_t id;
    std::int32_t volume;
    std::int32_t loops;
    StoredData<SOUND_ASSET> asset;
};
DK_ASSERT_SIZE(SOUND_EFFECT, 0x10);
DK_ASSERT_OFFSET(SOUND_EFFECT, id, 0x00);
DK_ASSERT_OFFSET(SOUND_EFFECT, volume, 0x04);
DK_ASSERT_OFFSET(SOUND_EFFECT, loops, 0x08);
DK_ASSERT_OFFSET(SOUND_EFFECT, asset, 0x0C);

inline SOUND_EFFECT ClearedSoundEffect() noexcept { return {-1, -1, -1, nullptr}; }

struct SOUND_EFFECT_NODE {
    SOUND_EFFECT effect;
    StoredData<SOUND_EFFECT_NODE> next;
};
DK_ASSERT_SIZE(SOUND_EFFECT_NODE, 0x14);
DK_ASSERT_OFFSET(SOUND_EFFECT_NODE, effect, 0x00);
DK_ASSERT_OFFSET(SOUND_EFFECT_NODE, next, 0x10);

struct RESERVED_VOICE {
    std::int32_t index;
    std::int32_t queued;
    StoredData<SOUND_EFFECT_NODE> head;
    StoredData<SOUND_EFFECT_NODE> tail;
};
DK_ASSERT_SIZE(RESERVED_VOICE, 0x10);
DK_ASSERT_OFFSET(RESERVED_VOICE, index, 0x00);
DK_ASSERT_OFFSET(RESERVED_VOICE, queued, 0x04);
DK_ASSERT_OFFSET(RESERVED_VOICE, head, 0x08);
DK_ASSERT_OFFSET(RESERVED_VOICE, tail, 0x0C);
} // namespace dk
