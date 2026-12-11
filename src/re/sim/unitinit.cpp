#include "sim/unitinit.h"
#include "ai/ai.h"
#include "sim/build.h"
#include "sim/buildid.h"
#include "core/debug.h"
#include "core/error.h"
#include "sim/iterate.h"
#include "sim/prereq.h"
#include "save/save.h"
#include "core/tlog.h"
#include "sim/unitid.h"
#include "sim/unitlist.h"
#include "sim/unitmisc.h"

#include "core/dk_globals.h"
#include "world/fog.h"
#include "core/geom.h"
#include "core/id.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "sim/parts.h"
#include "world/path.h"
#include "world/pathsrch_queue.h"
#include "render/phaseeff.h"
#include "core/random.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "render/trail.h"

#include <algorithm>
#include <bit>
#include <iterator>

namespace dk {
namespace {

inline auto& unit_init_state() noexcept { return ::dk::g_unit_initialization_state; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }

void require(bool condition, int line, const char* file, const char* expression) {
    if (!condition) {
        ::dk::Debug_Assert(
            line, file, expression);
    }
}

template <typename... Args>
void log(int level, int line, const char* file, const char* format, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(level, format, args...);
}

template <typename... Args>
void error(int level, int line, const char* file, const char* format, Args... args) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(level, format, args...);
}

UNIT*& tile_head(MAPCELL* cell) {
    return cell->unit_head;
}

const char* type_label(const UNIT_TYPE* type) {
    return type->description;
}

void free_type(UNIT_TYPE* type) {
    if (type->menu_sprite) {
        Sprite_Free(type->menu_sprite);
        type->menu_sprite = nullptr;
    }
    if (type->shadow_sprite) {
        Sprite_Free(type->shadow_sprite);
        type->shadow_sprite = nullptr;
    }
}

void flush_pool() {
    while (unit_free()) {
        auto* next = unit_free()->next;
        ::dk::Debug_ReleaseFree(reinterpret_cast<void**>(&unit_free()));
        unit_free() = next;
        --unit_allocated_count();
    }
}

void reset_units() {
    unit_init_state() = 0;
    for (int i = 0; i < unit_type_count(); ++i) free_type(&unit_types()[i]);
    unit_type_count() = 0;
    flush_pool();
    ::dk::Units_InitConstructQueues();
    ::dk::Units_ResetGroupId();
}

UNIT_TYPE* find_type(const char* name) {
    const auto compare = &::_stricmp;
    for (int i = 0; i < unit_type_count(); ++i) {
        auto* type = &unit_types()[i];
        if (!compare(name, type->name)) return type;
    }
    return nullptr;
}

UNIT* allocate_unit() {
    auto* unit = unit_free();
    if (unit) {
        unit_free() = unit->next;
    } else {
        unit = static_cast<UNIT*>(dk_malloc(sizeof(UNIT)));
        if (!unit) {
            error_file() = original_data::str_005E71BC;
            error_line() = 0x12F;
            ::dk::_error(3, original_data::str_005E71E4);
        }
        ++unit_allocated_count();
    }
    *unit = {};
    return unit;
}

void init_at(UNIT* unit, UNIT_TYPE* type, int team, int id, int x, int y) {
    require(x > 0, 0x372, original_data::str_005E738C, original_data::str_005E7384);
    require(y > 0, 0x373, original_data::str_005E73BC, original_data::str_005E73B4);
    require(x < map_width(), 0x374, original_data::str_005E73F4, original_data::str_005E73E4);
    require(y < map_height(), 0x375, original_data::str_005E742C, original_data::str_005E741C);
    require(unit != nullptr, 0x376, original_data::str_005E7458, original_data::str_005E7454);
    Units_NewInit(unit, type, team, id);
    Units_SetUnitPosition(unit, x, y);
    Units_AddToMap(unit);
}

void unlink_unit(UNIT*& head, UNIT* unit) {
    require(unit != nullptr, 0x3F, original_data::str_005E6ED0, original_data::str_005E6ECC);
    require(head != nullptr, 0x40, original_data::str_005E6F00, original_data::str_005E6EF8);
    if (unit->previous) unit->previous->next = unit->next;
    if (unit->next) unit->next->previous = unit->previous;
    if (head == unit) head = unit->next;
    unit->next = nullptr;
    unit->previous = nullptr;
}

void prepend_unit(UNIT*& head, UNIT* unit) {
    require(unit != nullptr, 0x55, original_data::str_005E6F2C, original_data::str_005E6F28);
    unit->previous = nullptr;
    unit->next = head;
    if (head) head->previous = unit;
    head = unit;
}

void get_shadow_frame(const UNIT* unit, const SPRITE* sprite, int* frame, int* orientation) {
    require(unit != nullptr, 0x4A4, original_data::str_005E77D4, original_data::str_005E77D0);
    require(unit->primary_part != nullptr, 0x4A5, original_data::str_005E7808, original_data::str_005E77FC);
    require(sprite != nullptr, 0x4A6, original_data::str_005E7840, original_data::str_005E7830);
    const int frames = Sprite_Frames(sprite);
    *frame = Parts_GetDisplayFrame(unit->primary_part);
    *frame = (std::min)(frames - 1, *frame);
    const int rotations = Sprite_Rotations(sprite);
    *orientation = Geom_OrientationScale(unit->primary_part->angle, rotations);
}

void update_shadow(UNIT* unit) {
    require(unit != nullptr, 0x466, original_data::str_005E75EC, original_data::str_005E75E8);
    if (!unit->element) return;
    require(unit->primary_part != nullptr, 0x46E, original_data::str_005E7620, original_data::str_005E7614);
    require(unit->primary_part->element != nullptr, 0x46F, original_data::str_005E7660, original_data::str_005E7648);
    require(unit->tile_x > 0, 0x470, original_data::str_005E769C, original_data::str_005E7688);
    require(unit->tile_y > 0, 0x471, original_data::str_005E76D8, original_data::str_005E76C4);
    require(unit->tile_x < map_width(), 0x472, original_data::str_005E7718, original_data::str_005E7700);
    require(unit->tile_y < map_height(), 0x473, original_data::str_005E7758, original_data::str_005E7740);
    int offset = 2;
    if (!unit->category) {
        const int altitude = ::dk::Units_GetAltitude(unit);
        const int current = Line_GetElement(unit->tile_x, unit->tile_y, original_data::str_005E7780, 0x478)->height_word & 31;
        const int destination = Line_GetElement(unit->movement_words[5], unit->movement_words[6],
            original_data::str_005E77A8, 0x47F)->height_word & 31;
        const int interpolation = (std::min)(static_cast<int>(unit->interpolation_words[2]), 99);
        offset += (2 * interpolation * (destination - current)) / 100 + 2 * (altitude - destination);
    }
    const auto* sprite = Sortdisp_GetSprite(unit->element);
    int frame{}, orientation{}, xy[2]{};
    get_shadow_frame(unit, sprite, &frame, &orientation);
    Parts_GetDisplayPos(unit->primary_part, xy);
    xy[0] += offset;
    xy[1] += offset / 2;
    Sortdisp_UpdateFrame(unit->element, frame);
    Sortdisp_UpdateOrientation(unit->element, orientation);
    Sortdisp_UpdateXY(unit->element, xy[0], xy[1]);
}

void update_display(UNIT* unit) {
    for (auto* part = unit->primary_part; part; part = part->next) Parts_UpdateDisplayPos(part);
    Units_UpdateShadow(unit);
}

} // namespace

void Units_ClaimTile(UNIT* unit) {
    require(unit != nullptr, 0x65, original_data::str_005E6F58, original_data::str_005E6F54);
    auto& link = unit->tile_link;
    require(!link.previous, 0x66, original_data::str_005E6F94, original_data::str_005E6F80);
    require(!link.next, 0x67, original_data::str_005E6FD0, original_data::str_005E6FBC);
    auto& head = tile_head(Line_GetElement(unit->tile_x, unit->tile_y, original_data::str_005E6FF8, 0x6D));
    UNIT* previous = nullptr;
    auto* next = head;
    while (next && next->map_level < unit->map_level) {
        previous = next;
        next = next->tile_link.next;
    }
    if (next && next->map_level == unit->map_level) {
        log(1, 0x8E, original_data::str_005E7020, original_data::str_005E7048, type_label(unit->type), unit->id,
            unit->tile_x, unit->tile_y, type_label(next->type), next->id);
        return;
    }
    link.next = next;
    link.previous = previous;
    if (previous) previous->tile_link.next = unit;
    else head = unit;
    if (next) next->tile_link.previous = unit;
    Mapgrid_PutUnit(unit, unit->tile_x, unit->tile_y);
    Fog_Sweep(unit);
}

void Units_UnClaimTile(UNIT* unit) {
    require(unit != nullptr, 0x9A, original_data::str_005E7078, original_data::str_005E7074);
    auto& head = tile_head(Line_GetElement(unit->tile_x, unit->tile_y, original_data::str_005E70A0, 0x9D));
    auto* current = head;
    while (current && current->map_level < unit->map_level) current = current->tile_link.next;
    if (current == unit) {
        auto& link = unit->tile_link;
        if (link.previous) link.previous->tile_link.next = link.next;
        else head = link.next;
        if (link.next) link.next->tile_link.previous = link.previous;
        link = {};
        Fog_UnSweep(unit);
        Mapgrid_RemoveUnit(unit, unit->tile_x, unit->tile_y);
    } else if (current && current->map_level == unit->map_level) {
        log(1, 0xBC, original_data::str_005E70C8, original_data::str_005E70F0, type_label(unit->type), unit->id,
            unit->tile_x, unit->tile_y, type_label(current->type), current->id);
    } else {
        log(1, 0xC6, original_data::str_005E7120, original_data::str_005E7148, type_label(unit->type), unit->id,
            unit->tile_x, unit->tile_y);
    }
}

void Units_DisplayHide(UNIT* unit) {
    for (auto* part = unit->primary_part; part; part = part->next) Parts_DisplayHide(part);
    if (unit->element) Sortdisp_TurnOff(unit->element);
}

void Units_DisplayShow(UNIT* unit) {
    for (auto* part = unit->primary_part; part; part = part->next) Parts_DisplayShow(part);
    if (unit->element) Sortdisp_TurnOn(unit->element);
}

void Units_FreeUnitType(UNIT_TYPE* type) {
    free_type(type);
}

void Units_FlushAvailList() {
    flush_pool();
}

void Units_Init() {
    reset_units();
}

void Units_Close() {
    ITERATOR iterator{};
    ::dk::Iterate_UnitInitAll(&iterator);
    const auto next = &::dk::Iterate_UnitNext;
    while (auto* unit = next(&iterator)) Units_ActuallyDelete(unit, 1);
    reset_units();
    if (unit_allocated_count()) log(4, 0x17C, original_data::str_005E7218, original_data::str_005E7240, unit_allocated_count());
}

void Units_InitType(UNIT_TYPE* type) {
    require(type != nullptr, 0x187, original_data::str_005E7258, original_data::str_005E7254);
    type->name[0] = type->description[0] = type->menu_filename[0] =
        type->shadow_filename[0] = type->effects_name[0] = '\0';
    type->menu_sprite = nullptr;
    type->shadow_sprite = nullptr;
    type->damage_inset = 0;
    type->map_level = 1;
    type->defense = -1;
    type->max_hp = 50;
    type->sight = 5;
    type->movement_effects = nullptr;
    type->default_category = 3;
    type->tick_interval = 20;
    type->steal_time = 200;
    type->material_cost = type->production_time = 100;
    type->mass = 5;
    type->speed = 10;
    type->hold_slots = 0;
    type->hold_mass = 2;
    type->default_attack_mode = type->select_sound_count = type->response_sound_count = 0;
    type->construct_message = type->charged_message = nullptr;
    type->command_point_load = type->transport_count = 0;
    for (auto& transport : type->resource_transport) transport[0] = 0;
    type->flags &= 0x2E004200U;
    type->special_flags &= ~1U;
    type->los_mask_required = type->ally_los_mask_required = type->los_mask_duration = 0;
    type->control_mask_required = type->ally_control_mask_required = type->control_mask_duration = 0;
    type->ally_control_mask_taken = type->neutral_control_mask_taken = type->enemy_control_mask_taken = 0;
    type->retraining_time = type->provoked_behavior = type->provoked_radius = 0;
    for (auto& priority : type->wander_priorities) priority = 0;
    type->influence_mask = type->influence_range = type->group_interval = 0;
    for (auto& setting : type->tactical_ai) setting = -1;
    type->emp_radius = type->emp_ticks = type->emp_power = type->emp_cooldown = type->emp_animation = 0;
    type->terraform_radius = type->terraform_texture = type->terraform_anim = 0;
    type->emp_explosion = type->terraform_explosion = nullptr;
    type->self_heal_interval = 0;
    type->self_heal_amount = 0.0F;
    type->decoy_mode = type->decoy_duration = 0;
    type->decoy_type = nullptr;
    type->spike_arm_ticks = type->spike_animation = type->spike_cooldown = type->spike_duration = 0;
    type->spy_min_delay = type->spy_max_delay = type->spy_cooldown = 0;
    type->weapon_charge_time = type->crush_strength = type->crush_resistance = 0;
    type->special_weapon = nullptr;
    Sound_ClearEffect(&type->emp_sound);
    Sound_ClearEffect(&type->terraform_sound);
    Sound_ClearEffect(&type->crush_sound);
    type->load_angle = type->unload_angle = -1;
    type->load_animation = type->unload_animation = 0;
    type->side = 0;
    type->part_count = 0;
    type->prerequisite_id = type->makers[0] = type->prerequisites[0] = type->equivalence_id = 0;
    type->tech_level = 0;
}

UNIT_TYPE* Units_NewType() {
    const int index = unit_type_count();
    if (index >= 200) {
        log(1, 0xF2, original_data::str_005E7174, original_data::str_005E719C, index);
        return nullptr;
    }
    auto* type = &unit_types()[index];
    *type = {};
    type->index = index;
    unit_type_count() = index + 1;
    Units_InitType(type);
    return type;
}

UNIT_TYPE* Units_FindType(const char* name) {
    return find_type(name);
}

UNIT* Units_New(UNIT_TYPE* type, int team, int id) {
    auto* unit = allocate_unit();
    Units_NewInit(unit, type, team, id);
    return unit;
}

void Units_NewInit(UNIT* unit, UNIT_TYPE* type, int team, int id) {
    require(unit != nullptr, 0x256, original_data::str_005E7284, original_data::str_005E7280);
    require(type != nullptr, 0x257, original_data::str_005E72B0, original_data::str_005E72AC);
    require(team >= 0 && team < 9, 0x258, original_data::str_005E72FC, original_data::str_005E72D8);
    unit->type = type;
    unit->next = unit->previous = nullptr;
    unit->grid_link = {};
    unit->tile_link = {};
    unit->id = id == -1 ? Id_New() : Id_Claim(id);
    unit->category = type->default_category;
    unit->map_level = ::dk::Units_GetMapLevel(unit->category);
    unit->team = static_cast<std::uint8_t>(team);
    unit->idle_delay = 0;
    unit->flags = (unit->flags & ~0x1FU) | ((type->flags >> 12) & 4);
    unit->activity_words[0] = type->group_interval;
    std::ranges::fill(unit->influence_links, MAPGRID_UNIT_LINK{});
    unit->flags = (unit->flags & ~0x1C0U) |
        ((type->flags & 0x80000) ? 0U : 0x80U) |
        ((type->flags & 0x40000) ? 0U : 0x40U) |
        ((type->flags & 0x200000) ? 0U : 0x100U);
    for (auto& word : std::span(unit->activity_words).subspan(1)) word = 0;
    unit->activity_words[4] = 9;
    BuildId_Clear(&unit->pending_building);
    unit->last_hit = 0;
    unit->combat_state = 0;
    unit->flags &= ~0x200U;
    if (type->flags & 0x40000000U) Units_ResetIdleDelay(unit);
    std::ranges::fill(unit->known_team, unit->team);
    std::ranges::fill(unit->visibility, 0);
    std::ranges::fill(unit->visible, 0);
    std::ranges::fill(unit->detection_state, 0);
    Trail_InitTrailPtr(&unit->local_trail);
    unit->current_order = {};
    unit->next_order = {};
    auto& owner = teams()[team];
    const int defaults[] = {owner.tenacity, owner.autonomy, owner.self_preservation};
    const int configured[] = {type->tactical_ai[0], type->tactical_ai[2], type->tactical_ai[1]};
    for (int i = 0; i < 3; ++i) {
        unit->behavior[i] = unit->default_behavior[i] =
            static_cast<unsigned>(configured[i] == -1 ? defaults[i] : configured[i]);
    }
    unit->hp = type->max_hp;
    unit->package = nullptr;
    unit->health_state[0] = unit->health_state[2] = 0;
    unit->alternate_type = nullptr;
    unit->action_state[0] = unit->action_state[3] = unit->action_state[7] = 0;
    unit->spy_cooldown = unit->control_cooldown = 0;
    unit->flags &= ~0x20U;
    unit->health_state[1] = type->decoy_duration;
    BuildId_Clear(&unit->home_building);
    unit->tile_x = unit->tile_y = unit->pixel_x = unit->pixel_y = -1;
    Seemap_Get(&unit->sight_map);
    Units_ListInit(&unit->targets);
    BuildId_Clear(&unit->pickup_building);
    BuildId_Clear(&unit->service_building);
    for (auto& assigned : unit->assigned_units) UnitId_Clear(&assigned);
    unit->movement_order = 0;
    unit->deferred_order = {};
    Path_New(&unit->path);
    unit->movement_words[0] = 0;
    unit->movement_words[1] = unit->movement_words[5] = unit->tile_x;
    unit->movement_words[2] = unit->movement_words[6] = unit->tile_y;
    std::ranges::fill(unit->interpolation_words, 0);
    unit->position_samples = nullptr;
    unit->movement_deadline = 0;
    unit->path_ready = 0;
    unit->squad = nullptr;
    unit->resource_words[0] = 0;
    std::ranges::fill(unit->group_flags, 0);
    unit->primary_part = nullptr;
    PART* previous = nullptr;
    for (int i = 0; i < type->part_count; ++i) {
        previous = Parts_New(type->part_types[i], unit, previous, 0, team);
        if (!i) unit->primary_part = previous;
    }
    unit->element = nullptr;
    if (auto* shadow = unit->type->shadow_sprite) {
        int frame{}, orientation{};
        get_shadow_frame(unit, shadow, &frame, &orientation);
        unit->element = Sortdisp_AddElement(shadow, nullptr, team, frame, orientation,
            unit->pixel_x, unit->pixel_y, 1, 0);
        Sortdisp_UpdateTeam(unit->element, 0x30);
        Sortdisp_UpdateRenderType(unit->element, 2);
    }
    require(unit->primary_part != nullptr, 0x32D, original_data::str_005E7330, original_data::str_005E7324);
    prepend_unit(owner.unit_head, unit);
    ++owner.unit_count;
    ::dk::count_owned_unit(team);
    unit_init_state() += static_cast<unsigned>(unit->hp);
}

void Units_NewKeepPtr(UNIT* unit, UNIT_TYPE* type, int team, int id) {
    require(unit != nullptr, 0x361, original_data::str_005E735C, original_data::str_005E7358);
    Units_NewInit(unit, type, team, id);
}

void Units_NewAtKeepPtr(UNIT* unit, UNIT_TYPE* type, int team, int id, int x, int y) {
    init_at(unit, type, team, id, x, y);
}

UNIT* Units_NewAt(UNIT_TYPE* type, int team, int id, int x, int y) {
    require(x > 0, 0x38F, original_data::str_005E7488, original_data::str_005E7480);
    require(y > 0, 0x390, original_data::str_005E74B8, original_data::str_005E74B0);
    require(x < map_width(), 0x391, original_data::str_005E74F0, original_data::str_005E74E0);
    require(y < map_height(), 0x392, original_data::str_005E7528, original_data::str_005E7518);
    auto* unit = allocate_unit();
    init_at(unit, type, team, id, x, y);
    return unit;
}

int Units_CanCreateNewAt(const UNIT_TYPE* type, int x, int y) {
    require(type != nullptr, 0x3A4, original_data::str_005E7554, original_data::str_005E7550);
    if (!Map_ValidLocation(x, y)) return 0;
    return ::dk::Units_UnitAtMapLevel(type->map_level, x, y) == nullptr;
}

void Units_Delete(UNIT* unit) {
    Units_ActuallyDelete(unit, 1);
}

void Units_DeleteKeepPtr(UNIT* unit) {
    Units_ActuallyDelete(unit, 0);
}

void Units_ActuallyDelete(UNIT* unit, int recycle) {
    require(unit != nullptr, 0x3BB, original_data::str_005E7580, original_data::str_005E757C);
    if (unit->flags & 8U) PhaseEff_Delete(unit->id);
    if (unit->flags & 2U) {
        Units_RemoveFromMap(unit);
    } else if (unit->current_order.kind == 4) {
        auto* building = BuildId_Ptr(&unit->current_order.data.spy.building);
        if (building) {
            UnitId_Clear(&building->team_units[unit->team]);
            building->scan_words[1] &= ~0xFFU;
            const auto spy_effect = building->type->spy_effect;
            const auto owner = building->team;
            if (spy_effect == 2) Team_DecSeeResource(unit->team, owner);
            if (spy_effect == 1) {
                --teams()[unit->team].shared_vision[owner];
                Units_UpdateRelationRelatedInformationForTeam(owner);
                Build_UpdateRelationRelatedInformationForTeam(owner);
            }
        }
    }
    unlink_unit(teams()[unit->team].unit_head, unit);
    ::dk::Units_HoldDeleteAll(unit);
    if (auto* trail = unit->local_trail) {
        Trail_ClearTrail(trail);
        ::dk::Debug_ReleaseFree(reinterpret_cast<void**>(&unit->local_trail));
    }
    Path_Clear(&unit->path);
    Pathsrch_DeleteUnitFromQueue(unit);
    if (auto* extra = unit->package) {
        if (extra->retained_unit) Units_ActuallyDelete(extra->retained_unit, 1);
        ::dk::Debug_ReleaseFree(reinterpret_cast<void**>(&unit->package));
    }
    Seemap_Unget(&unit->sight_map);
    ::dk::AI_UnitRemove(unit);
    --teams()[unit->team].unit_count;
    auto* part = unit->primary_part;
    while (part) {
        auto* next = part->next;
        Parts_Delete(part);
        part = next;
    }
    if (recycle) {
        require(unit != nullptr, 0x140, original_data::str_005E71F0, original_data::str_005E71EC);
        unit->id = -1;
        unit->next = unit_free();
        unit_free() = unit;
    }
}

void Units_ResetIdleDelay(UNIT* unit) {
    const auto& type = *unit->type;
    const auto minimum = type.idle_delay_min;
    unit->idle_delay = Random_Sync(type.idle_delay_max - minimum + 1U) + minimum;
}

UNIT_TYPE* Units_SymToTypePtr(const char* name) {
    return find_type(name);
}

UNIT_TYPE* Units_GetTypePtr(int index) {
    require(index >= 0 && index < unit_type_count(), 0x455, original_data::str_005E75C0, original_data::str_005E75A8);
    return &unit_types()[index];
}

int Units_UnitTypeCount() {
    return unit_type_count();
}

void Units_UpdateShadow(UNIT* unit) {
    update_shadow(unit);
}

void Units_GetShadowFrameAndOrientation(const UNIT* unit, const SPRITE* sprite,
    int* frame, int* orientation) {
    get_shadow_frame(unit, sprite, frame, orientation);
}

void Units_SetUnitPosition(UNIT* unit, int x, int y) {
    require(unit != nullptr, 0x4B9, original_data::str_005E786C, original_data::str_005E7868);
    require(x > 0, 0x4BA, original_data::str_005E7898, original_data::str_005E7894);
    require(x < map_width(), 0x4BB, original_data::str_005E78CC, original_data::str_005E78C0);
    require(y > 0, 0x4BC, original_data::str_005E78F8, original_data::str_005E78F4);
    require(y < map_height(), 0x4BD, original_data::str_005E792C, original_data::str_005E7920);
    unit->tile_x = x;
    unit->movement_words[5] = x;
    unit->interpolation_words[2] = 0;
    unit->tile_y = y;
    unit->movement_words[6] = y;
    unit->pixel_x = std::bit_cast<int>(static_cast<unsigned>(x) * 24U);
    unit->pixel_y = std::bit_cast<int>(static_cast<unsigned>(y) * 24U);
    update_display(unit);
}

void Units_UpdateDisplay(UNIT* unit) {
    update_display(unit);
}

void Units_AddToMap(UNIT* unit) {
    require(unit != nullptr, 0x4E5, original_data::str_005E7958, original_data::str_005E7954);
    require(unit->team < 9, 0x4E6, original_data::str_005E79A4, original_data::str_005E7980);
    require(unit->category >= 0 && unit->category < 5, 0x4E7, original_data::str_005E79F8, original_data::str_005E79CC);
    require(!(unit->flags & 2), 0x4E8, original_data::str_005E7A2C, original_data::str_005E7A20);
    ::dk::PREREQ_Add(
        unit->type->prerequisite_id, unit->team);
    unlink_unit(teams()[unit->team].unit_head, unit);
    prepend_unit(teams()[unit->team].unit_heads_by_category[unit->category], unit);
    Units_ClaimTile(unit);
    unit->flags |= 2;
    Units_DisplayShow(unit);
    ::dk::Units_UpdateRenderInfo(unit);
    ::dk::Units_UpdateDisplayLayer(unit);
}

void Units_RemoveFromMap(UNIT* unit) {
    require(unit != nullptr, 0x509, original_data::str_005E7A58, original_data::str_005E7A54);
    require(unit->team < 9, 0x50A, original_data::str_005E7AA4, original_data::str_005E7A80);
    require(unit->category >= 0 && unit->category < 5, 0x50B, original_data::str_005E7AF8, original_data::str_005E7ACC);
    require(unit->flags & 2, 0x50C, original_data::str_005E7B2C, original_data::str_005E7B20);
    unit->flags &= ~2U;
    ::dk::PREREQ_Remove(
        unit->type->prerequisite_id, unit->team);
    Units_DisplayHide(unit);
    Units_UnClaimTile(unit);
    unlink_unit(teams()[unit->team].unit_heads_by_category[unit->category], unit);
    prepend_unit(teams()[unit->team].unit_head, unit);
}

void Units_SetUnitToTeam(UNIT* unit, int team) {
    require(unit != nullptr, 0x52C, original_data::str_005E7B58, original_data::str_005E7B54);
    require(!(unit->flags & 2), 0x52D, original_data::str_005E7B8C, original_data::str_005E7B80);
    unlink_unit(teams()[unit->team].unit_head, unit);
    for (auto* part = unit->primary_part; part; part = part->next) {
        part->element->flags = (part->element->flags & ~0x3FU) | (static_cast<unsigned>(team) & 0x3FU);
    }
    unit->team = static_cast<std::uint8_t>(team);
    std::ranges::fill(unit->known_team, unit->team);
    prepend_unit(teams()[unit->team].unit_head, unit);
}

int Units_IsValidType(const UNIT_TYPE* type) {
    require(type != nullptr, 0x549, original_data::str_005E7BB8, original_data::str_005E7BB4);
    const char* name = type->name;
    if (!*name) {
        log(1, 0x54D, original_data::str_005E7BE0, original_data::str_005E7C08);
        return 0;
    }
    const auto check = [name](bool passed, int line, const char* file, const char* format) {
        if (!passed) log(1, line, file, format, name);
        return passed;
    };
    return check(type->description[0] != 0, 0x553, original_data::str_005E7C28, original_data::str_005E7C50) &&
        check(type->menu_filename[0] != 0, 0x559, original_data::str_005E7C68, original_data::str_005E7C90) &&
        check(type->menu_sprite != nullptr, 0x55F, original_data::str_005E7CA4, original_data::str_005E7CCC) &&
        check(type->effects_name[0] != 0, 0x565, original_data::str_005E7CE4, original_data::str_005E7D0C) &&
        check(type->movement_effects != nullptr, 0x56B, original_data::str_005E7D28, original_data::str_005E7D50) &&
        check(type->defense != -1, 0x571, original_data::str_005E7D68, original_data::str_005E7D90) &&
        check(type->part_count != 0, 0x577, original_data::str_005E7DA8, original_data::str_005E7DD0) &&
        check(type->prerequisite_id != 0, 0x57D, original_data::str_005E7DE4, original_data::str_005E7E0C) &&
        check(!(type->flags & 8) || (type->flags & 0x400), 0x583, original_data::str_005E7E20, original_data::str_005E7E48) &&
        check(!(type->flags & 4) || (type->flags & 0x400), 0x589, original_data::str_005E7E70, original_data::str_005E7E98);
}

void Units_PostScenarioLoadProcessing() {
    const auto building_type = &::dk::Build_SymbolToType;
    for (int index = 0; index < unit_type_count(); ++index) {
        auto* type = &unit_types()[index];
        const auto set_capability = [type](unsigned flag, int (* check)(const PART_TYPE*)) {
            bool enabled = false;
            for (int i = 0; i < type->part_count; ++i) {
                if (check(type->part_types[i])) {
                    enabled = true;
                    break;
                }
            }
            type->flags = (type->flags & ~flag) | (enabled ? flag : 0U);
        };
        set_capability(0x2000000U, Parts_CanTypeSelfDestruct);
        set_capability(0x4000000U, Parts_CanTypeHeal);
        set_capability(0x8000000U, Parts_CanTypeFireIndirect);
        if (type->flags & 0x20000000U) {
            type->phase_prerequisite = building_type(type->phase_building_name);
            if (!type->phase_prerequisite) log(1, 0x5D7, original_data::str_005E7EC0, original_data::str_005E7EE8,
                                              type->phase_building_name, type->name);
        }
        if (type->decoy_mode == 1) {
            const auto* name = type->decoy_name;
            auto* other = find_type(name);
            if (!other) error(4, 0x5E1, original_data::str_005E7F18, original_data::str_005E7F40, name);
            if (other->decoy_mode == 2) error(4, 0x5E5, original_data::str_005E7F64, original_data::str_005E7F8C, name);
            if (other->decoy_mode == 1) error(4, 0x5E9, original_data::str_005E7FB0, original_data::str_005E7FD8, name);
            type->decoy_type = other;
            other->decoy_mode = 2;
            other->decoy_type = type;
        }
        if (type->flags & 1U) {
            const auto* name = type->grab_name;
            auto* other = find_type(name);
            type->grab_type = other;
            if (!other) error(4, 0x5F5, original_data::str_005E8010, original_data::str_005E8038, name);
        }
        if (type->flags & 0x2000U) {
            const auto* name = type->alternate_name;
            auto* other = find_type(name);
            type->alternate_type = other;
            if (!other) error(4, 0x5FC, original_data::str_005E8060, original_data::str_005E8088, name);
        }
        if (type->flags & 0x8000U) {
            const auto* name = type->veteran_name;
            auto* other = find_type(name);
            type->veteran_type = other;
            if (!other) error(4, 0x603, original_data::str_005E80B0, original_data::str_005E80D8, name);
        }
        for (int i = 0; i < type->transport_count; ++i) {
            auto& route = type->transport_routes[i];
            const auto* first = building_type(route.source);
            const auto* second = building_type(route.destination);
            route.source_type = first ? first->index : -1;
            route.destination_type = second ? second->index : -1;
        }
    }
}

void Save_GetUnits() {
    auto save = &::dk::Save_Block_;
    save(1, &unit_allocated_count(), 3, 4);
    for (int i = 0; i < unit_type_count(); ++i) {
        save(3, &unit_types()[i], 0x24, sizeof(UNIT_TYPE));
    }
}

} // namespace dk
