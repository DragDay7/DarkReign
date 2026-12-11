#pragma once

#include "platform/dk_platform.h"

namespace dk {
#pragma pack(push, 1)
struct SPRITE_SECTION {
    std::int32_t x, y, scale, hotspot_count;
};
DK_ASSERT_SIZE(SPRITE_SECTION, 0x10);
DK_ASSERT_OFFSET(SPRITE_SECTION, hotspot_count, 0x0C);

struct SPRITE_HOTSPOT {
    std::uint8_t x, y, kind;
};
DK_ASSERT_SIZE(SPRITE_HOTSPOT, 3);

struct SPRITE_IMAGE {
    std::uint32_t pixel_offset, hotspot_offset;
};
DK_ASSERT_SIZE(SPRITE_IMAGE, 8);
DK_ASSERT_OFFSET(SPRITE_IMAGE, hotspot_offset, 4);

struct SPRITE {
    char name[261];
    std::uint8_t padding_0x105[3];
    std::int32_t caps;
    std::int32_t references;
    std::int32_t frames;
    std::int32_t rotations;
    std::int32_t width;
    std::int32_t height;
    std::int32_t hotspots;
    std::int32_t sections;
    StoredData<std::uint32_t> image_indices;
    StoredData<SPRITE_SECTION> section_data;
    StoredData<std::uint32_t> frame_geometry;
    StoredData<SPRITE_IMAGE> image_data;
    StoredData<std::uint8_t> pixels;
    StoredData<SPRITE_HOTSPOT> hotspot_data;
    StoredData<SPRITE> next;
    StoredData<SPRITE> previous;
    std::uint32_t allocated_bytes;
    std::int32_t alternate_pack;
};
#pragma pack(pop)
DK_ASSERT_SIZE(SPRITE, 0x150);
DK_ASSERT_OFFSET(SPRITE, caps, 0x108);
DK_ASSERT_OFFSET(SPRITE, references, 0x10C);
DK_ASSERT_OFFSET(SPRITE, frames, 0x110);
DK_ASSERT_OFFSET(SPRITE, rotations, 0x114);
DK_ASSERT_OFFSET(SPRITE, width, 0x118);
DK_ASSERT_OFFSET(SPRITE, height, 0x11C);
DK_ASSERT_OFFSET(SPRITE, hotspots, 0x120);
DK_ASSERT_OFFSET(SPRITE, sections, 0x124);
DK_ASSERT_OFFSET(SPRITE, image_indices, 0x128);
DK_ASSERT_OFFSET(SPRITE, section_data, 0x12C);
DK_ASSERT_OFFSET(SPRITE, frame_geometry, 0x130);
DK_ASSERT_OFFSET(SPRITE, image_data, 0x134);
DK_ASSERT_OFFSET(SPRITE, pixels, 0x138);
DK_ASSERT_OFFSET(SPRITE, hotspot_data, 0x13C);
DK_ASSERT_OFFSET(SPRITE, next, 0x140);
DK_ASSERT_OFFSET(SPRITE, previous, 0x144);
DK_ASSERT_OFFSET(SPRITE, allocated_bytes, 0x148);
DK_ASSERT_OFFSET(SPRITE, alternate_pack, 0x14C);
} // namespace dk
