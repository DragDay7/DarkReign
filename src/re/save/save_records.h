#pragma once

#include "platform/dk_platform.h"

namespace dk {
struct SAVE_BLOCK_NODE {
    StoredData<void> address;
    std::uint32_t id;
    std::uint32_t descriptor;
    StoredData<SAVE_BLOCK_NODE> next;
    StoredData<SAVE_BLOCK_NODE> left;
    StoredData<SAVE_BLOCK_NODE> right;
    std::uint32_t unknown_0x18;
};
DK_ASSERT_SIZE(SAVE_BLOCK_NODE, 0x1C);
DK_ASSERT_OFFSET(SAVE_BLOCK_NODE, id, 0x04);
DK_ASSERT_OFFSET(SAVE_BLOCK_NODE, descriptor, 0x08);
DK_ASSERT_OFFSET(SAVE_BLOCK_NODE, next, 0x0C);
DK_ASSERT_OFFSET(SAVE_BLOCK_NODE, left, 0x10);
DK_ASSERT_OFFSET(SAVE_BLOCK_NODE, right, 0x14);

using SavePointerSlot = StoredData<void>;
struct SAVE_PTR_PAGE {
    SavePointerSlot fields[256];
    StoredData<SAVE_PTR_PAGE> next;
};
DK_ASSERT_SIZE(SAVE_PTR_PAGE, 0x404);
DK_ASSERT_OFFSET(SAVE_PTR_PAGE, next, 0x400);

DK_GLOBAL(std::uint32_t, save_mode, 0x00718A3CU)
} // namespace dk
