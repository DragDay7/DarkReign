#include "ai/aip.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>
#include "core/debug.h"
#include "core/tlog.h"

#include "ai/aibuild.h"
#include "core/dk_structs.h"
#include "io/parse_it.h"
#include "sim/prereq.h"
#include "sim/unitinit.h"

#include <algorithm>
#include <cstring>

namespace dk {
namespace {

inline const char*& aip_log_file() noexcept { return ::dk::g_trace_file; }
inline int& aip_log_line() noexcept { return ::dk::g_trace_line; }
inline int& expansion() noexcept { return ::dk::g_active_expansion_rules; }
inline auto& expansion_bad_symbol() noexcept { return ::dk::tactics_save_state.campaign_warnings[0]; }
inline auto& base_bad_symbol() noexcept { return ::dk::tactics_save_state.campaign_warnings[1]; }


template<class... Args>
void log(int level, int line, const char* file, const char* message, Args... args) {
    aip_log_file() = file;
    aip_log_line() = line;
    ::dk::tlog(level, message, args...);
}

void check(bool condition, int line, const char* file, const char* expression) {
    if (!condition)
        ::dk::Debug_Assert(line, file, expression);
}

void mark_bad_symbol() { (expansion() ? expansion_bad_symbol() : base_bad_symbol()) = 1; }

constexpr int type_count = AIP::type_count;

struct ArrayReader {
    ExpressionContext* domain;
    int error{};
    char field[256]{};

    template<class... Args> void key(const char* format, Args... args) {
        std::sprintf(field, format, args...);
    }
    int integer() { return IParse_Get_Runtime_Int_Field(domain, field, &error); }
    float floating() { return static_cast<float>(IParse_Get_Runtime_Float_Field(domain, field, &error)); }
    void string(char* dest) { IParse_Get_Runtime_String_Field(domain, field, &error, dest); }
    int count(const char* name) { return IParse_Get_Struct_Array_Element_Count(domain, name, &error); }
};

} // namespace

void* AIP_Load_Account(ExpressionContext* domain, AIP*, const char* name) {
    ArrayReader read{domain};
    char item[80]{};
    constexpr int max_levels = 512;
    int level_scratch[3 * max_levels]{};
    int* types = level_scratch;
    int* priorities = types + max_levels;
    int* node_counts = priorities + max_levels;
    int level_count = 0;
    int last_priority = -1;
    log(0x200, 0x51, original_data::str_005C6E84, original_data::str_005C6EA4);
    const int entries = IParse_Get_Struct_Array_Element_Count(domain, name, &read.error);
    if (read.error) log(1, 0x59, original_data::str_005C6EB4, original_data::str_005C6ED4, name);
    for (int i = 0; i < entries; ++i) {
        read.key(original_data::str_005C6EFC, name, i);
        const int priority = read.integer();
        if (priority == last_priority) {
            // A leading -1 increments the word immediately before the count array.
            ++node_counts[level_count - 1];
        } else {
            last_priority = priority;
            const int level = level_count++;
            priorities[level] = priority;
            node_counts[level] = 1;
            read.key(original_data::str_005C6F0C, name, i);
            types[level] = read.integer();
        }
    }
    log(0x200, 0x86, original_data::str_005C6F20, original_data::str_005C6F40, level_count);
    auto* account = ::dk::AIBuild_AccountNew(level_count);
    for (int level_index = 0, ordinal = 0; level_index < level_count; ++level_index) {
        const int priority = priorities[level_index];
        const int nodes = node_counts[level_index];
        const int type = types[level_index];
        log(0x100, 0x94, original_data::str_005C6F60, original_data::str_005C6F80, level_index, priority, nodes, type);
        ::dk::AIBuild_PriorityLevelIs(
            account, level_index, priority, nodes, type);
        for (int node = 0; node < nodes; ++node, ++ordinal) {
            read.key(original_data::str_005C6FBC, name, ordinal);
            read.string(item);
            read.key(original_data::str_005C6FD0, name, ordinal);
            const int amount = read.integer();
            log(0x200, 0xA7, original_data::str_005C6FE4, original_data::str_005C7004, item, priority, type, amount);
            int id = PREREQ_WhatIs(item);
            if (!id) {
                log(1, 0xAF, original_data::str_005C7048, original_data::str_005C7068, item, name);
                mark_bad_symbol();
                id = 1;
            }
            ::dk::AIBuild_PriorityLevelNodeIs(
                account, level_index, node, id, amount);
        }
    }
    return account;
}

void AIP_Load_UCP(ExpressionContext* domain, AIP* aip) {
    ArrayReader read{domain};
    char name[80]{};
    IParse_Get_Runtime_String(domain, original_data::str_005C70A4, &read.error, name);
    aip->builder_prerequisite = PREREQ_WhatIs(name);
    auto*& program = aip->construction_program;
    program = static_cast<AI_CONSTRUCTION_PROGRAM*>(AIBuild_ConstructionProgramNew());
    log(0x200, 0xF2, original_data::str_005C70B0, original_data::str_005C70D0);
    auto* budget = aip->construction_budget;
    auto* reserve = aip->construction_reserve;
    for (int i = 0; i < 32; ++i) {
        budget[i] = 0;
        reserve[i] = 0;
    }
    const int count = read.count(original_data::str_005C70DC);
    log(0x200, 0x101, original_data::str_005C70F8, original_data::str_005C7118, count);
    for (int i = 0; i < count; ++i) {
        read.key(original_data::str_005C712C, i);
        read.string(name);
        read.key(original_data::str_005C7158, i);
        int node_budget = read.integer();
        if (node_budget < 0 || read.error) node_budget = 0;
        read.key(original_data::str_005C7180, i);
        int node_reserve = read.integer();
        if (node_reserve < 0 || read.error) node_reserve = 0;
        log(0x200, 0x118, original_data::str_005C71AC, original_data::str_005C71CC, name, node_budget, node_reserve);
        auto* account = AIP_Load_Account(domain, aip, name);
        ::dk::AIBuild_ConstructionProgramAddAccount(program, i, account);
        if (i != 0) {
            budget[i] = node_budget;
            reserve[i] = node_reserve;
        }
    }
}

void AIP_Load_Force_Matching(ExpressionContext* domain, AIP* aip) {
    ArrayReader read{domain};
    char name[80]{};
    auto& weights = aip->force_weight;
    log(0x200, 0x147, original_data::str_005C7204, original_data::str_005C7224);
    std::fill_n(weights, type_count, 1.0f);
    const int count = read.count(original_data::str_005C723C);
    log(0x200, 0x156, original_data::str_005C724C, original_data::str_005C726C, count);
    for (int i = 0; i < count; ++i) {
        read.key(original_data::str_005C7288, i);
        read.string(name);
        read.key(original_data::str_005C72A4, i);
        const float weight = read.floating();
        const int id = PREREQ_WhatIs(name);
        if (!id) {
            log(1, 0x16A, original_data::str_005C72C0, original_data::str_005C72E0, name);
            mark_bad_symbol();
            continue;
        }
        const int unit = PREREQ_MapPrereqIdToUnitId(id);
        log(0x200, 0x17E, original_data::str_005C731C, original_data::str_005C733C, double(weight), name, unit, id);
        check(unit >= 0, 0x182, original_data::str_005C7378, original_data::str_005C736C);
        check(unit < type_count, 0x183, original_data::str_005C73B4, original_data::str_005C7398);
        weights[unit] = weight;
    }
}

void AIP_Load_Building_Matching(ExpressionContext* domain, AIP* aip) {
    ArrayReader read{domain};
    char name[80]{};
    auto& match = *aip;
    log(0x200, 0x1A8, original_data::str_005C73D4, original_data::str_005C73F4);
    for (int i = 0; i < type_count; ++i) {
        match.building_weight[i] = 1.0f;
        match.building_position[i] = 0;
    }
    const int count = read.count(original_data::str_005C7410);
    log(0x200, 0x1B8, original_data::str_005C7428, original_data::str_005C7448, count);
    for (int i = 0; i < count; ++i) {
        read.key(original_data::str_005C7468, i);
        read.string(name);
        read.key(original_data::str_005C748C, i);
        const float weight = read.floating();
        read.key(original_data::str_005C74B4, i);
        const int position = read.integer();
        const int id = PREREQ_WhatIs(name);
        if (!id) {
            log(1, 0x1D0, original_data::str_005C74D8, original_data::str_005C74F8, name);
            mark_bad_symbol();
            continue;
        }
        const int building = PREREQ_MapPrereqIdToBuildingId(id);
        log(0x200, 0x1E4, original_data::str_005C7538, original_data::str_005C7558, double(weight), name, building, id);
        check(building >= 0, 0x1EB, original_data::str_005C759C, original_data::str_005C758C);
        check(building < type_count, 0x1EC, original_data::str_005C75D8, original_data::str_005C75BC);
        match.building_weight[building] = weight;
        match.building_position[building] = position;
    }
}

void AIP_Load_Unit_Match_Ups(ExpressionContext* domain, AIP* aip) {
    ArrayReader read{domain};
    char unit_name[80]{}, match_name[80]{};
    auto& match = *aip;
    log(0x200, 0x213, original_data::str_005C75F8, original_data::str_005C7618);
    for (int i = 0; i < type_count; ++i) {
        match.assignments[i] = nullptr;
        match.unit_weight[i] = 0.0f;
        match.enemy_weight[i] = 0.0f;
    }
    const int count = read.count(original_data::str_005C762C);
    log(0x200, 0x229, original_data::str_005C763C, original_data::str_005C765C, count);
    for (int i = 0; i < count; ++i) {
        read.key(original_data::str_005C7670, i);
        read.string(unit_name);
        read.key(original_data::str_005C768C, i);
        read.string(match_name);
        read.key(original_data::str_005C76AC, i);
        const float amount = read.floating();
        const int unit = PREREQ_WhatIs(unit_name);
        const int opponent = PREREQ_WhatIs(match_name);
        if (!opponent || (expansion() && !unit)) {
            log(1, 0x245, original_data::str_005C76CC, original_data::str_005C76EC, opponent ? unit_name : match_name);
            mark_bad_symbol();
        } else if (unit) {
            const int index = PREREQ_MapPrereqIdToUnitId(unit);
            check(index >= 0, 0x25E, original_data::str_005C7730, original_data::str_005C7724);
            check(index < type_count, 0x25F, original_data::str_005C776C, original_data::str_005C7750);
            match.assignments[index] = Units_GetTypePtr(PREREQ_MapPrereqIdToUnitId(opponent));
            match.unit_weight[index] = amount;
        }
    }
}

AIP* AIP_load_AIP(const char* filename) {
    log(0x200, 0x27F, original_data::str_005C778C, original_data::str_005C77AC);
    auto* domain = IParse_New_Domain();
    IParse_Append_Path(domain, ::dk::tactics_save_state.working_directory);
    const int status = IParse_Parse_File(filename, domain);
    log(0x200, 0x28C, original_data::str_005C77B8, original_data::str_005C77D8);
    if (status == 10) {
        log(0x200, 0x293, original_data::str_005C77E8, original_data::str_005C7808, filename);
        // The native file-not-found branch does not trash the domain.
        return nullptr;
    }
    auto* aip = static_cast<AIP*>(dk_calloc(1, sizeof(AIP)));
    // The native loader's callers supply a backslash-qualified path.
    const auto* basename = std::strrchr(filename, '\\') + 1;
    std::memcpy(aip->debug_name, basename, std::strlen(basename) + 1);
    int error{};
    const auto integer = [&](int& field, const char* name) {
        field = IParse_Get_Runtime_Int(domain, name, &error);
    };
    const auto default_integer = [&](int& field, const char* name, int fallback) {
        integer(field, name);
        if (error) field = fallback;
    };
    integer(aip->ground_threat, original_data::str_005C7824);
    integer(aip->threat_priority, original_data::str_005C7838);
    integer(aip->distance_priority, original_data::str_005C7848);
    integer(aip->defend_buildings_priority, original_data::str_005C785C);
    integer(aip->perimeter_priority, original_data::str_005C7878);
    integer(aip->persistence_priority, original_data::str_005C788C);
    integer(aip->exploration_priority, original_data::str_005C78A4);
    integer(aip->scripted_priority, original_data::str_005C78BC);
    integer(aip->resource_priority, original_data::str_005C78D0);
    integer(aip->danger_priority, original_data::str_005C78E4);
    auto& diminishment = aip->danger;
    diminishment = static_cast<float>(IParse_Get_Runtime_Float(domain, original_data::str_005C78F4, &error));
    if (error) {
        diminishment = static_cast<float>(IParse_Get_Runtime_Int(domain, original_data::str_005C7908, &error));
        if (error) diminishment = 1.0f;
    }
    integer(aip->attack_enemy_base_priority, original_data::str_005C791C);
    integer(aip->relaxation_cycles, original_data::str_005C7938);
    aip->relaxation = static_cast<float>(IParse_Get_Runtime_Float(domain, original_data::str_005C794C, &error));
    default_integer(aip->tactical_ai, original_data::str_005C7964, 0);
    default_integer(aip->recon_period, original_data::str_005C7970, 150);
    default_integer(aip->infiltrator_period, original_data::str_005C7980, 100);
    default_integer(aip->construction_delay, original_data::str_005C7994, 150);
    aip->maximum_matching_ratio = IParse_Get_Runtime_Double(domain, original_data::str_005C79A4, &error);
    aip->minimum_matching_ratio = IParse_Get_Runtime_Double(domain, original_data::str_005C79C0, &error);
    aip->generic_ground_ratio = IParse_Get_Runtime_Double(domain, original_data::str_005C79DC, &error);
    integer(aip->defense_max, original_data::str_005C79F4);
    integer(aip->defense_min, original_data::str_005C7A10);
    integer(aip->exploration_max, original_data::str_005C7A2C);
    integer(aip->exploration_min, original_data::str_005C7A44);
    integer(aip->perimeter_max, original_data::str_005C7A5C);
    integer(aip->perimeter_min, original_data::str_005C7A70);
    integer(aip->resource_max, original_data::str_005C7A84);
    integer(aip->resource_min, original_data::str_005C7A98);
    integer(aip->strategy_period, original_data::str_005C7AAC);
    aip->last_strategy_update = static_cast<std::uint32_t>(~aip->strategy_period);
    default_integer(aip->repair_buildings, original_data::str_005C7AC8, 1);
    AIP_Load_UCP(domain, aip);
    AIP_Load_Force_Matching(domain, aip);
    AIP_Load_Building_Matching(domain, aip);
    AIP_Load_Unit_Match_Ups(domain, aip);
    IParse_Trash_Domain(domain);
    return aip;
}

void AIP_Delete(AIP* aip) {
    check(aip != nullptr, 0x371, original_data::str_005C7AE4, original_data::str_005C7ADC);
    log(0x100, 0x374, original_data::str_005C7B04, original_data::str_005C7B24);
    ::dk::AIBuild_ConstructionProgramDelete(aip->construction_program);
    log(0x100, 0x378, original_data::str_005C7B58, original_data::str_005C7B78);
    void* allocation = aip;
    dk_free(&allocation);
}

} // namespace dk
