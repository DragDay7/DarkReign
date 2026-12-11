#include "sim/iterate.h"
#include "core/debug.h"

#include "core/dk_globals.h"
#include "sim/unitid.h"

#include <algorithm>

namespace dk {
namespace {

constexpr int kAllCategories = 6;
constexpr int kTeamCount = 9;
using UnitTeams = ITERATOR::UnitTeams;
using BuildingTeams = ITERATOR::BuildingTeams;
using GridBounds = ITERATOR::GridBounds;
using UnitGrid = ITERATOR::UnitGrid;
using BuildingGrid = ITERATOR::BuildingGrid;

inline auto& iterate_rows() noexcept { return ::dk::g_mapgrid_rows; }


void assert_native(bool condition, int line, const char* file, const char* expression) {
    if (!condition) ::dk::Debug_Assert(
        line, file, expression);
}

bool matches(int team, int other, int relation) {
    return (teams()[team].relations[other] & relation) != 0;
}

bool next_team(int& current, int team, int relation) {
    while (++current < kTeamCount && relation) {
        if (matches(team, current, relation)) return true;
    }
    return false;
}

void seek_unit_team(UnitTeams& iterator) {
    for (;;) {
        iterator.current = teams()[iterator.current_team].unit_heads_by_category[iterator.current_category];
        if (iterator.current) return;
        if (iterator.category == kAllCategories) {
            if (++iterator.current_category < 5) continue;
            iterator.current_category = 0;
        }
        if (!next_team(iterator.current_team, iterator.team, iterator.relation)) return;
    }
}

bool clip(int& left, int& top, int& right, int& bottom) {
    left = (std::max)(left, 0);
    top = (std::max)(top, 0);
    right = (std::min)(right, map_width() - 1);
    bottom = (std::min)(bottom, map_height() - 1);
    return left <= right && top <= bottom;
}

GridBounds make_bounds(int team, int relation, int left, int top, int right, int bottom) {
    return {left / 16, top / 16, right / 16, bottom / 16, left, top, right, bottom, team, relation};
}

template<class Grid>
bool first_grid_team(Grid& iterator) {
    const auto& bounds = iterator.bounds;
    iterator.team = bounds.relation ? 0 : bounds.team;
    if (bounds.relation) {
        while (!matches(bounds.team, iterator.team, bounds.relation)) {
            if (++iterator.team == kTeamCount) {
                iterator.current = nullptr;
                return false;
            }
        }
    }
    iterator.col = bounds.first_col;
    iterator.row = bounds.first_row;
    return true;
}

template<class Grid>
bool next_grid_team(Grid& iterator) {
    const auto& bounds = iterator.bounds;
    do {
        if (++iterator.team >= kTeamCount || !bounds.relation) {
            iterator.team = bounds.relation ? 0 : bounds.team;
            if (++iterator.col > bounds.last_col) {
                ++iterator.row;
                iterator.col = bounds.first_col;
                if (iterator.row > bounds.last_row) return false;
            }
        }
    } while (bounds.relation && !matches(bounds.team, iterator.team, bounds.relation));
    return true;
}

bool contains(const GridBounds& bounds, int x, int y) {
    return x >= bounds.left && x <= bounds.right && y >= bounds.top && y <= bounds.bottom;
}

UNIT* grid_head(const UnitGrid& iterator) {
    return iterate_rows()[iterator.row][iterator.col].unit_heads[iterator.team];
}

BUILDING* grid_head(const BuildingGrid& iterator) {
    return iterate_rows()[iterator.row][iterator.col].building_heads[iterator.team];
}

bool matches_grid(const UnitGrid& iterator, const UNIT& unit) {
    return contains(iterator.bounds, unit.tile_x, unit.tile_y) &&
           (iterator.category == kAllCategories || iterator.category == unit.category);
}

bool matches_grid(const BuildingGrid& iterator, const BUILDING& building) {
    return contains(iterator.bounds, building.tile_x, building.tile_y);
}

UNIT* grid_next(const UNIT& unit) { return unit.grid_link.next; }
BUILDING* grid_next(const BUILDING& building) { return building.grid_next; }

template<class Grid>
void seek_grid(Grid& iterator) {
    for (;;) {
        while (iterator.current) {
            if (matches_grid(iterator, *iterator.current)) return;
            iterator.current = grid_next(*iterator.current);
        }
        if (!next_grid_team(iterator)) return;
        iterator.current = grid_head(iterator);
    }
}

void seek_building_team(BuildingTeams& iterator) {
    for (;;) {
        iterator.current = teams()[iterator.current_team].building_head;
        if (iterator.current || !next_team(iterator.current_team, iterator.team, iterator.relation)) return;
    }
}

} // namespace

void Iterate_UnitInitAll(ITERATOR* iterator) {
    iterator->kind = ITERATOR::unit_teams;
    iterator->units = {};
    auto& state = iterator->units;
    state.team = 0;
    state.relation = 7;
    state.category = kAllCategories;
    state.current_team = state.current_category = 0;
    Iterate_UnitFirst(iterator);
}

void Iterate_UnitInit(ITERATOR* iterator, int team, int relation, int category) {
    iterator->kind = ITERATOR::unit_teams;
    iterator->units = {};
    auto& state = iterator->units;
    state.team = team;
    state.relation = relation;
    state.category = category;
    state.current_team = relation ? 0 : team;
    state.current_category = category == kAllCategories ? 0 : category;
    Iterate_UnitFirst(iterator);
}

void Iterate_UnitFirst(ITERATOR* iterator) {
    auto& state = iterator->units;
    if (state.relation && !matches(state.team, state.current_team, state.relation) &&
        !next_team(state.current_team, state.team, state.relation)) {
        state.current = nullptr;
        return;
    }
    seek_unit_team(state);
}

UNIT* Iterate_UnitNext(ITERATOR* iterator) {
    assert_native(iterator->kind == ITERATOR::unit_teams, 0x9C, original_data::str_005E5900, original_data::str_005E58EC);
    auto& state = iterator->units;
    auto* current = state.current;
    if (!current) return nullptr;
    state.current = current->next;
    if (!state.current) {
        if (state.category == kAllCategories) {
            if (++state.current_category < 5) {
                seek_unit_team(state);
                return current;
            }
            state.current_category = 0;
        }
        if (next_team(state.current_team, state.team, state.relation)) seek_unit_team(state);
    }
    return current;
}

void Iterate_UnitInitList(ITERATOR* iterator, const UNIT_LIST* list) {
    iterator->kind = ITERATOR::unit_list;
    iterator->list = {list->head};
}

UNIT* Iterate_UnitNextList(ITERATOR* iterator) {
    assert_native(iterator->kind == ITERATOR::unit_list, 0xE5, original_data::str_005E593C, original_data::str_005E5924);
    auto& state = iterator->list;
    while (state.current) {
        auto* unit = UnitId_Ptr(&state.current->handle);
        state.current = state.current->next;
        if (unit) return unit;
    }
    return nullptr;
}

void Iterate_UnitInitMapGrid(ITERATOR* iterator, int team, int relation, int category,
                                      int left, int top, int right, int bottom) {
    iterator->kind = ITERATOR::unit_grid;
    iterator->grid_units = {};
    auto& state = iterator->grid_units;
    if (!clip(left, top, right, bottom)) return;
    state.bounds = make_bounds(team, relation, left, top, right, bottom);
    state.category = category;
    if (first_grid_team(state)) Iterate_UnitFirstMapGrid(iterator);
}

void Iterate_UnitFirstMapGrid(ITERATOR* iterator) {
    auto& state = iterator->grid_units;
    state.current = grid_head(state);
    seek_grid(state);
}

UNIT* Iterate_UnitNextMapGrid(ITERATOR* iterator) {
    assert_native(iterator->kind == ITERATOR::unit_grid, 0x184, original_data::str_005E597C, original_data::str_005E5960);
    auto& state = iterator->grid_units;
    auto* current = state.current;
    if (current) {
        state.current = grid_next(*current);
        seek_grid(state);
    }
    return current;
}

void Iterate_BuildInitMapGrid(ITERATOR* iterator, int team, int relation,
                                       int left, int top, int right, int bottom) {
    iterator->kind = ITERATOR::building_grid;
    iterator->grid_buildings = {};
    auto& state = iterator->grid_buildings;
    if (!clip(left, top, right, bottom)) return;
    state.bounds = make_bounds(team, relation, left, top, right, bottom);
    if (first_grid_team(state)) Iterate_BuildFirstMapGrid(iterator);
}

void Iterate_BuildFirstMapGrid(ITERATOR* iterator) {
    auto& state = iterator->grid_buildings;
    state.current = grid_head(state);
    seek_grid(state);
}

BUILDING* Iterate_BuildNextMapGrid(ITERATOR* iterator) {
    assert_native(iterator->kind == ITERATOR::building_grid, 0x253, original_data::str_005E59C0, original_data::str_005E59A0);
    auto& state = iterator->grid_buildings;
    auto* current = state.current;
    if (current) {
        state.current = grid_next(*current);
        seek_grid(state);
    }
    return current;
}

void Iterate_BuildInit(ITERATOR* iterator, int team, int relation) {
    iterator->kind = ITERATOR::building_teams;
    iterator->buildings = {};
    auto& state = iterator->buildings;
    state.team = team;
    state.relation = relation;
    state.current_team = relation ? 0 : team;
    if (relation && !matches(team, 0, relation) && !next_team(state.current_team, team, relation)) {
        state.current = nullptr;
        return;
    }
    seek_building_team(state);
}

void Iterate_BuildFirst(ITERATOR* iterator) {
    seek_building_team(iterator->buildings);
}

BUILDING* Iterate_BuildNext(ITERATOR* iterator) {
    assert_native(iterator->kind == ITERATOR::building_teams, 0x2DD, original_data::str_005E59FC, original_data::str_005E59E4);
    auto& state = iterator->buildings;
    auto* current = state.current;
    if (current) {
        assert_native(state.current_team >= 0 && state.current_team < kTeamCount,
                      0x2E5, original_data::str_005E5A58, original_data::str_005E5A20);
        state.current = current->team_next;
        if (!state.current && next_team(state.current_team, state.team, state.relation)) seek_building_team(state);
    }
    return current;
}

} // namespace dk
