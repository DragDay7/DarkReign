#include "sim/team.h"
#include "ai/ai_team.h"
#include "sim/build.h"
#include "core/debug.h"
#include "core/error.h"
#include "net/net.h"
#include "net/net_slot.h"
#include "core/tlog.h"
#include "render/trail.h"
#include "sim/unitlist.h"
#include "sim/unitmisc.h"

#include "core/dk_globals.h"
#include "core/mlstring.h"

#include <algorithm>
#include <bit>

namespace dk {

void count_owned_unit(int team) { ++teams()[team].units_created; }
void count_completed_building(int team) { ++teams()[team].buildings_completed; }
void count_resource_visibility(int team, int other) {
    ++teams()[team].seen_resources[other];
}
namespace {

constexpr int kTeamCount = 9;
constexpr int kSpecialTeam = 8;

inline int& local_team() noexcept { return ::dk::g_viewing_team; }
inline auto& alliance_blocked() noexcept { return ::dk::game_rule_flags[4]; }
inline auto& alliance_override() noexcept { return ::dk::g_editing_flags; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }

constexpr int add(int value, int delta) {
    return std::bit_cast<int>(static_cast<unsigned>(value) + static_cast<unsigned>(delta));
}


void assert_team(bool condition, int line, const char* file, const char* expression) {
    if (!condition) {
        ::dk::Debug_Assert(line, file, expression);
    }
}

bool valid_team(int team) {
    return team >= 0 && team < kTeamCount;
}

template<class... Args>
void log(int line, const char* file, const char* format, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(0x1000, format, args...);
}

void force_relation(int first, int second, int relation) {
    assert_team(valid_team(first), 0x4B, original_data::str_005C2244, original_data::str_005C2224);
    assert_team(valid_team(second), 0x4C, original_data::str_005C2288, original_data::str_005C2268);
    if (first == second) relation = 4;
    if (first >= kSpecialTeam || second >= kSpecialTeam) relation = 2;
    teams()[first].relations[second] = relation;
    const auto update_units = &::dk::Units_UpdateRelationRelatedInformationForTeam;
    const auto update_buildings = &::dk::Build_UpdateRelationRelatedInformationForTeam;
    update_units(first);
    update_units(second);
    update_buildings(first);
    update_buildings(second);
}

void set_colour(int team, int colour) {
    assert_team(valid_team(team), 0xFE, original_data::str_005C24F8, original_data::str_005C24D4);
    assert_team(colour >= 0 && colour < 8, 0xFF, original_data::str_005C253C, original_data::str_005C251C);
    auto& record = teams()[team];
    record.colour = colour;
    record.palette_colour = original_data::team_palette_rows[colour] * 8 + 0x27;
}

void set_tactical_defaults(TEAM& team, int tenacity, int self_preservation, int autonomy) {
    team.tenacity = std::clamp(tenacity, 0, 2);
    team.self_preservation = std::clamp(self_preservation, 0, 2);
    team.autonomy = std::clamp(autonomy, 0, 2);
}

} // namespace

int Team_GetLowestCommonRelation(int first, int second) {
    assert_team(valid_team(first), 0x2A, original_data::str_005C20AC, original_data::str_005C208C);
    assert_team(valid_team(second), 0x2B, original_data::str_005C20F0, original_data::str_005C20D0);
    return (std::min)(teams()[second].relations[first], teams()[first].relations[second]);
}

int Team_GetRelation(int first, int second) {
    assert_team(valid_team(first), 0x36, original_data::str_005C2134, original_data::str_005C2114);
    assert_team(valid_team(second), 0x37, original_data::str_005C2178, original_data::str_005C2158);
    return teams()[first].relations[second];
}

bool Team_AgreedRelation(int first, int second, int relation) {
    assert_team(valid_team(first), 0x40, original_data::str_005C21BC, original_data::str_005C219C);
    assert_team(valid_team(second), 0x41, original_data::str_005C2200, original_data::str_005C21E0);
    return teams()[first].relations[second] == relation && teams()[second].relations[first] == relation;
}

void Team_ForceRelation(int first, int second, int relation) {
    force_relation(first, second, relation);
}

void Team_SetRelation(int first, int second, int relation) {
    if (!alliance_blocked() || alliance_override()) force_relation(first, second, relation);
}

void Team_SetCredits(int team, int credits) {
    assert_team(valid_team(team), 0x73, original_data::str_005C22CC, original_data::str_005C22AC);
    teams()[team].credits = (std::max)(credits, 0);
}

void Team_ChangeCredits(int team, int delta) {
    assert_team(valid_team(team), 0x7E, original_data::str_005C2310, original_data::str_005C22F0);
    auto& record = teams()[team];
    record.credits = (std::max)(add(record.credits, delta), 0);
}

void Team_Stats_BuildingKill(int killer, int victim) {
    if (killer != victim) ++teams()[killer].building_kills;
    ++teams()[victim].building_losses;
}

void Team_Stats_UnitKill(int killer, int victim, int x, int y) {
    if (killer != victim) ++teams()[killer].unit_kills;
    ++teams()[victim].unit_losses;
    const auto adjust = &::dk::AI_Team_Adjust_Mapgrid_Death_Differential;
    adjust(killer, 1, x, y, 1);
    adjust(victim, -1, x, y, 1);
}

void Team_DecSeeResource(int team, int resource) {
    auto& count = teams()[team].seen_resources[resource];
    assert_team(count > 0, 0xBE, original_data::str_005C2360, original_data::str_005C2334);
    count = add(count, -1);
}

void Team_SetTacticalAiDefaults(int team, int tenacity, int self_preservation, int autonomy) {
    assert_team(valid_team(team), 0xCF, original_data::str_005C23A4, original_data::str_005C2384);
    set_tactical_defaults(teams()[team], tenacity, self_preservation, autonomy);
}

void Team_SetDefaultTenacity(int team, int value) {
    assert_team(valid_team(team), 0xDA, original_data::str_005C23E8, original_data::str_005C23C8);
    teams()[team].tenacity = std::clamp(value, 0, 2);
}

void Team_SetDefaultSelfPres(int team, int value) {
    assert_team(valid_team(team), 0xE2, original_data::str_005C242C, original_data::str_005C240C);
    teams()[team].self_preservation = std::clamp(value, 0, 2);
}

void Team_SetDefaultAutonomy(int team, int value) {
    assert_team(valid_team(team), 0xEA, original_data::str_005C2470, original_data::str_005C2450);
    teams()[team].autonomy = std::clamp(value, 0, 2);
}

void Team_SetSide(int team, int side) {
    assert_team(side >= -1 && side < 6, 0xF0, original_data::str_005C24B0, original_data::str_005C2494);
    teams()[team].side = team == kSpecialTeam ? 2 : side;
}

void Team_SetColour(int team, int colour) {
    set_colour(team, colour);
}

void Team_SetDefaults() {
    log(0x116, original_data::str_005C2560, original_data::str_005C2584);
    for (int i = 0; i < kTeamCount; ++i) {
        auto& team = teams()[i];
        set_colour(i, i & 7);
        for (int j = 0; j < kTeamCount; ++j) {
            team.relations[j] = j == kSpecialTeam ? 2 : j == i ? 4 : 1;
            team.shared_vision[j] = team.seen_resources[j] = 0;
        }
        team.command_point_supply = team.command_point_capacity = team.command_point_percent = 0;
        team.start = {-1, -1};
        team.credits = 15000;
        team.starting_credits = 0;
        std::ranges::fill(team.resources, TeamResource{});
        team.emp_active = team.emp_cooldown = team.emp_next = team.power_spike = 0;
        team.expansion_units = 0;
        team.side = i == kSpecialTeam ? 2 : -1;
        team.presentation_flags &= ~0xFFU;
        team.type = 2;
        team.controller = 2;
    }
}

void Team_InitTeamData() {
    const auto init_list = &::dk::Units_ListInit;
    const auto init_trail = &::dk::Trail_InitTrail;
    for (int i = 0; i < kTeamCount; ++i) {
        auto& team = teams()[i];
        team.command_point_load = 0;
        team.unit_head = nullptr;
        std::ranges::fill(team.unit_heads_by_category, nullptr);
        team.building_head = nullptr;
        team.group = i;
        init_list(&team.unit_list);
        team.unit_count = 0;
        team.surrendered = 0;
        for (auto& trail : team.trails) init_trail(&trail);
        assert_team(valid_team(i), 0xCF, original_data::str_005C23A4, original_data::str_005C2384);
        set_tactical_defaults(team, 1, 1, 1);
        team.unit_kills = team.building_kills = team.unit_losses = team.building_losses = 0;
        team.units_created = team.buildings_completed = 0;
        std::ranges::fill(team.resources_collected, 0);
        team.won = team.map_flag = team.map_flag_x = team.map_flag_y = 0;
        const auto& relation = team.relations;
        log(0x194, original_data::str_005C2598, original_data::str_005C25BC, i, team.type, team.side, team.colour,
            relation[0], relation[1], relation[2], relation[3], relation[4], relation[5], relation[6], relation[7], relation[8]);
    }
    // Multiplayer already assigned every controller and type from the shared
    // launch roster. Viewing a team must not change its simulation state.
    if (!NET_multiplay()) {
        auto& local = teams()[local_team()];
        local.controller = 1;
        local.type = 1;
    }
}

void Team_SetGroup(int team, int group) {
    assert_team(valid_team(team), 0x19E, original_data::str_005C2634, original_data::str_005C2614);
    assert_team(valid_team(group), 0x19F, original_data::str_005C2670, original_data::str_005C2658);
    teams()[team].group = group;
}

const char* Team_GetPlayerNameString(int team) {
    const auto multiplay = &::dk::NET_multiplay;
    const auto team_to_slot = &::dk::NET_SLOT_team2slot;
    if (multiplay() && ::dk::NET_SLOT_valid(team_to_slot(team))) {
        return ::dk::NET_SLOT_get_name(team_to_slot(team));
    }
    switch (teams()[team].type) {
    case 0:
        return MLString_KeyLookupPtrDef(original_data::str_005C2698, 1, original_data::str_005C2694);
    case 1:
        return multiplay() ? MLString_KeyLookupPtrDef(original_data::str_005C26AC, 1, original_data::str_005C26A8)
                           : network_identity.player_name;
    case 2:
        return MLString_KeyLookupPtrDef(original_data::str_005C26C0, 1, original_data::str_005C26BC);
    default:
        error_file() = original_data::str_005C26D4;
        error_line() = 0x1C4;
        ::dk::_error(4, original_data::str_005C26F8);
#ifdef _WIN32
        __assume(0); // The native fatal-error routine calls exit.
#else
        __builtin_unreachable();
#endif
    }
}

} // namespace dk
