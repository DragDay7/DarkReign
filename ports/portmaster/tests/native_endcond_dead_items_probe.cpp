#include "sim/endcond.h"

#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "core/genllist.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"
#include "sim/unit_actor_record.h"

#include <cstdio>
#include <initializer_list>
#include <stdexcept>

namespace dk {
void Endcond_ResetDeadItems();
void Endcond_MarkInitialStateDeadItems(END_STATE* state);
}

namespace {
using namespace dk;
using namespace dk::portmaster;

auto& memory() { return EnginePlatform::current().memory(); }

void require(bool value, const char* detail) {
    if (!value) throw std::runtime_error(detail);
}

template<class T> T& global(LegacyWord word) { return *memory().get(LegacyRef<T>{word}); }
template<class T> T* make() { return memory().get(LegacyRef<T>{memory().allocate(sizeof(T)).value}); }

template<class Action>
void rejects_overflow(Action action) {
    try { action(); }
    catch (const std::overflow_error&) { return; }
    throw std::runtime_error("Accepted dead-item overflow");
}

void field(END_CRITERIA& criterion, unsigned offset, LegacyWord value) {
    store_word(reinterpret_cast<std::byte*>(&criterion) + offset, value);
}

END_CRITERIA* criterion(unsigned kind) {
    auto* value = make<END_CRITERIA>();
    value->kind = static_cast<std::uint16_t>(kind);
    return value;
}

GLL* list() {
    auto* value = GLL_Create();
    require(value != nullptr, "Cannot allocate GLL fixture list");
    return value;
}

END_CRITERIA* named(unsigned kind, int killer, std::initializer_list<int> ids) {
    auto* value = criterion(kind);
    auto* entries = list();
    for (auto id : ids) require(!GLL_AddInteger(entries, id), "Cannot append an integer actor ID");
    field(*value, 0xC, memory().encode(entries));
    field(*value, 0x18, static_cast<LegacyWord>(killer));
    return value;
}

void team_head(int team, unsigned offset, UNIT* unit) {
    const auto base = ScenarioTeamFields::base + ScenarioTeamFields::stride * team;
    global<LegacyWord>(base + offset) = memory().encode(unit);
}

void add_condition(END_STATE& state, END_CRITERIA* test) {
    auto* value = make<END_CONDITION>();
    value->criteria = test;
    require(!GLL_Add(state.conditions, value), "Cannot append a condition");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x0047D3A0U, &Endcond_DeadItemAdd);
    engine.bind(0x0047E420U, &Endcond_CheckTeamDestroyBuilding);
    engine.bind(0x0047E6F0U, &Endcond_CheckTeamDestroyUnit);
    const auto add = engine.find_function<void (*)(int, int)>(0x0047D3A0U);
    using Check = int (*)(int, END_CRITERIA*);
    const auto check_building = engine.find_function<Check>(0x0047E420U);
    const auto check_unit = engine.find_function<Check>(0x0047E6F0U);
    require(add && check_building && check_unit, "Missing typed dead-item binding");

    Team_SetDefaults();
    Endcond_ResetDeadItems();
    auto* first = make<UNIT>();
    auto* second = make<UNIT>();
    auto* off_map = make<UNIT>();
    first->id = 0;
    second->id = 42;
    off_map->id = 88;
    first->team = second->team = off_map->team = 2;
    first->next = memory().reference(second);
    second->previous = memory().reference(first);
    first->flags = second->flags = unit_on_map;
    team_head(2, 0xE4, first);
    team_head(2, 0xE0, off_map);
    auto* building = Build_Alloc();
    building->id = 700;
    building->state_flags = 1;
    global<LegacyWord>(0x0071792CU) = memory().encode(building);
    global<int>(0x00717920U) = 1;

    auto* state = make<END_STATE>();
    state->conditions = list();
    auto* destroy_units = named(36, 4, {0, 42, 88});
    auto* destroy_buildings = named(35, 0, {700, 700});
    auto* once = criterion(31);
    auto* evaluate_for = criterion(33);
    auto* negate = criterion(2);
    field(*once, 4, memory().encode(evaluate_for));
    field(*evaluate_for, 4, memory().encode(negate));
    field(*negate, 4, memory().encode(destroy_units));
    auto* all = criterion(1);
    auto* branches = list();
    require(!GLL_Add(branches, once) && !GLL_Add(branches, destroy_buildings), "Cannot append Boolean operands");
    field(*all, 4, memory().encode(branches));
    add_condition(*state, all);
    const auto position = state->conditions->position;

    Endcond_MarkInitialStateDeadItems(state);
    auto& marked = global<int>(0x00718B54U);
    auto& count = global<int>(0x00719254U);
    require(marked == 3 && count == 0 && state->conditions->position == position &&
                first->flags == (unit_on_map | 0x200U) && second->flags == first->flags &&
                off_map->flags == 0 && building->state_flags == 9,
            "Initial mark did not walk nested criteria, deduplicate, or preserve the stock flags/cursor");
    Endcond_MarkInitialStateDeadItems(state);
    require(marked == 0 && count == 0, "Already watched actors changed initial marking count");
    marked = 199;
    second->flags &= ~0x200U;
    rejects_overflow([&] { Endcond_DeadItemCheckSingleUnit(42, 0); });
    require(second->flags == unit_on_map && marked == 199, "Watch limit changed actor state");
    Endcond_MarkInitialStateDeadItems(state);

    require(!check_unit(4, destroy_units) && !check_building(0, destroy_buildings),
            "Marking an actor was treated as proof of death");
    add(0, 1);
    add(0, 4);
    require(!check_unit(4, destroy_units), "Later death entry replaced first match");
    add(42, 1);
    field(*destroy_units, 0x18, 1);
    require(!check_unit(4, destroy_units) && !check_unit(4, destroy_units),
            "Watched off-map ID matched without an event");
    field(*destroy_units, 0x18, static_cast<LegacyWord>(-1));
    require(check_unit(4, destroy_units), "Absent ID did not produce the stock -1 sentinel");
    add(700, 0);
    require(!check_building(8, destroy_buildings) && check_building(8, destroy_buildings),
            "Killer team zero or stock advancement after removing adjacent IDs differs");
    require(count == 4 && global<int>(0x00718B90U) == 0 && global<int>(0x00718B94U) == 1,
            "Polling changed the arena's fixed-width death table");
    for (int i = count; i < 200; ++i) add(i + 1000, 2);
    rejects_overflow([&] { add(2000, 2); });
    require(count == 200, "Death table overflow changed the arena count");

    Endcond_FreeCondState(state);
    team_head(2, 0xE4, nullptr);
    team_head(2, 0xE0, nullptr);
    for (const auto* unit : {first, second, off_map}) memory().release({memory().encode(unit)});
    global<LegacyWord>(0x0071792CU) = 0;
    global<int>(0x00717920U) = 0;
    Build_Free(building);
    Build_DeAlloc();
    Endcond_ResetDeadItems();
    require(count == 0 && marked == 0, "Dead-item reset retained the preceding scenario");
    std::puts("PASS END/FSM dead items: initial watches, first killer, numeric lists, stock polling and capacity");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
