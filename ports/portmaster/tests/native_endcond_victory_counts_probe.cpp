#include "sim/endcond.h"

#include "sim/building_actor_record.h"
#include "sim/building_type_records.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"
#include "sim/unit_actor_record.h"

#include <array>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;

auto& memory() { return EnginePlatform::current().memory(); }

void require(bool value, const char* detail) {
    if (!value) throw std::runtime_error(detail);
}

template<class T>
T& cell(LegacyWord word) { return *memory().get(LegacyRef<T>{word}); }

template<class T>
T* make() { return memory().get(LegacyRef<T>{memory().allocate(sizeof(T)).value}); }

void release(const void* object) { memory().release({memory().encode(object)}); }

void set_operand(END_CRITERIA& criterion, unsigned offset, int value) {
    store_word(reinterpret_cast<std::byte*>(&criterion) + offset, static_cast<LegacyWord>(value));
}

void world_head(BUILDING* head) { store_word(&cell<LegacyWord>(0x0071792CU), memory().encode(head)); }
void team_head(int team, unsigned offset, const void* head) {
    const auto base = ScenarioTeamFields::base + ScenarioTeamFields::stride * team;
    store_word(&cell<LegacyWord>(base + offset), memory().encode(head));
}

int& unit_count(int team) { return ScenarioTeamFields::get<0x108>(team); }

void verify_counts(const std::array<int, 9>& units, const std::array<int, 9>& buildings) {
    for (int team = 0; team < 9; ++team) {
        int other_units = 0, other_buildings = 0;
        for (int other = 0; other < 9; ++other) {
            if (other == team) continue;
            other_units += units[other];
            other_buildings += buildings[other];
        }
        require(cell<int>(0x00718B30U + 4 * team) == units[team] &&
                    cell<int>(0x00718AD0U + 4 * team) == buildings[team] &&
                    cell<int>(0x00718B00U + 4 * team) == other_units &&
                    cell<int>(0x00718B60U + 4 * team) == other_buildings,
                "Initial or other-team count missing from stock snapshot bank");
    }
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x004802E0U, &Endcond_GrabCurrentState);
    engine.bind(0x0047ECD0U, &Endcond_CheckDefaultWinCond);
    engine.bind(0x0047E8D0U, &Endcond_CheckKillTeamUnits);
    engine.bind(0x0047E910U, &Endcond_CheckDestroyTeamBuildings);
    const auto snapshot = engine.find_function<void (*)()>(0x004802E0U);
    const auto victory = engine.find_function<int (*)(int)>(0x0047ECD0U);
    using Check = int (*)(int, const END_CRITERIA*);
    const auto kill_team = engine.find_function<Check>(0x0047E8D0U);
    const auto destroy_team = engine.find_function<Check>(0x0047E910U);
    require(snapshot && victory && kill_team && destroy_team, "Missing typed victory binding");

    Team_SetDefaults();
    auto* ordinary_type = make<BUILDING_TYPE>();
    auto* producer_type = make<BUILDING_TYPE>();
    ordinary_type->resources[0].rate = -1;
    ordinary_type->resources[0].supplied = 10;
    producer_type->resources[4].rate = 1;

    auto* own = make<BUILDING>();
    auto* ordinary = make<BUILDING>();
    auto* producer = make<BUILDING>();
    auto* neutral = make<BUILDING>();
    auto* builder = make<UNIT>();
    own->type = ordinary->type = neutral->type = ordinary_type;
    producer->type = producer_type;
    own->team = 0;
    ordinary->team = producer->team = builder->team = 2;
    neutral->team = 8;
    own->next = ordinary;
    ordinary->next = producer;
    producer->next = neutral;
    ordinary->team_next = producer;
    world_head(own);
    team_head(0, 0xF8, own);
    team_head(2, 0xF8, ordinary);
    team_head(8, 0xF8, neutral);
    team_head(2, 0xE0, builder);
    unit_count(0) = 2;
    unit_count(2) = 5;
    unit_count(8) = 7;

    snapshot();
    verify_counts({2, 0, 5, 0, 0, 0, 0, 0, 7}, {1, 0, 2, 0, 0, 0, 0, 0, 1});
    require(!Endcond_ProducerBuilding(ordinary) && Endcond_ProducerBuilding(producer),
            "Producer was not determined by positive generation across all five resource slots");
    END_CRITERIA condition{};
    set_operand(condition, 4, 2);
    set_operand(condition, 8, 50);
    unit_count(2) = 3;
    require(!kill_team(0, &condition) && Endcond_CheckKillEnemyUnits(0, &condition),
            "Named-team and enemy unit percentages should truncate differently");
    unit_count(2) = 2;
    require(kill_team(8, &condition), "Named-team unit threshold should be inclusive and use its operand");
    require(destroy_team(0, &condition) && !Endcond_CheckDestroyEnemyBuildings(0, &condition),
            "Building snapshot should include producers; only the named-team remaining count excludes them");
    set_operand(condition, 8, 49);
    require(!destroy_team(0, &condition), "Named-team building threshold did not truncate");

    auto& net = cell<int>(0x0060F4F4U);
    auto& skirmish = cell<int>(0x0074F294U);
    auto& allied = cell<std::uint8_t>(0x0074F176U);
    net = skirmish = allied = 0;
    unit_count(2) = 1;
    producer->builder = builder;
    require(!victory(0), "Ordinary enemy building did not block default victory");
    own->next = producer;
    team_head(2, 0xF8, producer);
    require(victory(0), "Own or neutral actors blocked victory, or producer builder offset was ignored");
    set_operand(condition, 8, 0);
    require(destroy_team(0, &condition), "Producer blocked zero-percent named-team building criterion");
    set_operand(condition, 8, 100);
    require(!Endcond_CheckDestroyEnemyBuildings(0, &condition), "Enemy producer was ignored at 100 percent");
    producer->builder = nullptr;
    require(!victory(0), "Producer without a builder offset a unit");
    producer->builder = builder;
    unit_count(2) = 2;
    require(!victory(0), "Producer offset more than one unit");

    auto& forward = ScenarioTeamFields::get<0x20 + 2 * 4>(0);
    auto& reverse = ScenarioTeamFields::get<0x20>(2);
    allied = 1;
    forward = reverse = 4;
    require(!victory(0) && Endcond_CheckKillAll(0) && !Endcond_CheckKillAllAndAllies(0),
            "Campaign default differs from explicit mutual-alliance elimination");
    skirmish = 1;
    require(victory(0), "Skirmish fixed-alliance victory ignored");
    reverse = 1;
    require(!victory(0), "Unilateral alliance was treated as mutual");
    reverse = 4;
    skirmish = 0;
    net = 1;
    require(victory(0), "Multiplayer fixed-alliance victory ignored");
    allied = 0;
    require(!victory(0), "Multiplayer preserved allies without the stock option");
    forward = 3;
    require(Endcond_CheckKillEnemyUnits(0, &condition) && Endcond_CheckDestroyEnemyBuildings(0, &condition),
            "Enemy thresholds accepted a combined relation mask instead of exact relation 1");

    world_head(nullptr);
    for (int team : {0, 2, 8}) {
        team_head(team, 0xF8, nullptr);
        unit_count(team) = 0;
    }
    team_head(2, 0xE0, nullptr);
    snapshot();
    verify_counts({}, {});
    require(victory(0), "Empty world failed stock default win");
    for (const auto* building : {own, ordinary, producer, neutral}) release(building);
    release(builder);
    release(producer_type);
    release(ordinary_type);
    std::puts("PASS END/FSM victory: four initial count banks, stock thresholds, producer and alliance rules");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
