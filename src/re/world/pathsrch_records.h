#pragma once

#include "platform/dk_platform.h"
#include "world/path_records.h"

namespace dk {
struct UNIT;

#pragma pack(push, 1)
struct PATH_UNIT_REF {
    StoredData<UNIT> unit;
    std::int32_t generation;
};

struct PATH_UNIT_QUEUE {
    PATH_UNIT_REF entries[1000];
    std::uint32_t append_index;
    std::uint32_t read_index;
    std::int32_t count;
    std::uint32_t work;
};

struct PATH_CELL {
    std::uint8_t stamp;
    std::uint16_t cost;
    std::uint16_t score;
    std::uint8_t flags;
};
#pragma pack(pop)

DK_ASSERT_SIZE(PATH_UNIT_REF, 0x08);
DK_ASSERT_OFFSET(PATH_UNIT_REF, unit, 0x00);
DK_ASSERT_OFFSET(PATH_UNIT_REF, generation, 0x04);
DK_ASSERT_SIZE(PATH_UNIT_QUEUE, 0x1F50);
DK_ASSERT_OFFSET(PATH_UNIT_QUEUE, entries, 0x0000);
DK_ASSERT_OFFSET(PATH_UNIT_QUEUE, append_index, 0x1F40);
DK_ASSERT_OFFSET(PATH_UNIT_QUEUE, read_index, 0x1F44);
DK_ASSERT_OFFSET(PATH_UNIT_QUEUE, count, 0x1F48);
DK_ASSERT_OFFSET(PATH_UNIT_QUEUE, work, 0x1F4C);
DK_ASSERT_SIZE(PATH_CELL, 0x06);
DK_ASSERT_OFFSET(PATH_CELL, stamp, 0x00);
DK_ASSERT_OFFSET(PATH_CELL, cost, 0x01);
DK_ASSERT_OFFSET(PATH_CELL, score, 0x03);
DK_ASSERT_OFFSET(PATH_CELL, flags, 0x05);

struct PATH_POINT {
    std::int32_t x, y;
};
DK_ASSERT_SIZE(PATH_POINT, 8);

struct PATH_FRONTIER {
    std::uint32_t count;
    std::uint32_t capacity;
    StoredData<std::uint32_t> entries;
};
DK_ASSERT_SIZE(PATH_FRONTIER, 0x0C);
DK_ASSERT_OFFSET(PATH_FRONTIER, entries, 0x08);

using PathRow = StoredData<PATH_CELL>;
DK_GLOBAL(StoredData<PATH_FRONTIER>, path_frontier, 0x0074F4E4U)
DK_GLOBAL(StoredData<PathRow>, path_cell_rows, 0x0074F4E8U)
DK_GLOBAL(StoredData<UNIT>, path_current_unit, 0x0074F4F0U)
DK_GLOBAL_ARRAY(PATH_UNIT_QUEUE, path_unit_queues, 9, 0x0074F534U)
DK_GLOBAL(PATH, path_search_result, 0x00760F60U)
} // namespace dk
