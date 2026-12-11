#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct UNIT_TYPE;

struct AipPriorityNode {
    std::uint16_t prereq, padding;
    std::int32_t amount, remaining;
};

struct AipPriorityLevel {
    std::int32_t priority, kind, count;
    StoredData<AipPriorityNode> nodes;
};

struct AipAccount {
    std::int32_t count;
    StoredData<AipPriorityLevel> levels;
};

struct AipConstructionProgram {
    static constexpr int capacity = 32;
    StoredData<AipAccount> accounts[capacity];
};

struct AIP {
    static constexpr int type_count = 200;

    std::int32_t ground_unit_threat, threat_priority, distance_priority;
    std::int32_t recon_period, infiltrator_period, powerup_period;
    std::int32_t defend_buildings_priority, attack_enemy_base_priority, persistence_priority;
    std::int32_t exploration_priority, scripted_priority, perimeter_priority;
    std::int32_t resource_priority, danger_priority;
    float danger_diminishment;
    std::byte unused_3c[4];
    double max_matching_force_ratio, min_matching_force_ratio, generic_ground_ratio;
    std::int32_t min_perimeter_force, max_perimeter_force;
    std::int32_t max_building_defense_force, min_building_defense_force;
    std::int32_t min_exploration_force, max_exploration_force;
    std::int32_t min_resource_force, max_resource_force;
    std::int32_t relaxation_cycles;
    float relaxation_coefficient;
    std::int32_t tactical_ai, recompute_strategy_period, inverted_strategy_period;
    StoredData<AipConstructionProgram> program;
    StoredData<std::int32_t> budgets, reserves;
    std::int32_t repair_buildings, transport_prereq;
    float unit_weights[type_count], building_weights[type_count];
    std::int32_t building_positions[type_count];
    StoredData<UNIT_TYPE> opposing_units[type_count];
    float opposing_amounts[type_count];
    std::int32_t reserved[type_count];
    char name[0x130];
};

DK_ASSERT_SIZE(AipPriorityNode, 0x0C);
DK_ASSERT_OFFSET(AipPriorityNode, amount, 4);
DK_ASSERT_OFFSET(AipPriorityNode, remaining, 8);
DK_ASSERT_SIZE(AipPriorityLevel, 0x10);
DK_ASSERT_OFFSET(AipPriorityLevel, nodes, 0x0C);
DK_ASSERT_SIZE(AipAccount, 8);
DK_ASSERT_OFFSET(AipAccount, levels, 4);
DK_ASSERT_SIZE(AipConstructionProgram, 0x80);
DK_ASSERT_SIZE(AIP, 0x1490);
DK_ASSERT_OFFSET(AIP, max_matching_force_ratio, 0x40);
DK_ASSERT_OFFSET(AIP, relaxation_cycles, 0x78);
DK_ASSERT_OFFSET(AIP, program, 0x8C);
DK_ASSERT_OFFSET(AIP, budgets, 0x90);
DK_ASSERT_OFFSET(AIP, transport_prereq, 0x9C);
DK_ASSERT_OFFSET(AIP, unit_weights, 0xA0);
DK_ASSERT_OFFSET(AIP, building_weights, 0x3C0);
DK_ASSERT_OFFSET(AIP, building_positions, 0x6E0);
DK_ASSERT_OFFSET(AIP, opposing_units, 0xA00);
DK_ASSERT_OFFSET(AIP, opposing_amounts, 0xD20);
DK_ASSERT_OFFSET(AIP, reserved, 0x1040);
DK_ASSERT_OFFSET(AIP, name, 0x1360);

} // namespace dk
