#pragma once

#include "ai/aip_records.h"

namespace dk {

struct AibuildTeamListCell {
    // Borrowed UNIT arena reference or raw building ID, depending on the list.
    portmaster::LegacyWord payload;
    portmaster::LegacyRef<AibuildTeamListCell> next, previous;
};

struct AibuildTeamList {
    std::int32_t modified;
    portmaster::LegacyRef<void> cached_cell;
    std::int32_t count;
    portmaster::LegacyRef<void> head, tail;
};

struct AibuildQueueNode {
    std::int32_t count, id, account, kind;
    portmaster::LegacyRef<AipPriorityNode> nodes;
    std::int32_t node;
};

struct AibuildQueue {
    std::int32_t cursor, count, requested;
    AibuildQueueNode nodes[40];
};

struct AibuildConstructionSite {
    std::int32_t radius, timeout, searching;
};

// AIBuild-owned portion of AI_TEAM. The overall AI team/strategy layout
// belongs to its own subsystem; no native pointers are stored here.
struct AibuildTeamConstruction {
    static constexpr unsigned team_size = 0x1028;
    static constexpr unsigned offset = 0xF0;
    enum ListIndex { unassigned_crews, unassigned_transports, assigned_transports, consumer_water, consumer_mineral };

    portmaster::LegacyRef<AipConstructionProgram> program;
    std::int32_t pending_credits;
    std::int32_t balances[32], weights[32];
    float total_weight;
    std::int32_t reserves[32];
    std::int32_t has_budget, base_x, base_y;
    AibuildTeamList lists[5];
    std::int32_t required_transports;
    AibuildQueue queue;
    AibuildConstructionSite sites[200];
    std::int32_t last_process;
};

DK_ASSERT_SIZE(AibuildTeamList, 0x14);
DK_ASSERT_SIZE(AibuildTeamListCell, 0x0C);
DK_ASSERT_OFFSET(AibuildTeamListCell, next, 4);
DK_ASSERT_OFFSET(AibuildTeamListCell, previous, 8);
DK_ASSERT_OFFSET(AibuildTeamList, count, 8);
DK_ASSERT_OFFSET(AibuildTeamList, head, 0xC);
DK_ASSERT_OFFSET(AibuildTeamList, tail, 0x10);
DK_ASSERT_SIZE(AibuildQueueNode, 0x18);
DK_ASSERT_SIZE(AibuildQueue, 0x3CC);
DK_ASSERT_SIZE(AibuildConstructionSite, 0x0C);
DK_ASSERT_SIZE(AibuildTeamConstruction, 0xF30);
DK_ASSERT_OFFSET(AibuildTeamConstruction, program, 0);
DK_ASSERT_OFFSET(AibuildTeamConstruction, balances, 0xF8 - 0xF0);
DK_ASSERT_OFFSET(AibuildTeamConstruction, weights, 0x178 - 0xF0);
DK_ASSERT_OFFSET(AibuildTeamConstruction, total_weight, 0x1F8 - 0xF0);
DK_ASSERT_OFFSET(AibuildTeamConstruction, reserves, 0x1FC - 0xF0);
DK_ASSERT_OFFSET(AibuildTeamConstruction, has_budget, 0x27C - 0xF0);
DK_ASSERT_OFFSET(AibuildTeamConstruction, lists, 0x288 - 0xF0);
static_assert(AibuildTeamConstruction::offset + offsetof(AibuildTeamConstruction, lists) +
              sizeof(AibuildTeamList) * AibuildTeamConstruction::consumer_mineral == 0x2D8);
DK_ASSERT_OFFSET(AibuildTeamConstruction, queue, 0x2F0 - 0xF0);
DK_ASSERT_OFFSET(AibuildTeamConstruction, sites, 0x6BC - 0xF0);
DK_ASSERT_OFFSET(AibuildTeamConstruction, last_process, 0x101C - 0xF0);

} // namespace dk
