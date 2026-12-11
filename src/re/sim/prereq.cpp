#include "sim/prereq.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/error.h"
#include "core/tlog.h"

#include "core/dk_globals.h"
#include "sim/iterate.h"
#include "sim/unitinit.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace dk {

struct PrerequisiteEquivalent {
    PrereqId id;
    std::uint16_t side;
    PrerequisiteEquivalent* next;
};
using Equivalent = PrerequisiteEquivalent;

struct PrerequisiteRecord {
    std::uint8_t kind;
    void* type;
    std::uint8_t side;
    PrereqId* direct;
    PrereqId* all;
    PrereqId* makers;
    Equivalent* equivalents;
    int counts[9];
    std::uint8_t prerequisites[9], can_make[9], plans[9], stolen[9];
};
using Record = PrerequisiteRecord;

namespace {

auto& records() noexcept { return prerequisite_records; }
int record_count_storage{};
inline auto& record_count() noexcept { return record_count_storage; }
Equivalent** equivalent_lists_storage{};
inline auto& equivalent_lists() noexcept { return equivalent_lists_storage; }
int equivalent_count_storage{};
inline auto& equivalent_count() noexcept { return equivalent_count_storage; }
std::uint8_t initialized_storage{};
inline auto& initialized() noexcept { return initialized_storage; }
inline int& visible_team() noexcept { return ::dk::g_viewing_team; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }
int* id_map_storage{};
inline auto& id_map() noexcept { return id_map_storage; }
int* group_map_storage{};
inline auto& group_map() noexcept { return group_map_storage; }
int first_building_id_storage{};
inline auto& first_building_id() noexcept { return first_building_id_storage; }
PrereqId* closure_cursor_storage{};
inline auto& closure_cursor() noexcept { return closure_cursor_storage; }
PrereqId* closure_buffer_storage{};
inline auto& closure_buffer() noexcept { return closure_buffer_storage; }
inline auto& building_type_count() noexcept { return ::dk::g_building_type_count; }
auto* building_types() noexcept { return building_definitions; }
inline auto& tech_level() noexcept { return ::dk::g_game_tech_level; }



void require(bool condition, int line, const char* file, const char* expression) {
    if (!condition) ::dk::Debug_Assert(
        line, file, expression);
}

int team_side(int team) {
    return teams()[team].side;
}

bool valid(PrereqId id) { return id && id < record_count(); }

template<class T> void release(T*& address) {
    void* allocation = address;
    dk_free(&allocation);
    address = static_cast<T*>(allocation);
}

int add(int lhs, int rhs) {
    return std::bit_cast<int>(static_cast<unsigned>(lhs) + static_cast<unsigned>(rhs));
}

bool have_equivalent(PrereqId id, std::uint8_t team) {
    if (records()[id].counts[team] > 0) return true;
    for (auto* node = records()[id].equivalents; node; node = node->next)
        if (records()[node->id].counts[team] > 0) return true;
    return false;
}

bool test_equivalent(PrereqId id, PrereqId other) {
    if (id == other) return true;
    for (auto* node = records()[id].equivalents; node; node = node->next)
        if (node->id == other) return true;
    return false;
}

BUILDING_TYPE* building_type(PrereqId id) {
    require(valid(id), 0x542, original_data::str_005FA82C, original_data::str_005FA818);
    require(records()[id].kind == 1, 0x56D, original_data::str_005FA8A0, original_data::str_005FA888);
    return static_cast<BUILDING_TYPE*>(records()[id].type);
}

UNIT_TYPE* unit_type(PrereqId id) {
    require(valid(id), 0x551, original_data::str_005FA864, original_data::str_005FA850);
    require(records()[id].kind == 0, 0x57B, original_data::str_005FA8D8, original_data::str_005FA8C4);
    return static_cast<UNIT_TYPE*>(records()[id].type);
}

[[maybe_unused]] void* checked_type(PrereqId id) {
    require(valid(id), 0x542, original_data::str_005FA82C, original_data::str_005FA818);
    if (records()[id].kind == 1) return building_type(id);
    return unit_type(id);
}

const char* display_name(PrereqId id) {
    require(id != 0, 0x508, original_data::str_005FA7F4, original_data::str_005FA7EC);
    const auto& row = records()[id];
    if (row.kind == 0) return static_cast<const UNIT_TYPE*>(row.type)->description;
    return static_cast<const BUILDING_TYPE*>(row.type)->description;
}

void change_count(PrereqId id, std::uint8_t team, int delta) {
    if (!initialized()) return;
    bool changed = false;
    const auto increment = [&](PrereqId member) {
        auto& count = records()[member].counts[team];
        count = add(count, delta);
        if (count == (delta > 0 ? 1 : 0)) changed = true;
    };
    if (records()[id].kind == 1) {
        for (auto* type = building_type(id)->upgrade_base; type; type = type->upgrade_base)
            increment(type->prerequisite_id);
    }
    increment(id);
    if (changed) PREREQ_Update(team);
}

void search(PrereqId id, PrereqId** output) {
    for (auto* required = records()[id].direct; *required; ++required) search(*required, output);
    *(*output)++ = id;
}

template<class T> T* allocate_zero(unsigned count) {
    return static_cast<T*>(dk_calloc(count, sizeof(T)));
}

void assign_id(PrereqId& id, PrereqId& group, const char* identifier, bool building) {
    if (id_map()[id]) {
        error_file() = building ? original_data::str_005FA740 : original_data::str_005FA6F0;
        error_line() = building ? 0xB4 : 0x92;
        ::dk::_error(
            4, building ? original_data::str_005FA764 : original_data::str_005FA714, id, identifier);
    }
    if (group) {
        auto& mapped = group_map()[group];
        if (!mapped) mapped = equivalent_count()++;
        group = static_cast<PrereqId>(mapped);
    }
    id_map()[id] = record_count();
    id = static_cast<PrereqId>(record_count()++);
}

void add_equivalent(PrereqId group, PrereqId id, std::uint16_t side) {
    if (!group) return;
    auto* node = static_cast<Equivalent*>(dk_malloc(sizeof(Equivalent)));
    *node = {id, side, equivalent_lists()[group]};
    equivalent_lists()[group] = node;
}

PrereqId* remap(PrereqId (&ids)[8]) {
    auto* list = allocate_zero<PrereqId>(9);
    for (int i = 0; i < 8; ++i) list[i] = ids[i] = static_cast<PrereqId>(id_map()[ids[i]]);
    return list;
}

int building_side(const BUILDING_TYPE* type) {
    return std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(type->placement >> 8));
}

} // namespace

void PREREQ_Log(PrereqId id) {
    trace_file() = original_data::str_005FA670;
    trace_line() = 0x4E;
    const auto& row = records()[id];
    const int team = visible_team();
    ::dk::tlog(0x1000, original_data::str_005FA694,
        id, row.counts[team], row.side, row.prerequisites[team], row.can_make[team], row.plans[team],
        row.direct[0], row.direct[1], row.direct[2], row.direct[3],
        row.makers[0], row.makers[1], row.makers[2], row.makers[3]);
}

std::size_t PREREQ_PermissionRowCount() {
    return static_cast<std::size_t>(Units_UnitTypeCount() + building_type_count() + 1);
}

void PREREQ_CapturePermissions(std::span<PrereqPermissionState> rows) {
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& source = records()[i];
        auto& dest = rows[i];
        std::ranges::copy(source.prerequisites, dest.prerequisites);
        std::ranges::copy(source.can_make, dest.can_make);
        std::ranges::copy(source.plans, dest.plans);
        std::ranges::copy(source.stolen, dest.stolen);
    }
}

void PREREQ_ApplyPermissions(std::span<const PrereqPermissionState> rows) {
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& source = rows[i];
        auto& dest = records()[i];
        std::ranges::copy(source.prerequisites, dest.prerequisites);
        std::ranges::copy(source.can_make, dest.can_make);
        std::ranges::copy(source.plans, dest.plans);
        std::ranges::copy(source.stolen, dest.stolen);
    }
}

void PREREQ_Init() {
    records() = allocate_zero<Record>(Units_UnitTypeCount() + building_type_count() + 1);
    id_map() = allocate_zero<int>(0x10000);
    group_map() = allocate_zero<int>(0x10000);
    record_count() = equivalent_count() = 1;
    for (int i = 0; i < Units_UnitTypeCount(); ++i) {
        auto* type = Units_GetTypePtr(i);
        assign_id(type->prerequisite_id, type->equivalence_id, type->name, false);
    }
    first_building_id() = record_count();
    for (int i = 0; i < building_type_count(); ++i) {
        auto* type = &building_types()[i];
        assign_id(type->prerequisite_id, type->equivalence_id, type->name, true);
    }
    release(group_map());
    equivalent_lists() = allocate_zero<Equivalent*>(equivalent_count());
    for (int i = 0; i < Units_UnitTypeCount(); ++i) {
        auto* type = Units_GetTypePtr(i);
        add_equivalent(type->equivalence_id, type->prerequisite_id, type->side);
    }
    for (int i = 0; i < building_type_count(); ++i) {
        auto* type = &building_types()[i];
        add_equivalent(type->equivalence_id, type->prerequisite_id, static_cast<std::uint16_t>(building_side(type)));
    }
    for (int i = 0; i < Units_UnitTypeCount(); ++i) {
        auto* type = Units_GetTypePtr(i);
        auto& row = records()[type->prerequisite_id];
        row.kind = 0;
        row.type = type;
        row.side = type->side;
        row.equivalents = equivalent_lists()[type->equivalence_id];
        row.direct = remap(type->prerequisites);
        row.makers = remap(type->makers);
        for (int team = 0; team < 9; ++team) {
            row.counts[team] = 0;
            row.can_make[team] = row.stolen[team] = 0;
            row.plans[team] = type->tech_level <= tech_level() && row.side == team_side(team) && *row.makers;
        }
    }
    for (int i = 0; i < building_type_count(); ++i) {
        auto* type = &building_types()[i];
        auto& source = *type;
        auto& row = records()[source.prerequisite_id];
        row.kind = 1;
        row.type = type;
        const int side = building_side(type);
        row.side = static_cast<std::uint8_t>(side);
        row.equivalents = equivalent_lists()[source.equivalence_id];
        row.direct = remap(source.prerequisites);
        row.makers = remap(source.makers);
        for (int team = 0; team < 9; ++team) {
            row.counts[team] = 0;
            row.can_make[team] = row.stolen[team] = 0;
            row.plans[team] = source.tech_level <= tech_level() && (side == team_side(team) || side == -1) &&
                (*row.makers || type->upgrade_base);
        }
    }
    release(id_map());
    for (int i = 1; i < record_count(); ++i) {
        for (auto* maker = records()[i].makers; *maker; ++maker) {
            auto& row = records()[*maker];
            if (!row.kind) static_cast<UNIT_TYPE*>(row.type)->flags |= 0x100U;
        }
    }
    closure_buffer() = allocate_zero<PrereqId>(Units_UnitTypeCount() + building_type_count() + 1);
    for (int i = 1; i < record_count(); ++i) {
        closure_cursor() = closure_buffer();
        for (auto* id = records()[i].direct; *id; ++id) search(*id, &closure_cursor());
        *closure_cursor()++ = 0;
        PREREQ_PruneDuplicates(closure_buffer());
        closure_cursor() = closure_buffer();
        while (*closure_cursor()) ++closure_cursor();
        const auto count = static_cast<unsigned>(closure_cursor() - closure_buffer() + 1);
        records()[i].all = allocate_zero<PrereqId>(count);
        std::memcpy(records()[i].all, closure_buffer(), count * sizeof(PrereqId));
    }
    release(closure_buffer());
    initialized() = 1;
    ITERATOR iterator{};
    Iterate_UnitInitAll(&iterator);
    while (auto* unit = Iterate_UnitNext(&iterator)) change_count(unit->type->prerequisite_id, unit->team, 1);
    Iterate_BuildInit(&iterator, 0, 7);
    while (auto* building = Iterate_BuildNext(&iterator))
        change_count(building->type->prerequisite_id, static_cast<std::uint8_t>(building->team), 1);
}

void PREREQ_Done() {
    if (!initialized()) return;
    for (int id = 1; id < record_count(); ++id) {
        release(records()[id].direct);
        release(records()[id].all);
        release(records()[id].makers);
    }
    for (int i = 0; i < equivalent_count(); ++i) {
        for (auto* node = equivalent_lists()[i]; node;) {
            auto* next = node->next;
            release(node);
            node = next;
        }
    }
    release(equivalent_lists());
    release(records());
    initialized() = 0;
}

PrereqId* PREREQ_GetPrereqs(PrereqId id) {
    return records()[id].direct;
}

PrereqId* PREREQ_GetAllPrereqs(PrereqId id) {
    return records()[id].all;
}

PrereqId* PREREQ_GetMakers(PrereqId id) {
    return records()[id].makers;
}

void PREREQ_Update(std::uint8_t team) {
    if (!initialized()) return;
    for (int i = 1; i < record_count(); ++i) {
        auto& row = records()[i];
        row.can_make[team] = row.prerequisites[team] = 0;
        auto* required = row.direct;
        while (*required && have_equivalent(*required, team)) ++required;
        if (*required) continue;
        row.prerequisites[team] = 1;
        for (auto* maker = row.makers; *maker; ++maker) {
            if (!have_equivalent(*maker, team)) continue;
            row.can_make[team] = 1;
            break;
        }
    }
}

void PREREQ_Add(PrereqId id, std::uint8_t team) {
    change_count(id, team, 1);
}

void PREREQ_Remove(PrereqId id, std::uint8_t team) {
    change_count(id, team, -1);
}

std::uint8_t PREREQ_CanMake(PrereqId id, std::uint8_t team) {
    return records()[id].can_make[team];
}

std::uint8_t PREREQ_HavePrereqs(PrereqId id, std::uint8_t team) {
    return records()[id].prerequisites[team];
}

int PREREQ_HowMany(PrereqId id, std::uint8_t team) {
    return records()[id].counts[team];
}

int PREREQ_HowManyEquivalent(PrereqId id, std::uint8_t team) {
    auto* node = records()[id].equivalents;
    if (!node) return records()[id].counts[team];
    int count = 0;
    for (; node; node = node->next) count = add(count, records()[node->id].counts[team]);
    return count;
}

std::uint8_t PREREQ_HavePlans(PrereqId id, std::uint8_t team) {
    return records()[id].plans[team];
}

std::uint8_t PREREQ_HaveStolen(PrereqId id, std::uint8_t team) {
    return records()[id].stolen[team];
}

void PREREQ_GetRequirements(PrereqId id, std::uint8_t team, char** names, int* required, int* makers) {
    *required = 0;
    *makers = 0;
    PrereqId missing[30]{};
    PrereqId absent_makers[30]{};
    PrereqId existing_makers[30]{};
    int existing_count = 0;
    PrereqId name_index = 0;
    const auto& row = records()[id];
    auto* maker_ids = row.makers;
    for (auto* entry = row.all; *entry; ++entry) {
        const auto resolved = PREREQ_GetEquivalent(*entry, team);
        if (!resolved || records()[resolved].counts[team]) continue;
        const auto* name = display_name(resolved);
        std::memcpy(names[name_index++], name, std::strlen(name) + 1);
        missing[(*required)++] = resolved;
    }
    for (; *maker_ids; ++maker_ids) {
        const auto resolved = PREREQ_GetEquivalent(*maker_ids, team);
        if (!resolved) continue;
        if (records()[resolved].counts[team]) {
            existing_makers[existing_count++] = resolved;
        } else {
            const auto* name = display_name(resolved);
            std::memcpy(names[name_index++], name, std::strlen(name) + 1);
            absent_makers[(*makers)++] = resolved;
        }
    }
    const auto clear_name = [&](int i) {
        absent_makers[i] = 0;
        names[*required + i] = nullptr;
    };
    const auto building = [](PrereqId key) {
        return key && records()[key].kind == 1 ? building_type(key) : nullptr;
    };
    for (int i = 0; i < *makers; ++i) {
        if (!absent_makers[i]) continue;
        for (int j = 0; j < *makers; ++j) {
            if (j == i || !absent_makers[j]) continue;
            const auto* type = building(absent_makers[i]);
            for (auto* node = type ? type->upgrade : nullptr; node; node = node->upgrade) {
                if (node != building(absent_makers[j])) continue;
                clear_name(j);
                break;
            }
        }
    }
    for (int i = 0; i < existing_count; ++i) {
        for (int j = 0; j < *makers; ++j) {
            if (!absent_makers[j]) continue;
            const auto* type = building(existing_makers[i]);
            for (auto* node = type ? type->upgrade : nullptr; node; node = node->upgrade) {
                if (node != building(absent_makers[j])) continue;
                clear_name(j);
                break;
            }
        }
    }
    for (int i = 0; i < *makers; ++i) {
        if (!absent_makers[i]) continue;
        for (int j = 0; j < *required; ++j) {
            if (missing[j] == absent_makers[i]) clear_name(i);
        }
    }
    for (int i = 0; i < *makers; ++i) {
        if (!absent_makers[i]) continue;
        for (int j = 0; j < *required; ++j) {
            const auto* type = building(missing[j]);
            for (auto* node = type ? type->upgrade_base : nullptr; node; node = node->upgrade_base) {
                if (node != building(absent_makers[i])) continue;
                clear_name(i);
                break;
            }
        }
    }
}

void PREREQ_StolePlans(PrereqId id, std::uint8_t team) {
    const auto steal = [team](PrereqId member) {
        auto& row = records()[member];
        if (row.plans[team]) return false;
        row.plans[team] = row.stolen[team] = 1;
        return true;
    };
    const auto& row = records()[id];
    bool changed = false;
    if (row.kind == 0) changed = steal(id);
    else if (row.kind == 1) {
        for (auto* type = static_cast<const BUILDING_TYPE*>(row.type); type; type = type->upgrade)
            if (steal(type->prerequisite_id)) changed = true;
    }
    if (changed) PREREQ_Update(team);
}

void PREREQ_LostPlans(PrereqId id, std::uint8_t team) {
    auto& row = records()[id];
    if (row.plans[team] != 1) return;
    row.plans[team] = row.stolen[team] = 0;
    PREREQ_Update(team);
}

bool PREREQ_TestEquivalent(PrereqId id, int, PrereqId other) {
    return test_equivalent(id, other);
}

bool PREREQ_HaveEquivalent(PrereqId id, std::uint8_t team) {
    return have_equivalent(id, team);
}

PrereqId PREREQ_GetEquivalent(PrereqId id, std::uint8_t team) {
    auto* list = records()[id].equivalents;
    if (!list) return id;
    const int side = team_side(team);
    for (auto* node = list; node; node = node->next)
        if (records()[node->id].side == side && node->id != id) return node->id;
    for (auto* node = list; node; node = node->next)
        if (records()[node->id].plans[team] && node->id != id) return node->id;
    return id;
}

void PREREQ_Search(PrereqId id, PrereqId** output) {
    search(id, output);
}

void PREREQ_PruneDuplicates(PrereqId* ids) {
    for (auto* first = ids; *first; ++first) {
        for (auto* cursor = first + 1; *cursor;) {
            if (*cursor != *first) ++cursor;
            else PREREQ_Prune(cursor);
        }
    }
}

void PREREQ_Prune(PrereqId* ids) {
    for (; *ids; ++ids) *ids = ids[1];
}

int PREREQ_MapPrereqIdToUnitId(int id) {
    require(id > 0, 0x4D5, original_data::str_005FA79C, original_data::str_005FA794);
    return static_cast<UNIT_TYPE*>(records()[id].type)->index;
}

int PREREQ_MapPrereqIdToBuildingId(int id) {
    require(id > 0, 0x4DD, original_data::str_005FA7C8, original_data::str_005FA7C0);
    return static_cast<BUILDING_TYPE*>(records()[id].type)->equivalence_index;
}

PrereqId PREREQ_WhatIs(const char* name) {
    for (int i = 1; i < record_count(); ++i) {
        const auto& row = records()[i];
        const auto* bytes = static_cast<const char*>(row.type);
        const char* identifier = row.kind == 0 ? bytes + 4 : bytes + 0x88;
        if (!std::strncmp(name, identifier, 0x40)) return static_cast<PrereqId>(i);
    }
    return 0;
}

const char* PREREQ_MapPrereqIdtoName(PrereqId id) {
    return display_name(id);
}

bool PREREQ_CanThisMakeThat(PrereqId maker, PrereqId product, int) {
    for (auto* candidate = records()[product].makers; *candidate; ++candidate)
        if (test_equivalent(*candidate, maker)) return true;
    return false;
}

bool PREREQ_IsBuilding(PrereqId id) {
    require(valid(id), 0x542, original_data::str_005FA82C, original_data::str_005FA818);
    return records()[id].kind == 1;
}

bool PREREQ_IsUnit(PrereqId id) {
    require(valid(id), 0x551, original_data::str_005FA864, original_data::str_005FA850);
    return records()[id].kind == 0;
}

bool PREREQ_IsValid(PrereqId id) {
    return valid(id);
}

BUILDING_TYPE* PREREQ_BuildingTypePtr(PrereqId id) {
    return building_type(id);
}

UNIT_TYPE* PREREQ_UnitTypePtr(PrereqId id) {
    return unit_type(id);
}

} // namespace dk
