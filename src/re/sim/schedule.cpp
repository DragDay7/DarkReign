#include "sim/schedule.h"
#include "sim/squad.h"

#include "core/dk_numeric.h"
#include "core/linklist.h"
#include "core/sortlist.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace dk {

namespace {

constexpr float excluded = -1.0e9F;
constexpr float priority_floor = -5.0e8F;
constexpr double extrema_start = 1.0e9;
constexpr double flow_baseline = 0.999999;

AI_TEAM& state(AI_TEAM* team) { return *team; }
int add(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) + std::uint32_t(b)); }
int sub(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) - std::uint32_t(b)); }
int mul(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) * std::uint32_t(b)); }
bool less_or_unordered(double lhs, double rhs) { return !(lhs >= rhs); }

AI_SQUAD* squad_at(AI_TEAM& team, int index) {
    return static_cast<AI_SQUAD*>(C_Linked_List_Return_Data_By_Number(&team.lists[1], index));
}

SCHEDULE_MATCH* match_at(C_LINKED_LIST* list, int index) {
    return static_cast<SCHEDULE_MATCH*>(C_Linked_List_Return_Data_By_Number(list, index));
}

void delete_match(SCHEDULE_MATCH* match) {
    ::dk::Squad_Matching_Delete(match);
}

void delete_squad(AI_SQUAD* squad) {
    ::dk::Squad_Delete(squad);
}

void compute_location(AI_SQUAD* squad) {
    ::dk::Squad_Compute_Location(squad);
}

void transfer_strength(AI_TEAM* team, AI_SQUAD* from, AI_SQUAD* to, int amount, int* transferred) {
    ::dk::Squad_Transfer_N_Strength_Points(
        team, from, to, amount, transferred);
}

void clear_sorted_matches(AI_TEAM& team) {
    for (int i = 0; i < team.sorted_matches->count; ++i) {
        auto* match = static_cast<SCHEDULE_MATCH*>(Sortlist_Return_Data_By_Number(team.sorted_matches, i));
        if (!match->retained) delete_match(match);
    }
    Sortlist_Delete(team.sorted_matches);
    team.sorted_matches = nullptr;
}

void clear_subschedule(AI_TEAM& team) {
    if (team.sorted_matches) {
        C_Linked_List_Empty(team.active_goals);
        clear_sorted_matches(team);
    }
}

void reset_subschedule(AI_TEAM& team) {
    team.sub_ready = team.matches_ready = team.storage_ready = team.resources_ready = team.squads_updated = 0;
    clear_subschedule(team);
}

bool satisfied(const SCHEDULE_GOAL& goal) {
    return goal.squad && goal.matched_first <= goal.squad->first_strength &&
           goal.matched_second <= goal.squad->second_strength;
}

bool undercommitted(const SCHEDULE_GOAL& goal) {
    return goal.desired_first > goal.matched_first || goal.minimum_first > goal.matched_second;
}

bool no_local_score(const SCHEDULE_GOAL& goal) {
    return !goal.unit_count && !goal.priority_2c && std::bit_cast<float>(goal.priority_30) == 0.0F &&
           std::bit_cast<float>(goal.priority_34) == 0.0F && !goal.field_38;
}

double distance(const STRATEGY_MAP& map, const AI_SQUAD& squad, const SCHEDULE_GOAL& goal) {
    const int size = static_cast<int>(map.field_0x2C);
    const int dx = sub(squad.x, add(mul(size, goal.x), size / 2));
    const int dy = sub(squad.y, add(mul(size, goal.y), size / 2));
    return std::sqrt(static_cast<double>(add(mul(dx, dx), mul(dy, dy))));
}

void check_fully_done(AI_TEAM& team) {
    if (team.goal_index >= 0 && sub(team.lists[0].count, team.assigned_strength) > 0) reset_subschedule(team);
}

void fill_last_priorities(const STRATEGY_MAP& map, AI_TEAM& team) {
    double highest = -extrema_start;
    double lowest = extrema_start;
    for (int row = 0; row < static_cast<int>(map.field_0x24); ++row) {
        for (int col = 0; col < static_cast<int>(map.field_0x28); ++col) {
            auto& goal = *team.targets[row][col];
            goal.priority_08 = goal.unknown_04;
            const auto priority = std::bit_cast<float>(goal.priority_08);
            if (!(priority > priority_floor)) continue;
            if (priority < lowest) lowest = priority;
            if (highest < priority) highest = priority;
        }
    }
    team.maximum_priority = highest;
    team.minimum_priority = lowest;
}

} // namespace

void Schedule_Planning_Status_Reset(AI_TEAM* owner) {
    auto& team = state(owner);
    team.squads_collected = team.clean = team.mapgrid_ready = team.resources_collected = team.squads_ready = 0;
    team.sub_ready = team.matches_ready = team.storage_ready = team.resources_ready = team.squads_updated = 0;
    team.missions_sent = team.assigned_strength = 0;
}

void Schedule_Clean_Up(AI_TEAM* owner) {
    auto& team = state(owner);
    if (team.sorted_goals) {
        Sortlist_Delete(team.sorted_goals);
        team.sorted_goals = nullptr;
    }
    if (team.active_goals) {
        C_Linked_List_Delete(team.active_goals);
        team.active_goals = nullptr;
    }
    if (team.sorted_matches) clear_sorted_matches(team);
    if (team.active_matches) {
        for (int i = 0; i < team.active_matches->count; ++i) {
            auto* match = match_at(team.active_matches, i);
            if (!match) continue;
            if (!team.squads_updated) {
                delete_squad(match->destination);
                match->destination = nullptr;
            }
            delete_match(match);
        }
        C_Linked_List_Delete(team.active_matches);
        team.active_matches = nullptr;
    }
    team.clean = 1;
}

void Schedule_Subschedule_Clean_Up(AI_TEAM* owner) {
    clear_subschedule(state(owner));
}

void Schedule_Reset_Subschedule(AI_TEAM* owner) {
    reset_subschedule(state(owner));
}

int Schedule_Is_Goal_Satisfied(SCHEDULE_GOAL* goal, int* first, int* second) {
    if (!satisfied(*goal)) return 0;
    *first = sub(goal->squad->first_strength, goal->desired_second);
    *second = sub(goal->squad->second_strength, goal->minimum_second);
    return 1;
}

double Schedule_Distance_From_Squad_To_Goal(const STRATEGY_MAP* map, const AI_SQUAD* squad,
                                                       const SCHEDULE_GOAL* goal) {
    return distance(*map, *squad, *goal);
}

void Schedule_Classify_Goal(const STRATEGY_MAP*, AI_TEAM* owner, SCHEDULE_GOAL* goal, int row, int col) {
    const auto& team = state(owner);
    const int territory = team.explored[row][col];
    if (!territory) {
        goal->squad_kind = team.explored_distance[row][col] > 1 ? 0 : 4;
        return;
    }
    const bool influence = team.control_distance[row][col] == 1;
    if (!goal->threat && std::bit_cast<float>(goal->priority_34) == 0.0F &&
        std::bit_cast<float>(goal->priority_30) == 0.0F && !goal->priority_2c &&
        territory == 1 && !goal->field_38 && !influence) goal->squad_kind = 0;
    else if (goal->priority_30 > 0) goal->squad_kind = 3;
    else if (!goal->threat && goal->priority_34 > 0) goal->squad_kind = 1;
    else if (goal->threat > 0) goal->squad_kind = 2;
    else if (goal->priority_2c > 0) goal->squad_kind = 8;
    else if (goal->field_38 > 0) goal->squad_kind = 5;
    else if (influence) goal->squad_kind = 6;
    else goal->squad_kind = territory == 2 ? 7 : 0;
}

void Schedule_Compute_Flow_Values(const STRATEGY_MAP*, AI_TEAM* owner, SCHEDULE_GOAL* goal, int row, int col) {
    goal->desired_second = goal->minimum_second = goal->matched_first = goal->matched_second = 0;
    const auto& team = state(owner);
    const auto& weights = *owner->profile;
    const double remaining_fraction = flow_baseline - weights.generic_ground_ratio;
    const int influence = team.control_distance[row][col] == 1;
    if (no_local_score(*goal) && !influence && team.explored[row][col] == 1) return;

    const int score_count = (goal->priority_34 > 0) + (goal->priority_30 > 0);
    const int has_score = goal->priority_2c > 0;
    const int alternate = team.explored[row][col] == 2;
    const int second = add(add(add(mul(weights.perimeter_max, influence), mul(weights.defense_max, score_count)),
                               mul(weights.resource_max, has_score)), goal->field_40);
    const int first = add(add(add(mul(weights.perimeter_min, influence), mul(weights.defense_min, score_count)),
                              mul(weights.resource_min, has_score)), goal->field_3c);
    goal->minimum_second = ftol_low_word(goal->priority_1c * weights.maximum_matching_ratio +
        add(second, mul(alternate, weights.exploration_max)) * weights.generic_ground_ratio);
    goal->minimum_first = ftol_low_word(goal->priority_1c * weights.minimum_matching_ratio +
        add(first, mul(alternate, weights.exploration_min)) * weights.generic_ground_ratio);
    goal->desired_second = ftol_low_word(goal->priority_20 * weights.maximum_matching_ratio + second * remaining_fraction);
    goal->desired_first = ftol_low_word(goal->priority_20 * weights.minimum_matching_ratio + first * remaining_fraction);
    if (goal->squad_kind == 4) {
        goal->minimum_first = weights.exploration_min;
        goal->minimum_second = weights.exploration_max;
    }
}

float Schedule_Compute_Matching_Value(const STRATEGY_MAP* map, AI_TEAM* owner, const AI_SQUAD* squad,
                                                 SCHEDULE_GOAL* goal, int row, int col) {
    const auto& team = state(owner);
    const int influence = team.control_distance[row][col];
    const int territory = team.explored[row][col];
    if (no_local_score(*goal) && influence != 1 && territory == 1) return excluded;
    const double travel = distance(*map, *squad, *goal);
    const auto& weights = *owner->profile;
    const int change = squad->goal && squad->goal != goal ? weights.persistence_priority : 0;
    double score;
    if (!map->field_0x34 && !territory) {
        score = weights.distance_priority * travel + static_cast<double>(sub(0, change)) +
                static_cast<double>(weights.exploration_priority);
    } else {
        score = static_cast<double>(mul(territory == 2, weights.exploration_priority)) +
                mul(influence == 1, weights.perimeter_priority) - change;
        score += mul(goal->threat, weights.threat_priority);
        score += mul(goal->field_38, weights.scripted_priority);
        score += static_cast<double>(weights.danger_priority) * goal->death_differential;
        score += static_cast<double>(weights.defend_buildings_priority) * std::bit_cast<float>(goal->priority_34);
        score += mul(goal->priority_2c, weights.resource_priority);
        score += static_cast<double>(weights.attack_enemy_base_priority) * std::bit_cast<float>(goal->priority_30);
        score += weights.distance_priority * travel;
    }
    const float result = static_cast<float>(score);
    if (less_or_unordered(std::bit_cast<float>(goal->priority_00), result))
        goal->priority_00 = std::bit_cast<int>(result);
    return result;
}

double Schedule_Compute_Raw_Goal_Priority(const STRATEGY_MAP* map, AI_TEAM* owner,
                                                     SCHEDULE_GOAL* goal, int row, int col) {
    const auto& team = state(owner);
    const int influence = team.control_distance[row][col];
    const int territory = team.explored[row][col];
    if (no_local_score(*goal) && influence != 1 && territory == 1) {
        goal->unknown_04 = std::bit_cast<int>(excluded);
        goal->squad_kind = 0;
        return excluded;
    }
    const auto& weights = *owner->profile;
    double score;
    if (!map->field_0x34 && !territory) {
        score = static_cast<double>(weights.distance_priority) * influence + weights.exploration_priority;
    } else {
        score = static_cast<double>(mul(territory == 2, weights.exploration_priority)) +
                mul(influence == 1, weights.perimeter_priority);
        if (goal->squad) score += weights.persistence_priority;
        score += mul(goal->field_38, weights.scripted_priority);
        score += mul(goal->threat, weights.threat_priority);
        score += static_cast<double>(weights.danger_priority) * goal->death_differential;
        score += static_cast<double>(weights.defend_buildings_priority) * std::bit_cast<float>(goal->priority_34);
        score += static_cast<double>(weights.attack_enemy_base_priority) * std::bit_cast<float>(goal->priority_30);
        score += mul(goal->priority_2c, weights.resource_priority);
        score += static_cast<double>(weights.distance_priority) * influence;
    }
    goal->unknown_04 = std::bit_cast<int>(static_cast<float>(score));
    return score;
}

int Schedule_Prepare_Goals(const STRATEGY_MAP* map, AI_TEAM* owner) {
    auto& team = state(owner);
    if (team.squads_ready) return 0;
    team.lowest_match = extrema_start;
    team.top_match = std::bit_cast<int>(0xC4653600U);
    team.sorted_goals = Sortlist_New(mul(static_cast<int>(map->field_0x24), static_cast<int>(map->field_0x28)));
    for (int row = 0; row < static_cast<int>(map->field_0x24); ++row) {
        for (int col = 0; col < static_cast<int>(map->field_0x28); ++col) {
            auto* goal = team.targets[row][col];
            Schedule_Classify_Goal(map, owner, goal, row, col);
            goal->unknown_04 = 0;
            if (goal->squad_kind) {
                const double priority = Schedule_Compute_Raw_Goal_Priority(map, owner, goal, row, col);
                if (goal->squad_kind) {
                    goal->priority_00 = std::bit_cast<int>(excluded);
                    Schedule_Compute_Flow_Values(map, owner, goal, row, col);
                    Sortlist_Add_Data(team.sorted_goals, goal, priority);
                }
            }
            goal->assigned = 0;
        }
    }
    team.goal_index = team.sorted_goals->count - 1;
    team.active_matches = C_Linked_List_New();
    team.active_goals = C_Linked_List_New();
    return 0;
}

int Schedule_Prepare_Squads(AI_TEAM* owner) {
    auto& team = state(owner);
    if (team.squads_ready) return 0;
    for (int i = 0; i < team.lists[1].count; ++i) {
        auto* squad = squad_at(team, i);
        compute_location(squad);
        squad->matched_first = 0;
        squad->initial_first = squad->units.count;
        squad->matched_second = 0;
        squad->initial_second = squad->units.count;
        squad->retained = squad->temporary = 0;
    }
    team.squads_ready = 1;
    return 1;
}

void Schedule_Init_Subscheduling(AI_TEAM* owner) {
    auto& team = state(owner);
    if (team.sub_ready) return;
    int index = team.goal_index;
    const auto goal_at = [&] {
        return static_cast<SCHEDULE_GOAL*>(Sortlist_Return_Data_By_Number(team.sorted_goals, index));
    };
    while (index >= 0) {
        auto* goal = goal_at();
        if (!satisfied(*goal)) break;
        goal->squad->retained = 1;
        --index;
    }
    while (index >= 0) {
        auto* goal = goal_at();
        if (satisfied(*goal)) break;
        --index;
        C_Linked_List_Append_Data(team.active_goals, goal);
    }
    team.sub_ready = 1;
    team.goal_index = index;
}

int Schedule_Init_Precomputation(const STRATEGY_MAP*, AI_TEAM* owner) {
    auto& team = state(owner);
    if (team.storage_ready) return 0;
    const int count = mul(team.active_goals->count, team.lists[1].count);
    if (!count) team.sorted_matches = nullptr;
    else {
        team.sorted_matches = Sortlist_New(count);
        team.match_index = 0;
    }
    team.storage_ready = 1;
    return 1;
}

int Schedule_Precompute_Matches(const STRATEGY_MAP* map, AI_TEAM* owner) {
    auto& team = state(owner);
    if (team.matches_ready) return 0;
    if (team.lists[1].count <= team.match_index) {
        team.matches_ready = 1;
        return 1;
    }
    int processed = 0;
    for (; team.match_index < team.lists[1].count; ++team.match_index) {
        auto* squad = squad_at(team, team.match_index);
        if (!squad->retained && squad->units.count > 0) {
            for (int index = 0; index < team.active_goals->count; ++index) {
                auto* goal = static_cast<SCHEDULE_GOAL*>(C_Linked_List_Return_Data_By_Number(team.active_goals, index));
                const float score = Schedule_Compute_Matching_Value(map, owner, squad, goal, goal->y, goal->x);
                if (score > priority_floor && score < team.lowest_match) team.lowest_match = score;
                if (less_or_unordered(team.top_match, score)) team.top_match = ftol_low_word(score);
                auto* match = static_cast<SCHEDULE_MATCH*>(dk_malloc(sizeof(SCHEDULE_MATCH)));
                match->source = squad;
                match->destination = ::dk::Squad_New(owner);
                match->destination->temporary = 1;
                match->destination->id = team.next_squad_id;
                team.next_squad_id = add(team.next_squad_id, 1);
                match->goal = goal;
                match->score = score;
                match->matched_first = match->matched_second = 0;
                match->source_strength = squad->strength;
                match->retained = 0;
                Sortlist_Add_Data(team.sorted_matches, match, score);
                ++processed;
            }
        }
        if (processed >= 150) {
            ++team.match_index;
            break;
        }
    }
    return 1;
}

int Schedule_Match_Resources_One_Pass(const STRATEGY_MAP*, AI_TEAM* owner) {
    auto& team = state(owner);
    int available = sub(team.lists[0].count, team.assigned_strength);
    for (int i = team.sorted_matches->count - 1; i >= 0 && available > 0; --i) {
        auto* match = static_cast<SCHEDULE_MATCH*>(Sortlist_Return_Data_By_Number(team.sorted_matches, i));
        if (!match || match->goal->assigned || match->source->units.count <= 0) continue;
        auto& goal = *match->goal;
        const int needed = add(sub(sub(goal.desired_second, goal.matched_first), goal.matched_second), goal.minimum_second);
        if (needed <= 0) continue;
        int total{}, first{}, second{};
        if (::dk::Squad_Transfer_N_Appropriate_Strength_Points(owner, match->source, match->destination,
            std::min(needed, match->source->strength), &total, &goal, &first, &second) <= 0) continue;
        match->matched_first = first;
        goal.matched_first = add(goal.matched_first, first);
        match->source->matched_first = add(match->source->matched_first, first);
        match->matched_second = second;
        goal.matched_second = add(goal.matched_second, second);
        match->source->matched_second = add(match->source->matched_second, second);
        available = sub(available, total);
        if (!match->retained) {
            match->retained = 1;
            C_Linked_List_Add_Data(team.active_matches, match);
        }
    }
    team.assigned_strength = sub(team.lists[0].count, available);
    return team.assigned_strength;
}

int Schedule_Is_Match_Undercommitted(const STRATEGY_MAP*, const SCHEDULE_MATCH* match) {
    return undercommitted(*match->goal);
}

int Schedule_Free_Undercommitted_Troops(const STRATEGY_MAP*, AI_TEAM* owner) {
    auto& team = state(owner);
    auto* candidates = C_Linked_List_New();
    SCHEDULE_MATCH* worst = nullptr;
    double lowest = extrema_start;
    for (int i = 0; i < team.active_matches->count; ++i) {
        auto* match = match_at(team.active_matches, i);
        auto& goal = *match->goal;
        if (!undercommitted(goal)) {
            goal.assigned = 1;
            continue;
        }
        if (const auto best_match = std::bit_cast<float>(goal.priority_00); less_or_unordered(best_match, lowest)) {
            lowest = best_match;
            worst = match;
            C_Linked_List_Empty(candidates);
        }
        if (worst->goal == &goal) C_Linked_List_Add_Data(candidates, match);
    }
    int released = 0;
    if (worst) {
        worst->goal->assigned = 1;
        for (int i = 0; i < candidates->count; ++i) {
            auto* match = match_at(candidates, i);
            int transferred{};
            transfer_strength(owner, match->destination, match->source, match->destination->strength, &transferred);
            match->goal->matched_first = sub(match->goal->matched_first, match->matched_first);
            match->source->matched_first = sub(match->source->matched_first, match->matched_first);
            match->matched_first = 0;
            match->goal->matched_second = sub(match->goal->matched_second, match->matched_second);
            match->source->matched_second = sub(match->source->matched_second, match->matched_second);
            match->matched_second = 0;
            released = add(released, transferred);
            C_Linked_List_Remove_Data(team.active_matches, match);
            match->retained = 0;
        }
    }
    C_Linked_List_Delete(candidates);
    team.assigned_strength = sub(team.assigned_strength, released);
    return !worst;
}

void Schedule_Check_Fully_Done(AI_TEAM* owner) {
    check_fully_done(state(owner));
}

int Schedule_Match_Resources(const STRATEGY_MAP* map, AI_TEAM* owner) {
    auto& team = state(owner);
    if (team.resources_ready) return 0;
    Schedule_Match_Resources_One_Pass(map, owner);
    if (Schedule_Free_Undercommitted_Troops(map, owner)) {
        team.resources_ready = 1;
        check_fully_done(team);
    }
    return 1;
}

int Schedule_Update_Squads(const STRATEGY_MAP* map, AI_TEAM* owner) {
    auto& team = state(owner);
    if (team.squads_updated) return 0;
    for (int row = 0; row < static_cast<int>(map->field_0x24); ++row) {
        for (int col = 0; col < static_cast<int>(map->field_0x28); ++col) {
            auto& goal = *team.targets[row][col];
            if (goal.squad && !goal.squad->retained) goal.squad = nullptr;
        }
    }
    for (int i = 0; i < team.active_matches->count; ++i) {
        auto* match = match_at(team.active_matches, i);
        C_Linked_List_Add_Data(&team.lists[1], match->destination);
        match->retained = 1;
        if (!match->goal->squad) {
            ::dk::Squad_Set_Goal(match->destination, match->goal);
        } else {
            int transferred{};
            transfer_strength(owner, match->destination, match->goal->squad, match->destination->strength, &transferred);
        }
    }
    for (int i = team.lists[1].count - 1; i >= 0; --i) {
        auto* squad = squad_at(team, i);
        if (squad->units.count > 0) continue;
        C_Linked_List_Remove_Data(&team.lists[1], squad);
        delete_squad(squad);
    }
    team.squads_updated = 1;
    return 1;
}

void Schedule_Fill_Last_Priorities(const STRATEGY_MAP* map, AI_TEAM* owner) {
    fill_last_priorities(*map, state(owner));
}

void Schedule_Allocate_Remaining_Troops(const STRATEGY_MAP* map, AI_TEAM* owner) {
    auto& team = state(owner);
    if (!team.constructor_argument) return;
    Schedule_Prepare_Goals(map, owner);
    if (Schedule_Prepare_Squads(owner) == 1) return;
    Schedule_Init_Subscheduling(owner);
    const int storage_created = Schedule_Init_Precomputation(map, owner);
    if (!team.sorted_matches) team.matches_ready = team.resources_ready = 1;
    if (storage_created == 1 || Schedule_Precompute_Matches(map, owner) == 1 ||
        Schedule_Match_Resources(map, owner) == 1 || Schedule_Update_Squads(map, owner) == 1) return;
    Schedule_Clean_Up(owner);
    fill_last_priorities(*map, team);
}

void Schedule_Send_Groups_On_Missions(const STRATEGY_MAP* map, AI_TEAM* owner) {
    auto& team = state(owner);
    const auto send = &::dk::Squad_Send_Units;
    for (int i = team.lists[1].count - 1; i >= 0; --i) {
        if (auto* squad = squad_at(team, i)) send(map, squad);
    }
}

} // namespace dk
