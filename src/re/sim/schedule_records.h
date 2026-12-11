#pragma once

#include "ai/ai_team_records.h"

namespace dk {

struct ScheduleSortEntry {
    StoredData<void> data;
    std::byte padding[4];
    double key;
};
using ScheduleSortSlot = StoredData<ScheduleSortEntry>;
struct ScheduleSortList {
    StoredData<ScheduleSortSlot> entries;
    std::int32_t count, capacity;
};
struct SCHEDULE_MATCH {
    StoredData<AI_SQUAD> destination, source;
    StoredData<AiTeamTargetCell> goal;
    std::int32_t matched_first, matched_second, source_strength, unknown_0x18;
    float score;
    std::int32_t retained;
};
DK_ASSERT_SIZE(ScheduleSortEntry, 0x10);
DK_ASSERT_OFFSET(ScheduleSortEntry, key, 8);
DK_ASSERT_SIZE(ScheduleSortSlot, 4);
DK_ASSERT_SIZE(ScheduleSortList, 0x0C);
DK_ASSERT_OFFSET(ScheduleSortList, count, 4);
DK_ASSERT_OFFSET(ScheduleSortList, capacity, 8);
DK_ASSERT_SIZE(SCHEDULE_MATCH, 0x24);
DK_ASSERT_OFFSET(SCHEDULE_MATCH, source, 4);
DK_ASSERT_OFFSET(SCHEDULE_MATCH, goal, 8);
DK_ASSERT_OFFSET(SCHEDULE_MATCH, retained, 0x20);

} // namespace dk
