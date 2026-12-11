#pragma once

#include "core/dk_structs.h"

namespace dk::save_detail {

template<class Team, class Scalar, class Ref>
bool visit_ai_team(Team& team, Scalar scalar, Ref ref) {
    const auto fields = [&](auto& array) {
        for (auto& field : array) scalar(field);
    };
    const auto list = [&](auto& list, unsigned tag) {
        scalar(list.modified);
        scalar(list.count);
        ref(list.cached_cell, tag);
        ref(list.head, tag);
        ref(list.tail, tag);
        return list.count >= 0;
    };
    scalar(team.index);
    scalar(team.constructor_argument);
    if (!list(team.lists[0], 0x6E) || !list(team.lists[1], 0x7B) || !list(team.lists[2], 0x7B)) return false;
    scalar(team.next_squad_id);
    ref(team.profile, 0x56);
    scalar(team.planning_reserved);
    scalar(team.top_match);
    scalar(team.match_reserved);
    scalar(team.lowest_match);
    scalar(team.maximum_priority);
    scalar(team.minimum_priority);
    scalar(team.peak_threat);
    scalar(team.enemy_units);
    fields(team.targeting_words);
    scalar(team.rows);
    scalar(team.columns);
    ref(team.targets, 0x01);
    ref(team.control, 0x01);
    ref(team.control_distance, 0x01);
    scalar(team.maximum_control_distance);
    ref(team.explored, 0x01);
    ref(team.explored_distance, 0x01);
    scalar(team.squads_collected);
    scalar(team.clean);
    scalar(team.mapgrid_ready);
    scalar(team.resources_collected);
    scalar(team.squads_ready);
    scalar(team.sub_ready);
    scalar(team.matches_ready);
    scalar(team.storage_ready);
    scalar(team.resources_ready);
    scalar(team.squads_updated);
    scalar(team.missions_sent);
    scalar(team.goal_index);
    ref(team.sorted_goals, 0x72);
    ref(team.sorted_matches, 0x74);
    ref(team.active_goals, 0x78);
    ref(team.active_matches, 0x7A);
    scalar(team.match_index);
    scalar(team.assigned_strength);
    scalar(team.scheduling_reserved);
    ref(team.construction_program, 0x01);
    scalar(team.spending);
    fields(team.balances);
    fields(team.budget_weights);
    scalar(team.budget_total);
    fields(team.reserve_caps);
    scalar(team.credit_distribution);
    scalar(team.base_x);
    scalar(team.base_y);
    for (auto& units : team.construction_units) if (!list(units, 0x6E)) return false;
    for (auto& consumers : team.resource_consumers) if (!list(consumers, 0x70)) return false;
    scalar(team.requested_transports);
    auto& queue = team.build_queue;
    scalar(queue.cursor);
    scalar(queue.count);
    scalar(queue.requested);
    if (queue.count < 0 || queue.count > 40) return false;
    for (int i = 0; i < queue.count; ++i) {
        auto& entry = queue.nodes[i];
        scalar(entry.count);
        scalar(entry.id);
        scalar(entry.account);
        scalar(entry.kind);
        if (entry.kind < 0 || entry.kind > 3) return false;
        if (entry.kind == 1 || entry.kind == 2) ref(entry.priority_nodes, 0x87);
        scalar(entry.priority_index);
    }
    for (auto& site : team.construction_sites) {
        scalar(site.radius);
        scalar(site.timeout);
        scalar(site.searching);
    }
    scalar(team.construction_countdown);
    ref(team.grid, 0x01);
    return team.index >= 0 && team.index < 9 && team.rows >= 0 && team.columns >= 0;
}

} // namespace dk::save_detail
