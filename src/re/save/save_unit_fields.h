#pragma once

#include "core/dk_structs.h"

namespace dk::save_detail {

template<class Target, class Scalar, class Handle>
bool visit_unit_target(Target& target, Scalar scalar, Handle handle) {
    scalar(target.kind);
    scalar(target.tile_x);
    scalar(target.tile_y);
    switch (target.kind) {
    case 0: break;
    case 1:
        scalar(target.position.x);
        scalar(target.position.y);
        break;
    case 2: handle(target.unit.pointer, target.unit.id, 0x20); break;
    case 3: handle(target.building.pointer, target.building.id, 0x08); break;
    default: return false;
    }
    return true;
}

template<class Order, class Scalar, class Ref, class Handle>
bool visit_standing_order(Order& order, Scalar scalar, Ref ref, Handle handle) {
    scalar(order.kind);
    scalar(order.time);
    auto& data = order.data;
    const auto words = [&](int count) {
        for (int i = 0; i < count; ++i) scalar(data.words[i]);
    };
    const auto building = [&](int count) {
        handle(data.building.handle.pointer, data.building.handle.id, 0x08);
        for (int i = 0; i < count; ++i) scalar(data.building.arguments[i]);
    };
    switch (order.kind) {
    case 0: case 6: case 19: case 20: case 21: break;
    case 1:
        if (!visit_unit_target(data.attack.target, scalar, handle)) return false;
        scalar(data.attack.origin_x);
        scalar(data.attack.origin_y);
        scalar(data.attack.flags1);
        scalar(data.attack.flags2);
        scalar(data.attack.sub_range);
        scalar(data.attack.passes);
        break;
    case 2: case 3: words(4); break;
    case 4:
        handle(data.spy.building.pointer, data.spy.building.id, 0x08);
        scalar(data.spy.command);
        scalar(data.spy.attempts);
        scalar(data.spy.x);
        scalar(data.spy.y);
        scalar(data.spy.eject_x);
        scalar(data.spy.eject_y);
        scalar(data.spy.eject_delay);
        scalar(data.spy.prerequisite);
        scalar(data.spy.duration);
        scalar(data.spy.remaining);
        break;
    case 5:
        handle(data.sabotage.building.pointer, data.sabotage.building.id, 0x08);
        handle(data.sabotage.spare_unit.pointer, data.sabotage.spare_unit.id, 0x20);
        scalar(data.sabotage.ticks);
        scalar(data.sabotage.attempts);
        break;
    case 7: case 8: building(2); break;
    case 9:
        scalar(data.trail.starting);
        scalar(data.trail.mode);
        scalar(data.trail.value);
        ref(data.trail.trail, 0x1F);
        ref(data.trail.waypoint, 0x26);
        break;
    case 10:
        handle(data.unit.handle.pointer, data.unit.handle.id, 0x20);
        scalar(data.unit.attempts);
        break;
    case 11: building(1); break;
    case 12: case 17: words(1); break;
    case 13: case 14: building(3); break;
    case 15:
        ref(data.morph_overlay.type, 0x13);
        scalar(data.morph_overlay.delay);
        break;
    case 16:
        ref(data.morph_unit.type, 0x24);
        scalar(data.morph_unit.team);
        scalar(data.morph_unit.delay);
        break;
    case 18: words(2); break;
    default: return false;
    }
    return true;
}

template<class Unit, class Scalar, class Ref, class Handle>
bool visit_unit(Unit& unit, Scalar scalar, Ref ref, Handle handle) {
    const auto fields = [&](auto& array) {
        for (auto& field : array) scalar(field);
    };
    const auto entity = [&](auto& value, unsigned tag) { handle(value.pointer, value.id, tag); };
    const auto unit_links = [&](auto& links) {
        ref(links.next, 0x20);
        ref(links.previous, 0x20);
    };
    ref(unit.type, 0x24);
    scalar(unit.id);
    scalar(unit.category);
    scalar(unit.map_level);
    scalar(unit.team);
    fields(unit.team_state);
    scalar(unit.idle_delay);
    scalar(unit.flags);
    entity(unit.home_building, 0x08);
    fields(unit.visibility);
    fields(unit.visible);
    fields(unit.known_team);
    scalar(unit.visibility_state);
    fields(unit.detection_state);
    ref(unit.local_trail, 0x1F);
    if (!visit_standing_order(unit.current_order, scalar, ref, handle) ||
        !visit_standing_order(unit.next_order, scalar, ref, handle)) return false;
    fields(unit.behavior);
    fields(unit.default_behavior);
    scalar(unit.hp);
    fields(unit.health_state);
    scalar(unit.last_hit);
    scalar(unit.combat_state);
    ref(unit.package, 0x09);
    ref(unit.alternate_type, 0x24);
    fields(unit.action_state);
    fields(unit.stolen_plans);
    scalar(unit.spy_cooldown);
    scalar(unit.tile_x);
    scalar(unit.tile_y);
    scalar(unit.pixel_x);
    scalar(unit.pixel_y);
    for (auto& slot : unit.sight_map.slots) {
        ref(slot.map, 0x2E);
        scalar(slot.mask);
    }
    scalar(unit.sight_map.teams);
    scalar(unit.sight_map.x);
    scalar(unit.sight_map.y);
    scalar(unit.sight_map.radius);
    scalar(unit.targets.count);
    ref(unit.targets.head, 0x23);
    ref(unit.targets.tail, 0x23);
    entity(unit.pickup_building, 0x08);
    entity(unit.service_building, 0x08);
    for (auto& assigned : unit.assigned_units) entity(assigned, 0x20);
    scalar(unit.movement_order);
    auto& deferred = unit.deferred_order;
    scalar(deferred.kind);
    scalar(deferred.phase);
    switch (deferred.kind) {
    case 0: case 1: case 7: case 8: case 9: break;
    case 2: case 4: scalar(deferred.value); break;
    case 3:
        scalar(deferred.move.x);
        scalar(deferred.move.y);
        scalar(deferred.move.group);
        break;
    case 5: case 6:
        if (!visit_unit_target(deferred.target, scalar, handle)) return false;
        break;
    default: return false;
    }
    ref(unit.path.head, 0x2B);
    ref(unit.path.tail, 0x2B);
    scalar(unit.path.count);
    scalar(unit.path.last_x);
    scalar(unit.path.last_y);
    fields(unit.movement_words);
    fields(unit.interpolation_words);
    ref(unit.position_samples, 0x2A);
    scalar(unit.movement_deadline);
    scalar(unit.path_ready);
    ref(unit.squad, 0x29);
    fields(unit.resource_words);
    ref(unit.primary_part, 0x14);
    ref(unit.next, 0x20);
    ref(unit.previous, 0x20);
    unit_links(unit.grid_link);
    unit_links(unit.tile_link);
    ref(unit.element, 0x0B);
    for (auto& links : unit.influence_links) unit_links(links);
    fields(unit.activity_words);
    entity(unit.pending_building, 0x08);
    scalar(unit.control_cooldown);
    fields(unit.group_flags);
    return true;
}

} // namespace dk::save_detail
