#include "sim/squad.h"
#include "ai/ai_match.h"
#include "core/debug.h"
#include "core/tlog.h"
#include "sim/unitact.h"
#include "sim/unitmisc.h"
#include "sim/unitmove.h"

#include "core/dk_globals.h"
#include "core/line.h"
#include "core/linklist.h"
#include "core/random.h"
#include "sim/schedule.h"

#include <bit>

namespace dk {
namespace {

inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }

constexpr int add(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}

constexpr int subtract(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
}

int abs_difference(int a, int b) {
    const auto d = subtract(a, b);
    return d < 0 ? subtract(0, d) : d;
}

int clamp_tile(int value, int bound, int lower) {
    if (value < lower) value = lower;
    if (value >= bound) value = subtract(bound, 1);
    return value;
}


void assert_squad(bool condition, int line, const char* file, const char* expression) {
    if (!condition) {
        ::dk::Debug_Assert(line, file, expression);
    }
}

template<class... Args>
void log(int level, int line, const char* file, const char* format, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(level, format, args...);
}

C_LINKED_LIST* unit_list(AI_SQUAD* squad) {
    return &squad->units;
}

UNIT* unit_at(AI_SQUAD* squad, int number) {
    return static_cast<UNIT*>(C_Linked_List_Return_Data_By_Number(unit_list(squad), number));
}

void delete_squad(AI_SQUAD* squad) {
    C_Linked_List_Remove_Data(&squad->owner->lists[2], squad);
    C_Linked_List_Empty(unit_list(squad));
    if (auto* goal = squad->goal) goal->squad = nullptr;
    auto* allocation = static_cast<void*>(squad);
    dk_free(&allocation);
}

bool blocked_order(int order) {
    return order == 0xE || order == 0xD;
}

unsigned distance_to(const UNIT* unit, int x, int y, const char* file, int line) {
    const auto dx = abs_difference(x, unit->tile_x);
    const auto dy = abs_difference(y, unit->tile_y);
    return static_cast<unsigned>(Line_GetHyps(dx, dy, file, line));
}

void send_unit(UNIT* unit, int x, int y) {
    ::dk::Units_SOrderMove(unit, x, y);
}

void wait_for_squad(AI_SQUAD* squad, bool skip_zero) {
    const auto wait = &::dk::Units_OrderWait;
    for (int i = 0; i < unit_list(squad)->count; ++i) {
        auto* unit = unit_at(squad, i);
        const auto duration = std::bit_cast<int>(unit->resource_words[0]);
        if (!skip_zero || duration != 0) wait(unit, subtract(squad->travel, duration));
    }
}

void update_travel(AI_SQUAD* squad, int duration) {
    if (squad->travel < duration) squad->travel = duration;
}

int random_goal_coordinate(std::uint16_t coordinate) {
    const auto random = Random_Sync(8);
    return add(static_cast<int>(std::bit_cast<std::int16_t>(coordinate)) * 8, std::bit_cast<int>(random));
}

struct Strength {
    int amount;
    int air;
    int ground;
};

int strength_amount(UNIT* unit, AI_TEAM* team) {
    return ::dk::AI_Match_Get_Unit_Strength(unit, team);
}

std::uint8_t shoots_air(UNIT* unit) {
    return ::dk::Units_CanShootAnyFlyer(unit);
}

std::uint8_t shoots_ground(UNIT* unit) {
    return ::dk::Units_CanShootAnyGround(unit);
}

Strength measure(UNIT* unit, AI_TEAM* team) {
    return {strength_amount(unit, team), shoots_air(unit), shoots_ground(unit)};
}

template<bool Adding>
void update_strength(AI_SQUAD* squad, Strength strength) {
    const auto update = [&](int& value) {
        value = Adding ? add(value, strength.amount) : subtract(value, strength.amount);
    };
    update(squad->strength);
    if (strength.air) update(squad->first_strength);
    if (strength.ground) update(squad->second_strength);
}

void add_unit(AI_SQUAD* squad, UNIT* unit, Strength strength) {
    update_strength<true>(squad, strength);
    C_Linked_List_Add_Data(unit_list(squad), unit);
    unit->squad = squad;
}

void remove_unit(AI_SQUAD* squad, UNIT* unit, Strength strength) {
    update_strength<false>(squad, strength);
    C_Linked_List_Remove_Data(unit_list(squad), unit);
    if (unit->squad == squad) unit->squad = nullptr;
}

} // namespace

int Squad_Check_Squad_List_Valid_Body(C_LINKED_LIST* list, const char* file, int line) {
    for (int i = 0; i < list->count; ++i) C_Linked_List_Return_Data_By_Number(list, i);
    for (;;) {
        bool unique = true;
        for (int i = 0; unique && i < list->count; ++i) {
            for (int j = i + 1; unique && j < list->count; ++j) {
                auto* first = C_Linked_List_Return_Data_By_Number(list, i);
                if (first == C_Linked_List_Return_Data_By_Number(list, j)) {
                    unique = false;
                    log(1, line, file, original_data::str_005C2828);
                    C_Linked_List_Remove_Data(list, first);
                }
            }
        }
        if (unique) return 1;
    }
}

AI_SQUAD* Squad_New(AI_TEAM* team) {
    auto* squad = static_cast<AI_SQUAD*>(dk_calloc(1, sizeof(AI_SQUAD)));
    C_Linked_List_Init(unit_list(squad));
    squad->x = squad->y = -1;
    squad->owner = team;
    C_Linked_List_Add_Data(&team->lists[2], squad);
    return squad;
}

void Squad_Matching_Delete(SCHEDULE_MATCH* match) {
    if (!match->retained) {
        auto* squad = match->destination;
        if (squad && !squad->goal) delete_squad(squad);
    }
    auto* allocation = static_cast<void*>(match);
    dk_free(&allocation);
}

void Squad_Delete(AI_SQUAD* squad) {
    if (squad) {
        delete_squad(squad);
    } else {
        log(1, 0xE8, original_data::str_005C2864, original_data::str_005C2888);
    }
}

void Squad_Set_Goal(AI_SQUAD* squad, SCHEDULE_GOAL* goal) {
    if (auto* old = squad->goal) {
        if (auto* previous = old->squad) {
            previous->goal = nullptr;
        }
    }
    squad->goal = goal;
    goal->squad = squad;
}

void Squad_Compute_Location(AI_SQUAD* squad) {
    const auto count = unit_list(squad)->count;
    squad->x = squad->y = -1;
    if (count == 0) return;
    int x = 0, y = 0;
    for (int i = 0; i < unit_list(squad)->count; ++i) {
        auto* unit = unit_at(squad, i);
        x = add(x, unit->tile_x);
        y = add(y, unit->tile_y);
    }
    const auto divisor = unit_list(squad)->count;
    squad->x = static_cast<std::int16_t>(x / divisor);
    squad->y = static_cast<std::int16_t>(y / divisor);
}

void Squad_Send_Units_To_Specified_TilePos(const STRATEGY_MAP* map, AI_SQUAD* squad, int x, int y) {
    assert_squad(squad != nullptr, 0x186, original_data::str_005C290C, original_data::str_005C2900);
    if (map->field_0x30) return;
    squad->travel = 0;
    for (int i = 0; i < unit_list(squad)->count; ++i) {
        auto* unit = unit_at(squad, i);
        assert_squad(unit != nullptr, 0x19B, original_data::str_005C293C, original_data::str_005C2930);
        if (blocked_order(unit->current_order.kind)) continue;
        x = clamp_tile(x, map_width(), 1);
        y = clamp_tile(y, map_height(), 1);
        const auto distance = distance_to(unit, x, y, original_data::str_005C2960, 0x1BB);
        const auto speed = unit->type->speed;
        const auto duration = std::bit_cast<int>(distance / speed);
        unit->resource_words[0] = std::bit_cast<std::uint32_t>(duration);
        update_travel(squad, duration);
        log(0x100, 0x1C2, original_data::str_005C2984, original_data::str_005C29A8, unit->id, x, y);
        send_unit(unit, x, y);
    }
    wait_for_squad(squad, false);
}

void Squad_Send_Units_To_Specified_Mapgrid(const STRATEGY_MAP* map, AI_SQUAD* squad, SCHEDULE_GOAL* goal) {
    assert_squad(squad != nullptr, 0x1F0, original_data::str_005C29D0, original_data::str_005C29C4);
    if (!goal || map->field_0x30) return;
    squad->travel = 0;
    for (int i = 0; i < unit_list(squad)->count; ++i) {
        auto* unit = unit_at(squad, i);
        assert_squad(unit != nullptr, 0x209, original_data::str_005C2A00, original_data::str_005C29F4);
        const auto col = std::bit_cast<std::int16_t>(goal->x);
        const auto row = std::bit_cast<std::int16_t>(goal->y);
        const auto order = unit->current_order.kind;
        bool skip = (unit->tile_x / 8 == col && unit->tile_y / 8 == row) ||
            blocked_order(order) || !(unit->flags & 2U);
        if (!skip && order == 2) {
            skip = std::bit_cast<int>(unit->current_order.data.words[0]) / 8 == col &&
                std::bit_cast<int>(unit->current_order.data.words[1]) / 8 == row;
        }
        unit->resource_words[1] = unit->resource_words[0] = 0;
        if (skip) continue;

        auto x = random_goal_coordinate(goal->x);
        auto y = random_goal_coordinate(goal->y);
        x = clamp_tile(x, map_width(), 1);
        y = clamp_tile(y, map_height(), 1);
        const auto speed = unit->type->speed;
        if (speed == 0) {
            log(1, 0x254, original_data::str_005C2A24, original_data::str_005C2A48, unit->type->description, unit->id);
        } else {
            const auto distance = distance_to(unit, x, y, original_data::str_005C2A64, 0x25C);
            unit->resource_words[0] = distance / speed;
        }
        update_travel(squad, std::bit_cast<int>(unit->resource_words[0]));
        log(0x100, 0x264, original_data::str_005C2A88, original_data::str_005C2AAC, unit->id, x, y);
        send_unit(unit, x, y);
    }
    wait_for_squad(squad, true);
}

void Squad_Send_Units(const STRATEGY_MAP* map, AI_SQUAD* squad) {
    assert_squad(squad != nullptr, 0x28F, original_data::str_005C2AD4, original_data::str_005C2AC8);
    if (auto* goal = squad->goal) {
        Squad_Send_Units_To_Specified_Mapgrid(map, squad, goal);
    }
}

void Squad_Add_Unit(AI_SQUAD* squad, UNIT* unit, AI_TEAM* team) {
    add_unit(squad, unit, measure(unit, team));
}

void Squad_Remove_Unit(AI_SQUAD* squad, UNIT* unit, AI_TEAM* team) {
    remove_unit(squad, unit, measure(unit, team));
}

void Squad_Add_Unit_With_Data(AI_SQUAD* squad, UNIT* unit, int strength, int air, int ground) {
    add_unit(squad, unit, {strength, air, ground});
}

void Squad_Remove_Unit_With_Data(AI_SQUAD* squad, UNIT* unit, int strength, int air, int ground) {
    remove_unit(squad, unit, {strength, air, ground});
}

int Squad_Transfer_N_Strength_Points(AI_TEAM* team, AI_SQUAD* source, AI_SQUAD* destination,
    int amount, int* transferred) {
    int total = 0;
    *transferred = 0;
    while (amount > 0) {
        auto* unit = unit_at(source, 0);
        if (!unit) break;
        const auto strength = measure(unit, team);
        remove_unit(source, unit, strength);
        add_unit(destination, unit, strength);
        amount = subtract(amount, strength.amount);
        total = add(total, strength.amount);
        *transferred = add(*transferred, 1);
    }
    return total;
}

int Squad_Unit_Is_Appropriate(UNIT* unit, SCHEDULE_GOAL* goal, int& air, int& ground) {
    if (blocked_order(unit->current_order.kind)) return 0;
    air = shoots_air(unit);
    ground = shoots_ground(unit);
    if (!air) {
        if (goal->matched_first < goal->desired_second && !ground) {
            const auto* type = unit->type;
            const auto flags = type->flags;
            if (!(flags & 0x10281U) && type->decoy_mode != 1 && !(flags & 0x4400000U) &&
                goal->matched_second < goal->minimum_second) {
                return 0;
            }
        }
        if (!ground) {
            const auto* type = unit->type;
            if (!(type->flags & 0x4410281U) && type->decoy_mode != 1) return 0;
        }
    }
    const auto reachable = &::dk::Units_Can_Reach_X_Y;
    for (int i = 0; i < 3; ++i) {
        auto x = random_goal_coordinate(goal->x);
        auto y = random_goal_coordinate(goal->y);
        x = clamp_tile(x, map_width(), 0);
        y = clamp_tile(y, map_height(), 0);
        if (reachable(unit, x, y)) return 1;
    }
    return 0;
}

int Squad_Transfer_N_Appropriate_Strength_Points(AI_TEAM* team, AI_SQUAD* source, AI_SQUAD* destination,
    int amount, int* transferred, SCHEDULE_GOAL* goal, int* air_strength, int* other_strength) {
    int total = 0;
    *transferred = 0;
    *other_strength = 0;
    *air_strength = 0;
    int index = 0;
    while (amount > 0) {
        auto* unit = unit_at(source, index);
        if (!unit) break;
        Strength strength;
        if (!Squad_Unit_Is_Appropriate(unit, goal, strength.air, strength.ground)) {
            ++index;
            continue;
        }
        strength.amount = strength_amount(unit, team);
        remove_unit(source, unit, strength);
        add_unit(destination, unit, strength);
        amount = subtract(amount, strength.amount);
        total = add(total, strength.amount);
        auto* category = strength.air && goal->matched_first < goal->desired_second
            ? air_strength : other_strength;
        *category = add(*category, strength.amount);
        *transferred = add(*transferred, 1);
    }
    return total;
}

} // namespace dk
