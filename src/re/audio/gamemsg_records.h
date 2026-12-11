#pragma once

#include "audio/sound_records.h"

namespace dk {

#pragma pack(push, 1)
struct BlipForm {
    std::int32_t kind, color, life, speed, repeats;
    StoredData<BlipForm> next;
};
DK_ASSERT_SIZE(BlipForm, 0x18);
DK_ASSERT_OFFSET(BlipForm, kind, 0x00);
DK_ASSERT_OFFSET(BlipForm, color, 0x04);
DK_ASSERT_OFFSET(BlipForm, life, 0x08);
DK_ASSERT_OFFSET(BlipForm, speed, 0x0C);
DK_ASSERT_OFFSET(BlipForm, repeats, 0x10);
DK_ASSERT_OFFSET(BlipForm, next, 0x14);

struct GAME_MSG {
    char name[0x40];
    std::int32_t type;
    StoredData<SOUND_EFFECT_NODE> sounds;
    std::uint8_t queue_sounds;
    std::uint8_t padding_0x49[3];
    std::int32_t sound_type;
    std::uint8_t force_string;
    std::uint8_t padding_0x51[3];
    StoredData<BlipForm> blip;
    char text[0x100];
    std::uint32_t type_time;
    std::uint32_t last_trigger;
    StoredData<GAME_MSG> next;
};
#pragma pack(pop)
DK_ASSERT_SIZE(GAME_MSG, 0x164);
DK_ASSERT_OFFSET(GAME_MSG, name, 0x00);
DK_ASSERT_OFFSET(GAME_MSG, type, 0x40);
DK_ASSERT_OFFSET(GAME_MSG, sounds, 0x44);
DK_ASSERT_OFFSET(GAME_MSG, queue_sounds, 0x48);
DK_ASSERT_OFFSET(GAME_MSG, sound_type, 0x4C);
DK_ASSERT_OFFSET(GAME_MSG, force_string, 0x50);
DK_ASSERT_OFFSET(GAME_MSG, blip, 0x54);
DK_ASSERT_OFFSET(GAME_MSG, text, 0x58);
DK_ASSERT_OFFSET(GAME_MSG, type_time, 0x158);
DK_ASSERT_OFFSET(GAME_MSG, last_trigger, 0x15C);
DK_ASSERT_OFFSET(GAME_MSG, next, 0x160);

} // namespace dk
