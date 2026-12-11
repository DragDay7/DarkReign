#pragma once

#include "platform/dk_platform.h"

namespace dk {
#pragma pack(push, 1)
struct GRAPH_CLIP_RECT {
    std::int32_t x, y, width, height;
};
DK_ASSERT_SIZE(GRAPH_CLIP_RECT, 0x10);
DK_ASSERT_OFFSET(GRAPH_CLIP_RECT, x, 0x00);
DK_ASSERT_OFFSET(GRAPH_CLIP_RECT, y, 0x04);
DK_ASSERT_OFFSET(GRAPH_CLIP_RECT, width, 0x08);
DK_ASSERT_OFFSET(GRAPH_CLIP_RECT, height, 0x0C);

struct GRAPH_DIRTY_GRID {
    StoredData<std::uint8_t> cells;
    std::uint32_t borrowed;
    std::int32_t columns;
    std::int32_t rows;
};
DK_ASSERT_SIZE(GRAPH_DIRTY_GRID, 0x10);
DK_ASSERT_OFFSET(GRAPH_DIRTY_GRID, cells, 0x00);
DK_ASSERT_OFFSET(GRAPH_DIRTY_GRID, borrowed, 0x04);
DK_ASSERT_OFFSET(GRAPH_DIRTY_GRID, columns, 0x08);
DK_ASSERT_OFFSET(GRAPH_DIRTY_GRID, rows, 0x0C);

struct GRAPH_SCREEN_MOVE {
    StoredData<const std::uint8_t> source;
    std::int32_t source_step;
    std::uint32_t secondary_source;
    std::int32_t secondary_source_step;
    std::uint32_t fog;
    std::int32_t fog_step;
    StoredData<std::uint8_t> dest;
    std::uint32_t secondary_dest;
    std::int32_t dest_step;
    std::int32_t dest_offset;
    std::int32_t columns;
    std::int32_t source_delay;
    std::int32_t source_rows;
    std::uint8_t unknown_0x34[8];
    std::int32_t fog_delay;
    std::int32_t fog_rows;
    std::int32_t rows;
};
DK_ASSERT_SIZE(GRAPH_SCREEN_MOVE, 0x48);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, source, 0x00);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, source_step, 0x04);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, secondary_source, 0x08);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, secondary_source_step, 0x0C);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, fog, 0x10);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, fog_step, 0x14);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, dest, 0x18);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, secondary_dest, 0x1C);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, dest_step, 0x20);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, dest_offset, 0x24);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, columns, 0x28);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, source_delay, 0x2C);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, source_rows, 0x30);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, fog_delay, 0x3C);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, fog_rows, 0x40);
DK_ASSERT_OFFSET(GRAPH_SCREEN_MOVE, rows, 0x44);

struct TILE_BITMAP {
    StoredData<std::uint8_t> pixels;
    std::uint32_t flags;
    std::int32_t width;
    std::int32_t height;
};
DK_ASSERT_SIZE(TILE_BITMAP, 16);
DK_ASSERT_OFFSET(TILE_BITMAP, pixels, 0);
DK_ASSERT_OFFSET(TILE_BITMAP, flags, 4);
DK_ASSERT_OFFSET(TILE_BITMAP, width, 8);
DK_ASSERT_OFFSET(TILE_BITMAP, height, 12);
#pragma pack(pop)
} // namespace dk
