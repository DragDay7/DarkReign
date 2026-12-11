#pragma once

#include "core/dk_structs.h"

namespace dk {

struct AI_SQUAD {
    std::int32_t id;
    std::int16_t x, y;
    C_LINKED_LIST units;
    std::int32_t matched_first, matched_second, initial_first, initial_second;
    SCHEDULE_GOAL* goal;
    std::int32_t travel;
    std::int32_t strength, first_strength, second_strength;
    std::int32_t retained, temporary;
    AI_TEAM* owner;
};

struct SCHEDULE_MATCH {
    AI_SQUAD* destination;
    AI_SQUAD* source;
    SCHEDULE_GOAL* goal;
    std::int32_t matched_first, matched_second, source_strength, unknown_0x18;
    float score;
    std::int32_t retained;
};

struct AITargetCell {
    std::int32_t priority_00, unknown_04, priority_08, threat, relaxed_threat;
    float death_differential;
    std::int32_t unit_count, priority_1c, priority_20, priority_24, priority_28, priority_2c, priority_30, priority_34;
    std::int32_t field_38, field_3c, field_40;
    std::uint16_t x, y;
    std::int32_t matched_first, matched_second, desired_second, minimum_second, desired_first, minimum_first;
    AI_SQUAD* squad;
    std::int32_t assigned, squad_kind, field_6c;
    std::uint8_t field_70;
};

void Schedule_Planning_Status_Reset(AI_TEAM* team);
void Schedule_Clean_Up(AI_TEAM* team);
void Schedule_Subschedule_Clean_Up(AI_TEAM* team);
void Schedule_Reset_Subschedule(AI_TEAM* team);
int Schedule_Is_Goal_Satisfied(SCHEDULE_GOAL* goal, int* first, int* second);
double Schedule_Distance_From_Squad_To_Goal(const STRATEGY_MAP* map, const AI_SQUAD* squad,
                                                       const SCHEDULE_GOAL* goal);
void Schedule_Classify_Goal(const STRATEGY_MAP* map, AI_TEAM* team, SCHEDULE_GOAL* goal, int row, int col);
void Schedule_Compute_Flow_Values(const STRATEGY_MAP* map, AI_TEAM* team, SCHEDULE_GOAL* goal, int row, int col);
float Schedule_Compute_Matching_Value(const STRATEGY_MAP* map, AI_TEAM* team, const AI_SQUAD* squad,
                                                 SCHEDULE_GOAL* goal, int row, int col);
double Schedule_Compute_Raw_Goal_Priority(const STRATEGY_MAP* map, AI_TEAM* team,
                                                     SCHEDULE_GOAL* goal, int row, int col);
int Schedule_Prepare_Goals(const STRATEGY_MAP* map, AI_TEAM* team);
int Schedule_Prepare_Squads(AI_TEAM* team);
void Schedule_Init_Subscheduling(AI_TEAM* team);
int Schedule_Init_Precomputation(const STRATEGY_MAP* map, AI_TEAM* team);
int Schedule_Precompute_Matches(const STRATEGY_MAP* map, AI_TEAM* team);
int Schedule_Match_Resources_One_Pass(const STRATEGY_MAP* map, AI_TEAM* team);
int Schedule_Is_Match_Undercommitted(const STRATEGY_MAP* map, const SCHEDULE_MATCH* match);
int Schedule_Free_Undercommitted_Troops(const STRATEGY_MAP* map, AI_TEAM* team);
void Schedule_Check_Fully_Done(AI_TEAM* team);
int Schedule_Match_Resources(const STRATEGY_MAP* map, AI_TEAM* team);
int Schedule_Update_Squads(const STRATEGY_MAP* map, AI_TEAM* team);
void Schedule_Fill_Last_Priorities(const STRATEGY_MAP* map, AI_TEAM* team);
void Schedule_Allocate_Remaining_Troops(const STRATEGY_MAP* map, AI_TEAM* team);
void Schedule_Send_Groups_On_Missions(const STRATEGY_MAP* map, AI_TEAM* team);

} // namespace dk
