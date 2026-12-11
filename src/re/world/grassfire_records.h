#pragma once

#include "platform/dk_platform.h"

namespace dk {

using GrassfireRow = portmaster::LegacyRef<std::int32_t>;

// Retail scratch globals at 0x007275EC. Matrix rows are separately owned,
// zero-based allocations; front and back each include two border cells.
struct GrassfireScratchRecord {
    GrassfireRow front, copy, back;
    std::int32_t rows;
    portmaster::LegacyRef<GrassfireRow> matrix;
    std::int32_t columns;
};

DK_ASSERT_SIZE(GrassfireRow, 4);
DK_ASSERT_SIZE(GrassfireScratchRecord, 0x18);
DK_ASSERT_OFFSET(GrassfireScratchRecord, copy, 0x04);
DK_ASSERT_OFFSET(GrassfireScratchRecord, back, 0x08);
DK_ASSERT_OFFSET(GrassfireScratchRecord, rows, 0x0C);
DK_ASSERT_OFFSET(GrassfireScratchRecord, matrix, 0x10);
DK_ASSERT_OFFSET(GrassfireScratchRecord, columns, 0x14);

} // namespace dk
