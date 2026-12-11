#pragma once

#include "core/gll_records.h"

namespace dk {

struct END_CRITERIA {
    std::uint16_t kind;
    std::uint8_t payload[0x1A];
};
DK_ASSERT_SIZE(END_CRITERIA, 0x1C);
DK_ASSERT_OFFSET(END_CRITERIA, kind, 0);
DK_ASSERT_OFFSET(END_CRITERIA, payload, 2);

struct END_CONDITION {
    std::int32_t arguments[4];
    StoredData<END_CRITERIA> criteria;
    char description[0x3C];
};
DK_ASSERT_SIZE(END_CONDITION, 0x50);
DK_ASSERT_OFFSET(END_CONDITION, arguments, 0);
DK_ASSERT_OFFSET(END_CONDITION, criteria, 0x10);
DK_ASSERT_OFFSET(END_CONDITION, description, 0x14);

struct END_STATE {
    StoredData<GLL> conditions;
    StoredData<GLL> action_lists[8];
    std::uint8_t unknown_0x24[0x24];
    StoredData<void> allocated_data;
    std::uint8_t unknown_0x4C[4];
};
DK_ASSERT_SIZE(END_STATE, 0x50);
DK_ASSERT_OFFSET(END_STATE, conditions, 0);
DK_ASSERT_OFFSET(END_STATE, action_lists, 4);
DK_ASSERT_OFFSET(END_STATE, unknown_0x24, 0x24);
DK_ASSERT_OFFSET(END_STATE, allocated_data, 0x48);
DK_ASSERT_OFFSET(END_STATE, unknown_0x4C, 0x4C);

struct END_TREE {
    StoredData<GLL> states;
    std::int32_t current, unknown_0x08, unknown_0x0C;
    StoredData<void> allocated_data;
};
DK_ASSERT_SIZE(END_TREE, 0x14);
DK_ASSERT_OFFSET(END_TREE, states, 0);
DK_ASSERT_OFFSET(END_TREE, current, 4);
DK_ASSERT_OFFSET(END_TREE, unknown_0x08, 8);
DK_ASSERT_OFFSET(END_TREE, unknown_0x0C, 0xC);
DK_ASSERT_OFFSET(END_TREE, allocated_data, 0x10);

} // namespace dk
