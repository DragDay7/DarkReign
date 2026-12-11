#include "ai/aibuild.h"
#include "ai/aibuild_team_records.h"
#include "ai/ai_team.h"
#include "sim/building_actor_record.h"
#include "sim/building_type_records.h"
#include "sim/scenario_team_fields.h"
#include "world/stratmap.h"
#include "sim/team.h"
#include "sim/unit_actor_record.h"

#include <cstdio>
#include <initializer_list>
#include <stdexcept>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;
using Data = AibuildTeamConstruction;
using Cell = AibuildTeamListCell;

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

template<class T> T* make(LegacyAddressSpace& memory) {
    return memory.get(LegacyRef<T>{memory.allocate(sizeof(T)).value});
}

void expect_list(LegacyAddressSpace& memory, const AibuildTeamList& list, std::initializer_list<LegacyWord> values,
                 std::vector<LegacyWord>& nodes) {
    require(list.count == static_cast<int>(values.size()) && list.modified == -999,
            "Stock enrollment count or cache invalidation differs");
    LegacyRef<Cell> previous{}, next{list.head.value};
    for (auto value : values) {
        const auto* current = memory.get(next);
        require(current && current->payload == value && current->previous == previous,
                "Stock enrollment order or link differs");
        nodes.push_back(next.value);
        previous = next;
        next = current->next;
    }
    require(!next && previous.value == list.tail.value, "Stock enrollment tail differs");
}

template<class Action>
void refuses(Action action) {
    try { action(); }
    catch (const std::logic_error&) { return; }
    throw std::runtime_error("Malformed or unsupported enrollment accepted");
}

void check_producer_ownership(EnginePlatform& engine, BUILDING* building, BUILDING_TYPE* type) {
    auto& memory = engine.memory();
    // Build both catalog banks using published TEAM chains and stock rates.
    auto* mineral = make<BUILDING>(memory);
    auto* mineral_type = make<BUILDING_TYPE>(memory);
    *mineral = {};
    mineral->id = building->id + 1;
    mineral->team = 2;
    mineral->type = mineral_type;
    mineral_type->resources[1].rate = 1;
    building->team_next = mineral;
    mineral->team_previous = building;
    type->resources[0].rate = 1;
    ScenarioTeamFields::get<0xF8>(2) = static_cast<int>(memory.encode(building));
    auto& live = *memory.get(LegacyRef<int>{0x00717920U});
    live = 2;
    AIBuild_Init();
    const auto claims = AIBuild_ClaimProducerOwnership();
    require(claims.size() == 4, "Both stock producer roots must own a node and payload");
    const auto* roots = memory.resolve(0x0061ACA8U, 0x28);
    const auto water_node = load_word(roots + 0xC);
    const auto mineral_node = load_word(roots + 0x14 + 0xC);
    const auto water_payload = load_word(memory.resolve(water_node, 0xC));
    const auto mineral_payload = load_word(memory.resolve(mineral_node, 0xC));
    for (const auto word : {water_node, mineral_node, water_payload, mineral_payload})
        require(claims.contains(word), "Missing stock producer ownership word");
    require(!claims.contains(memory.encode(building)) && !claims.contains(memory.encode(mineral)),
            "Producer catalog claimed a borrowed world actor");

    auto* map = Strategy_Map_New(4, 3, 8);
    auto& root = *memory.get(LegacyRef<StoredData<STRATEGY_MAP>>{0x005EB7E8U});
    root = map;
    engine.bind(0x00477960U, &AI_Team_Delete);
    auto* team = make<AI_TEAM>(memory);
    team->index = 2;
    AIBuild_TeamInit(team);
    AITeam_TargetsNew(team, 4, 3);
    AI_Team_Initialize_Regions_Of_Control(team, 4, 3);
    team->grid = Strategy_Map_NewPartitionGrid(map);
    map->teams[2] = team;

    // A producer cell has the same four-byte layout as a team list cell.
    // This corruption passes either subsystem's standalone validation.
    auto& consumers = team->construction.lists[Data::consumer_water];
    consumers = {-999, {}, 1, {water_node}, {water_node}};
    Strategy_Map_PreflightDelete(map);
    require(AIBuild_ClaimProducerOwnership() == claims, "Standalone producer preflight changed ownership");
    refuses([&] { Strategy_Map_PreflightDelete(map, claims); });
    require(root.get() == map && map->teams[2].get() == team && team->grid && team->targets &&
                consumers.count == 1 && consumers.head.value == water_node &&
                AIBuild_ClaimProducerOwnership() == claims && memory.allocation_size({water_payload}) == 0x78,
            "Combined refusal changed producer or team state");
    consumers = {-999, {}, 0, {}, {}};

    // Closing the catalog by itself must also reject aliased owned payloads.
    auto* mineral_cell = memory.resolve(mineral_node, 0xC);
    store_word(mineral_cell, water_payload);
    refuses([] { AIBuild_Close(); });
    require(load_word(mineral_cell) == water_payload && load_word(roots + 0xC) == water_node,
            "Catalog refusal partially retired its roots");
    store_word(mineral_cell, mineral_payload);
    Strategy_Map_PreflightDelete(map, claims);
    Strategy_Map_Delete(map);
    root = nullptr;
    require(AIBuild_ClaimProducerOwnership() == claims, "Map close retired producer storage out of order");
    AIBuild_Close();
    require(AIBuild_ClaimProducerOwnership().empty(), "Catalog close left owned producer storage");
    for (const auto word : claims)
        refuses([&] { (void)memory.resolve(word, 1); });
    require(building->team_next.get() == mineral && mineral->type.get() == mineral_type,
            "Producer close changed its borrowed world records");
    building->team_next = nullptr;
    ScenarioTeamFields::get<0xF8>(2) = 0;
    live = 0;
    memory.release({memory.encode(mineral)});
    memory.release({memory.encode(mineral_type)});
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    Team_SetDefaults();
    engine.bind(0x0044A7C0U, &AIBuild_UnassignedCCAdd);
    engine.bind(0x0044A980U, &AIBuild_UnassignedTransportAdd);
    engine.bind(0x0044ADF0U, &AIBuild_ResourceConsumerAdd);
    const auto crew_add = engine.find_function<void (*)(AI_TEAM*, UNIT*)>(0x0044A7C0U);
    const auto transport_add = engine.find_function<void (*)(AI_TEAM*, UNIT*)>(0x0044A980U);
    const auto consumer_add = engine.find_function<void (*)(AI_TEAM*, BUILDING*)>(0x0044ADF0U);
    require(crew_add && transport_add && consumer_add, "Missing typed enrollment APIs");

    const auto owner = memory.allocate(Data::team_size);
    *memory.get(LegacyRef<int>{owner.value}) = 2;
    auto* team = reinterpret_cast<AI_TEAM*>(memory.resolve(owner.value, Data::team_size));
    auto& data = *memory.get(LegacyRef<Data>{owner.value + Data::offset});
    AIBuild_TeamInit(team);
    auto* first = make<UNIT>(memory);
    auto* second = make<UNIT>(memory);
    first->team = second->team = 2;
    first->id = 10;
    second->id = 11;
    const auto first_word = memory.encode(first), second_word = memory.encode(second);
    crew_add(team, first);
    data.lists[Data::unassigned_crews].cached_cell = data.lists[Data::unassigned_crews].head;
    const auto old_cache = data.lists[Data::unassigned_crews].cached_cell;
    data.lists[Data::unassigned_crews].modified = 0;
    crew_add(team, second);
    crew_add(team, first);
    require(data.lists[Data::unassigned_crews].cached_cell == old_cache,
            "Stock prepend invalidates the index without clearing the cached cell");
    transport_add(team, second);
    transport_add(team, first);

    auto* type = make<BUILDING_TYPE>(memory);
    auto* actor = make<BUILDING>(memory);
    actor->type = type;
    actor->team = 2;
    actor->id = 0;
    type->resources[0].sale_amount = 1;
    type->resources[0].supplied = -1;
    type->resources[1].sale_amount = -1;
    type->resources[1].supplied = 0;
    consumer_add(team, actor);
    // An arena-looking integer is still an ID and cannot retire the unit.
    actor->id = static_cast<int>(first_word);
    type->resources[0].sale_amount = 0;
    type->resources[0].supplied = -1;
    consumer_add(team, actor);
    std::vector<LegacyWord> nodes;
    expect_list(memory, data.lists[Data::unassigned_crews], {first_word, second_word, first_word}, nodes);
    expect_list(memory, data.lists[Data::unassigned_transports], {first_word, second_word}, nodes);
    expect_list(memory, data.lists[Data::consumer_water], {0}, nodes);
    expect_list(memory, data.lists[Data::consumer_mineral], {first_word, 0}, nodes);

    auto& water = data.lists[Data::consumer_water];
    auto& assigned = data.lists[Data::assigned_transports];
    assigned = water;
    refuses([&] { AIBuild_PreflightTeamClose(team); });
    refuses([&] { AIBuild_TeamClose(team); });
    assigned = {-999, {}, 0, {}, {}};
    auto& mineral = data.lists[Data::consumer_mineral];
    const auto original_mineral = mineral;
    mineral = water;
    refuses([&] { AIBuild_TeamClose(team); });
    mineral = original_mineral;
    for (const auto word : nodes) require(memory.allocation_size({word}) == sizeof(Cell), "Refusal retired a node");
    AIBuild_PreflightTeamClose(team);
    AIBuild_TeamClose(team);
    for (const auto& list : data.lists) {
        std::vector<LegacyWord> empty;
        expect_list(memory, list, {}, empty);
        require(!list.cached_cell, "Stock close did not clear the cache");
    }
    for (const auto word : nodes) {
        bool retired = false;
        try { (void)memory.resolve(word, 1); } catch (const std::out_of_range&) { retired = true; }
        require(retired, "Enrollment node survived close");
    }
    require(first->id == 10 && second->id == 11 && actor->id == static_cast<int>(first_word) &&
                memory.allocation_size({memory.encode(type)}) == sizeof(BUILDING_TYPE),
            "Close retired borrowed actors or a numeric building ID as a reference");
    actor->id = 20;
    check_producer_ownership(engine, actor, type);
    for (auto* borrowed : {static_cast<void*>(first), static_cast<void*>(second), static_cast<void*>(actor),
                           static_cast<void*>(type)})
        memory.release({memory.encode(borrowed)});
    memory.release(owner);
    std::puts("PASS AIBuild enrollment and producer/map teardown ownership");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
