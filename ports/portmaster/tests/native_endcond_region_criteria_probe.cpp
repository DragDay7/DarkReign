#include "sim/endcond.h"
#include "core/line.h"
#include "world/mapgrid.h"
#include "world/region.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"
#include "sim/unit_actor_record.h"
#include "sim/unit_type_record.h"

#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;

auto& memory() { return EnginePlatform::current().memory(); }

void require(bool value, const char* detail) {
    if (!value) throw std::runtime_error(detail);
}

template<class Error, class Action>
void rejects(Action action, const char* detail) {
    try { action(); }
    catch (const Error&) { return; }
    throw std::runtime_error(detail);
}

template<class T>
T* make() {
    return memory().get(LegacyRef<T>{memory().allocate(sizeof(T)).value});
}

template<class T>
void release(T* object) { memory().release({memory().encode(object)}); }

void field(END_CRITERIA& criterion, unsigned offset, LegacyWord value) {
    store_word(reinterpret_cast<std::byte*>(&criterion) + offset, value);
}

void team_head(int team, unsigned offset, UNIT* unit) {
    const auto base = ScenarioTeamFields::base + ScenarioTeamFields::stride * team;
    store_word(memory().resolve(base + offset, 4), memory().encode(unit));
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x0047DA30U, &Endcond_CheckEnemyInRegion);
    engine.bind(0x0047DB90U, &Endcond_CheckTeamInRegion);
    engine.bind(0x0047DD00U, &Endcond_CheckInRegion);
    using Check = int (*)(int, const END_CRITERIA*);
    const auto enemy = engine.find_function<Check>(0x0047DA30U);
    const auto named = engine.find_function<Check>(0x0047DB90U);
    const auto own = engine.find_function<Check>(0x0047DD00U);
    require(enemy && named && own, "Missing typed region binding");

    Team_SetDefaults();
    Region_Init();
    const REGION fgx1_region{1495, 0, 700, 963, 930, 1222, {}};
    auto* rectangle = Region_Add(&fgx1_region);
    const REGION test_circle{1, 0x101, 34 * 24, 46 * 24, 5 * 24, 0, {}};
    auto* circle = Region_Add(&test_circle);
    END_CRITERIA criterion{};
    require(!enemy(0, &criterion) && !named(0, &criterion) && !own(0, &criterion), "Missing region counted");
    field(criterion, 0xC, memory().encode(rectangle));
    field(criterion, 4, 0);
    map_width() = 128;
    map_height() = 128;
    rejects<std::logic_error>([&] { named(0, &criterion); }, "Missing Mapgrid rows were accepted");

    auto* type = make<UNIT_TYPE>();
    auto* unit = make<UNIT>();
    unit->type = type;
    unit->team = 2;
    unit->category = 4;
    unit->tile_x = 38;
    unit->tile_y = 50;
    unit->initial_team_by_view[0] = 0;
    unit->initial_team_by_view[2] = 3;
    team_head(2, 0xE0, unit);
    require(!own(2, &criterion), "Off-map TEAM chain contributed to rectangle occupancy");
    team_head(2, 0xE0, nullptr);
    team_head(2, 0xF4, unit);
    field(criterion, 0xC, memory().encode(circle));
    rejects<std::logic_error>([&] { own(2, &criterion); }, "Missing Line rows were accepted");
    require(Line_Init(), "Initialize real Line geometry");
    Mapgrid_InitRows();
    field(criterion, 0xC, memory().encode(rectangle));
    require(own(2, &criterion) && !own(0, &criterion), "TEAM category 4 or self-only inclusive rectangle differs");
    require(!named(0, &criterion), "TEAM-only unit was counted by Mapgrid rectangle");

    Mapgrid_PutUnit(unit, unit->tile_x, unit->tile_y);
    require(!named(0, &criterion), "Category 4 counted by named rectangle");
    unit->category = 0;
    team_head(2, 0xF4, nullptr);
    team_head(2, 0xE4, unit);
    unit->flags = 8;
    require(!named(0, &criterion) && own(2, &criterion), "Mapgrid rectangle flag filter differs");
    unit->flags = 0;
    auto* state = reinterpret_cast<std::byte*>(unit) + 0x100;
    store_word(state, 3);
    require(!named(0, &criterion), "Mapgrid rectangle state filter differs");
    store_word(state, 0);
    auto* later = make<UNIT>();
    later->type = type;
    later->team = 2;
    later->tile_x = 39;
    later->tile_y = 50;
    Mapgrid_PutUnit(later, later->tile_x, later->tile_y);
    require(named(0, &criterion) && !enemy(0, &criterion), "Grid chain, inclusive endpoint, or viewed team differs");
    require(!enemy(2, &criterion), "Enemy rectangle searched the observer's own grid chain");
    unit->initial_team_by_view[0] = 3;
    require(!named(0, &criterion) && enemy(0, &criterion), "Enemy rectangle used actual rather than viewed team");

    auto& actual_relation = ScenarioTeamFields::get<0x20 + 2 * 4>(0);
    auto& viewed_relation = ScenarioTeamFields::get<0x20 + 3 * 4>(0);
    actual_relation = 3;
    viewed_relation = 3;
    require(!enemy(0, &criterion), "Enemy rectangle accepted a combined relation mask");
    field(criterion, 0xC, memory().encode(circle));
    field(criterion, 4, 2);
    require(own(2, &criterion) && named(0, &criterion) && enemy(0, &criterion),
            "Circle TEAM selection, mask overlap, or integer distance truncation differs");
    unit->flags = 8;
    store_word(state, 3);
    require(enemy(0, &criterion), "Circle applied rectangle-only actor exclusions");
    circle->right_or_radius = 4 * 24 + 23;
    require(!enemy(0, &criterion) && !named(0, &criterion), "Circle radius was not truncated to tiles");
    actual_relation = 2;
    circle->right_or_radius = 5 * 24;
    require(!enemy(0, &criterion) && named(0, &criterion), "Circle accepted a nonenemy TEAM");

    field(criterion, 0xC, memory().encode(rectangle));
    store_word(state, 0);
    unit->flags = 0;
    rectangle->x = -48;
    rectangle->right_or_radius = -24;
    require(!named(0, &criterion), "Fully clipped rectangle queried Mapgrid");
    Mapgrid_RemoveUnit(later, later->tile_x, later->tile_y);
    Mapgrid_RemoveUnit(unit, unit->tile_x, unit->tile_y);
    team_head(2, 0xE4, nullptr);
    release(later);
    release(unit);
    release(type);
    Region_Shutdown();
    rejects<std::out_of_range>([&] { own(0, &criterion); }, "Retired region reference was accepted");
    Mapgrid_Done();
    Line_Closedown();
    std::puts("PASS END/FSM region criteria: FGX1 bounds, TEAM/Mapgrid occupancy, relation masks and circle geometry");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
