#include "sim/weapon.h"
#include "core/dk_data.h"
#include "ai/ai_team.h"
#include "render/anim.h"
#include "sim/build.h"
#include "sim/buildid.h"
#include "core/debug.h"
#include "sim/endcond.h"
#include "core/error.h"
#include "render/expl.h"
#include "render/enhanced_visuals.h"
#include "render/enhanced_hud.h"
#include "world/fog.h"
#include "audio/gamemsg.h"
#include "ui/igievnt.h"
#include "sim/iterate.h"
#include "core/line.h"
#include "render/ovl.h"
#include "sim/parts.h"
#include "world/region.h"
#include "save/save.h"
#include "save/save_archive.h"
#include "save/saveblk.h"
#include "save/saveget.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "render/swave.h"
#include "sim/team.h"
#include "core/tlog.h"
#include "sim/unitact.h"
#include "sim/unitid.h"
#include "sim/unitmisc.h"
#include "render/vortex.h"

#include "sim/damage.h"
#include "sim/world_sync.h"
#include "core/dk_globals.h"
#include "core/dk_numeric.h"
#include "render/sortdisp.h"
#include "sim/target.h"
#include "core/geom.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <unordered_set>

namespace dk {
namespace {

int weapon_count_storage{};
inline auto& weapon_count() noexcept { return weapon_count_storage; }
WEAPON_TYPE* weapon_types_storage[128]{};
inline auto& weapon_types() noexcept { return weapon_types_storage; }
int projectile_serial_storage{};
inline auto& projectile_serial() noexcept { return projectile_serial_storage; }
int& rapid_defense_range() noexcept { return g_rapid_defense_range; }
inline int& weapon_viewing_team() noexcept { return ::dk::g_viewing_team; }
inline auto& weapon_suppress_diplomacy() noexcept { return ::dk::game_rule_flags[4]; }
inline const char*& weapon_log_file() noexcept { return ::dk::g_trace_file; }
inline int& weapon_log_line() noexcept { return ::dk::g_trace_line; }
inline const char*& weapon_error_file() noexcept { return ::dk::g_error_file; }
inline int& weapon_error_line() noexcept { return ::dk::g_error_line; }

constexpr float inverse_tile_size = 0x1.555556p-5F; // Native float at 0x005B21B0.

WEAPON_TYPE& view(WEAPON_TYPE* type) { return *type; }
PROJECTILE& view(PROJECTILE* projectile) { return *projectile; }
UNIT& view(UNIT* unit) { return *unit; }
BUILDING& view(BUILDING* building) { return *building; }
template<class... Args>
void log_native(int line, const char* file, const char* format, Args... args) {
    weapon_log_file() = file;
    weapon_log_line() = line;
    ::dk::tlog(0x40, format, args...);
}
template<class... Args>
void error_native(int line, const char* file, const char* format, Args... args) {
    weapon_error_file() = file;
    weapon_error_line() = line;
    ::dk::_error(4, format, args...);
}
void assert_native(bool condition, int line, const char* file, const char* expr) {
    if (!condition) ::dk::Debug_Assert(
        line, file, expr);
}
int mul(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) * std::uint32_t(b)); }
int add(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) + std::uint32_t(b)); }
int sub(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) - std::uint32_t(b)); }
int abs_delta(int a, int b) {
    const int delta = sub(a, b);
    return delta < 0 ? sub(b, a) : delta;
}

void unlink_projectile(PROJECTILE* projectile) {
    if (projectile->next) projectile->next->previous = projectile->previous;
    if (projectile->previous) projectile->previous->next = projectile->next;
    else projectile_head() = projectile->next;
}
void recycle_projectile(PROJECTILE* projectile) {
    projectile->next = projectile_free();
    if (projectile_free()) projectile_free()->previous = projectile;
    projectile->previous = nullptr;
    projectile_free() = projectile;
}
void retire_projectile(PROJECTILE* projectile) {
    unlink_projectile(projectile);
    recycle_projectile(projectile);
}
void close_weapons() {
    for (int i = 0; i < weapon_count(); ++i) dk_free(reinterpret_cast<void**>(&weapon_types()[i]));
    weapon_count() = 0;
    for (auto** list : {&projectile_head(), &projectile_free()}) {
        while (*list) {
            auto* next = (*list)->next;
            dk_free(reinterpret_cast<void**>(list));
            *list = next;
        }
    }
    projectile_serial() = 0;
}
WEAPON_TYPE* allocate_type() {
    auto* type = static_cast<WEAPON_TYPE*>(dk_malloc(sizeof(WEAPON_TYPE)));
    Weapon_InitType(type);
    const int index = weapon_count()++;
    weapon_types()[index] = type;
    return type;
}

bool shootable(const WEAPON_TYPE& type, UNIT* unit) {
    if (::dk::Units_IsTunnelUnit(unit)) return false;
    const auto human = &::dk::Units_IsHumanUnit;
    if (type.human_only && !human(unit)) return false;
    if (type.nonhuman_only && human(unit)) return false;
    if (type.reject_field_10C && unit->action_state[3]) return false;
    if ((type.offense.base < 0 || type.alternate_damage < 0) && view(unit).type->max_hp <= view(unit).hp) return false;
    const auto flies = &::dk::Units_IsFlyUnit;
    if (type.ground && !flies(unit)) return true;
    return type.air && flies(unit);
}

int can_shoot(WEAPON_TYPE* type, TARGET* target) {
    assert_native(type != nullptr, 0x15A, original_data::str_005D9AE8, original_data::str_005D9AE0);
    assert_native(target != nullptr, 0x15B, original_data::str_005D9B14, original_data::str_005D9B0C);
    if (!::dk::Target_Valid(target) || view(type).kind == 5) return 0;
    switch (target->kind) {
    case 1: return view(type).tile;
    case 2: return shootable(view(type), target->unit.pointer);
    case 3: return view(type).building;
    default: return 0;
    }
}

void clear_id(PROJECTILE_ID* handle, bool id_first) {
    assert_native(handle != nullptr, 0x7DA, original_data::str_005D9CF8, original_data::str_005D9CF4);
    if (id_first) handle->id = -1;
    handle->ptr = nullptr;
    if (!id_first) handle->id = -1;
}
bool validate_id(PROJECTILE_ID* handle, bool id_first) {
    assert_native(handle != nullptr, 0x7EA, original_data::str_005D9D48, original_data::str_005D9D44);
    if (handle->ptr && handle->ptr->id == handle->id) return true;
    clear_id(handle, id_first);
    return false;
}

using ComputeDamage = decltype(&Damage_ComputeDamage);

void trigger_message(std::size_t index) {
    ::dk::GameMsg_TriggerStd(game_message_slots[index]);
}
int trigger_location(std::size_t index, int x, int y) {
    return ::dk::GameMsg_TriggerStdXY(game_message_slots[index], x, y);
}

void record_building_damage(BUILDING* building, int hp, int team) {
    if (::dk::enhanced_visuals && building->team == weapon_viewing_team() && hp < building->hp && building->hp > 0) {
        int x{}, y{};
        Build_GetCentrePosition(building, &x, &y);
        hud::notify_attack(building->team, team, x * 24, y * 24);
    }
    if (hp <= 0 && view(building).hp > 0) {
        ::dk::Team_Stats_BuildingKill(team, view(building).team);
        if (building->operational_flags & 8U) {
            ::dk::Endcond_DeadItemAdd(view(building).id, team);
        }
    }
}
void record_unit_damage(UNIT* unit, int hp, int team) {
    auto& u = view(unit);
    if (::dk::enhanced_visuals && hp < u.hp && u.hp > 0 && u.team == weapon_viewing_team())
        hud::notify_attack(u.team, team, u.pixel_x, u.pixel_y);
    if (hp <= 0 && u.hp > 0) {
        ::dk::Team_Stats_UnitKill(team, u.team, u.tile_x, u.tile_y);
        if (u.flags & 0x200U) ::dk::Endcond_DeadItemAdd(u.id, team);
    }
}
void damage_building(BUILDING* building, const WEAPON_TYPE& type, int team, int& immune, const PROJECTILE* vortex) {
    const auto* definition = view(building).type;
    const int damage = ::dk::Damage_ComputeDamage(
        type.offense.category, definition->defense, type.offense.base, definition->strength,
        type.offense.radius, 0, &immune);
    const int before = view(building).hp;
    const int hp = immune ? 0 : sub(before, damage);
    record_building_damage(building, hp, team);
    ::dk::Build_DoDamaged(building, hp);
    // A fatal hit can remove the building. Only surviving targets can
    // anchor a subsequent arc, and only if the hit actually cost HP.
    if (vortex && hp > 0 && view(building).hp < before) atmosphere::notify_vortex_hit(vortex->id, *building);
}

void display_visibility(PROJECTILE& p) {
    const int team = weapon_viewing_team();
    int x, y;
    ::dk::Sortdisp_GetXY(p.element, &x, &y);
    x = add(x, 12) / 24;
    y = add(y, 12) / 24;
    const int visible = ::dk::Fog_VisibleTileRect(
        x, y, add(x, 2), add(y, 2), team);
    (visible ? &::dk::Sortdisp_TurnOn : &::dk::Sortdisp_TurnOff)(p.element);
}

} // namespace

void Projectile_Debug(PROJECTILE* projectile) {
    auto& p = view(projectile);
    ::dk::UnitId_Valid(&p.owner);
    ::dk::Target_Valid(&p.target);
    log_native(0x4C, original_data::str_005D9634, "Projectile %p", static_cast<void*>(projectile));
    log_native(0x4D, original_data::str_005D9668, original_data::str_005D968C, p.id);
    log_native(0x4E, original_data::str_005D9698, original_data::str_005D96BC, view(p.type).name);
    log_native(0x4F, original_data::str_005D96C8, original_data::str_005D96EC, p.owner.id);
    log_native(0x50, original_data::str_005D96F8, original_data::str_005D971C, p.team);
    log_native(0x51, original_data::str_005D9728, original_data::str_005D974C, p.distance);
    log_native(0x52, original_data::str_005D9764, original_data::str_005D9788, p.impact_x, p.impact_y);
    log_native(0x53, original_data::str_005D97A4, original_data::str_005D97C8, p.velocity_x, p.velocity_y);
    log_native(0x54, original_data::str_005D97E4, original_data::str_005D9808, p.unit_x, p.unit_y);
    log_native(0x55, original_data::str_005D982C, original_data::str_005D9850, p.x, p.y);
    log_native(0x56, original_data::str_005D9878, original_data::str_005D989C, p.speed);
    log_native(0x57, original_data::str_005D98AC, original_data::str_005D98D0, p.orientation);
    log_native(0x58, original_data::str_005D98E4, " display = %p", static_cast<void*>(p.element));
    if (p.animation.finished) log_native(0x5A, original_data::str_005D9918, original_data::str_005D993C);
    else log_native(0x5C, original_data::str_005D994C, " sprite = %p, frame = %d",
                    static_cast<void*>(p.animation.sprite), p.animation.display_frame);
    log_native(0x5D, original_data::str_005D9998, original_data::str_005D99BC, p.smoke_time);
    log_native(0x5F, original_data::str_005D99D8, " prev, next = %p, %p",
               static_cast<void*>(p.previous), static_cast<void*>(p.next));
}

void Projectile_Free(PROJECTILE* projectile) {
    recycle_projectile(projectile);
}

void Projectile_Unlink(PROJECTILE* projectile) {
    unlink_projectile(projectile);
}

void Weapon_Init() {
    close_weapons();
    weapon_count() = 0;
    allocate_type();
}

void Weapon_Close() {
    close_weapons();
}

void Weapon_InitType(WEAPON_TYPE* type) {
    assert_native(type != nullptr, 0xCA, original_data::str_005D9A64, original_data::str_005D9A5C);
    auto& t = view(type);
    t = {};
    std::memcpy(t.name, original_data::str_005D9A88, 15);
    t.kind = t.max_range = t.ammo = t.reload_time = t.field_58 = t.field_70 = t.smoke_interval = -1;
    t.travel_limit = t.field_64 = t.field_68 = t.field_6C = -1.0F;
    t.offense = {-1, 50, 5};
    t.persistent_offense = t.offense;
    t.persistence_delay = 1;
    t.scale_low = t.health_high = t.scale_high = 100;
    const auto clear = &::dk::Sound_ClearEffect;
    clear(&t.launch_sound);
    clear(&t.impact_sound);
}

WEAPON_TYPE* Weapon_NewType() {
    if (weapon_count() >= 128) error_native(0x118, original_data::str_005D9A98, original_data::str_005D9ABC, 128);
    return allocate_type();
}

WEAPON_TYPE* Weapon_FindType(const char* name) {
    for (int i = 0; i < weapon_count(); ++i) {
        if (std::strcmp(name, view(weapon_types()[i]).name) == 0) return weapon_types()[i];
    }
    return nullptr;
}

WEAPON_TYPE* Weapon_DefaultType() {
    return weapon_types()[0];
}

int Weapon_UnitShootable(WEAPON_TYPE* type, UNIT* unit) {
    return shootable(view(type), unit);
}

int Weapon_CanShoot(WEAPON_TYPE* type, TARGET* target) {
    return can_shoot(type, target);
}

int Weapon_TargetInRange(UNIT* unit, WEAPON_TYPE* type, TARGET* target, int allowance) {
    assert_native(unit != nullptr, 0x184, original_data::str_005D9B3C, original_data::str_005D9B38);
    assert_native(view(unit).type != nullptr, 0x185, original_data::str_005D9B68, original_data::str_005D9B60);
    assert_native(type != nullptr, 0x186, original_data::str_005D9B94, original_data::str_005D9B8C);
    assert_native(target != nullptr, 0x187, original_data::str_005D9BC0, original_data::str_005D9BB8);
    if (!::dk::Target_Valid(target)) return 1;
    auto& u = view(unit);
    const TARGET_POSITION from{u.tile_x, u.tile_y};
    const int from_z = ::dk::Units_GetAltitude(unit);
    TARGET_POSITION to{};
    ::dk::Target_GetTilePosition(target, &to);
    const int to_z = ::dk::Target_GetAltitude(target);
    // x87 spills the squared distance and both range operands to float.
    const double dx = double(sub(to.x, from.x)) * 24.0;
    const double dy = double(sub(to.y, from.y)) * 24.0;
    const float distance = static_cast<float>(double(float(dx)) * float(dx) + dy * float(dy));
    auto& t = view(type);
    const float minimum = static_cast<float>((t.min_range + (to_z == from_z ? 0.5 : 0.0)) * 24.0);
    if (double(minimum) * minimum > distance) return 2;
    const double maximum = (double(sub(t.max_range, allowance)) + 0.5) * 24.0;
    const float max_range = maximum < 0.0 ? 0.5F : static_cast<float>(maximum);
    const float max_squared = static_cast<float>(double(max_range) * max_range);
    const auto seen = &::dk::Line_Seen;
    const bool visible = ::dk::Target_Visible(target, u.team) != 0;
    if (!(visible && (t.ignore_line_if_visible || seen(from.x, from.y, from_z, to.x, to.y, to_z)))) {
        if ((u.flags & 0x40U) || u.type->sight < abs_delta(from.x, to.x) ||
            u.type->sight < abs_delta(from.y, to.y) ||
            !seen(from.x, from.y, from_z, to.x, to.y, to_z)) return 4;
    }
    return distance > max_squared ? 3 : 0;
}

void Weapon_DoDamage(int x, int y, WEAPON_TYPE* type, int team, const PROJECTILE* vortex) {
    auto& t = view(type);
    const bool check_relation = t.kind == 4;
    const auto agreed = &::dk::Team_AgreedRelation;
    // The native rolls share this scratch slot; a defense without a table leaves it unwritten.
    int immune{};
    if (t.tile) {
        auto* building = ::dk::Build_TileIsBuilding(x, y);
        if (building && (!check_relation || !agreed(view(building).team, team, 4))) {
            bool occupied = false;
            for (auto& id : view(building).occupants) {
                auto* unit = UnitId_Ptr(&id);
                if (unit && unit->tile_x == x && unit->tile_y == y) {
                    occupied = true;
                    break;
                }
            }
            if (!occupied) damage_building(building, t, team, immune, vortex);
        }
    }
    for (int level = 0; level < 3; ++level) {
        auto* unit = ::dk::Units_UnitAtMapLevel(level, x, y);
        if (!unit || !shootable(t, unit)) continue;
        auto& u = view(unit);
        if (check_relation && agreed(u.team, team, 4)) continue;
        if (auto* building = BuildId_Ptr(&u.service_building)) {
            damage_building(building, t, team, immune, vortex);
            continue;
        }
        const int damage = ::dk::Damage_ComputeDamage(
            t.offense.category, u.type->defense, t.offense.base, u.type->damage_scale, t.offense.radius, 0, &immune);
        const int before = u.hp;
        const int hp = immune ? 0 : sub(before, damage);
        record_unit_damage(unit, hp, team);
        ::dk::Units_SetHitpoints(unit, hp);
        if (vortex && u.hp > 0 && u.hp < before) atmosphere::notify_vortex_hit(vortex->id, *unit);
        u.last_hit = timer_cycles();
    }
}

void Weapon_ProcessHitToBuilding(BUILDING* building, PROJECTILE* projectile, int* experience) {
    auto& p = view(projectile);
    auto& b = view(building);
    const auto* definition = b.type;
    const int x = add(ftol_low_word(p.impact_x), 12) / 24;
    const int y = add(ftol_low_word(p.impact_y), 12) / 24;
    const auto offense = p.offense;
    int immune{};
    const int damage = ::dk::Damage_ComputeDamage(
        offense.category, definition->defense, offense.base, definition->strength, offense.radius, 0, &immune);
    if (p.team != b.team) {
        *experience = add(*experience, damage < 0 ? sub(0, damage) : damage);
        TARGET_POSITION owner{-1, -1};
        if (auto* unit = UnitId_Ptr(&p.owner)) owner = {unit->tile_x, unit->tile_y};
        ::dk::AI_Team_Trigger_Rapid_Base_Defense(b.team, x, y, 1, owner.x, owner.y);
        const int radius = (std::max)(p.offense.radius, mul(rapid_defense_range(), 24));
        const int left = ftol_low_word((double(p.impact_x) - radius) * inverse_tile_size);
        const int top = ftol_low_word((double(p.impact_y) - radius) * inverse_tile_size);
        const int right = ftol_low_word((double(p.impact_x) + radius) * inverse_tile_size);
        const int bottom = ftol_low_word((double(p.impact_y) + radius) * inverse_tile_size);
        ITERATOR iter{};
        Iterate_UnitInitMapGrid(&iter, b.team, 0, 6, left, top, right, bottom);
        while (auto* unit = Iterate_UnitNextMapGrid(&iter)) {
            auto* attacker = ::dk::UnitId_Ptr(&p.owner);
            ::dk::Units_Tactical_Hit_Response(unit, attacker, 0);
        }
    }
    const int hp = immune ? 0 : sub(b.hp, damage);
    record_building_damage(building, hp, p.team);
    ::dk::Build_DoDamaged(building, hp);
    const auto relation = &::dk::Team_GetRelation;
    const auto set_relation = &::dk::Team_SetRelation;
    if (p.team < 8 && b.team < 8) {
        bool announced = false;
        if (relation(p.team, b.team) == 2) {
            set_relation(p.team, b.team, 1);
            if (b.team == weapon_viewing_team() && !weapon_suppress_diplomacy()) {
                trigger_message(55);
                announced = true;
            }
        }
        if (relation(b.team, p.team) == 2 && b.team < 8) {
            set_relation(b.team, p.team, 1);
            if (p.team == weapon_viewing_team() && !announced && !weapon_suppress_diplomacy()) {
                trigger_message(55);
            }
        }
    }
    if (p.target.kind != 3 || p.team == b.team) return;
    const auto agreed = &::dk::Team_AgreedRelation;
    if (weapon_viewing_team() == b.team) {
        if (agreed(weapon_viewing_team(), p.team, 4)) {
            trigger_location(89, x, y);
        } else if (!trigger_location(90, x, y)) {
            trigger_location(92, x, y);
        }
    } else if (agreed(weapon_viewing_team(), b.team, 4)) {
        trigger_location(91, x, y);
    }
}

float Weapon_GetDamage(PROJECTILE* projectile, int x, int y, int defense, int scale, int inset,
                                  int shield, int* damage, int* absorbed, int* shield_cost, int* immune) {
    auto& p = view(projectile);
    const VECTOR2 delta{static_cast<float>(double(p.impact_x) - x), static_cast<float>(double(p.impact_y) - y)};
    const double magnitude = ::dk::Geom_VectorMagnitude(&delta);
    const float distance = static_cast<float>(magnitude);
    const int adjusted = sub(ftol_low_word(magnitude), inset);
    const auto offense = p.offense;
    const int raw = ::dk::Damage_ComputeDamage(
        offense.category, defense, offense.base, scale, offense.radius, adjusted > 0 ? adjusted : 0, immune);
    auto& t = view(p.type);
    const int blocked = t.use_shields ? (raw < shield ? raw : shield) : 0;
    const int remainder = t.use_shields ? (std::max)(0, sub(raw, shield)) : raw;
    *damage = add(remainder, mul(t.shield_penetration, blocked) / 100);
    *absorbed = blocked;
    *shield_cost = mul(blocked, 2);
    return distance;
}

namespace {

void persistent_explode(PROJECTILE* projectile) {
    auto& p = view(projectile);
    p.persistent_time = sub(p.persistent_time, 1);
    if (p.persistent_time > 0) return;
    Weapon_ProcessHit(projectile);
    p.persistent_time = view(p.type).persistence_delay;
    p.persistent_count = sub(p.persistent_count, 1);
    if (p.persistent_count <= 0) retire_projectile(projectile);
}

} // namespace

void Projectile_PersistentExplode(PROJECTILE* projectile) {
    persistent_explode(projectile);
}

void Weapon_ProcessHit(PROJECTILE* projectile) {
    auto& p = view(projectile);
    const int px = ftol_low_word(p.impact_x);
    const int py = ftol_low_word(p.impact_y);
    const int tx = add(px, 12) / 24;
    const int ty = add(py, 12) / 24;
    const auto valid = &::dk::Target_Valid;
    const auto unit_id = &::dk::UnitId_Ptr;
    const auto building_id = &::dk::BuildId_Ptr;
    const auto flies = &::dk::Units_IsFlyUnit;
    const auto relation = &::dk::Team_GetRelation;
    const auto set_relation = &::dk::Team_SetRelation;
    const auto agreed = &::dk::Team_AgreedRelation;
    const auto hit_response = &::dk::Units_Tactical_Hit_Response;
    const auto set_hp = &::dk::Units_SetHitpoints;
    auto* target_unit_id = &p.target.unit;
    auto* target_building_id = &p.target.building;
    int target_team = -1;
    int experience = 0;
    valid(&p.target);
    if (p.target.kind == 2) {
        if (auto* unit = unit_id(target_unit_id)) target_team = view(unit).team;
    } else if (p.target.kind == 3) {
        if (auto* building = building_id(target_building_id)) target_team = view(building).team;
    }
    const auto offense = p.offense;
    bool impact_emitted = false;
    bool airborne = false;
    if (p.target.kind == 2) {
        if (auto* unit = unit_id(target_unit_id)) airborne = flies(unit) != 0;
    }
    if (!airborne) {
        if (auto* region = ::dk::Region_FindRegionAt(px, py)) {
            auto& damage = region->damage_received[p.team];
            damage = add(damage, offense.base);
        }
        if (auto* overlay = ::dk::Ovl_IsThingAbsolute(px, py)) {
            ::dk::Ovl_DoDamage(overlay, offense.base);
        }
        if (view(p.type).building) {
            if (auto* building = ::dk::Build_TileIsBuilding(tx, ty)) {
                UNIT* occupant = nullptr;
                for (auto& id : view(building).occupants) {
                    auto* unit = unit_id(&id);
                    if (unit && unit->tile_x == tx && unit->tile_y == ty) {
                        occupant = unit;
                        break;
                    }
                }
                if (occupant) {
                    ::dk::Target_Setup(&p.target, 2, occupant, nullptr, -1, -1);
                } else {
                    if (::dk::enhanced_visuals) {
                        atmosphere::notify_impact(p, true);
                        impact_emitted = true;
                    }
                    Weapon_ProcessHitToBuilding(building, projectile, &experience);
                }
            }
        }
    }
    if (p.target.kind == 2 && valid(&p.target) && can_shoot(p.type, &p.target)) {
        auto* unit = p.target.unit.pointer;
        auto& u = view(unit);
        if (::dk::enhanced_visuals && !impact_emitted) {
            atmosphere::notify_impact(p, true);
            impact_emitted = true;
        }
        if (auto* building = building_id(&u.service_building)) {
            Weapon_ProcessHitToBuilding(building, projectile, &experience);
        } else {
            int damage{}, absorbed{}, shield_cost{}, immune{};
            Weapon_GetDamage(projectile, u.pixel_x, u.pixel_y, u.type->defense, u.type->damage_scale,
                             u.type->damage_inset, 0, &damage, &absorbed, &shield_cost, &immune);
            auto* type = p.type;
            damage = add(damage, view(type).alternate_damage);
            shield_cost = add(shield_cost, view(type).field_60);
            const int previous_hp = u.hp;
            const bool was_boosted = u.action_state[3] != 0;
            if (view(type).reject_field_10C) {
                Units_Boost(unit, type);
            }
            if (view(p.type).field_A4 && u.action_state[3]) {
                u.action_state[3] = u.action_state[4] = u.action_state[5] = 0;
                shield_cost = absorbed = damage = 0;
            }
            if (immune) damage = u.hp;
            record_unit_damage(unit, sub(u.hp, damage), p.team);
            set_hp(unit, sub(u.hp, damage));
            if (::dk::enhanced_visuals && u.hp > 0) {
                const bool boosted = !was_boosted && u.action_state[3] != 0;
                if (boosted || u.hp > previous_hp) atmosphere::notify_support(u, boosted);
            }
            u.last_hit = timer_cycles();
            if (relation(p.team, u.team) == 1 || damage > 0) {
                auto* attacker = unit_id(&p.owner);
                hit_response(unit, attacker, damage);
            }
            if (damage > 0) {
                if (p.team < 8 && u.team < 8) {
                    bool announced = false;
                    if (relation(p.team, u.team) == 2) {
                        set_relation(p.team, u.team, 1);
                        if (u.team == weapon_viewing_team() && !weapon_suppress_diplomacy()) {
                            trigger_message(55);
                            announced = true;
                        }
                    }
                    if (relation(u.team, p.team) == 2) {
                        set_relation(u.team, p.team, 1);
                        if (p.team == weapon_viewing_team() && !announced && !weapon_suppress_diplomacy()) {
                            trigger_message(55);
                        }
                    }
                }
                if (u.team == weapon_viewing_team() && u.team != p.team) {
                    const bool allied = agreed(p.team, u.team, 4) != 0;
                    trigger_location(allied ? 89 : 92, tx, ty);
                }
            }
            if (u.team != p.team || view(p.type).offense.base < 0) {
                experience = add(experience, damage < 0 ? sub(0, damage) : damage);
            }
        }
    }
    if (::dk::UnitId_Valid(&p.owner) && experience) {
        ::dk::Units_AddExperience(p.owner.pointer, experience);
    }
    if (::dk::enhanced_visuals && !impact_emitted) atmosphere::notify_impact(p);
    const int radius = (std::max)(p.offense.radius, mul(g_retaliation_range, 24));
    const int left = ftol_low_word((double(p.impact_x) - radius) * inverse_tile_size);
    const int top = ftol_low_word((double(p.impact_y) - radius) * inverse_tile_size);
    const int right = ftol_low_word((double(p.impact_x) + radius) * inverse_tile_size);
    const int bottom = ftol_low_word((double(p.impact_y) + radius) * inverse_tile_size);
    for (int team = 0; team < 9; ++team) {
        ITERATOR iter{};
        Iterate_UnitInitMapGrid(&iter, team, 0, 6, left, top, right, bottom);
        while (auto* unit = Iterate_UnitNextMapGrid(&iter)) {
            assert_native(projectile != nullptr, 0x2DC, original_data::str_005D9C14, original_data::str_005D9C0C);
            auto& u = view(unit);
            auto& type = view(p.type);
            if (type.field_9C && u.team == p.team) continue;
            if (!(u.flags & 8U) && !shootable(type, unit)) continue;
            UNIT* direct = nullptr;
            if (p.target.kind == 2) {
                direct = unit_id(target_unit_id);
                if (direct == unit) continue;
            }
            if (flies(unit)) {
                if (p.target.kind != 2 || !direct || !flies(direct)) continue;
            } else if ((u.flags & 8U) && p.target.kind != 1) {
                if (p.target.kind != 2 || !direct || !type.tile) continue;
                if (ftol_low_word(double(p.impact_x) + 12.0) / 24 == direct->tile_x &&
                    ftol_low_word(double(p.impact_y) + 12.0) / 24 == direct->tile_y) {
                    continue;
                }
            }
            const int scale = (u.flags & 8U)
                ? static_cast<int>(u.type->garrison_damage_scale * std::uint32_t(u.type->damage_scale) / 100U)
                : u.type->damage_scale;
            int damage{}, absorbed{}, shield_cost{}, immune{};
            Weapon_GetDamage(projectile, u.pixel_x, u.pixel_y, u.type->defense, scale, u.type->damage_inset,
                             0, &damage, &absorbed, &shield_cost, &immune);
            if (immune) damage = u.hp;
            record_unit_damage(unit, sub(u.hp, damage), p.team);
            if (damage) {
                set_hp(unit, sub(u.hp, damage));
                u.last_hit = timer_cycles();
            }
            if (u.type->flags & 0x10000000U) continue;
            if (damage <= 0) {
                if (target_team == -1 || relation(p.team, target_team) == 4) continue;
                if (target_team != u.team && (relation(target_team, u.team) != 4 || relation(p.team, u.team) != 1)) continue;
            }
            auto* attacker = unit_id(&p.owner);
            hit_response(unit, attacker, damage);
        }
    }
}

void Projectile_Explode(PROJECTILE* projectile) {
    auto& p = view(projectile);
    int y = ftol_low_word(p.impact_y) / 24;
    int x = ftol_low_word(p.impact_x) / 24;
    ::dk::IGI_PlayEffectAtLocation(&view(p.type).impact_sound, x, y, -1);
    Weapon_ProcessHit(projectile);
    if (::dk::enhanced_visuals && view(p.type).kind != 3) {
        wildlife::notify_heavy_blast(ftol_low_word(p.impact_x), ftol_low_word(p.impact_y),
                                     p.offense.base, p.offense.radius);
    }
    if (view(p.type).explosion) {
        auto* sprite = p.element ? p.animation.sprite : nullptr;
        const int frame = p.element ? p.animation.display_frame : 0;
        const int rotations = sprite ? ::dk::Sprite_Rotations(sprite) : 0;
        const int orientation = ::dk::Geom_OrientationScale(p.orientation, rotations);
        y = ftol_low_word(p.impact_y);
        x = ftol_low_word(p.impact_x);
        EXPLOSION_REF handle{};
        ::dk::Expl_MakeExplosion(
            &handle, p.type->explosion, nullptr, p.team, frame, orientation, x, y, sprite);
    }
    if (p.element) {
        ::dk::Sortdisp_DeleteElement(p.element);
        p.element = nullptr;
    }
    auto& t = view(p.type);
    if (t.kind == 3) return;
    if (!t.persistent) {
        retire_projectile(projectile);
    } else {
        p.persistent_count = t.persistence_count;
        p.persistent_time = t.persistence_delay;
        p.offense = t.persistent_offense;
    }
}

void Weapon_SetupOffenseInfo(PROJECTILE* projectile) {
    auto& p = view(projectile);
    p.offense = view(p.type).offense;
    if (view(p.type).kind != 5) return;
    int ratio = 0;
    if (::dk::UnitId_Valid(&p.owner)) {
        const auto& u = view(p.owner.pointer);
        ratio = mul(u.hp, 100) / u.type->max_hp;
    }
    ratio = (std::clamp)(ratio, 0, 100);
    auto& t = view(p.type);
    int low, high, start, end;
    if (ratio < t.health_low) {
        low = 0;
        high = t.health_low;
        start = 0;
        end = t.scale_low;
    } else if (ratio > t.health_high) {
        low = t.health_high;
        high = 100;
        start = t.scale_high;
        end = 100;
    } else {
        low = t.health_low;
        high = t.health_high;
        start = t.scale_low;
        end = t.scale_high;
    }
    if (high > low) start = add(start, mul(sub(ratio, low), sub(end, start)) / sub(high, low));
    p.offense.category = mul(p.offense.category, start) / 100;
}

int Weapon_MakeProjectile(PROJECTILE_ID* id, WEAPON_TYPE* type, const TARGET* target, PART* part) {
    assert_native(id != nullptr, 0x60D, original_data::str_005D9C48, original_data::str_005D9C38);
    assert_native(type != nullptr, 0x60E, original_data::str_005D9C74, original_data::str_005D9C6C);
    assert_native(target != nullptr, 0x60F, original_data::str_005D9CA0, original_data::str_005D9C98);
    assert_native(part != nullptr, 0x610, original_data::str_005D9CD0, original_data::str_005D9CC4);
    auto* projectile = projectile_free();
    if (projectile) {
        projectile_free() = projectile->next;
    } else {
        projectile = static_cast<PROJECTILE*>(dk_malloc(sizeof(PROJECTILE)));
        if (!projectile) {
            weapon_error_file() = original_data::str_005D9A18;
            weapon_error_line() = 0x79;
            ::dk::_error(3, original_data::str_005D9A3C);
        }
    }
    *projectile = {};
    auto& p = view(projectile);
    auto& t = view(type);
    auto& source = *part;
    auto* owner = source.owner;
    p.id = projectile_serial();
    projectile_serial() = add(projectile_serial(), 1);
    assert_native(id != nullptr, 0x7E2, original_data::str_005D9D20, original_data::str_005D9D1C);
    id->id = p.id;
    id->ptr = projectile;
    p.type = type;
    p.team = view(owner).team;
    ::dk::UnitId_Setup(&p.owner, owner);
    const int source_frame = ::dk::Parts_GetDisplayFrame(reinterpret_cast<const dk::PART*>(part));
    const int source_rotation = ::dk::Parts_GetDisplayOrientation(reinterpret_cast<const dk::PART*>(part));
    TARGET_POSITION origin{};
    ::dk::Parts_GetDisplayPos(reinterpret_cast<const dk::PART*>(part), reinterpret_cast<int*>(&origin));
    auto* source_sprite = ::dk::Parts_GetDisplaySprite(reinterpret_cast<const dk::PART*>(part));
    SPRITE_HOTSPOT center{}, muzzle{};
    const auto hotspot = &::dk::Sprite_HotspotInfo;
    hotspot(source_sprite, 0, source_frame, source_rotation, &center);
    hotspot(source_sprite, 2, source_frame, source_rotation, &muzzle);
    p.impact_x = static_cast<float>(add(origin.x, muzzle.x - center.x));
    p.impact_y = static_cast<float>(add(origin.y, muzzle.y - center.y));
    if (::dk::enhanced_visuals && source.element && ::dk::Sortdisp_CheckOn(source.element))
        atmosphere::notify_muzzle(p.impact_x, p.impact_y, t, source.element);
    p.target = *target;
    if (::dk::Target_Valid(&p.target)) {
        TARGET_POSITION pos{};
        ::dk::Target_GetPosition(&p.target, &pos);
        p.x = static_cast<float>(pos.x);
        p.y = static_cast<float>(pos.y);
    }
    p.speed = t.field_64;
    p.smoke_time = t.smoke_interval;
    const bool same_x = p.impact_x == p.x || std::isnan(p.impact_x) || std::isnan(p.x);
    const bool same_y = p.impact_y == p.y || std::isnan(p.impact_y) || std::isnan(p.y);
    if (same_x && same_y) {
        p.orientation = 0;
        p.unit_x = p.unit_y = p.velocity_x = p.velocity_y = p.distance = 0.0F;
    } else {
        const VECTOR2 delta{p.x - p.impact_x, p.y - p.impact_y};
        const double magnitude = ::dk::Geom_VectorMagnitude(&delta);
        const float distance = static_cast<float>(magnitude);
        const float inv = static_cast<float>(1.0 / magnitude);
        p.orientation = static_cast<int>(::dk::Geom_VectorToAngle(&delta));
        switch (view(p.type).kind) {
        case 0:
            p.unit_x = inv * delta.x;
            p.unit_y = inv * delta.y;
            p.velocity_x = p.speed * p.unit_x;
            p.velocity_y = p.speed * p.unit_y;
            p.distance = distance > view(p.type).travel_limit ? view(p.type).travel_limit : distance;
            break;
        case 1:
            p.velocity_x = static_cast<float>(double(p.speed) * inv * delta.x);
            p.velocity_y = static_cast<float>(double(p.speed) * inv * delta.y);
            p.distance = view(p.type).travel_limit;
            break;
        case 2:
            ::dk::Target_Clear(&p.target);
            ::dk::VORTEX_Create(projectile);
            break;
        case 3: {
            ::dk::Target_Clear(&p.target);
            ::dk::Swave_Construct(projectile);
            const int y = ftol_low_word(p.impact_y);
            const int x = ftol_low_word(p.impact_x);
            trigger_location(93, x, y);
            trigger_message(94);
            if (::dk::UnitId_Valid(&p.owner)) {
                ::dk::Units_SetHitpoints(p.owner.pointer, 0);
            }
            break;
        }
        }
    }
    if (view(p.type).kind == 5 && ::dk::UnitId_Valid(&p.owner)) {
        ::dk::Units_SetHitpoints(p.owner.pointer, 0);
    }
    if (t.animation && ::dk::Anim_IteratorStart(&p.animation, t.animation)) {
        auto* sprite = p.animation.sprite;
        const int angle = p.orientation;
        const auto rotations = ::dk::Sprite_Rotations(sprite);
        const int orientation = (std::max)(0, (std::min)(angle, sub(rotations, 1)));
        const int y = ftol_low_word(p.impact_y);
        const int x = ftol_low_word(p.impact_x);
        p.element = ::dk::Sortdisp_AddElement(sprite, 0, p.team, p.animation.display_frame, orientation, x, y, 6, 0);
        display_visibility(p);
    } else {
        p.element = nullptr;
    }
    if (part && source.element && t.launch_explosion) {
        auto* element = source.element;
        int x, y;
        ::dk::Sortdisp_GetXY(element, &x, &y);
        auto* sprite = Sortdisp_GetSprite(element);
        const int team = ::dk::Sortdisp_GetTeam(element);
        const int frame = ::dk::Sortdisp_GetFrame(element);
        const int orientation = ::dk::Sortdisp_GetOrientation(element);
        EXPLOSION_REF handle{};
        Expl_MakeExplosion(&handle, t.launch_explosion, part, team, frame, orientation, x, y, sprite);
    }
    const int y = ftol_low_word(p.impact_y) / 24;
    const int x = ftol_low_word(p.impact_x) / 24;
    ::dk::IGI_PlayEffectAtLocation(&view(p.type).launch_sound, x, y, -1);
    Weapon_SetupOffenseInfo(projectile);
    projectile->previous = nullptr;
    projectile->next = projectile_head();
    if (projectile_head()) projectile_head()->previous = projectile;
    projectile_head() = projectile;
    return 1;
}

void Weapon_UpdateProjectiles() {
    for (auto* projectile = projectile_head(); projectile;) {
        auto* next = projectile->next;
        Projectile_Update(projectile);
        projectile = next;
    }
}

void Projectile_Update(PROJECTILE* projectile) {
    auto& p = view(projectile);
    if (p.persistent_count) {
        persistent_explode(projectile);
        return;
    }
    if (p.element && !::dk::Anim_IteratorUpdate(&p.animation)) {
        ::dk::Sortdisp_DeleteElement(p.element);
        p.element = nullptr;
    }
    if (::dk::Target_Valid(&p.target)) {
        TARGET_POSITION pos{};
        ::dk::Target_GetPosition(&p.target, &pos);
        p.x = static_cast<float>(pos.x);
        p.y = static_cast<float>(pos.y);
    }
    auto& t = view(p.type);
    const auto sin_cos = &::dk::Geom_SinCos;
    if (t.kind == 0) {
        if (!(p.distance > p.speed)) {
            p.impact_x = static_cast<float>(double(p.unit_x) * p.distance + p.impact_x);
            p.impact_y = static_cast<float>(double(p.unit_y) * p.distance + p.impact_y);
            Projectile_Explode(projectile);
            return;
        }
        p.impact_x += p.velocity_x;
        p.impact_y += p.velocity_y;
        p.distance -= p.speed;
        if (t.field_6C > p.speed) {
            p.speed += t.field_68;
            p.velocity_x = p.speed * p.unit_x;
            p.velocity_y = p.speed * p.unit_y;
        }
    } else if (t.kind == 1) {
        const float dx = p.x - p.impact_x;
        const double dy = double(p.y) - p.impact_y;
        const float squared = static_cast<float>(double(dx) * dx + dy * float(dy));
        const double speed_squared = double(p.speed) * p.speed;
        if (speed_squared >= squared || p.distance < p.speed) {
            float sine, cosine;
            sin_cos(p.orientation, &sine, &cosine);
            const double range = speed_squared >= squared ? std::sqrt(double(squared)) : double(p.distance);
            p.impact_x = static_cast<float>(double(cosine) * range + p.impact_x);
            p.impact_y = static_cast<float>(double(p.impact_y) - double(sine) * range);
            Projectile_Explode(projectile);
            return;
        }
        p.impact_x += p.velocity_x;
        p.impact_y += p.velocity_y;
        p.distance -= p.speed;
        const VECTOR2 delta{p.x - p.impact_x, p.y - p.impact_y};
        if (t.field_6C > p.speed) {
            p.speed += t.field_68;
            if (p.speed > t.field_6C) p.speed = t.field_6C;
        }
        constexpr int mask = 0xFFFFFF;
        constexpr int half_turn = 0x800000;
        const int angle = static_cast<int>(::dk::Geom_VectorToAngle(&delta));
        p.orientation &= mask;
        if (angle != p.orientation) {
            if ((sub(angle, p.orientation) & mask) < half_turn) {
                p.orientation = add(p.orientation, t.field_70);
                if ((sub(angle, p.orientation) & mask) >= half_turn) p.orientation = angle;
            } else {
                p.orientation = sub(p.orientation, t.field_70);
                if ((sub(angle, p.orientation) & mask) < half_turn) p.orientation = angle;
            }
        }
        float sine, cosine;
        sin_cos(p.orientation, &sine, &cosine);
        p.velocity_x = p.speed * cosine;
        p.velocity_y = -p.speed * sine;
    } else if (t.kind == 5) {
        Projectile_Explode(projectile);
        return;
    }
    const auto rotations = &::dk::Sprite_Rotations;
    const auto scale_angle = &::dk::Geom_OrientationScale;
    if (view(p.type).smoke_explosion) {
        const int timer = p.smoke_time;
        p.smoke_time = sub(timer, 1);
        if (timer <= 0) {
            auto* sprite = p.element ? p.animation.sprite : nullptr;
            const int frame = p.element ? p.animation.display_frame : 0;
            const int orientation = scale_angle(p.orientation & 0xFFFFFF, sprite ? rotations(sprite) : 0);
            p.smoke_time = view(p.type).smoke_interval;
            const int y = ftol_low_word(p.impact_y);
            const int x = ftol_low_word(p.impact_x);
            EXPLOSION_REF handle{};
            Expl_MakeExplosion(&handle, p.type->smoke_explosion, nullptr, p.team, frame, orientation, x, y, sprite);
        }
    }
    if (!p.element) return;
    auto* sprite = p.animation.sprite;
    const int frame = p.animation.display_frame;
    const int orientation = scale_angle(p.orientation, rotations(sprite));
    ::dk::Sortdisp_UpdateFrame(p.element, frame);
    Sortdisp_UpdateSprite(p.element, sprite);
    const int y = ftol_low_word(p.impact_y);
    const int x = ftol_low_word(p.impact_x);
    ::dk::Sortdisp_UpdateXY(p.element, x, y);
    ::dk::Sortdisp_UpdateOrientation(p.element, orientation);
    display_visibility(p);
}

void ProjectileId_Clear(PROJECTILE_ID* id) {
    clear_id(id, true);
}

void ProjectileId_Setup(PROJECTILE_ID* id, PROJECTILE* projectile) {
    assert_native(id != nullptr, 0x7E2, original_data::str_005D9D20, original_data::str_005D9D1C);
    id->id = projectile->id;
    id->ptr = projectile;
}

int ProjectileId_Valid(PROJECTILE_ID* id) {
    return validate_id(id, false);
}

PROJECTILE* ProjectileId_Ptr(PROJECTILE_ID* id) {
    validate_id(id, true);
    return id->ptr;
}

int ProjectileId_Id(PROJECTILE_ID* id) {
    validate_id(id, false);
    return id->id;
}

std::int32_t Projectile_GetNextID() { return projectile_serial(); }
void Projectile_SetNextID(std::int32_t id) { projectile_serial() = id; }

int world_sync::WeaponIndex(const WEAPON_TYPE* type) noexcept {
    if (!type) return -1;
    for (int i = 0; i < weapon_count() && i < static_cast<int>(std::size(weapon_types())); ++i)
        if (weapon_types()[i] == type) return i;
    return -1;
}

namespace {

template<class Projectile, class Visit>
void visit_projectile_fields(Projectile& p, Visit visit) {
    visit(p.id);
    visit(p.owner.id);
    visit(p.target.kind);
    visit(p.target.tile_x);
    visit(p.target.tile_y);
    visit(p.team);
    for (auto* f : {&p.distance, &p.impact_x, &p.impact_y, &p.velocity_x, &p.velocity_y,
                    &p.unit_x, &p.unit_y, &p.x, &p.y, &p.speed}) visit(*f);
    visit(p.orientation);
    visit(p.animation.frame);
    visit(p.animation.step);
    visit(p.animation.remaining);
    visit(p.animation.display_frame);
    visit(p.animation.finished);
    visit(p.animation.frame_changed);
    visit(p.animation.type_changed);
    visit(p.animation.loops);
    visit(p.smoke_time);
    visit(p.persistent_count);
    visit(p.persistent_time);
    visit(p.offense.category);
    visit(p.offense.base);
    visit(p.offense.radius);
}

void free_projectile_record(PROJECTILE* projectile) {
    void* allocation = projectile;
    dk_free(&allocation);
}

} // namespace

bool Projectile_WriteArchive(SaveWriter& writer) {
    const auto rejected = [](const PROJECTILE& p, const char* reason) {
        std::fprintf(stderr, "Dark Reign save: projectile %d: %s\n", p.id, reason);
        return false;
    };
    std::unordered_set<int> ids;
    std::vector<const PROJECTILE*> projectiles;
    for (auto* p = projectile_head(); p; p = p->next) {
        if (!ids.insert(p->id).second || p->previous != (projectiles.empty() ? nullptr : projectiles.back()))
            return rejected(*p, "duplicate id or broken list linkage");
        projectiles.push_back(p);
    }
    if (projectiles.size() > UINT32_MAX) return false;
    writer.write_u32(static_cast<std::uint32_t>(projectiles.size()));
    for (const auto* p : projectiles) {
        if (!p->type || p->team < 0 || p->team >= 9) return rejected(*p, "missing weapon type or invalid team");
        visit_projectile_fields(*p, [&]<class T>(T value) {
            if constexpr (std::is_same_v<T, float>) writer.write_f32(value);
            else if constexpr (sizeof(T) == 1) writer.write_u8(value);
            else writer.write_i32(value);
        });
        const auto write_link = [&](const void* address, unsigned tag, const char* field) {
            const auto id = SaveBlock_ReferenceID(address, tag);
            writer.write_u32(id);
            return !address || id != 0 || rejected(*p, field);
        };
        // Entity handles are lazy: a shot can outlive its owner or target.
        // Check registration before dereferencing and do not mutate the live shot.
        const auto entity_ref = [](const auto& handle, unsigned tag) {
            const auto id = SaveBlock_ReferenceID(handle.pointer, tag);
            return id && handle.id != -1 && handle.pointer->id == handle.id ? id : 0U;
        };
        const auto write_target = [&](const auto& handle, unsigned tag) {
            const auto ref = entity_ref(handle, tag);
            writer.write_u32(ref);
            writer.write_i32(ref ? handle.id : -1);
        };
        if (!write_link(p->type, 0x27, "unregistered weapon type")) return false;
        writer.write_u32(entity_ref(p->owner, 0x20));
        if (!write_link(p->element, 0x0B, "unregistered visibility element") ||
            !write_link(p->animation.type, 0x05, "unregistered animation type") ||
            !write_link(p->animation.range, 0x30, "unregistered animation range") ||
            !write_link(p->animation.sprite, 0x2D, "unregistered animation sprite")) return false;
        switch (p->target.kind) {
        case 0:
            break;
        case 1:
            writer.write_i32(p->target.position.x);
            writer.write_i32(p->target.position.y);
            break;
        case 2:
            write_target(p->target.unit, 0x20);
            break;
        case 3:
            write_target(p->target.building, 0x08);
            break;
        default:
            return rejected(*p, "invalid target kind");
        }
    }
    return writer.good();
}

bool Projectile_ReadArchive(SaveReader& reader, ProjectileArchive& archive) {
    constexpr std::size_t base_record_size = (6 + 10 + 1 + 4 + 6 + 6) * 4 + 4;
    const auto count = reader.read_u32();
    if (!reader.good() || count > reader.remaining_bytes() / base_record_size) return false;
    ProjectileArchive decoded;
    std::unordered_set<int> ids;
    decoded.projectiles.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        auto& record = decoded.projectiles.emplace_back();
        auto& p = record.value;
        visit_projectile_fields(p, [&]<class T>(T& value) {
            if constexpr (std::is_same_v<T, float>) value = reader.read_f32();
            else if constexpr (sizeof(T) == 1) value = reader.read_u8();
            else value = reader.read_i32();
        });
        record.type = reader.read_u32();
        record.owner = reader.read_u32();
        record.element = reader.read_u32();
        record.animation = reader.read_u32();
        record.range = reader.read_u32();
        record.sprite = reader.read_u32();
        if (!reader.good() || !record.type || p.team < 0 || p.team >= 9 || !ids.insert(p.id).second)
            return false;
        switch (p.target.kind) {
        case 0:
            break;
        case 1:
            p.target.position = {reader.read_i32(), reader.read_i32()};
            break;
        case 2:
            record.target = reader.read_u32();
            p.target.unit = {nullptr, reader.read_i32()};
            break;
        case 3:
            record.target = reader.read_u32();
            p.target.building = {nullptr, reader.read_i32()};
            break;
        default:
            return false;
        }
    }
    if (!reader.at_end()) return false;
    archive = std::move(decoded);
    return true;
}

bool Projectile_ApplyArchive(const ProjectileArchive& archive) {
    std::vector<std::unique_ptr<PROJECTILE, decltype(&free_projectile_record)>> staged;
    staged.reserve(archive.projectiles.size());
    for (const auto& record : archive.projectiles) {
        auto* p = static_cast<PROJECTILE*>(dk_malloc(sizeof(PROJECTILE)));
        if (!p) return false;
        staged.emplace_back(p, free_projectile_record);
        *p = record.value;
        const auto read_link = []<class T>(T*& field, std::uint32_t id, unsigned type) {
            field = static_cast<T*>(SaveBlock_ResolveReference(id, type));
            return id == 0 || field;
        };
        if (!read_link(p->type, record.type, 0x27) || !p->type ||
            !read_link(p->owner.pointer, record.owner, 0x20) ||
            !read_link(p->element, record.element, 0x0B) ||
            !read_link(p->animation.type, record.animation, 0x05) ||
            !read_link(p->animation.range, record.range, 0x30) ||
            !read_link(p->animation.sprite, record.sprite, 0x2D)) return false;
        if (p->target.kind == 2 && !read_link(p->target.unit.pointer, record.target, 0x20)) return false;
        if (p->target.kind == 3 && !read_link(p->target.building.pointer, record.target, 0x08)) return false;
    }
    while (auto* old = projectile_head()) {
        projectile_head() = old->next;
        free_projectile_record(old);
    }
    PROJECTILE* previous{};
    for (auto& owner : staged) {
        auto* p = owner.release();
        p->next = nullptr;
        p->previous = previous;
        if (previous) previous->next = p;
        else projectile_head() = p;
        previous = p;
    }
    return true;
}

void Save_GetProjectiles() {
    const auto save = &::dk::Save_Block_;
    for (int i = 0; i < weapon_count(); ++i) save(3, weapon_types()[i], 0x27, sizeof(WEAPON_TYPE));
}

} // namespace dk
