#include "sim/unitmisc.h"
#include "core/dk_data.h"
#include "ai/ai.h"
#include "sim/ap.h"
#include "sim/build.h"
#include "sim/buildid.h"
#include "core/debug.h"
#include "ui/igievnt.h"
#include "sim/iterate.h"
#include "sim/prereq.h"
#include "core/tlog.h"
#include "sim/unitact.h"
#include "sim/unitmove.h"

#include "world/cre.h"
#include "core/dk_globals.h"
#include "render/enhanced_visuals.h"
#include "render/expl.h"
#include "world/fog.h"
#include "audio/gamemsg.h"
#include "core/line.h"
#include "world/map.h"
#include "sim/parts.h"
#include "render/sortdisp.h"
#include "sim/target.h"
#include "sim/team.h"
#include "render/trail.h"
#include "sim/unitid.h"
#include "sim/unitinit.h"
#include "sim/unitlist.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace dk {
namespace {

struct QueueEntry { int type, building; };
using IteratorScratch = ITERATOR;
struct Point { int x, y; };
struct TransportCapacity { int target, load_rate, unload_rate; };

unsigned group_id_storage{};
inline auto& group_id() noexcept { return group_id_storage; }
int queue_limit_storage{};
inline auto& queue_limit() noexcept { return queue_limit_storage; }
int type_limit_storage{};
inline auto& type_limit() noexcept { return type_limit_storage; }
int queue_count_storage{};
inline auto& queue_count() noexcept { return queue_count_storage; }
int per_type_storage[200]{};
inline auto& per_type() noexcept { return per_type_storage; }
QueueEntry queue_storage[80]{};
inline auto& queue() noexcept { return queue_storage; }
inline int& visible_team() noexcept { return ::dk::g_viewing_team; }
inline auto& primary_queue() noexcept { return ::dk::primary_production_queue; }
inline auto& total_hp() noexcept { return ::dk::g_unit_initialization_state; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }

void check(bool condition, int line, const char* file, const char* expression) {
    if (!condition) ::dk::Debug_Assert(
        line, file, expression);
}

void log(int line, const char* file, const char* format, int value) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(1, format, value);
}

int add(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}

int difference(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
}

int magnitude(int v) { return v >= 0 ? v : difference(0, v); }

int times100(int value) { return std::bit_cast<int>(static_cast<unsigned>(value) * 100U); }

int multiply(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) * static_cast<unsigned>(b));
}

int movement(const UNIT* unit) { return unit->category; }

UNIT_LIST* hold(UNIT* unit) { return &unit->targets; }

void init_iterator(IteratorScratch& iterator, int team, int relation) {
    ::dk::Iterate_UnitInit(&iterator, team, relation, 6);
}

UNIT* next_unit(IteratorScratch& iterator) {
    return ::dk::Iterate_UnitNext(&iterator);
}

void init_list_iterator(IteratorScratch& iterator, UNIT_LIST* list) {
    ::dk::Iterate_UnitInitList(&iterator, list);
}

UNIT* next_list_unit(IteratorScratch& iterator) {
    return ::dk::Iterate_UnitNextList(&iterator);
}

int list_size(const UNIT_LIST* list) { return Units_ListSize(list); }

int building_id(const BUILDING* building) { return building->id; }

void clear_queue() {
    queue_count() = 0;
    for (auto& count : per_type()) count = 0;
}

void drop_queue_entry(int index) {
    --per_type()[queue()[index].type];
    for (int i = index; i < queue_count() - 1; ++i) queue()[i] = queue()[i + 1];
    --queue_count();
}

template<class Predicate>
void remove_queue_entries(Predicate match) {
    for (int i = 0; i < queue_count();) {
        if (match(queue()[i])) drop_queue_entry(i);
        else ++i;
    }
}

void clear_unit_trails(UNIT* unit) {
    check(unit != nullptr, 0xFF, original_data::str_005E5EC4, original_data::str_005E5EC0);
    Trail_ClearTrail(unit->local_trail);
    if (unit->current_order.kind == 9) {
        unit->current_order.data.trail.trail = nullptr;
        unit->current_order.data.trail.waypoint = nullptr;
    }
    if (unit->next_order.kind == 9) {
        unit->next_order.data.trail.trail = nullptr;
        unit->next_order.data.trail.waypoint = nullptr;
    }
}

void add_experience(UNIT* unit, unsigned amount) {
    check(unit != nullptr, 0x11C, original_data::str_005E5EF0, original_data::str_005E5EEC);
    const unsigned experience = unit->health_state[0] + amount;
    auto* type = unit->type;
    unit->health_state[0] = experience;
    if ((type->flags & 0x8000U) && static_cast<unsigned>(type->veteran_threshold) <= experience) {
        ::dk::Units_SOrderVeteran(unit);
    }
}

void play_animation(UNIT* unit, int animation, int mode) {
    check(unit != nullptr, 0xABF, original_data::str_005E6BCC, original_data::str_005E6BC8);
    for (auto* part = unit->primary_part; part; part = part->next) {
        ::dk::Parts_SetAnimation(part, animation, 0x10000, mode);
    }
    unit->flags |= 0x10U;
}

void trigger_health(UNIT* unit, int previous, int current) {
    for (auto* part = unit->primary_part; part; part = part->next) {
        ::dk::Parts_TriggerHealthExplosions(part, previous, current);
    }
}


bool tick(int& value) {
    if (!value) return false;
    value = difference(value, 1);
    return value == 0;
}

int mobility(const UNIT* unit) {
    return unit->type->movement_effects->index;
}

int display_layer(const UNIT* unit) {
    check(unit != nullptr, 0x149, original_data::str_005E5F1C, original_data::str_005E5F18);
    constexpr int layers[]{5, 2, 4, 2, 0};
    const int kind = movement(unit);
    if (static_cast<unsigned>(kind) < 5) return layers[kind];
    log(0x162, original_data::str_005E5F44, original_data::str_005E5F6C, kind);
    return 0;
}

int tile_effects(UNIT_TYPE* type, int x, int y, int* speed, int* grade) {
    return Units_GetTileEffects(type, x, y, speed, grade);
}

int closest_location(UNIT* unit, int x, int y, int* out_x, int* out_y, int radius, bool exclude_bay) {
    const auto available = [&](int x, int y) {
        check(unit != nullptr, exclude_bay ? 0x7D : 0x64, exclude_bay ? original_data::str_005E5D60 : original_data::str_005E5D0C,
            exclude_bay ? original_data::str_005E5D5C : original_data::str_005E5D08);
        if (!Map_ValidLocation(x, y) || Units_UnitAtMapLevel(unit->map_level, x, y) ||
            !tile_effects(unit->type, x, y, nullptr, nullptr)) return false;
        if (unit->map_level != 1) return true;
        const auto* cell = Line_GetElement(x, y, exclude_bay ? original_data::str_005E5D88 : original_data::str_005E5D34, exclude_bay ? 0x8A : 0x71);
        const int terrain = (cell->height_word & 0x3E0) >> 5;
        return terrain != 5 && (!exclude_bay || terrain != 2);
    };
    for (int distance = 0; distance <= radius; distance = add(distance, 1)) {
        for (int dy = 0; dy <= distance; dy = add(dy, 1)) {
            const int dx = difference(distance, dy);
            const int south = add(y, dy);
            const int north = difference(y, dy);
            const int west = difference(x, dx);
            *out_x = add(x, dx);
            *out_y = south;
            const int east = *out_x;
            if (available(east, south)) return 1;
            *out_x = east;
            *out_y = north;
            if (available(*out_x, north)) return 1;
            *out_x = west;
            *out_y = south;
            if (available(*out_x, south)) return 1;
            *out_x = west;
            *out_y = north;
            if (available(*out_x, north)) return 1;
        }
    }
    return 0;
}

int height_at(int x, int y, const char* file, int line) {
    return Line_GetElement(x, y, file, line)->height_word & 31;
}

bool allied(const UNIT* unit) { return Team_AgreedRelation(unit->team, visible_team(), 4); }

bool is_tunnel(const BUILDING* building) {
    const int type = building->category;
    return type == 9 || type == 10;
}

void update_render_type(UNIT* unit) {
    int render = 0;
    if (!(unit->flags & 2U)) render = 7;
    else if (unit->flags & 8U) render = allied(unit) ? 3 : 7;
    else if (unit->type->decoy_mode == 1 && allied(unit)) render = 6;
    else if (movement(unit) == 4) {
        if (!allied(unit)) render = 7;
        else {
            const auto* entrance = BuildId_Ptr(&unit->pickup_building);
            render = !entrance || is_tunnel(entrance) ? 1 : 6;
        }
    } else if ((unit->type->flags & 0x4000U) && (unit->flags & 4U)) {
        if (allied(unit)) render = 3;
        else {
            const int state = unit->movement_order;
            render = state == 1 || state == 2 ? 3 : 5;
        }
    } else if (allied(unit)) {
        if (const auto* building = BuildId_Ptr(&unit->service_building); building && is_tunnel(building))
            render = 1;
    }
    for (auto* part = unit->primary_part; part; part = part->next) {
        ::dk::Parts_DisplaySetRenderType(part, render);
    }
}

void update_render_remap(UNIT* unit) {
    check(unit != nullptr, 0x8BA, original_data::str_005E6850, original_data::str_005E684C);
    int remap = teams()[unit->team].colour;
    if (unit->action_state[0] == 2) {
        remap = teams()[unit->action_state[1]].colour;
    } else {
        const auto* building = BuildId_Ptr(&unit->service_building);
        if (building && allied(unit) && is_tunnel(building)) remap = 10;
        else if (movement(unit) == 4 && allied(unit)) {
            if (const auto* entrance = BuildId_Ptr(&unit->pickup_building); entrance && is_tunnel(entrance))
                remap = 10;
        }
    }
    for (auto* part = unit->primary_part; part; part = part->next) {
        ::dk::Parts_DisplaySetRemap(part, remap);
    }
}

const BUILDING_TYPE* package_type(const UNIT* unit) {
    return &building_definitions[unit->package->equivalent_type];
}

int signed_nibble(unsigned value, int shift) {
    return std::bit_cast<int>(value << shift) >> 28;
}

void unpack_position(const BUILDING_TYPE* type, int* x, int* y) {
    *x = difference(*x, signed_nibble(type->placement, 12) / 2);
    *y = difference(*y, signed_nibble(type->placement, 8) / 2);
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
    const int width = signed_nibble(type->placement, 12);
    if (add(*x, width) >= map_width()) *x = difference(difference(map_width(), width), 1);
    const int height = signed_nibble(type->placement, 8);
    if (add(*y, height) >= map_height()) *y = difference(difference(map_height(), height), 1);
}

int can_attack(UNIT* unit, TARGET* target) {
    return ::dk::Units_CanAttackTarget(unit, target);
}

int part_can_attack(UNIT* unit, TARGET& target) {
    for (auto* part = unit->primary_part; part; part = part->next) {
        if (::dk::Parts_CanAttackTarget(part, &target)) return 1;
    }
    return 0;
}

void delete_cargo(UNIT* carrier) {
    check(carrier != nullptr, 0x557, original_data::str_005E64F4, original_data::str_005E64EC);
    auto* list = hold(carrier);
    IteratorScratch iterator{};
    init_list_iterator(iterator, list);
    while (auto* unit = next_list_unit(iterator))
        ::dk::Units_Delete(unit);
    Units_ListClose(list);
}

UNIT* find_cargo(UNIT_LIST* list, int id) {
    auto* entry = Units_ListFind(list, id);
    return entry ? UnitId_Ptr(&entry->handle) : nullptr;
}

bool place_cargo(UNIT* carrier, UNIT* cargo) {
    Point position{};
    if (!Units_ClosestLocation(cargo, carrier->tile_x, carrier->tile_y, &position.x, &position.y, 3)) return false;
    Units_ListDelete(hold(carrier), cargo->id);
    ::dk::Units_SetUnitPosition(cargo, position.x, position.y);
    ::dk::Units_AddToMap(cargo);
    if (carrier->action_state[0] == 1) carrier->action_state[0] = 0;
    return true;
}

int drop_cargo(UNIT* carrier) {
    auto* list = hold(carrier);
    IteratorScratch iterator{};
    init_list_iterator(iterator, list);
    while (auto* unit = next_list_unit(iterator)) {
        if (auto* cargo = find_cargo(list, unit->id)) place_cargo(carrier, cargo);
    }
    return list_size(list);
}

Point building_bay(const BUILDING* building) {
    const auto word = building->type->bay;
    return {add(building->tile_x, signed_nibble(word, 28)),
        add(building->tile_y, signed_nibble(word, 24))};
}

bool transport_animation(UNIT* unit, int angle, int animation) {
    if (angle == -1) return true;
    if ((std::bit_cast<int>(unit->primary_part->angle) >> 16) != angle) {
        if (Parts_AvailablePart(unit->primary_part)) Parts_OrderRotate(unit->primary_part, angle);
        return false;
    }
    if (!(unit->flags & 0x10U)) play_animation(unit, animation, 2);
    return Units_AnimationDone(unit) != 0;
}

TransportCapacity transport_capacity(const UNIT* unit, int resource) {
    const auto& capacity = unit->type->resource_transport[resource];
    return {capacity[0], capacity[1], capacity[2]};
}

int stored_resource(const BUILDING* building, int resource) { return building->resources[resource].stored; }
int cargo_resource(const UNIT* unit, int resource) {
    return std::bit_cast<int>(unit->detection_state[resource]);
}

int transfer_amount(int first, int second, int third) {
    const int lower = first < second ? first : second;
    const int limited = lower < third ? lower : third;
    return limited > 0 ? limited : 0;
}

void transfer_resource(UNIT* unit, BUILDING* building, int resource, int amount, int unload) {
    ::dk::Build_ChangeStoredResource(building, resource, amount, unload);
    if (::dk::enhanced_visuals && amount)
        atmosphere::notify_transfer(*unit, *building, resource, unload != 0);
}

void load_resource(UNIT* unit, BUILDING* building, int resource) {
    const auto capacity = transport_capacity(unit, resource);
    const auto amount = transfer_amount(difference(capacity.target, cargo_resource(unit, resource)),
        stored_resource(building, resource), capacity.load_rate);
    transfer_resource(unit, building, resource, difference(0, amount), 0);
    unit->detection_state[resource] += static_cast<unsigned>(amount);
}

bool trail_has_one_more(const UNIT* unit) {
    const auto* trail = unit->local_trail;
    return trail->head->next == trail->tail;
}

struct AssertSite { int line; const char* file; const char* expression; };

std::uint8_t can_shoot_any(UNIT* unit, std::uint8_t WEAPON_TYPE::*weapon_flag, const AssertSite (&sites)[4]) {
    check(unit != nullptr, sites[0].line, sites[0].file, sites[0].expression);
    auto* part = unit->primary_part;
    check(part != nullptr, sites[1].line, sites[1].file, sites[1].expression);
    for (; part; part = part->next) {
        const auto* type = part->type;
        check(type != nullptr, sites[2].line, sites[2].file, sites[2].expression);
        check(static_cast<unsigned>(type->weapon_count) < 5, sites[3].line, sites[3].file, sites[3].expression);
        for (int i = 0; i < type->weapon_count; ++i) {
            const auto* weapon = type->weapons[i].type;
            if (weapon && weapon->*weapon_flag) return 1;
        }
    }
    return 0;
}

} // namespace

void Units_InitConstructQueues() {
    queue_limit() = 80;
    type_limit() = 10;
    clear_queue();
}

void Units_ResetGroupId() {
    group_id() = 1;
}

unsigned Units_AllocGroupId() {
    const unsigned result = group_id()++;
    if (!group_id()) ++group_id();
    return result;
}

UNIT* Units_IdToUnitPtr(int id, int team) {
    IteratorScratch iterator{};
    if (static_cast<unsigned>(team) < 9U) init_iterator(iterator, team, 0);
    else ::dk::Iterate_UnitInitAll(&iterator);
    while (auto* unit = next_unit(iterator)) if (unit->id == id) return unit;
    return nullptr;
}

UNIT* Units_IdToUnitPtrOffMap(int id, int team) {
    const bool one_team = static_cast<unsigned>(team) < 9U;
    for (int i = one_team ? team : 0; i <= (one_team ? team : 8); ++i) {
        for (auto* unit = teams()[i].unit_head; unit; unit = unit->next) if (unit->id == id) return unit;
    }
    return nullptr;
}

UNIT* Units_UnitAtMapLevel(int level, int x, int y) {
    check(static_cast<unsigned>(level) < 3, 0xDD, original_data::str_005E5DCC, original_data::str_005E5DB0);
    auto* unit = Line_GetElement(x, y, original_data::str_005E5DF4, 0xDF)->unit_head;
    while (unit && unit->map_level != level) unit = unit->tile_link.next;
    if (!unit) return nullptr;
    const bool invalid = unit->id == -1;
    if (!invalid && (unit->flags & 2U)) return unit;
    trace_file() = invalid ? original_data::str_005E5E1C : original_data::str_005E5E70;
    trace_line() = invalid ? 0xE8 : 0xF0;
    const auto* name = unit->type->description;
    ::dk::tlog(1,
        invalid ? original_data::str_005E5E44 : original_data::str_005E5E98, name, x, y, unit->tile_x, unit->tile_y);
    ::dk::Debug_CallStackDump();
    return nullptr;
}

void Units_ClearUnitTrails(UNIT* unit) {
    clear_unit_trails(unit);
}

void Units_AddExperience(UNIT* unit, unsigned amount) {
    add_experience(unit, amount);
}

void Units_VeteranToNewUnit(UNIT* unit) {
    auto* old_type = unit->type;
    auto* veteran = Units_ChangeUnitType(unit, old_type->veteran_type, 1);
    if (!veteran || veteran->type == old_type) return;
    ::dk::Parts_StopAnimation(veteran->primary_part);
    play_animation(veteran, veteran->type->veteran_delay, 2);
    if (veteran->team == visible_team()) {
        GameMsg_TriggerStdXY(::dk::game_message_slots[79], veteran->tile_x, veteran->tile_y);
    }
}

int Units_GetDisplayLayer(const UNIT* unit) {
    return display_layer(unit);
}

int Units_GetMapLevel(unsigned movement) {
    constexpr int levels[]{0, 1, 1, 1, 2};
    if (movement < 5) return levels[movement];
    log(0x184, original_data::str_005E5F84, original_data::str_005E5FAC, std::bit_cast<int>(movement));
    return 1;
}

int Units_GetTileEffects(UNIT_TYPE* type, int x, int y, int* speed, int* grade) {
    check(type != nullptr, 0x1A1, original_data::str_005E5FC8, original_data::str_005E5FC4);
    const bool valid = Map_ValidLocation(x, y) != 0;
    if (!valid) {
        trace_file() = original_data::str_005E5FF0;
        trace_line() = 0x1A5;
        ::dk::tlog(1, original_data::str_005E6018, x, y);
        ::dk::Debug_CallStackDump();
    }
    const auto* mobility = valid ? type->movement_effects : nullptr;
    if (!mobility) {
        if (grade) *grade = 1;
        if (speed) *speed = 100;
        return 100;
    }
    const auto* cell = Line_GetElement(x, y, original_data::str_005E602C, 0x1B3);
    unsigned variant = (cell->height_word >> 5) & 31U;
    unsigned terrain = EFFECT_TYPE::first_overlay_row;
    if (variant == 31) {
        terrain = cell->tile_variants & 15;
        // At 0046D08F, selector 31 uses bits 18..20 of an unwritten native stack word.
        // Zeroed scratch selects variant 0 of this terrain's effect row.
        variant = 0;
    }
    const auto row = terrain + variant / EFFECT_TYPE::variants_per_row;
    const auto column = variant % EFFECT_TYPE::variants_per_row;
    if (grade) *grade = mobility->relative_speed[row][column];
    const int value = mobility->passable[row][column];
    if (speed) *speed = value;
    return value;
}

int Units_CalculateSpeed(UNIT* unit, int from_x, int from_y, int x, int y) {
    check(unit != nullptr, 0x1D9, original_data::str_005E6058, original_data::str_005E6054);
    int speed{}, grade{};
    tile_effects(unit->type, x, y, &speed, &grade);
    int adjusted = multiply(multiply(speed, unit->type->speed), 200);
    check(unit != nullptr, 0x214, original_data::str_005E61B4, original_data::str_005E61B0);
    if (movement(unit) != 4) {
        const int destination = height_at(x, y, original_data::str_005E6080, 0x1E0);
        const int source = height_at(from_x, from_y, original_data::str_005E60A8, 0x1E1);
        adjusted = difference(adjusted, magnitude(destination - source));
    }
    const int value = adjusted / 20000;
    return value >= 59 ? 59 : value <= 1 ? 1 : value;
}

int Units_AbleToMove(UNIT* unit, int from_x, int from_y, int x, int y) {
    check(unit != nullptr, 0x224, original_data::str_005E61E0, original_data::str_005E61DC);
    int source_speed{}, source_grade{}, destination_speed{}, destination_grade{};
    tile_effects(unit->type, from_x, from_y, &source_speed, &source_grade);
    tile_effects(unit->type, x, y, &destination_speed, &destination_grade);
    const int source = height_at(from_x, from_y, original_data::str_005E6208, 0x22A);
    const int destination = height_at(x, y, original_data::str_005E6230, 0x22A);
    const int delta = magnitude(source - destination);
    return delta <= source_grade && source_speed && delta <= destination_grade && destination_speed;
}

int Units_IsImpassible(UNIT_TYPE* type, int x, int y) {
    return tile_effects(type, x, y, nullptr, nullptr) == 0;
}

BUILDING* Units_FindMatchedTransportBuilding(UNIT* unit, BUILDING* building) {
    check(unit != nullptr, 0x345, original_data::str_005E62FC, original_data::str_005E62F8);
    check(building != nullptr, 0x346, original_data::str_005E6328, original_data::str_005E6324);
    check(unit->type->transport_count >= 0, 0x347, original_data::str_005E6370, original_data::str_005E6350);
    check(unit->type->transport_count <= 20, 0x348, original_data::str_005E63C8, original_data::str_005E6398);
    for (int i = 0; i < unit->type->transport_count; ++i) {
        const auto& route = unit->type->transport_routes[i];
        const auto type = building->type->index;
        const bool reverse = route.source_type != type;
        if (reverse && route.destination_type != type) continue;
        const int other = reverse ? route.source_type : route.destination_type;
        if (other < 0 || other >= g_building_type_count) continue;
        if (auto* match = ::dk::Build_FindNearestSuitableOneOfType(
                &native_building_types()[other], unit->team, static_cast<std::uint8_t>(reverse),
                route.parameter, building->tile_x, building->tile_y)) return match;
    }
    return nullptr;
}

int Units_IsHumanUnit(const UNIT* unit) {
    check(unit != nullptr, 0x1F0, original_data::str_005E60D4, original_data::str_005E60D0);
    check(unit->type != nullptr, 0x1F1, original_data::str_005E6104, original_data::str_005E60FC);
    return (unit->type->flags & 0x400U) ? -1 : 0;
}

int Units_IsFlyUnit(const UNIT* unit) {
    check(unit != nullptr, 0x1F9, original_data::str_005E6130, original_data::str_005E612C);
    return movement(unit) == 0;
}

int Units_IsHoverUnit(const UNIT* unit) {
    check(unit != nullptr, 0x202, original_data::str_005E615C, original_data::str_005E6158);
    return movement(unit) == 1;
}

int Units_IsGroundUnit(const UNIT* unit) {
    check(unit != nullptr, 0x20B, original_data::str_005E6188, original_data::str_005E6184);
    return movement(unit) == 3;
}

int Units_IsTunnelUnit(const UNIT* unit) {
    check(unit != nullptr, 0x214, original_data::str_005E61B4, original_data::str_005E61B0);
    return movement(unit) == 4;
}

void Units_GiveUnitToOtherTeam(UNIT* unit, int team) {
    Units_GiveUnitToOtherTeam_Long(unit, team, 0);
}

void Units_GiveUnitToOtherTeam_Long(UNIT* unit, int team, int suppress_notification) {
    check(unit != nullptr, 0x255, original_data::str_005E625C, original_data::str_005E6258);
    check(static_cast<unsigned>(team) < 9, 0x256, original_data::str_005E62A8, original_data::str_005E6284);
    if (movement(unit) == 2) return;
    ::dk::Units_DoUnMorph(unit);
    const bool on_map = (unit->flags & 2U) != 0;
    --teams()[unit->team].unit_count;
    ++teams()[team].unit_count;
    if (on_map) ::dk::Units_RemoveFromMap(unit);
    ::dk::Units_SetUnitToTeam(unit, team);
    ::dk::Units_SOrderStop(unit);
    clear_unit_trails(unit);
    if (on_map) ::dk::Units_AddToMap(unit);
    if (!suppress_notification) ::dk::AI_UnitAppeared(unit);
    IteratorScratch iterator{};
    init_list_iterator(iterator, hold(unit));
    while (auto* cargo = next_list_unit(iterator)) Units_GiveUnitToOtherTeam_Long(cargo, team, 0);
}

int Units_RelationInCircle(int x, int y, unsigned radius, int team, int relation) {
    IteratorScratch iterator{};
    init_iterator(iterator, team, relation);
    while (auto* unit = next_unit(iterator)) {
        const auto distance = Line_GetHyps(magnitude(difference(x, unit->tile_x)),
            magnitude(difference(y, unit->tile_y)), original_data::str_005E62D0, 0x29B);
        if (static_cast<unsigned>(distance) / 100U <= radius) return 1;
    }
    return 0;
}

int Units_RelationInRectangle(int left, int top, int right, int bottom, int team, int relation) {
    IteratorScratch iterator{};
    init_iterator(iterator, team, relation);
    while (auto* unit = next_unit(iterator)) {
        if (unit->tile_x >= left && unit->tile_x <= right && unit->tile_y >= top && unit->tile_y <= bottom) return 1;
    }
    return 0;
}

int Units_ClosestLocation(UNIT* unit, int x, int y, int* out_x, int* out_y, int radius) {
    return closest_location(unit, x, y, out_x, out_y, radius, false);
}

int Units_ClosestNonBayLocation(UNIT* unit, int x, int y, int* out_x, int* out_y, int radius) {
    return closest_location(unit, x, y, out_x, out_y, radius, true);
}

int Units_AddToConstructQueue(int type, int building) {
    if (queue_count() >= queue_limit() || per_type()[type] >= type_limit()) return 0;
    queue()[queue_count()] = {type, building};
    ++per_type()[type];
    ++queue_count();
    return 1;
}

int Units_GetFromConstructQueue(BUILDING* building) {
    for (int i = 0; i < queue_count(); ++i) {
        const auto [type, owner] = queue()[i];
        const auto* unit_type = ::dk::Units_GetTypePtr(type);
        if (primary_queue()) {
            const int team = building->team;
            const auto* primary = ::dk::AP_PrimaryMakerOfThisUnitType(team, type);
            if (::dk::AP_IsConstructQueuePaused(building, type)) continue;
            const int id = building_id(building);
            if (owner != id && !(owner == -1 && primary && building_id(primary) == id)) continue;
        } else if (owner != building_id(building) && owner != -1) continue;

        const int team = building->team;
        const auto* building_type = building->type;
        if (!::dk::PREREQ_CanThisMakeThat(
                building_type->prerequisite_id, unit_type->prerequisite_id, team)) continue;
        const int maker_team = team;
        if (!::dk::PREREQ_CanMake(
                unit_type->prerequisite_id, static_cast<std::uint8_t>(maker_team))) continue;
    if (teams()[building->team].credits
                < unit_type->material_cost) continue;
        drop_queue_entry(i);
        return type;
    }
    return -1;
}

void Units_ClearConstructQueue() {
    clear_queue();
}

bool Units_ReadConstructQueueEntry(int index, int& type, int& building) {
    if (index < 0 || index >= queue_count()) return false;
    type = queue()[index].type;
    building = queue()[index].building;
    return true;
}

void Units_DeleteBuildingFromConstructQueue(const BUILDING* building) {
    remove_queue_entries([&](const QueueEntry& entry) { return entry.building == building_id(building); });
}

void Units_DeleteUnitsForBuilding(int type, int building) {
    remove_queue_entries([&](const QueueEntry& entry) { return entry.type == type && entry.building == building; });
}

void Units_DeleteUnitTypeFromConstructQueue(int type) {
    remove_queue_entries([&](const QueueEntry& entry) { return entry.type == type; });
}

void Units_DecrementConstructQueue(int type, BUILDING* building) {
    bool primary = false;
    if (building) {
        const auto* maker = ::dk::AP_PrimaryMakerOfThisUnitType(visible_team(), type);
        primary = building_id(maker) == building_id(building);
    }
    for (int i = queue_count() - 1; i >= 0; --i) {
        const auto entry = queue()[i];
        if (entry.type == type && (!building || (primary && entry.building == -1)
                || entry.building == building_id(building))) {
            drop_queue_entry(i);
            return;
        }
    }
}

int Units_NumberOnConstructQueue(int type) {
    return per_type()[type];
}

int Units_NumberOnConstructQueueForBuilding(int type, int building) {
    int count = 0;
    for (int i = 0; i < queue_count(); ++i) {
        if (queue()[i].building == building && queue()[i].type == type) ++count;
    }
    return count;
}

int Units_QueuedOrdersForBuilding(int building) {
    int count = 0;
    for (int i = 0; i < queue_count(); ++i) if (queue()[i].building == building) ++count;
    return count;
}

void Units_TransferToPrimaryQueue(const BUILDING* building) {
    for (int i = queue_count() - 1; i >= 0; --i) {
        if (queue()[i].building == building_id(building)) queue()[i].building = -1;
    }
}

void Units_ClearGlobal(int team, int trail) {
    check(static_cast<unsigned>(team) < 9, 0x4A0, original_data::str_005E6414, original_data::str_005E63F0);
    check(static_cast<unsigned>(trail) < 30, 0x4A1, original_data::str_005E6468, original_data::str_005E643C);
    auto* selected = &teams()[team].trails[trail];
    Trail_ClearTrail(selected);
    IteratorScratch iterator{};
    init_iterator(iterator, team, 0);
    while (auto* unit = next_unit(iterator)) {
        if (unit->current_order.kind == 9 && unit->current_order.data.trail.trail == selected) {
            ::dk::Units_SOrderStop(unit);
        }
    }
}

int Units_TotalMass(UNIT* unit) {
    int mass = unit->type->mass;
    auto* list = hold(unit);
    if (list_size(list) > 0) {
        IteratorScratch iterator{};
        init_list_iterator(iterator, list);
        while (auto* cargo = next_list_unit(iterator)) mass = add(mass, Units_TotalMass(cargo));
    }
    return mass;
}

void Units_HoldAddUnit(UNIT* carrier, UNIT* cargo) {
    check(carrier != nullptr, 0x513, original_data::str_005E6498, original_data::str_005E6490);
    check(cargo != nullptr, 0x514, original_data::str_005E64C4, original_data::str_005E64C0);
    if (cargo->flags & 2U) ::dk::Units_RemoveFromMap(cargo);
    Units_ListAdd(hold(carrier), cargo, cargo->id, cargo->team);
}

int Units_HoldAvailable(UNIT* carrier, UNIT* cargo) {
    if (list_size(hold(carrier)) >= carrier->type->hold_slots) return 0;
    int mass = cargo->type->mass;
    auto* list = hold(cargo);
    if (list_size(list) > 0) {
        IteratorScratch iterator{};
        init_list_iterator(iterator, list);
        while (auto* nested = next_list_unit(iterator)) mass = add(mass, Units_TotalMass(nested));
    }
    return mass <= carrier->type->hold_mass;
}

int Units_HoldHowMany(UNIT* unit) {
    return list_size(hold(unit));
}

int Units_HoldDropAll(UNIT* unit) {
    return static_cast<unsigned>(drop_cargo(unit)) < 1;
}

void Units_HoldDeleteAll(UNIT* unit) {
    delete_cargo(unit);
}

int Units_HoldDropAllCritical(UNIT* unit) {
    check(unit != nullptr, 0x56B, original_data::str_005E6524, original_data::str_005E651C);
    if (!drop_cargo(unit)) return 1;
    delete_cargo(unit);
    return 0;
}

int Units_HoldDropLast(UNIT* unit) {
    auto* list = hold(unit);
    if (auto* first = Units_ListGetFirst(list)) {
        if (auto* cargo = find_cargo(list, first->id)) return place_cargo(unit, cargo);
    }
    return 1;
}

void Units_TriggerHealthExplosions(UNIT* unit, int previous, int current) {
    trigger_health(unit, previous, current);
}

void Units_SetHitpoints(UNIT* unit, int hitpoints) {
    check(unit != nullptr, 0x5A0, original_data::str_005E6550, original_data::str_005E654C);
    if (!unit->hp || BuildId_Valid(&unit->service_building)) return;
    if (hitpoints > unit->type->max_hp) {
        unit->combat_state = 0;
        hitpoints = unit->type->max_hp;
        if (unit->team == visible_team()) {
            const auto message = unit->type->flags & 0x400U ? 80 : 81;
            GameMsg_TriggerStdXY(::dk::game_message_slots[message], unit->tile_x, unit->tile_y);
        }
    }
    if (hitpoints < 0) hitpoints = 0;
    total_hp() += static_cast<unsigned>(hitpoints);
    total_hp() -= static_cast<unsigned>(unit->hp);
    const int maximum = unit->type->max_hp;
    const int current = times100(hitpoints) / maximum;
    const int previous = times100(unit->hp) / maximum;
    trigger_health(unit, previous, current);
    if (::dk::enhanced_visuals && unit->hp > 0 && hitpoints <= 0)
        atmosphere::notify_unit_destroyed(*unit);
    unit->hp = hitpoints;
}

UNIT* Units_ChangeUnitType(UNIT* unit, UNIT_TYPE* type, int keep_id) {
    check(unit != nullptr, 0x60B, original_data::str_005E657C, original_data::str_005E6578);
    check(type != nullptr, 0x60C, original_data::str_005E65A8, original_data::str_005E65A4);
    UNIT_LIST cargo{};
    Units_ListInit(&cargo);
    if (list_size(hold(unit))) {
        Units_ListAppendList(&cargo, hold(unit));
        Units_ListClear(hold(unit));
    }
    const bool on_map = (unit->flags & 2U) != 0;
    int rotation{};
    if (on_map) {
        const int new_level = type->map_level;
        if (unit->map_level != new_level && Units_UnitAtMapLevel(new_level, unit->tile_x, unit->tile_y)) {
            trace_file() = original_data::str_005E65D0;
            trace_line() = 0x61E;
            ::dk::tlog(2, original_data::str_005E65F8);
            Units_ListClear(&cargo);
            return nullptr;
        }
        rotation = std::bit_cast<int>(unit->primary_part->angle);
    }
    const int hp_ratio = multiply(unit->hp, 256) / unit->type->max_hp;
    const auto preferences = std::to_array(unit->behavior);
    const auto user_preferences = std::to_array(unit->default_behavior);
    const int old_id = unit->id;
    const int new_id = keep_id ? old_id : -1;
    const int team = unit->team;
    const Point position{unit->tile_x, unit->tile_y};
    Units_DeleteKeepPtr(unit);
    if (on_map) {
        Units_NewAtKeepPtr(unit, type, team, new_id, position.x, position.y);
        for (auto* part = unit->primary_part; part; part = part->next) {
            part->angle = std::bit_cast<unsigned>(rotation);
            ::dk::Parts_UpdateDisplayRotation(part);
            for (int i = 0; i < part->type->weapon_count; ++i) {
                auto& state = part->ammo[i];
                const auto* owner = part->owner;
                if ((owner->type->flags & 0x400000U) && state.remaining == 1) {
                    state.remaining = 0;
                    auto* current_owner = part->owner;
                    current_owner->flags |= 0x20U;
                    current_owner->health_state[2] = static_cast<unsigned>(current_owner->type->weapon_charge_time);
                }
                const auto* weapon = part->type->weapons[i].type;
                state.field_04 = timer_cycles() + static_cast<unsigned>(weapon->reload_time);
            }
        }
    } else {
        Units_NewKeepPtr(unit, type, team, new_id);
    }
    IteratorScratch iterator{};
    init_list_iterator(iterator, &cargo);
    while (auto* held = next_list_unit(iterator)) {
        if (Units_HoldAvailable(unit, held)) Units_HoldAddUnit(unit, held);
        else Units_PlaceOnMapCritical(held, unit->tile_x, unit->tile_y);
    }
    Units_ListClear(&cargo);
    unit->hp = add(multiply(unit->type->max_hp, hp_ratio), 0x80) >> 8;
    std::ranges::copy(preferences, unit->behavior);
    std::ranges::copy(user_preferences, unit->default_behavior);
    ::dk::IGI_NotifyUnitChange(old_id, unit);
    return unit;
}

void Units_AddAmmo(UNIT* unit, int amount) {
    for (auto* part = unit->primary_part; part; part = part->next) {
        ::dk::Parts_AddAmmo(part, amount);
    }
}

int Units_MatchedTransportPair(const UNIT* unit, const BUILDING_TYPE* building_type) {
    if (!building_type) return 0;
    for (int i = 0; i < unit->type->transport_count; ++i) {
        const auto& route = unit->type->transport_routes[i];
        if (route.source_type == building_type->index || route.destination_type == building_type->index) return 1;
    }
    return 0;
}

void Units_SetupBuildingTrail(UNIT* unit, BUILDING* first, BUILDING* second) {
    check(unit != nullptr, 0x69E, original_data::str_005E6614, original_data::str_005E6610);
    check(unit->local_trail != nullptr, 0x69F, original_data::str_005E664C, original_data::str_005E663C);
    check(first != nullptr, 0x6A0, original_data::str_005E6678, original_data::str_005E6674);
    check(second != nullptr, 0x6A1, original_data::str_005E66A8, original_data::str_005E66A0);
    const auto from = building_bay(first);
    const auto to = building_bay(second);
    clear_unit_trails(unit);
    Trail_AddWaypoint(unit->local_trail, 0, from.x, from.y, 0);
    Trail_AddWaypoint(unit->local_trail, 0, to.x, to.y, 0);
    ::dk::Units_SOrderFollowLocalTrail(unit, 1);
}

int Units_SetupTransportTrail(UNIT* unit, BUILDING* building) {
    check(unit != nullptr, 0x6BD, original_data::str_005E66D4, original_data::str_005E66D0);
    check(building != nullptr, 0x6BE, original_data::str_005E6700, original_data::str_005E66FC);
    if (!Units_MatchedTransportPair(unit, building->type)) return 0;
    auto* match = Units_FindMatchedTransportBuilding(unit, building);
    if (!match) return 0;
    Units_SetupBuildingTrail(unit, building, match);
    return 1;
}

int Units_SetupReusedTransportTrail(UNIT* unit, BUILDING* building) {
    check(unit != nullptr, 0x6D9, original_data::str_005E672C, original_data::str_005E6728);
    check(building != nullptr, 0x6DA, original_data::str_005E6758, original_data::str_005E6754);
    check(unit->type->transport_count >= 0, 0x6DB, original_data::str_005E67A0, original_data::str_005E6780);
    check(unit->type->transport_count <= 20, 0x6DC, original_data::str_005E67F8, original_data::str_005E67C8);
    auto* trail = unit->local_trail;
    Point from{}, to{};
    if (trail && Trail_PeekFirst(trail, nullptr, &from.x, &from.y, nullptr) &&
        Trail_PeekLast(trail, nullptr, &to.x, &to.y, nullptr)) {
        const auto at_bay = &::dk::Build_BuildingWithBayAt;
        const auto selected_type = building->type->index;
        BUILDING* ends[]{at_bay(from.x, from.y), at_bay(to.x, to.y)};
        const int types[]{ends[0] ? ends[0]->type->index : -1, ends[1] ? ends[1]->type->index : -1};
        const auto* type = unit->type;
        int other = -1;
        for (int i = 0; i < type->transport_count; ++i) {
            const auto& route = type->transport_routes[i];
            if (route.source_type == selected_type) other = route.destination_type;
            else if (route.destination_type == selected_type) other = route.source_type;
            if (other < 0) continue;
            for (int end = 0; end < 2; ++end) {
                BUILDING* match = nullptr;
                if (selected_type == types[end] && ends[1 - end]) match = ends[1 - end];
                else if (other == types[end] && ends[end]) match = ends[end];
                if (!match) continue;
                Units_SetupBuildingTrail(unit, building, match);
                return 1;
            }
        }
    }
    return Units_SetupTransportTrail(unit, building);
}

int Units_UnitTransportActions(UNIT* unit, BUILDING* building) {
    int resource = 0;
    while (resource < 5 && cargo_resource(unit, resource) <= 0) ++resource;
    if (resource == 5) {
        for (int i = 0; i < 5; ++i) {
            if (transport_capacity(unit, i).target <= 0 ||
                building->type->resources[i].generation <= 0 ||
                stored_resource(building, i) <= 0) continue;
            if (!transport_animation(unit, unit->type->load_angle, unit->type->load_animation)) return 0;
            load_resource(unit, building, i);
            if (transport_capacity(unit, i).target != cargo_resource(unit, i)) return 0;
        }
        return 1;
    }

    const auto& property = building->type->resources[resource];
    if (property.generation > 0) {
        if (stored_resource(building, resource) <= 0 ||
            !transport_animation(unit, unit->type->load_angle, unit->type->load_animation)) return 0;
        load_resource(unit, building, resource);
        return transport_capacity(unit, resource).target == cargo_resource(unit, resource);
    }

    const int limit = property.capacity;
    const int stored = stored_resource(building, resource);
    const bool same_team = unit->team == building->team;
    if (stored < limit && same_team) {
        if (!transport_animation(unit, unit->type->unload_angle, unit->type->unload_animation)) return 0;
        int amount = 0;
        if (building->operational_flags & 1U) {
            const int room = difference(limit, stored_resource(building, resource));
            amount = transfer_amount(room, cargo_resource(unit, resource), transport_capacity(unit, resource).unload_rate);
        }
        transfer_resource(unit, building, resource, amount, 1);
        const int left = difference(cargo_resource(unit, resource), amount);
        unit->detection_state[resource] = static_cast<unsigned>(left);
        if (limit != stored_resource(building, resource))
            return left == 0;
    } else if (!(limit > 0 && stored >= limit && same_team)) {
        for (int i = 0; i < 5; ++i) {
            if (transport_capacity(unit, i).target <= 0 || building->type->resources[i].generation <= 0 ||
                stored_resource(building, i) <= 0) continue;
            for (auto& cargo : unit->detection_state) if (std::bit_cast<int>(cargo) > 0) cargo = 0;
            return 0;
        }
        return 1;
    }

    if (property.sale_price) {
        if (cargo_resource(unit, resource) <= 0) return 1;
        const int kind = building->category;
        return !building_category_actions[0x10A + kind] && !trail_has_one_more(unit);
    }
    if (!trail_has_one_more(unit)) return 1;
    clear_unit_trails(unit);
    ::dk::Units_SOrderStop(unit);
    return 0;
}

void Units_UpdateDisplayLayer(UNIT* unit) {
    check(unit != nullptr, 0x844, original_data::str_005E6824, original_data::str_005E6820);
    const int layer = display_layer(unit);
    ::dk::Parts_DisplaySetUnitLayer(unit, layer);
}

void Units_UpdateRenderType(UNIT* unit) {
    update_render_type(unit);
}

void Units_UpdateRenderRemap(UNIT* unit) {
    update_render_remap(unit);
}

void Units_UpdateRenderInfo(UNIT* unit) {
    Units_UpdateRenderType(unit);
    Units_UpdateRenderRemap(unit);
}

void Units_UpdateRelationRelatedInformationForTeam(int team) {
    check(static_cast<unsigned>(team) < 9, 0x8FA, original_data::str_005E689C, original_data::str_005E6878);
    IteratorScratch iterator{};
    init_iterator(iterator, team, 0);
    while (auto* unit = next_unit(iterator)) {
        Fog_UnSweep(unit);
        Fog_Sweep(unit);
        Units_UpdateRenderType(unit);
        Units_UpdateRenderRemap(unit);
    }
}

int Units_GetAltitude(const UNIT* unit) {
    check(unit != nullptr, 0x90F, original_data::str_005E68C8, original_data::str_005E68C4);
    const int altitude = Line_GetElement(unit->tile_x, unit->tile_y, original_data::str_005E68F0, 0x911)->height_word & 31;
    switch (movement(unit)) {
    case 0: return 16;
    case 1: case 2: case 3: return altitude + 1;
    case 4: return 0;
    default: return altitude;
    }
}

void Units_DoUnpackBuilding(UNIT* unit, int x, int y) {
    check(unit != nullptr, 0x92D, original_data::str_005E691C, original_data::str_005E6918);
    ::dk::Units_SOrderConstruct(unit, unit->package->equivalent_type, x, y);
}

int Units_HasBuildingPackage(const UNIT* unit) {
    return unit->package != nullptr;
}

int Units_CanUnitUnpackHere(UNIT* unit) {
    const auto* type = package_type(unit);
    int x = unit->tile_x, y = unit->tile_y;
    unpack_position(type, &x, &y);
    return ::dk::Build_CanUnitBuildHere(unit, type, x, y, nullptr);
}

void Units_GetUnpackBuildingXY(const UNIT* unit, int* x, int* y) {
    *x = unit->tile_x;
    *y = unit->tile_y;
    unpack_position(package_type(unit), x, y);
}

int Units_AmmoLeft(UNIT* unit) {
    int count = 0;
    for (auto* part = unit->primary_part; part; part = part->next) {
        count = add(count, ::dk::Parts_AmmoLeft(part));
    }
    return count;
}

int Units_AmmoMax(UNIT* unit) {
    int count = 0;
    for (auto* part = unit->primary_part; part; part = part->next) {
        count = add(count, ::dk::Parts_AmmoMax(part));
    }
    return count;
}

int Units_IsTargetAppropriate(UNIT* unit, UNIT* target_unit) {
    TARGET target{};
    Target_Setup(&target, 2, target_unit, nullptr, -1, -1);
    return can_attack(unit, &target);
}

void Units_ArtilleryAttack(int team, TARGET* target) {
    if (!::dk::AI_IsEnabled(team)) return;
    for (auto* entry = teams()[team].unit_list.head; entry; entry = entry->next) {
        auto* unit = UnitId_Ptr(&entry->handle);
        if (!unit || unit->current_order.kind || !can_attack(unit, target)) continue;
        unit->behavior[0] = 0;
        ::dk::Units_SOrderAttack(
            unit, target, unit->tile_x, unit->tile_y, -1, -1);
    }
}

int Units_CanShootGround(UNIT* unit, int x, int y) {
    TARGET target{};
    Target_Setup(&target, 1, nullptr, nullptr, x, y);
    return part_can_attack(unit, target);
}

int Units_CanShootBuilding(UNIT* unit, BUILDING* building) {
    TARGET target{};
    Target_Setup(&target, 3, nullptr, building, building->tile_x, building->tile_y);
    return part_can_attack(unit, target);
}

UNIT* Units_DoAlternateState(UNIT* unit) {
    check(unit != nullptr, 0x9F9, original_data::str_005E6948, original_data::str_005E6944);
    int animation{};
    if (auto* previous = unit->alternate_type) {
        unit = Units_ChangeUnitType(unit, previous, 1);
        if (!unit) return nullptr;
        animation = unit->type->alternate_delay;
    } else {
        auto* old = unit->type;
        if (!(old->flags & 0x2000U)) return unit;
        animation = old->alternate_delay;
        unit = Units_ChangeUnitType(unit, old->alternate_type, 1);
        if (!unit) return nullptr;
        unit->alternate_type = old;
    }
    play_animation(unit, animation, 2);
    return unit;
}

void Units_ToggleBlend(UNIT* unit) {
    if (unit->type->flags & 0x4000U) {
        unit->flags ^= 4U;
        Units_UpdateRenderType(unit);
        Units_UpdateRenderRemap(unit);
    }
}

int Units_PlaceOnMapCritical(UNIT* unit, int x, int y) {
    check(unit != nullptr, 0xA3A, original_data::str_005E6974, original_data::str_005E6970);
    if (unit->flags & 2U) {
        trace_file() = original_data::str_005E699C;
        trace_line() = 0xA4B;
        ::dk::tlog(2, original_data::str_005E69C4, unit->id);
        return 0;
    }
    Point position{};
    if (!Units_ClosestLocation(unit, x, y, &position.x, &position.y, 5)) {
        ::dk::Units_Delete(unit);
        return 0;
    }
    ::dk::Units_SetUnitPosition(unit, position.x, position.y);
    ::dk::Units_AddToMap(unit);
    return 1;
}

void Units_Boost(UNIT* unit, const WEAPON_TYPE* weapon) {
    if (unit->action_state[3]) return;
    unit->action_state[3] = 1;
    unit->action_state[4] = weapon->knockback_speed;
    unit->action_state[5] = weapon->knockback_factor;
    unit->action_state[6] = weapon->knockback_cancel ? 0 : unit->hp;
    Units_SetHitpoints(unit, weapon->knockback_duration);
    unit->last_hit = timer_cycles();
    add_experience(unit, 1);
}

std::uint8_t Units_CanShootAnyFlyer(UNIT* unit) {
    constexpr AssertSite sites[]{
        {0xA72, original_data::str_005E69E0, original_data::str_005E69D8}, {0xA76, original_data::str_005E6A10, original_data::str_005E6A08},
        {0xA7C, original_data::str_005E6A44, original_data::str_005E6A38}, {0xA80, original_data::str_005E6AA8, original_data::str_005E6A6C}};
    return can_shoot_any(unit, &WEAPON_TYPE::air, sites);
}

std::uint8_t Units_CanShootAnyGround(UNIT* unit) {
    constexpr AssertSite sites[]{
        {0xA9B, original_data::str_005E6AD8, original_data::str_005E6AD0}, {0xA9F, original_data::str_005E6B08, original_data::str_005E6B00},
        {0xAA5, original_data::str_005E6B3C, original_data::str_005E6B30}, {0xAA9, original_data::str_005E6BA0, original_data::str_005E6B64}};
    return can_shoot_any(unit, &WEAPON_TYPE::tile, sites);
}

void Units_PlayAnimation(UNIT* unit, int animation, int mode) {
    play_animation(unit, animation, mode);
}

int Units_AnimationDone(UNIT* unit) {
    check(unit != nullptr, 0xAD1, original_data::str_005E6BF8, original_data::str_005E6BF4);
    for (auto* part = unit->primary_part; part; part = part->next) {
        if (!::dk::Parts_AnimationDone(part)) return 0;
    }
    unit->flags &= ~0x10U;
    return 1;
}

void Units_PlayExplosion(UNIT* unit, EXPLOSION_TYPE* type) {
    if (!type) return;
    const int frame = ::dk::Parts_GetDisplayFrame(unit->primary_part);
    const int angle = ::dk::Parts_GetDisplayOrientation(unit->primary_part);
    const unsigned team = ::dk::Parts_GetDisplayTeam(unit->primary_part);
    auto* sprite = ::dk::Parts_GetDisplaySprite(unit->primary_part);
    Point position{};
    ::dk::Parts_GetDisplayPos(unit->primary_part, reinterpret_cast<int*>(&position));
    EXPLOSION_REF reference{};
    Expl_MakeExplosion(&reference, type, nullptr, team, frame, angle, position.x, position.y, sprite);
}

void Units_DumpResources(UNIT* unit) {
    // At 004705E7, native starts with an unwritten stack word. If no cargo
    // slot is positive, only a stale value of 5 skips the bay lookup.
    int last_resource{};
    for (int i = 0; i < 5; ++i) {
        if (cargo_resource(unit, i) > 0) {
            unit->detection_state[i] = 0;
            last_resource = i;
        }
    }
    if (last_resource == 5) return;
    auto* building = ::dk::Build_BuildingWithBayAt(unit->tile_x, unit->tile_y);
    if (unit->current_order.kind || !building) return;
    if (Units_MatchedTransportPair(unit, building->type)) {
        if (auto* match = Units_FindMatchedTransportBuilding(unit, building)) {
            Units_SetupBuildingTrail(unit, building, match);
        }
    }
}

std::uint8_t Units_CanBoardBuilding(UNIT* unit, BUILDING* building) {
    const bool allied = Team_AgreedRelation(unit->team, building->team, 4);
    const int kind = building->category;
    if (!building_category_actions[(allied ? 0x1C : 0x2A) + kind]) return 0;
    return ::dk::Build_HoldAvailable(building, unit) != 0;
}

void Units_SetUserTenacity(UNIT* unit, int value) {
    const int order = unit->current_order.kind;
    unit->behavior[0] = static_cast<std::uint32_t>(value);
    unit->default_behavior[0] = static_cast<unsigned>(value);
    if (order == 1) {
        unit->current_order.data.attack.origin_x = static_cast<unsigned>(unit->tile_x);
        unit->current_order.data.attack.origin_y = static_cast<unsigned>(unit->tile_y);
    }
}

void Units_SetUserAutonomy(UNIT* unit, int value) {
    unit->behavior[1] = unit->default_behavior[1] = static_cast<unsigned>(value);
}

void Units_SetUserSelfPreservation(UNIT* unit, int value) {
    unit->behavior[2] = unit->default_behavior[2] = static_cast<unsigned>(value);
}

int Units_Can_Reach_X_Y(const UNIT* unit, int x, int y) {
    const int mask = mobility(unit);
    const auto origin = CRE_Get_Region_For_X_Y(mask, unit->tile_x, unit->tile_y);
    return CRE_Get_Region_For_X_Y(mask, x, y) == origin;
}

unsigned Units_Get_Connected_Region(const UNIT* unit) {
    return CRE_Get_Region_For_X_Y(mobility(unit), unit->tile_x, unit->tile_y);
}

void Units_Set_Seen(UNIT* unit, int team, int seen) {
    if (seen) unit->visible[team] = 1;
    unit->visibility[team] = static_cast<std::uint8_t>(seen);
}

void Units_InitiateSpecialFunction(UNIT* unit) {
    if (unit->type->hold_slots) {
        drop_cargo(unit);
    } else if (::dk::Units_AbleToPhase(unit)) {
        ::dk::Units_SOrderPhase(unit);
    } else if (unit->alternate_type || (unit->type->flags & 0x2000U)) {
        ::dk::Units_SOrderAlternateState(unit);
    } else if (unit->type->flags & 0x40U) {
        ::dk::Units_SOrderEmpPulse(unit, 0);
    } else if (unit->type->flags & 0x800000U) {
        ::dk::Units_SOrderTerraform(unit);
    }
}

void Units_UnHilite(UNIT* unit) {
    for (auto* part = unit->primary_part; part; part = part->next) {
        Sortdisp_UpdateTeam(part->element, unit->team);
        Sortdisp_UpdateRenderType(part->element, 0);
    }
}

void Units_Hilite(UNIT* unit) {
    for (auto* part = unit->primary_part; part; part = part->next) {
        Sortdisp_UpdateTeam(part->element, 16);
        Sortdisp_UpdateRenderType(part->element, 8);
    }
}

void Units_Dim(UNIT* unit) {
    for (auto* part = unit->primary_part; part; part = part->next) Sortdisp_UpdateRenderType(part->element, 3);
}

void Units_InitEmpPulses() {
    for (auto& team : teams()) {
        team.emp_active = team.emp_cooldown = team.emp_next = 0;
    }
}

void Units_UpdateEmpPulses() {
    for (int team = 0; team < 9; ++team) {
        auto& state = teams()[team];
        tick(state.emp_next);
        if (state.emp_cooldown) {
            if (tick(state.emp_cooldown) && team == visible_team()) GameMsg_TriggerStd(::dk::game_message_slots[73]);
        } else if (tick(state.emp_active) && team == visible_team()) {
            GameMsg_TriggerStd(::dk::game_message_slots[74]);
        }
    }
}

void Units_UpdatePowerSpikes() {
    for (auto& team : teams()) tick(team.power_spike);
}

void Units_InitPowerSpikes() {
    for (auto& team : teams()) team.power_spike = 0;
}

} // namespace dk
