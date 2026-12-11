#include "ai/ai_team.h"
#include "ai/aibuild.h"
#include "io/iparse_records.h"
#include "sim/scenario_team_fields.h"
#include "sim/schedule.h"
#include "world/stratmap.h"
#include "sim/team.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* detail) {
    if (!valid) throw std::runtime_error(detail);
}

template<class Action>
void requires_service(Action action, std::string_view service) {
    try { action(); }
    catch (const std::logic_error& error) {
        require(std::string_view(error.what()).ends_with(service), "Wrong lifecycle service was refused");
        return;
    }
    throw std::runtime_error("Lifecycle proceeded without its required native service");
}

template<class T>
T* allocate(LegacyAddressSpace& memory) {
    return memory.get(LegacyRef<T>{memory.allocate(sizeof(T)).value});
}

template<class Error, class Action>
void rejects(Action action, const char* detail) {
    try { action(); }
    catch (const Error&) { return; }
    throw std::runtime_error(detail);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    engine.bind(0x00477870U, &AI_Team_New);
    engine.bind(0x00477960U, &AI_Team_Delete);
    engine.bind(0x00477CD0U, &AI_Team_Assign_AIP);
    engine.bind(0x00477520U, &AITeam_TargetsNew);
    engine.bind(0x00477600U, &AITeam_TargetsDelete);
    engine.bind(0x004776A0U, &AI_Team_Initialize_Regions_Of_Control);
    engine.bind(0x004777E0U, &AI_Team_Trash_Regions_Of_Control);
    const auto make = engine.find_function<AI_TEAM* (*)(STRATEGY_MAP*, int, int)>(0x00477870U);
    const auto close = engine.find_function<void (*)(AI_TEAM*)>(0x00477960U);
    const auto assign = engine.find_function<void (*)(AI_TEAM*, AIP*)>(0x00477CD0U);
    const auto targets_new = engine.find_function<void (*)(AI_TEAM*, int, int)>(0x00477520U);
    const auto targets_delete = engine.find_function<void (*)(AI_TEAM*)>(0x00477600U);
    const auto control_new = engine.find_function<void (*)(AI_TEAM*, int, int)>(0x004776A0U);
    const auto control_delete = engine.find_function<void (*)(AI_TEAM*)>(0x004777E0U);
    require(make && close && assign && targets_new && targets_delete && control_new && control_delete,
            "Wrong ARM AI team signatures");

    Team_SetDefaults();
    auto* map = Strategy_Map_New(15, 8, 8);
    requires_service([&] { make(map, 2, 1); }, "AI_Match_Team_Init");
    require(!map->teams[2], "Failed constructor published a team");

    // Test the real components independently of strength initialization;
    // do not publish this test record as a complete team or install mock services.
    auto* team = allocate<AI_TEAM>(memory);
    team->index = 2;
    team->grid = Strategy_Map_NewPartitionGrid(map);
    auto* grid = team->grid.get();
    for (auto& list : team->lists) list = {-999, {}, 0, {}, {}};
    ScenarioTeamFields::get<ScenarioTeamFields::credits>(2) = 640;
    AIBuild_TeamInit(team);
    require(team->construction.balances[0] == 640 && team->construction.queue.cursor == 1,
            "Retail-sized team record does not share the native AIBuild layout");
    team->planning_phase = team->planning_clean = team->phase_ac = team->phase_b0 = 1;
    team->squads_ready = team->sub_ready = team->matches_ready = team->storage_ready = 2;
    team->resources_ready = team->squads_updated = team->phase_cc = team->assigned_strength = 3;
    team->maximum_control_distance = team->goal_index = team->match_index = 9;
    rejects<std::out_of_range>([&] { targets_new(team, 65537, 8); }, "Overflowed target coordinates");
    targets_new(team, 15, 8);
    require(team->columns == 15 && team->rows == 8 && !team->planning_phase && !team->planning_clean &&
                !team->phase_ac && !team->phase_b0 && !team->squads_ready && !team->sub_ready &&
                !team->matches_ready && !team->storage_ready && !team->resources_ready &&
                !team->squads_updated && !team->phase_cc && !team->assigned_strength &&
                team->maximum_control_distance == 9 && team->goal_index == 9 && team->match_index == 9,
            "Target init did not produce the stock planning reset");
    rejects<std::logic_error>([&] { control_new(team, 8, 15); }, "Mismatched control geometry was accepted");
    control_new(team, 15, 8);

    std::vector<LegacyWord> retired;
    const auto collect = [&](LegacyWord word, std::size_t size) {
        require(memory.allocation_size({word}) == size, "AI row or cell allocated with wrong legacy stride");
        retired.push_back(word);
    };
    collect(load_word(&team->targets), 8 * 4);
    auto* target_rows = team->targets.get();
    for (int y = 0; y < 8; ++y) {
        collect(load_word(&target_rows[y]), 15 * 4);
        auto* row = target_rows[y].get();
        for (int x = 0; x < 15; ++x) {
            collect(load_word(&row[x]), 0x74);
            const auto* cell = row[x].get();
            require(cell->x == x && cell->y == y && !cell->squad && !cell->field_38 && !cell->field_3c &&
                        !cell->field_40 && !cell->priority_34 && !cell->field_6c && !cell->field_70 &&
                        cell->death_differential == 0,
                    "Target defaults or coordinates differ");
        }
    }
    int matrix_index = 0;
    for (const auto* matrix : {&team->control, &team->control_distance, &team->explored, &team->explored_distance}) {
        collect(load_word(matrix), 8 * 4);
        auto* rows = matrix->get();
        for (int y = 0; y < 8; ++y) {
            collect(load_word(&rows[y]), 15 * 4);
            for (int x = 0; x < 15; ++x)
                require(rows[y][x] == (matrix_index % 2 ? 8 : 0), "Stock initial control value differs");
        }
        ++matrix_index;
    }
    auto* explored = team->explored.get();
    const auto original_row = explored[7];
    explored[7] = team->control.get()[0];
    rejects<std::logic_error>([&] { control_delete(team); }, "Aliased control row was freed");
    require(memory.allocation_size({load_word(&team->control)}) == 8 * 4,
            "Control teardown partially mutated an aliased table");
    store_word(&explored[7], load_word(&grid[0]));
    rejects<std::logic_error>([&] { control_delete(team); }, "Foreign partition row was freed as a control row");
    explored[7] = original_row;
    control_delete(team);
    require(!team->control && !team->control_distance && !team->explored && !team->explored_distance,
            "Control teardown left roots");
    auto* cells = target_rows[7].get();
    const auto last_cell = cells[14];
    cells[14] = cells[13];
    rejects<std::logic_error>([&] { targets_delete(team); }, "Aliased target cell was freed");
    cells[14] = last_cell;
    targets_delete(team);
    require(!team->targets && team->planning_clean == 1, "Empty schedule did not perform stock cleanup");
    for (const auto word : retired)
        rejects<std::out_of_range>([&] { memory.resolve(word, 1); }, "Owned target or control storage survived teardown");
    targets_new(team, 15, 8);
    control_new(team, 15, 8);

    auto* old = allocate<AIP>(memory);
    auto* next = allocate<AIP>(memory);
    auto* program = allocate<AipConstructionProgram>(memory);
    team->profile = old;
    AIBuild_TeamExecuteConstructionProgram(team, program);
    std::array<std::byte, sizeof(AI_TEAM)> before{};
    std::memcpy(before.data(), team, before.size());
    requires_service([&] { assign(team, next); }, "AI_Match_Team_Unit_Strength_Recalculate");
    require(!std::memcmp(team, before.data(), before.size()) && team->profile.get() == old &&
                memory.allocation_size({memory.encode(next)}) == sizeof(AIP),
            "Refused AIP assignment detached a borrowed profile or changed AIBuild state");

    auto& map_root = *memory.get(LegacyRef<StoredData<STRATEGY_MAP>>{0x005EB7E8U});
    map_root = map;
    const auto schedule = memory.allocate(sizeof(AiTeamList));
    store_word(&team->active_goals, schedule.value);
    requires_service([&] { close(team); }, "Schedule_Clean_Up");
    requires_service([&] { targets_delete(team); }, "Schedule_Clean_Up");
    team->active_goals = nullptr;
    memory.release(schedule);
    require(!std::memcmp(team, before.data(), before.size()) && !Strategy_Map_PartitionCell(map, grid, 7, 14),
            "Refused destructor changed team state or freed its partition grid");
    const auto shared = memory.allocate(sizeof(C_LIST_CELL));
    auto* node = memory.get(LegacyRef<C_LIST_CELL>{shared.value});
    *node = {};
    store_word(&node->data, memory.encode(old));
    auto& roster = team->lists[0];
    auto& crews = team->construction.lists[AibuildTeamConstruction::unassigned_crews];
    roster.count = crews.count = 1;
    store_word(&roster.head, shared.value);
    store_word(&roster.tail, shared.value);
    store_word(&crews.head, shared.value);
    store_word(&crews.tail, shared.value);
    rejects<std::logic_error>([&] { close(team); }, "Shared roster and crew node was accepted");
    require(team->grid && roster.count == 1 && crews.count == 1 &&
            memory.allocation_size(shared) == sizeof(C_LIST_CELL), "Alias refusal partially retired AI state");
    roster.count = crews.count = 0;
    roster.head = roster.tail = nullptr;
    crews.head = crews.tail = {};
    memory.release(shared);

    auto* duplicate_first = allocate<C_LIST_CELL>(memory);
    auto* duplicate_second = allocate<C_LIST_CELL>(memory);
    const auto squad_ref = memory.allocate(0x4C);
    auto* squad = memory.resolve(squad_ref.value, 0x4C);
    store_word(squad + 0x48, memory.encode(team));
    duplicate_first->data = duplicate_second->data = squad;
    duplicate_first->next = duplicate_second;
    duplicate_second->previous = duplicate_first;
    team->lists[1] = {-999, {}, 2, duplicate_first, duplicate_second};
    requires_service([&] { close(team); }, "Duplicate AI team squad payload");
    require(team->lists[1].count == 2 && team->grid, "Duplicate squad refusal partially retired the team");
    team->lists[1] = {-999, {}, 0, {}, {}};
    for (auto* node : {duplicate_first, duplicate_second}) memory.release({memory.encode(node)});

    // A pending destination must keep its borrowed goal live. Do not bind a
    // dummy squad destructor: the actual unported branch must refuse.
    engine.bind(0x00496800U, &Schedule_Clean_Up);
    auto* goal = team->targets[0][0].get();
    const auto goal_word = memory.encode(goal);
    store_word(squad + 0x2C, goal_word);
    auto* match = allocate<SCHEDULE_MATCH>(memory);
    store_word(&match->destination, squad_ref.value);
    match->goal = goal;
    auto* matches = allocate<AiTeamList>(memory);
    auto* match_node = allocate<C_LIST_CELL>(memory);
    match_node->data = match;
    *matches = {-999, {}, 1, match_node, match_node};
    team->active_matches = matches;
    requires_service([&] { targets_delete(team); }, "Squad_Delete");
    require(team->targets && team->active_matches && memory.allocation_size({goal_word}) == sizeof(AiTeamTargetCell),
            "Pending schedule refusal retired its borrowed goal");
    team->squads_updated = 1; // Published destination is now borrowed by the scheduler.

    // Two fully initialized cold teams. A late refusal must not retire the
    // earlier team's allocations or change either slot.
    auto* late = allocate<AI_TEAM>(memory);
    late->index = 5;
    AIBuild_TeamInit(late);
    targets_new(late, 15, 8);
    control_new(late, 15, 8);
    late->grid = Strategy_Map_NewPartitionGrid(map);
    map->teams[team->index] = team;
    map->teams[late->index] = late;
    auto& assigned = late->construction.lists[AibuildTeamConstruction::assigned_transports];
    assigned.count = 1;
    rejects<std::logic_error>([&] { Strategy_Map_PreflightDelete(map); }, "Late assigned transport passed admission");
    rejects<std::logic_error>([&] { Strategy_Map_Delete(map); }, "Late assigned transport passed retirement");
    require(map->teams[2].get() == team && map->teams[5].get() == late && team->grid && team->active_matches,
            "Late team failure partially retired the strategy map");
    assigned.count = 0;
    const auto late_row = late->grid[0];
    late->grid[0] = grid[0];
    rejects<std::logic_error>([&] { Strategy_Map_Delete(map); }, "Cross-team grid alias passed admission");
    require(team->grid && late->grid && team->active_matches, "Cross-team alias partially retired the strategy map");
    late->grid[0] = late_row;
    Strategy_Map_PreflightDelete(map);

    const auto team_word = memory.encode(team), grid_word = memory.encode(grid);
    const auto target_word = load_word(&team->targets), control_word = load_word(&team->control);
    const auto late_word = memory.encode(late), map_word = memory.encode(map);
    const auto matches_word = memory.encode(matches), match_word = memory.encode(match);
    Strategy_Map_Delete(map);
    map_root = nullptr;
    for (const auto word : {team_word, grid_word, target_word, control_word, late_word, map_word,
                           matches_word, match_word, goal_word})
        rejects<std::out_of_range>([&] { memory.resolve(word, 1); }, "Cold AI team teardown left owned storage");
    require(memory.allocation_size({memory.encode(old)}) == sizeof(AIP) &&
                memory.allocation_size({memory.encode(program)}) == sizeof(AipConstructionProgram),
            "AIBuild close freed a borrowed AIP or construction program");
    for (auto* borrowed : {old, next}) memory.release({memory.encode(borrowed)});
    memory.release({memory.encode(program)});
    memory.release(squad_ref);
    std::puts("PASS AI team: all-team admission, squad and goal ownership, real schedule and cold teardown");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
