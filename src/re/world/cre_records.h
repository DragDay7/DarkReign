#pragma once

#include "platform/dk_platform.h"

namespace dk {
struct CRE_ROW {
    std::int32_t word_count;
    StoredData<std::uint16_t> words;
};

struct CRE_MAP {
    std::int32_t row_count;
    StoredData<StoredData<CRE_ROW>> rows;
};

DK_ASSERT_SIZE(CRE_ROW, 8);
DK_ASSERT_SIZE(CRE_MAP, 8);
DK_ASSERT_OFFSET(CRE_ROW, words, 4);
DK_ASSERT_OFFSET(CRE_MAP, rows, 4);
}
