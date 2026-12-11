#include "ai/ai_team.h"
#include <cstdio>
#include "ai/aibuild.h"
#include "core/deb_cons.h"
#include "core/debug.h"
#include "core/tlog.h"

#include "ai/ai_match.h"
#include "core/dk_globals.h"
#include "core/dk_numeric.h"
#include "platform/dk_platform.h"
#include "world/grassfire.h"
#include "sim/iterate.h"
#include "core/linklist.h"
#include "core/nrutil.h"
#include "core/random.h"
#include "sim/schedule.h"
#include "sim/squad.h"
#include "sim/unitact.h"
#include "sim/unitmisc.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace dk {

struct AiTeamResource {
    int x, y;
    std::uint8_t unknown_08[8];
    struct Status { int contested, priority, unknown; } teams[9];
};

namespace {

using TargetCell = AITargetCell;


AI_TEAM& view(AI_TEAM* team) { return *team; }
AIP& profile(AI_TEAM* team) { return *team->profile; }
using PrintFormat = int (*)(char*, const char*, ...);
PrintFormat native_sprintf() { return &std::sprintf; }

void print(const char* value) {
    ::dk::DebCons_PutString(value);
}

template<class... Args>
void print_formatted(PrintFormat format_function, char* buffer, const char* format, Args... args) {
    format_function(buffer, format, args...);
    print(buffer);
}

template<class... Args>
void log(int level, int line, const char* file, const char* format, Args... args) {
    ::dk::g_trace_file = file;
    ::dk::g_trace_line = line;
    ::dk::tlog(level, format, args...);
}

void require(bool condition, int line, const char* file, const char* expression) {
    if (!condition) ::dk::Debug_Assert(line, file, expression);
}

template<class Visit>
void visit_cells(AI_TEAM* team, Visit visit) {
    auto& data = view(team);
    for (int y = 0; y < data.rows; ++y)
        for (int x = 0; x < data.columns; ++x)
            visit(data.targets[y][x]);
}

void targets_delete(AI_TEAM* team) {
    auto& data = view(team);
    visit_cells(team, [](TargetCell* cell) {
        void* allocation = cell;
        dk_free(&allocation);
    });
    NR_Free_Ptr_Matrix(reinterpret_cast<void***>(data.targets), 0, data.rows - 1, 0, data.columns - 1);
    Schedule_Clean_Up(team);
}

void trash_regions(AI_TEAM* team) {
    auto& data = view(team);
    NR_Free_Imatrix(data.control, 0, data.rows - 1, 0, data.columns - 1);
    NR_Free_Imatrix(data.control_distance, 0, data.rows - 1, 0, data.columns - 1);
    NR_Free_Imatrix(data.explored, 0, data.rows - 1, 0, data.columns - 1);
    NR_Free_Imatrix(data.explored_distance, 0, data.rows - 1, 0, data.columns - 1);
}

void tactical_response(int index, UNIT* attacker, int radius) {
    ITERATOR iterator{};
    Iterate_UnitInitMapGrid(&iterator, index, 0, 6, attacker->tile_x - radius, attacker->tile_y - radius,
                           attacker->tile_x + radius, attacker->tile_y + radius);
    while (auto* unit = Iterate_UnitNextMapGrid(&iterator))
        Units_Tactical_Hit_Response(unit, attacker, 0);
}

int wrapped_product(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) * static_cast<unsigned>(b));
}

int wrapped_sum(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}


void scouted(AI_TEAM* team, int x, int y, int radius) {
    auto& data = view(team);
    const int left = (std::max)(0, (x - radius) / 8);
    const int right = (std::min)(data.columns - 1, (x + radius) / 8);
    const int top = (std::max)(0, (y - radius) / 8);
    const int bottom = (std::min)(data.rows - 1, (y + radius) / 8);
    for (int row = top; row <= bottom; ++row)
        for (int column = left; column <= right; ++column)
            data.explored[row][column] = 1;
}

} // namespace

void AITeam_TargetsNew(AI_TEAM* team, int width, int height) {
    auto& data = view(team);
    data.columns = width;
    data.rows = height;
    Schedule_Planning_Status_Reset(team);
    data.targets = reinterpret_cast<TargetCell***>(NR_Ptr_Matrix(0, data.rows - 1, 0, data.columns - 1));
    for (int y = 0; y < data.rows; ++y) {
        for (int x = 0; x < data.columns; ++x) {
            auto* cell = static_cast<TargetCell*>(dk_calloc(1, sizeof(TargetCell)));
            cell->priority_34 = 0;
            cell->x = static_cast<std::uint16_t>(x);
            cell->y = static_cast<std::uint16_t>(y);
            cell->field_6c = 0;
            cell->field_70 = 0;
            cell->squad = nullptr;
            cell->field_38 = 0;
            cell->field_3c = 0;
            cell->field_40 = 0;
            cell->death_differential = 0;
            data.targets[y][x] = cell;
        }
    }
    data.sorted_matches = nullptr;
    data.active_matches = nullptr;
    data.active_goals = nullptr;
    data.sorted_goals = nullptr;
}

void AITeam_TargetsDelete(AI_TEAM* team) {
    targets_delete(team);
}

void AI_Team_Initialize_Regions_Of_Control(AI_TEAM* team, int width, int height) {
    auto& data = view(team);
    data.control = NR_Imatrix(0, height - 1, 0, width - 1);
    data.control_distance = NR_Imatrix(0, height - 1, 0, width - 1);
    for (int y = 0; y < data.rows; ++y)
        for (int x = 0; x < data.columns; ++x) {
            data.control[y][x] = 0;
            data.control_distance[y][x] = data.rows;
        }
    data.explored = NR_Imatrix(0, height - 1, 0, width - 1);
    data.explored_distance = NR_Imatrix(0, height - 1, 0, width - 1);
    for (int y = 0; y < data.rows; ++y)
        for (int x = 0; x < data.columns; ++x) {
            data.explored[y][x] = 0;
            data.explored_distance[y][x] = data.rows;
        }
}

void AI_Team_Trash_Regions_Of_Control(AI_TEAM* team) {
    trash_regions(team);
}

AI_TEAM* AI_Team_New(STRATEGY_MAP* map, int index, int argument) {
    auto* team = static_cast<AI_TEAM*>(dk_calloc(1, sizeof(AI_TEAM)));
    require(team != nullptr, 0x16C, original_data::str_005E8690, original_data::str_005E8684);
    team->index = index;
    team->constructor_argument = argument;
    for (auto& list : team->lists) C_Linked_List_Init(&list);
    team->next_squad_id = 1000;
    team->profile = nullptr;
    ::dk::AIBuild_TeamInit(team);
    ::dk::AI_Match_Team_Init(team);
    AITeam_TargetsNew(team, map->field_0x28, map->field_0x24);
    AI_Team_Initialize_Regions_Of_Control(team, map->field_0x28, map->field_0x24);
    team->grid = NR_Ptr_Matrix(0, static_cast<int>(map->field_0x24) - 1, 0, static_cast<int>(map->field_0x28) - 1);
    for (int y = 0; y < static_cast<int>(map->field_0x24); ++y)
        for (int x = 0; x < static_cast<int>(map->field_0x28); ++x)
            team->grid[y][x] = nullptr;
    return team;
}

void AI_Team_Delete(AI_TEAM* team) {
    log(0x100, 0x1B3, original_data::str_005E86B4, original_data::str_005E86D8);
    auto& data = view(team);
    NR_Free_Ptr_Matrix(team->grid, 0, data.rows - 1, 0, data.columns - 1);
    require(team != nullptr, 0x1BA, original_data::str_005E86FC, original_data::str_005E86F0);
    ::dk::AIBuild_TeamClose(team);
    AI_Match_Team_Close(team);
    trash_regions(team);
    ::dk::AIBuild_TeamClearConstructionProgram(team);
    data.profile = nullptr;
    log(0x100, 0x1D2, original_data::str_005E8720, original_data::str_005E8744);
    for (int i = 0; i < team->lists[1].count; ++i)
        Squad_Delete(static_cast<AI_SQUAD*>(C_Linked_List_Return_Data_By_Number(&team->lists[1], i)));
    log(0x100, 0x1DC, original_data::str_005E876C, original_data::str_005E8790);
    C_Linked_List_Empty(&team->lists[1]);
    log(0x100, 0x1DE, original_data::str_005E87D0, original_data::str_005E87F4);
    C_Linked_List_Empty(&team->lists[0]);
    log(0x100, 0x1E3, original_data::str_005E8830, original_data::str_005E8854);
    targets_delete(team);
    log(0x100, 0x1E7, original_data::str_005E8878, original_data::str_005E889C);
    for (int i = 0; i < team->lists[2].count; ++i) {
        Squad_Delete(static_cast<AI_SQUAD*>(C_Linked_List_Return_Data_By_Number(&team->lists[2], i)));
        log(4, 0x1EB, original_data::str_005E88CC, original_data::str_005E88F0, team->index);
    }
    C_Linked_List_Empty(&team->lists[2]);
    log(0x100, 0x1F0, original_data::str_005E8910, original_data::str_005E8934);
    void* allocation = team;
    dk_free(&allocation);
    log(0x100, 0x1F3, original_data::str_005E8968, original_data::str_005E898C);
}

void AI_Team_Assign_AIP(AI_TEAM* team, AIP* aip) {
    if (team->profile) ::dk::AIBuild_TeamClearConstructionProgram(team);
    team->profile = aip;
    ::dk::AIBuild_Budget(team, aip->construction_budget, aip->construction_reserve);
    ::dk::AIBuild_TeamExecuteConstructionProgram(team, profile(team).construction_program);
    ::dk::AI_Match_Team_Unit_Strength_Recalculate(team);
}

void AI_Team_Find_Units(STRATEGY_MAP* map, UNIT* unit, AI_TEAM* team, int* count, int* peak) {
    require(unit != nullptr, 0x230, original_data::str_005E89AC, original_data::str_005E89A4);
    const int scale = static_cast<int>(map->field_0x2C);
    const int row = unit->tile_y / scale;
    const int column = unit->tile_x / scale;
    auto& data = view(team);
    require(row >= 0, 0x238, original_data::str_005E89E0, original_data::str_005E89D0);
    require(column >= 0, 0x239, original_data::str_005E8A14, original_data::str_005E8A04);
    require(row < data.rows, 0x23A, original_data::str_005E8A64, original_data::str_005E8A38);
    require(column < data.columns, 0x23B, original_data::str_005E8ABC, original_data::str_005E8A88);
    auto* cell = data.targets[row][column];
    auto& unit_data = *unit;
    const int index = team->index;
    auto relation = [&] { return teams()[index].relations[unit->team]; };
    if (data.explored[row][column] != 0 && relation() == 1 && unit_data.known_team[index] != unit->team &&
        Random_Sync(profile(team).infiltrator_period) == 1)
        unit_data.known_team[team->index] = unit->team;

    if (unit->team == team->index || relation() != 1) {
        ++cell->priority_28;
        if (relation() == 4 || unit->team == team->index) scouted(team, unit->tile_x, unit->tile_y, unit->type->sight);
        return;
    }
    const int explored = data.explored[row][column];
    if ((explored != 1 && explored != 2) || (unit->flags & 0xC) ||
        unit_data.action_state[0] == 3 || unit_data.action_state[0] == 2 || unit->category == 4) return;
    ++cell->unit_count;
    ++*count;
    const int strength = ::dk::AI_Match_Get_Unit_Strength(unit, team);
    if (Units_IsFlyUnit(unit)) cell->priority_20 = wrapped_sum(cell->priority_20, strength);
    else cell->priority_1c = wrapped_sum(cell->priority_1c, strength);
    if (cell->unit_count > *peak) *peak = cell->unit_count;
}

void AI_Team_Zero_Priorities(AI_TEAM* team) {
    visit_cells(team, [](TargetCell* cell) {
        cell->unit_count = 0;
        cell->priority_28 = 0;
        cell->priority_1c = 0;
        cell->priority_20 = 0;
        cell->priority_24 = 0;
        cell->priority_00 = 0;
        cell->priority_08 = 0;
        cell->threat = 0;
        cell->priority_2c = 0;
        cell->priority_30 = 0;
        cell->priority_34 = 0;
    });
}

int AI_Team_Compute_Enemy_Units(AI_TEAM* team, STRATEGY_MAP* map) {
    for (int i = 0; i < 200; ++i) profile(team).enemy_weight[i] = 0;
    ITERATOR iterator{};
    int count{}, peak{};
    Iterate_UnitInitAll(&iterator);
    while (auto* unit = Iterate_UnitNext(&iterator)) {
        AI_Team_Find_Units(map, unit, team, &count, &peak);
        const auto& state = *unit;
        if (!state.visible[team->index] || teams()[team->index].relations[unit->team] != 1) continue;
        require(unit->type->index >= 0, 0x2F1, original_data::str_005E8AFC, original_data::str_005E8AE0);
        require(unit->type->index < 200, 0x2F2, original_data::str_005E8B4C, original_data::str_005E8B20);
        auto* assigned = profile(team).assignments[unit->type->index];
        if (!assigned) continue;
        require(assigned->index >= 0, 0x2F9, original_data::str_005E8B90, original_data::str_005E8B70);
        require(assigned->index < 200, 0x2FA, original_data::str_005E8BE0, original_data::str_005E8BB4);
        require(unit->type->index >= 0, 0x2FB, original_data::str_005E8C20, original_data::str_005E8C04);
        require(unit->type->index < 200, 0x2FC, original_data::str_005E8C70, original_data::str_005E8C44);
        profile(team).enemy_weight[assigned->index] += profile(team).unit_weight[unit->type->index];
    }
    view(team).enemy_units = peak;
    return count;
}

void AI_Team_Find_Houses(STRATEGY_MAP*, BUILDING* building, AI_TEAM* team, int* count, int* peak) {
    const int row = building->tile_y / 8;
    const int column = building->tile_x / 8;
    auto& data = view(team);
    require(row >= 0, 0x322, original_data::str_005E8CA8, original_data::str_005E8C94);
    require(column >= 0, 0x323, original_data::str_005E8CE4, original_data::str_005E8CCC);
    require(row < data.rows, 0x324, original_data::str_005E8D3C, original_data::str_005E8D08);
    require(column < data.columns, 0x325, original_data::str_005E8D98, original_data::str_005E8D60);
    auto* cell = data.targets[row][column];
    const int owner = building->team;
    const int relation = teams()[team->index].relations[owner];
    if (owner != team->index && relation == 1) {
        require(building->type->equivalence_index >= 0, 0x32E, original_data::str_005E8DDC, original_data::str_005E8DBC);
        require(building->type->equivalence_index < 200, 0x32F, original_data::str_005E8E2C, original_data::str_005E8E00);
        const float total = std::bit_cast<float>(cell->priority_30) + profile(team).building_weight[building->type->equivalence_index];
        cell->priority_30 = std::bit_cast<int>(total);
        ++*count;
        if (static_cast<double>(*peak) < total) *peak = ftol_low_word(total);
        return;
    }
    if (relation == 4 || owner == team->index)
        scouted(team, building->tile_x, building->tile_y, building->construction_flags & 0xFFU);
    if (building->team != team->index) return;
    require(building->type->equivalence_index >= 0, 0x344, original_data::str_005E8E70, original_data::str_005E8E50);
    require(building->type->equivalence_index < 200, 0x345, original_data::str_005E8EC0, original_data::str_005E8E94);
    const float total = std::bit_cast<float>(cell->priority_34) + profile(team).building_weight[building->type->equivalence_index];
    cell->priority_34 = std::bit_cast<int>(total);
}

int AI_Team_Compute_Houses(AI_TEAM* team, STRATEGY_MAP* map) {
    ITERATOR iterator{};
    int houses{}, other{};
    Iterate_BuildInit(&iterator, 0, 7);
    while (auto* building = Iterate_BuildNext(&iterator))
        AI_Team_Find_Houses(map, building, team, &houses, &other);
    return houses;
}

void AI_Team_Compute_Threats(AI_TEAM* team, STRATEGY_MAP*) {
    visit_cells(team, [team](TargetCell* cell) {
        cell->threat = wrapped_product(cell->unit_count, profile(team).ground_threat);
        if (cell->threat > view(team).peak_threat) view(team).peak_threat = cell->threat;
    });
}

void AI_Team_Relax_Two_Cells(AI_TEAM* team, SCHEDULE_GOAL* cell, int row, int column, float divisor) {
    auto& data = view(team);
    if (row < 0 || column < 0 || row >= data.rows || column >= data.columns) return;
    auto* target = cell;
    const int increment = ftol_low_word(static_cast<double>(data.targets[row][column]->threat) * profile(team).relaxation / divisor);
    target->relaxed_threat = wrapped_sum(target->relaxed_threat, increment);
    if (target->relaxed_threat > data.peak_threat) data.peak_threat = target->relaxed_threat;
}

void AI_Team_Relax_Threats(AI_TEAM* team) {
    auto& data = view(team);
    visit_cells(team, [](TargetCell* cell) { cell->relaxed_threat = cell->threat; });
    constexpr int neighbors[8][2]{{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
    constexpr auto diagonal_weight = std::bit_cast<float>(0x3F358F6FU);
    for (int cycle = 0; cycle < profile(team).relaxation_cycles; ++cycle) {
        for (int row = 0; row < data.rows; ++row) {
            for (int column = 0; column < data.columns; ++column) {
                auto* cell = data.targets[row][column];
                for (int i = 0; i < 8; ++i) {
                    const int nr = row + neighbors[i][0];
                    const int nc = column + neighbors[i][1];
                    if (nr < 0 || nc < 0 || nr >= data.rows || nc >= data.columns) continue;
                    double increment = static_cast<double>(data.targets[nr][nc]->threat) * profile(team).relaxation;
                    if (i >= 4) increment *= diagonal_weight;
                    cell->relaxed_threat = wrapped_sum(cell->relaxed_threat, ftol_low_word(increment));
                    if (cell->relaxed_threat > data.peak_threat) data.peak_threat = cell->relaxed_threat;
                }
            }
        }
        visit_cells(team, [](TargetCell* cell) { cell->threat = cell->relaxed_threat; });
    }
}

void AI_Team_Compute_Risky_Areas(AI_TEAM* team) {
    auto& data = view(team);
    for (int row = 0; row < data.rows; ++row) {
        for (int column = 0; column < data.columns; ++column) {
            auto* cell = data.targets[row][column];
            const float danger = profile(team).danger;
            if (!(std::fabs(cell->death_differential) > std::fabs(danger))) cell->death_differential = 0;
            else cell->death_differential += (std::bit_cast<unsigned>(cell->death_differential) > 0x80000000U ? 1 : 0) * danger;
            data.control[row][column] = cell->priority_34 > 0;
        }
    }
    Grassfire_Xform(data.control, data.control_distance, 1, 0, 0, 8, data.rows, data.columns);
    int maximum{};
    for (int row = 0; row < data.rows; ++row)
        for (int column = 0; column < data.columns; ++column)
            if (data.control_distance[row][column] > maximum) maximum = data.control_distance[row][column];
    data.maximum_control_distance = maximum;
}

void AI_Team_Compute_Explored_Areas(AI_TEAM* team) {
    auto& data = view(team);
    Grassfire_Xform(data.explored, data.explored_distance, 1, 0, 0, 8, data.rows, data.columns);
    for (int y = 0; y < data.rows; ++y)
        for (int x = 0; x < data.columns; ++x)
            if (data.explored[y][x] == 1) {
                const auto period = static_cast<unsigned>(profile(team).recon_period);
                if (Random_Sync(period) - period == static_cast<unsigned>(-1)) data.explored[y][x] = 2;
            }
}

void AI_Team_Compute_Mapgrid(STRATEGY_MAP* map, AI_TEAM* team) {
    AI_Team_Zero_Priorities(team);
    AI_Team_Compute_Enemy_Units(team, map);
    AI_Team_Compute_Houses(team, map);
    AI_Team_Compute_Threats(team, map);
    AI_Team_Relax_Threats(team);
    AI_Team_Compute_Risky_Areas(team);
    AI_Team_Compute_Explored_Areas(team);
}

void AI_Team_Update_Scouted(AI_TEAM* team, int x, int y, int radius) {
    scouted(team, x, y, radius);
}

void AI_Team_Update_Squads(STRATEGY_MAP* map, AI_TEAM* team) {
    auto& data = view(team);
    auto*** grid = team->grid;
    const auto clear_grid = [&] {
        for (int row = 0; row < data.rows; ++row)
            for (int column = 0; column < data.columns; ++column)
                grid[row][column] = nullptr;
    };
    clear_grid();
    for (int i = 0; i < team->lists[0].count; ++i) {
        auto* unit = static_cast<UNIT*>(C_Linked_List_Return_Data_By_Number(&team->lists[0], i));
        const int scale = static_cast<int>(map->field_0x2C);
        const int row = unit->tile_y / scale;
        const int column = unit->tile_x / scale;
        require(row >= 0, 0x531, original_data::str_005E8EF4, original_data::str_005E8EE4);
        require(row < data.rows, 0x532, original_data::str_005E8F4C, original_data::str_005E8F18);
        require(column >= 0, 0x533, original_data::str_005E8F84, original_data::str_005E8F70);
        require(column < data.columns, 0x534, original_data::str_005E8FE0, original_data::str_005E8FA8);
        if (unit->squad) continue;
        if (!grid[row][column]) {
            grid[row][column] = Squad_New(team);
            static_cast<AI_SQUAD*>(grid[row][column])->id = team->next_squad_id;
            team->next_squad_id = wrapped_sum(team->next_squad_id, 1);
            C_Linked_List_Add_Data(&team->lists[1], grid[row][column]);
        }
        Squad_Add_Unit(static_cast<AI_SQUAD*>(grid[row][column]), unit, team);
    }
    clear_grid();
}

void AI_Team_Init_Team_Strategy(STRATEGY_MAP* map, int index) {
    log(0x100, 0x571, original_data::str_005E9004, original_data::str_005E9028);
    require(map != nullptr, 0x573, original_data::str_005E9060, original_data::str_005E9058);
    require(index >= 0 && index < 9, 0x574, original_data::str_005E90AC, original_data::str_005E9084);
    auto* team = map->teams[index];
    require(team != nullptr, 0x576, original_data::str_005E90DC, original_data::str_005E90D0);
    AI_Team_Update_Squads(map, team);
    log(0x100, 0x57E, original_data::str_005E9100, original_data::str_005E9124);
}

void AI_Team_Rapid_Tactical_Response(int index, UNIT* attacker, int radius) {
    tactical_response(index, attacker, radius);
}

void AI_Team_Smash_Spy(int index, UNIT* spy) {
    const auto* team = strategy_map()->teams[index];
    if (!team || !team->constructor_argument) return;
    AI_Team_Trigger_Rapid_Base_Defense(index, spy->tile_x, spy->tile_y, 1, spy->tile_x, spy->tile_y);
    tactical_response(index, spy, 8);
}

void AI_Team_Calculate_Resource_Situation(STRATEGY_MAP* map, AI_TEAM* team, AiTeamResource* resource) {
    const int scale = static_cast<int>(map->field_0x2C);
    const int row = resource->y / scale;
    const int column = resource->x / scale;
    auto& data = view(team);
    auto* cell = data.targets[row][column];
    ++cell->priority_2c;
    auto& status = resource->teams[team->index];
    if (cell->priority_34 > 0 || ftol_low_word(cell->unit_count * 1.5) < cell->priority_28) {
        status.contested = 1;
        auto* unit = Units_UnitAtMapLevel(1, resource->x, resource->y);
        if (unit && teams()[team->index].relations[unit->team] == 1) {
            cell->priority_2c = wrapped_sum(cell->priority_2c, 10);
            tactical_response(team->index, unit, 8);
        }
    } else status.contested = 0;
    const auto& aip = profile(team);
    const float enemy_building = std::bit_cast<float>(cell->priority_30);
    const float own_building = std::bit_cast<float>(cell->priority_34);
    const int distance = data.control_distance[row][column];
    double priority = static_cast<double>(wrapped_product(cell->field_38, aip.scripted_priority));
    priority -= wrapped_product(distance, aip.distance_priority);
    priority -= wrapped_product(cell->threat, aip.threat_priority);
    priority -= static_cast<double>(aip.attack_enemy_base_priority) * enemy_building;
    priority += static_cast<double>(aip.defend_buildings_priority) * own_building;
    // The original publishes the weighted score before replacing it with the raw score.
    static_cast<volatile int&>(resource->teams[team->index].priority) = ftol_low_word(priority);
    priority = static_cast<double>(cell->priority_28) - distance - cell->unit_count - enemy_building + own_building;
    resource->teams[team->index].priority = ftol_low_word(priority);
    if (!data.explored[row][column]) resource->teams[team->index].priority = std::bit_cast<int>(0xC4653600U);
}

void AI_Team_Update_Resources(STRATEGY_MAP* map, AI_TEAM* team) {
    const auto find = &::dk::AIBuild_ResourceListFind;
    log(0x100, 0x648, original_data::str_005E9150, original_data::str_005E9174);
    for (int type = 0; type < 2; ++type) {
        for (int i = 0; auto* resource = find(type, i); ++i)
            AI_Team_Calculate_Resource_Situation(map, team, static_cast<dk::AiTeamResource*>(resource));
    }
    team->resources_collected = 1;
    log(0x100, 0x667, original_data::str_005E919C, original_data::str_005E91C0);
}

void AI_Team_Update_Team_Strategy(STRATEGY_MAP* map, int index) {
    require(index >= 0 && index < 8, 0x682, original_data::str_005E9210, original_data::str_005E91E4);
    auto* team = map->teams[index];
    require(team != nullptr, 0x687, original_data::str_005E9240, original_data::str_005E9234);
    auto& data = view(team);
    require(data.profile != nullptr, 0x688, original_data::str_005E9274, original_data::str_005E9264);
    if (timer_cycles() % 9 != static_cast<unsigned>(index) ||
        std::bit_cast<int>(timer_cycles() - profile(team).last_strategy_update) < profile(team).strategy_period)
        return;
    auto update_mapgrid = [&] {
        if (team->constructor_argument) AI_Team_Compute_Mapgrid(map, team);
        data.mapgrid_ready = 1;
    };
    if (!data.mapgrid_ready) {
        update_mapgrid();
        return;
    }
    if (!data.resources_collected) AI_Team_Update_Resources(map, team);
    if (!team->lists[0].count) {
        profile(team).last_strategy_update = timer_cycles();
        Schedule_Clean_Up(team);
        Schedule_Planning_Status_Reset(team);
        return;
    }
    if (!data.squads_collected) {
        AI_Team_Update_Squads(map, team);
        data.squads_collected = 1;
        return;
    }
    if (!data.mapgrid_ready) update_mapgrid();
    else if (!data.clean) Schedule_Allocate_Remaining_Troops(map, team);
    else if (!data.missions_sent) {
        Schedule_Send_Groups_On_Missions(map, team);
        data.missions_sent = 1;
    } else {
        profile(team).last_strategy_update = timer_cycles();
        Schedule_Planning_Status_Reset(team);
        AI_Team_Update_Rapid_Defenses(team);
    }
}

void AI_Team_GridCell_Debug(AI_TEAM* team, int x, int y) {
    auto& data = view(team);
    if (x < 0 || y < 0 || x >= data.columns || y >= data.rows) {
        print(original_data::str_005E9298);
        return;
    }
    auto* cell = data.targets[y][x];
    if (!cell) {
        print(original_data::str_005E92AC);
        return;
    }
    char buffer[200]{};
    const auto format = native_sprintf();
    const auto show = [&](const char* address, auto... args) {
        print_formatted(format, buffer, address, args...);
    };
    format(buffer, original_data::str_005E92C8, team->index, x, y);
    print(original_data::str_005E92E8);
    print(buffer);
    print(original_data::str_005E92EC);
    constexpr const char* kinds[]{
        original_data::str_005E92F0, original_data::str_005E9304, original_data::str_005E931C,
        original_data::str_005E9338, original_data::str_005E934C, original_data::str_005E9364,
        original_data::str_005E9384, original_data::str_005E93B8, original_data::str_005E939C,
    };
    const auto kind = static_cast<unsigned>(cell->squad_kind);
    show(kind < 9 ? kinds[kind] : original_data::str_005E93D0);
    show(original_data::str_005E93E8, static_cast<double>(std::bit_cast<float>(cell->priority_00)));
    show(original_data::str_005E93FC, static_cast<double>(std::bit_cast<float>(cell->unknown_04)));
    show(original_data::str_005E9414, cell->threat, cell->unit_count);
    show(original_data::str_005E9440, cell->priority_28);
    show(original_data::str_005E9450, cell->priority_1c, cell->priority_20);
    show(original_data::str_005E947C, cell->priority_24);
    show(original_data::str_005E948C, static_cast<double>(std::bit_cast<float>(cell->priority_30)),
         static_cast<double>(std::bit_cast<float>(cell->priority_34)));
    show(original_data::str_005E94B0, cell->field_38);
    show(original_data::str_005E94C4, data.control_distance[y][x]);
    show(data.explored[y][x] ? original_data::str_005E94DC : original_data::str_005E94E4);
    if (data.control[y][x]) show(original_data::str_005E94F0);
    if (cell->squad) show(original_data::str_005E9504, cell->squad->id);
    else show(original_data::str_005E94F8);
    print(original_data::str_005E9510);
}

void AI_Team_Print_Debug_Map(AI_TEAM* team, const char* mode) {
    auto& data = view(team);
    char symbol[12]{};
    symbol[11] = *mode;
    char buffer[200]{};
    const auto format = native_sprintf();
    print_formatted(format, buffer, original_data::str_005E9514, team->index);
    constexpr const char* goal_kinds[]{
        original_data::str_005E9564, original_data::str_005E9570, original_data::str_005E9574,
        original_data::str_005E9578, original_data::str_005E957C, original_data::str_005E9580,
        original_data::str_005E9588, original_data::str_005E9590, original_data::str_005E958C,
    };
    constexpr const char* squad_kinds[]{
        original_data::str_005E95A0, original_data::str_005E95AC, original_data::str_005E95B0,
        original_data::str_005E95B4, original_data::str_005E95B8, original_data::str_005E95BC,
        original_data::str_005E95C4, original_data::str_005E95CC, original_data::str_005E95C8,
    };
    for (int row = 0; row < data.rows; ++row) {
        buffer[0] = *original_data::str_005E9524;
        for (int column = 0; column < data.columns; ++column) {
            auto* cell = data.targets[row][column];
            if (!cell) {
                print(original_data::str_005E9528);
                return;
            }
            switch (symbol[11]) {
            case 'b': {
                const int distance = data.control_distance[row][column];
                if (distance > 9) format(symbol, original_data::str_005E9544);
                else format(symbol, original_data::str_005E9548, distance);
                break;
            }
            case 'd':
                if (std::bit_cast<int>(cell->death_differential) > 0x41100000) format(symbol, original_data::str_005E954C);
                else if (std::bit_cast<unsigned>(cell->death_differential) <= 0x80000000U)
                    format(symbol, original_data::str_005E9550, ftol_low_word(cell->death_differential));
                else if (std::bit_cast<unsigned>(cell->death_differential) <= 0xC1100000U)
                    format(symbol, original_data::str_005E9558, -ftol_low_word(cell->death_differential));
                else format(symbol, original_data::str_005E9560);
                break;
            case 'g':
            case 's': {
                const bool squads = symbol[11] == 's';
                const auto type = static_cast<unsigned>(cell->squad_kind);
                const char* marker = squads ? original_data::str_005E95D0 : original_data::str_005E9594;
                if (squads && !cell->squad) marker = original_data::str_005E959C;
                else if (type < 9) {
                    marker = squads ? squad_kinds[type] : goal_kinds[type];
                    if (type == 1) {
                        if (cell->field_6c == 1) marker = squads ? original_data::str_005E95A4 : original_data::str_005E9568;
                        else if (cell->field_6c == 2) marker = squads ? original_data::str_005E95A8 : original_data::str_005E956C;
                    } else if (type == 6 && cell->field_6c == 2) {
                        marker = squads ? original_data::str_005E95C0 : original_data::str_005E9584;
                    }
                }
                format(symbol, marker);
                break;
            }
            case 'p': {
                int priority = wrapped_sum(ftol_low_word(-data.minimum_priority), ftol_low_word(std::bit_cast<float>(cell->priority_08)));
                priority = (std::max)(0, priority);
                const int scale = ftol_low_word(data.maximum_priority - data.minimum_priority);
                if (scale) format(symbol, original_data::str_005E95D4, wrapped_product((std::min)(priority, scale), 9) / scale);
                else format(symbol, original_data::str_005E95D8);
                break;
            }
            case 't': {
                const int limit = data.peak_threat;
                const int threat = (std::min)((std::max)(cell->threat, 0), limit);
                format(symbol, original_data::str_005E9598, limit ? wrapped_product(threat, 9) / limit : threat);
                break;
            }
            default:
                format(symbol, original_data::str_005E95DC);
                break;
            }
            auto* end = buffer + std::strlen(buffer);
            std::memcpy(end, symbol, std::strlen(symbol) + 1);
        }
        print(buffer);
    }
    print(original_data::str_005E95E0);
}

void AI_Team_Debug_Display_AIP(AI_TEAM* team) {
    char buffer[200]{};
    print(original_data::str_005E95E4);
    print(original_data::str_005E95F4);
    const auto format = native_sprintf();
    const auto show = [&](const char* address, auto... args) {
        print_formatted(format, buffer, address, args...);
    };
    show(original_data::str_005E9604, profile(team).threat_priority);
    show(original_data::str_005E961C, profile(team).distance_priority);
    show(original_data::str_005E9634, profile(team).defend_buildings_priority);
    show(original_data::str_005E964C, profile(team).perimeter_priority);
    show(original_data::str_005E9664, profile(team).attack_enemy_base_priority);
    show(original_data::str_005E967C, profile(team).persistence_priority);
    show(original_data::str_005E9694, profile(team).exploration_priority);
    show(original_data::str_005E96AC, profile(team).scripted_priority);
    show(original_data::str_005E96C4, profile(team).minimum_matching_ratio, profile(team).maximum_matching_ratio);
    show(original_data::str_005E96D8, profile(team).defense_min, profile(team).defense_max);
    show(original_data::str_005E96F0, profile(team).perimeter_min, profile(team).perimeter_max);
    show(original_data::str_005E9708, profile(team).exploration_min, profile(team).exploration_max);
    show(original_data::str_005E9720, profile(team).resource_min, profile(team).resource_max);
    show(original_data::str_005E9738, profile(team).relaxation_cycles, static_cast<double>(profile(team).relaxation));
    show(original_data::str_005E9750, profile(team).strategy_period);
    print(profile(team).debug_name);
}

void AI_Team_Debug_Change_AIP_Param(AI_TEAM* team, const char* name, int value) {
    struct Parameter {
        const char* name;
        const char* alias;
        const char* before;
        const char* after;
        int AIP::*integer{};
        float AIP::*real32{};
        double AIP::*real64{};
    };
    constexpr Parameter parameters[]{
        {original_data::str_005E9770, original_data::str_005E9780, original_data::str_005E9788, original_data::str_005E97A0, &AIP::threat_priority},
        {original_data::str_005E97B8, original_data::str_005E97CC, original_data::str_005E97D8, original_data::str_005E97F4, &AIP::distance_priority},
        {original_data::str_005E9810, original_data::str_005E9820, original_data::str_005E9828, original_data::str_005E9840, &AIP::recon_period},
        {original_data::str_005E9858, original_data::str_005E9860, original_data::str_005E987C, original_data::str_005E9890, &AIP::defend_buildings_priority},
        {original_data::str_005E98A4, original_data::str_005E98B8, original_data::str_005E98C4, original_data::str_005E98E8, &AIP::perimeter_priority},
        {original_data::str_005E990C, original_data::str_005E9920, original_data::str_005E992C, original_data::str_005E9950, &AIP::resource_priority},
        {original_data::str_005E9974, original_data::str_005E9984, original_data::str_005E998C, original_data::str_005E99AC, &AIP::danger_priority},
        {original_data::str_005E99CC, original_data::str_005E99D4, original_data::str_005E99F0, original_data::str_005E9A0C, &AIP::attack_enemy_base_priority},
        {original_data::str_005E9A28, original_data::str_005E9A30, original_data::str_005E9A48, original_data::str_005E9A64, &AIP::persistence_priority},
        {original_data::str_005E9A80, original_data::str_005E9A8C, original_data::str_005E9AA4, original_data::str_005E9AC0, &AIP::exploration_priority},
        {original_data::str_005E9ADC, original_data::str_005E9AE8, original_data::str_005E9AFC, original_data::str_005E9B18, &AIP::scripted_priority},
        {original_data::str_005E9B34, original_data::str_005E9B40, original_data::str_005E9B5C, original_data::str_005E9B7C, nullptr, nullptr, &AIP::minimum_matching_ratio},
        {original_data::str_005E9B9C, original_data::str_005E9BA8, original_data::str_005E9BC4, original_data::str_005E9BE4, nullptr, nullptr, &AIP::maximum_matching_ratio},
        {original_data::str_005E9C04, original_data::str_005E9C0C, original_data::str_005E9C28, original_data::str_005E9C44, &AIP::defense_min},
        {original_data::str_005E9C60, original_data::str_005E9C68, original_data::str_005E9C84, original_data::str_005E9C9C, &AIP::defense_max},
        {original_data::str_005E9CB4, original_data::str_005E9CCC, original_data::str_005E9CD4, original_data::str_005E9CF4, &AIP::exploration_min},
        {original_data::str_005E9D14, original_data::str_005E9D2C, original_data::str_005E9D34, original_data::str_005E9D54, &AIP::exploration_max},
        {original_data::str_005E9D74, original_data::str_005E9D88, original_data::str_005E9D90, original_data::str_005E9DAC, &AIP::resource_min},
        {original_data::str_005E9DC8, original_data::str_005E9DDC, original_data::str_005E9DE4, original_data::str_005E9E00, &AIP::resource_max},
        {original_data::str_005E9E1C, original_data::str_005E9E24, original_data::str_005E9E38, original_data::str_005E9E54, &AIP::relaxation_cycles},
        {original_data::str_005E9E70, original_data::str_005E9E78, original_data::str_005E9E90, original_data::str_005E9EAC, nullptr, &AIP::relaxation},
        {original_data::str_005E9EC8, original_data::str_005E9EDC, original_data::str_005E9EE4, original_data::str_005E9F00, &AIP::ground_threat},
        {original_data::str_005E9F1C, original_data::str_005E9F30, original_data::str_005E9F38, original_data::str_005E9F60, nullptr, &AIP::danger},
        {original_data::str_005E9F88, original_data::str_005E9F90, original_data::str_005E9FAC, original_data::str_005E9FD0, &AIP::strategy_period},
    };
    for (const auto& parameter : parameters) {
        if (std::strcmp(name, parameter.name) && std::strcmp(name, parameter.alias)) continue;
        char buffer[200]{};
        const auto format = native_sprintf();
        const auto change = [&]<class T>(T AIP::* member, T replacement) {
            auto& current = team->profile->*member;
            print_formatted(format, buffer, parameter.before, current);
            current = replacement;
            print_formatted(format, buffer, parameter.after, current);
        };
        constexpr float scale = 0.1f;
        if (parameter.integer) change(parameter.integer, value);
        else if (parameter.real32) change(parameter.real32, static_cast<float>(static_cast<double>(value) * scale));
        else change(parameter.real64, static_cast<double>(value) * scale);
        return;
    }
}

void AI_Team_Adjust_Mapgrid_Death_Differential(int index, int amount, int x, int y, int world_coordinates) {
    if (teams()[index].type != 2) return;
    if (world_coordinates) {
        const auto scale = static_cast<int>(strategy_map()->field_0x2C);
        x /= scale;
        y /= scale;
    }
    require(index >= 0 && index < 9, 0xA98, original_data::str_005EA020, original_data::str_005E9FF4);
    auto* cell = view(strategy_map()->teams[index]).targets[y][x];
    cell->death_differential = static_cast<float>(static_cast<double>(cell->death_differential) + amount);
}

namespace {

void recruit_neighbor(AI_TEAM* team, TargetCell* origin, int dx, int dy, int mask, int reverse_mask, int x, int y) {
    const int column = std::bit_cast<std::int16_t>(origin->x) + dx;
    const int row = std::bit_cast<std::int16_t>(origin->y) + dy;
    if (column < 0 || row < 0 || column >= static_cast<int>(strategy_map()->field_0x28) ||
        row >= static_cast<int>(strategy_map()->field_0x24)) return;
    auto* cell = view(team).targets[row][column];
    if (!cell->squad || cell->field_6c || (cell->squad_kind != 6 && cell->squad_kind != 1)) return;
    cell->field_6c = 2;
    cell->field_70 = static_cast<std::uint8_t>(reverse_mask);
    if (x >= 0) Squad_Send_Units_To_Specified_TilePos(strategy_map(), cell->squad, x, y);
    else Squad_Send_Units_To_Specified_Mapgrid(strategy_map(), cell->squad, origin);
    origin->field_70 |= static_cast<std::uint8_t>(mask);
}

void unrecruit_neighbor(AI_TEAM* team, TargetCell* origin, int dx, int dy, int mask) {
    const int column = std::bit_cast<std::int16_t>(origin->x) + dx;
    const int row = std::bit_cast<std::int16_t>(origin->y) + dy;
    auto* cell = view(team).targets[row][column];
    if (cell->squad) {
        cell->field_6c = 0;
        cell->field_70 = 0;
        Squad_Send_Units(strategy_map(), cell->squad);
    }
    origin->field_70 &= static_cast<std::uint8_t>(~mask);
}

void end_defense(int index, int x, int y, int world_coordinates) {
    if (teams()[index].type != 2) return;
    if (world_coordinates) {
        const int scale = static_cast<int>(strategy_map()->field_0x2C);
        x /= scale;
        y /= scale;
    }
    require(index >= 0 && index < 9, 0xBA0, original_data::str_005EA070, original_data::str_005EA044);
    auto* team = strategy_map()->teams[index];
    auto* cell = view(team).targets[y][x];
    if (cell->field_6c == 1 && cell->field_70 && cell->unit_count <= 0 &&
        !(static_cast<double>(std::bit_cast<float>(cell->priority_30)) > 0.00001)) {
        AI_Team_UnRecruit_Neighbors(team, cell);
        cell->field_6c = 0;
    }
}

} // namespace

void AI_Team_Recruit_Single_Neighbor(AI_TEAM* team, SCHEDULE_GOAL* cell, int dx, int dy,
                                              int mask, int reverse_mask, int x, int y) {
    recruit_neighbor(team, cell, dx, dy, mask, reverse_mask, x, y);
}

void AI_Team_Recruit_Neighbors(AI_TEAM* team, SCHEDULE_GOAL* cell, int x, int y) {
    constexpr int neighbors[8][4]{{-1, -1, 1, 128}, {-1, 0, 8, 16}, {-1, 1, 32, 4}, {0, -1, 2, 64},
                                  {0, 1, 64, 2}, {1, -1, 4, 32}, {1, 0, 16, 8}, {1, 1, 128, 1}};
    for (const auto& neighbor : neighbors)
        AI_Team_Recruit_Single_Neighbor(team, cell, neighbor[0], neighbor[1], neighbor[2], neighbor[3], x, y);
}

void AI_Team_UnRecruit_Single_Neighbor(AI_TEAM* team, SCHEDULE_GOAL* cell, int dx, int dy, int mask) {
    unrecruit_neighbor(team, cell, dx, dy, mask);
}

void AI_Team_UnRecruit_Neighbors(AI_TEAM* team, SCHEDULE_GOAL* cell) {
    auto* origin = cell;
    constexpr int neighbors[8][3]{{-1, -1, 1}, {-1, 0, 8}, {-1, 1, 32}, {0, -1, 2},
                                  {0, 1, 64}, {1, -1, 4}, {1, 0, 16}, {1, 1, 128}};
    for (const auto& neighbor : neighbors)
        if (origin->field_70 & neighbor[2]) unrecruit_neighbor(team, origin, neighbor[0], neighbor[1], neighbor[2]);
    origin->field_70 = 0;
}

void AI_Team_End_Rapid_Base_Defense(int index, int x, int y, int world_coordinates) {
    end_defense(index, x, y, world_coordinates);
}

void AI_Team_Trigger_Rapid_Base_Defense(int index, int x, int y, int world_coordinates,
                                                 int attack_x, int attack_y) {
    if (teams()[index].type != 2) return;
    if (world_coordinates) {
        const int scale = static_cast<int>(strategy_map()->field_0x2C);
        x /= scale;
        y /= scale;
    }
    bool attack_in_cell = false;
    if (attack_x >= 0) {
        const int scale = static_cast<int>(strategy_map()->field_0x2C);
        const int ax = attack_x / scale;
        const int ay = attack_y / scale;
        attack_in_cell = ax == x && ay == y;
        if (std::abs(ax - x) > 1 || std::abs(ay - y) > 1) attack_x = attack_y = -1;
    }
    require(index >= 0 && index < 9, 0xBF7, original_data::str_005EA0C0, original_data::str_005EA094);
    auto* team = strategy_map()->teams[index];
    auto*** targets = view(team).targets;
    auto* cell = targets[y][x];
    if ((cell->squad_kind != 6 && cell->squad_kind != 1) || (cell->field_6c != 0 && cell->field_6c != 2)) return;
    if (cell->field_6c == 2) {
        constexpr int neighbors[8][4]{{-1, -1, 1, 128}, {-1, 0, 8, 16}, {-1, 1, 32, 4}, {0, -1, 2, 64},
                                      {0, 1, 64, 2}, {1, -1, 4, 32}, {1, 0, 16, 8}, {1, 1, 128, 1}};
        for (const auto& neighbor : neighbors) {
            if (cell->field_70 != neighbor[2]) continue;
            unrecruit_neighbor(team, targets[y + neighbor[1]][x + neighbor[0]], -neighbor[0], -neighbor[1], neighbor[3]);
            break;
        }
    }
    cell->field_6c = 1;
    AI_Team_Recruit_Neighbors(team, cell, attack_x, attack_y);
    if (attack_in_cell && cell->squad)
        Squad_Send_Units_To_Specified_TilePos(strategy_map(), cell->squad, attack_x, attack_y);
}

void AI_Team_Update_Rapid_Defenses(AI_TEAM* team) {
    for (int row = 0; row < static_cast<int>(strategy_map()->field_0x24); ++row)
        for (int column = 0; column < static_cast<int>(strategy_map()->field_0x28); ++column)
            end_defense(team->index, column, row, 0);
}

} // namespace dk
