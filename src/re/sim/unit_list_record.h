#pragma once

#include "sim/unit_id_record.h"

namespace dk {

struct UNIT_LIST_NODE {
    UNIT_ID handle;
    StoredData<UNIT_LIST_NODE> next;
};
DK_ASSERT_SIZE(UNIT_LIST_NODE, 0xC);
DK_ASSERT_OFFSET(UNIT_LIST_NODE, handle, 0);
DK_ASSERT_OFFSET(UNIT_LIST_NODE, next, 8);

struct UNIT_LIST {
    std::int32_t count;
    StoredData<UNIT_LIST_NODE> head, tail;
};
DK_ASSERT_SIZE(UNIT_LIST, 0xC);
DK_ASSERT_OFFSET(UNIT_LIST, count, 0);
DK_ASSERT_OFFSET(UNIT_LIST, head, 4);
DK_ASSERT_OFFSET(UNIT_LIST, tail, 8);

} // namespace dk
