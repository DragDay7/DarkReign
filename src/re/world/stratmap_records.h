#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct AI_TEAM;

struct STRATEGY_MAP {
    StoredData<AI_TEAM> teams[9];
    std::uint32_t field_0x24; // Partition rows.
    std::uint32_t field_0x28; // Partition columns.
    std::uint32_t field_0x2C; // Tiles per partition.
    std::uint32_t field_0x30;
    std::uint32_t field_0x34;
};
DK_ASSERT_SIZE(STRATEGY_MAP, 0x38);
DK_ASSERT_OFFSET(STRATEGY_MAP, teams, 0);
DK_ASSERT_OFFSET(STRATEGY_MAP, field_0x24, 0x24);
DK_ASSERT_OFFSET(STRATEGY_MAP, field_0x28, 0x28);
DK_ASSERT_OFFSET(STRATEGY_MAP, field_0x2C, 0x2C);
DK_ASSERT_OFFSET(STRATEGY_MAP, field_0x30, 0x30);
DK_ASSERT_OFFSET(STRATEGY_MAP, field_0x34, 0x34);

// Per-team NR_Ptr_Matrix(0, rows - 1, 0, columns - 1). Table and
// rows are separate allocations; cells borrow squad references.
using StrategyPartitionCell = StoredData<void>;
using StrategyPartitionRow = StoredData<StrategyPartitionCell>;
DK_ASSERT_SIZE(StrategyPartitionCell, 4);
DK_ASSERT_SIZE(StrategyPartitionRow, 4);

} // namespace dk
