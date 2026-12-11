#pragma once

#include "platform/dk_platform.h"

namespace dk {
// Line_GetElement (0046C9C0) uses a 14-byte stride; 0046CA03 computes its address.
struct MAPCELL {
    std::uint8_t pad_0x00[4];
    std::uint16_t tile_variants;
    std::uint16_t seen_tile_variants;
    std::uint16_t terrain_flags;
    std::uint8_t shade_flags;
    std::uint8_t effect_run;
    std::uint16_t height_word;
};
DK_ASSERT_SIZE(MAPCELL, 14);
DK_ASSERT_OFFSET(MAPCELL, tile_variants, 4);
DK_ASSERT_OFFSET(MAPCELL, seen_tile_variants, 6);
DK_ASSERT_OFFSET(MAPCELL, terrain_flags, 8);
DK_ASSERT_OFFSET(MAPCELL, shade_flags, 10);
DK_ASSERT_OFFSET(MAPCELL, effect_run, 11);
DK_ASSERT_OFFSET(MAPCELL, height_word, 12);

DK_GLOBAL(std::int32_t, map_width, 0x005E5A7CU)
DK_GLOBAL(std::int32_t, map_height, 0x005E5A80U)
DK_GLOBAL(std::int32_t, line_initialized, 0x005E5A84U)
DK_GLOBAL(std::int32_t, line_element_warning, 0x005E5A88U)
DK_GLOBAL(std::int32_t, line_hyp_warning, 0x005E5A8CU)
using HypRow = StoredData<std::int32_t>;
using MapRow = StoredData<MAPCELL>;
DK_GLOBAL(StoredData<HypRow>, line_hyp_rows, 0x006441ACU)
DK_GLOBAL(StoredData<MapRow>, map_rows, 0x006441B0U)
} // namespace dk
