#pragma once

#include "platform/dk_platform.h"

namespace dk {
#pragma pack(push, 1)
struct FONT {
    StoredData<std::uint8_t> pixels;
    std::int32_t width;
    std::int32_t height;
    std::uint8_t widths[256];
    std::int16_t offsets[256];
    std::uint8_t color;
    std::uint8_t unknown_0x30D[0x13];
};
DK_ASSERT_SIZE(FONT, 0x320);
DK_ASSERT_OFFSET(FONT, width, 0x04);
DK_ASSERT_OFFSET(FONT, height, 0x08);
DK_ASSERT_OFFSET(FONT, widths, 0x0C);
DK_ASSERT_OFFSET(FONT, offsets, 0x10C);
DK_ASSERT_OFFSET(FONT, color, 0x30C);

struct JAPANESE_FONT {
    std::uint8_t unknown_0x00[0x10];
    std::uint32_t glyph_count;
    StoredData<std::uint8_t> pixels;
    std::uint32_t pitch, width, height;
    std::uint8_t left[0x22B0];
    std::uint8_t widths[0x22B0];
};
DK_ASSERT_SIZE(JAPANESE_FONT, 0x4584);
DK_ASSERT_OFFSET(JAPANESE_FONT, glyph_count, 0x10);
DK_ASSERT_OFFSET(JAPANESE_FONT, pixels, 0x14);
DK_ASSERT_OFFSET(JAPANESE_FONT, pitch, 0x18);
DK_ASSERT_OFFSET(JAPANESE_FONT, width, 0x1C);
DK_ASSERT_OFFSET(JAPANESE_FONT, height, 0x20);
DK_ASSERT_OFFSET(JAPANESE_FONT, left, 0x24);
DK_ASSERT_OFFSET(JAPANESE_FONT, widths, 0x22D4);
#pragma pack(pop)
} // namespace dk
