#include "ai/aibuild.h"
#include "ai/aibuild_team_records.h"
#include "ai/ai_match.h"
#include "ai/ai_team.h"
#include "ai/aip.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "io/packman.h"
#include "sim/parts.h"
#include "sim/prereq.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"
#include "io/textfile.h"
#include "io/tfparse.h"
#include "sim/unit_actor_record.h"
#include "sim/unitinit.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

auto& memory() { return EnginePlatform::current().memory(); }

template<class T> T& data(LegacyWord ref) { return *memory().get(LegacyRef<T>{ref}); }

template<class T> void write(void* target, std::size_t offset, const T& value) {
    std::memcpy(static_cast<std::byte*>(target) + offset, &value, sizeof(value));
}

void path(LegacyWord ref, const char* value) {
    std::memcpy(memory().resolve(ref, std::strlen(value) + 1), value, std::strlen(value) + 1);
}

// Read stock definitions as in the isolated native prerequisite fixture,
// with no unrelated sprites, sounds, or AI startup.
void definitions(const char* filename, bool building) {
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> input(Textfile_Open(filename, 0), Textfile_Close);
    require(bool(input), "read stock definition file");
    std::vector<std::pair<BUILDING_TYPE*, std::string>> upgrades;
    char token[256]{}, name[64]{};
    void* current = nullptr;
    const auto read_name = [&] {
        require(Textfile_GetArgumentBegin(input.get()) && Textfile_GetString(input.get(), name, sizeof(name)) &&
                Textfile_GetArgumentEnd(input.get()), "read stock name");
    };
    while (Textfile_NextToken(input.get(), token, sizeof(token))) {
        const std::string_view command(token);
        if (command == (building ? "DefineBuildingType" : "DefineUnitType")) {
            read_name();
            if (building) {
                auto* type = Build_NewType();
                require(type != nullptr, "register stock building");
                std::strcpy(type->symbol, name);
                current = type;
            } else {
                auto* type = Units_NewType();
                require(type != nullptr, "register stock unit");
                std::strcpy(type->name, name);
                current = type;
            }
        } else if (current && command == "SetSide") {
            int side{};
            require(Textfile_ParseSetSide(input.get(), 1, &side), "read stock side");
            if (building) static_cast<BUILDING_TYPE*>(current)->placement = (unsigned(side) & 255U) << 8;
            else static_cast<UNIT_TYPE*>(current)->side = static_cast<std::uint8_t>(side);
        } else if (current && command == "SetRequirements") {
            PrereqId id{}, group{};
            std::array<PrereqId, 8> makers{}, required{};
            std::uint8_t tech{};
            require(Textfile_ParseSetRequirements(input.get(), 1, &id, makers.data(), required.data(), &group, &tech),
                    "read stock requirements");
            write(current, building ? 0x238 : 0xFA2, id);
            write(current, building ? 0x236 : 0xFC4, group);
            write(current, building ? 0x23A : 0xFA4, makers);
            write(current, building ? 0x24C : 0xFB4, required);
            write(current, building ? 0x24A : 0xFC6, tech);
        } else if (current && building && command == "IsUpgradeOf") {
            read_name();
            upgrades.emplace_back(static_cast<BUILDING_TYPE*>(current), name);
        }
    }
    for (const auto& [child, parent_name] : upgrades) {
        auto* parent = Build_FindType(parent_name.c_str());
        require(parent, "resolve stock building upgrade");
        child->upgrade_of = parent;
        parent->upgrade = child;
    }
}

void check_program(EnginePlatform& engine, const char* overflow_path) {
    path(0x0074D7CEU, ".");
    path(0x0074DFF4U, "$GAME\\aip");
    path(0x0074E81CU, "$GAME\\scenario\\FIXED\\M01F");
    constexpr auto file = "$GAME\\scenario\\FIXED\\M01F\\m01f.aip";
    auto* aip = AIP_load_AIP(file);
    auto* next = AIP_load_AIP(file);
    require(aip && next, "load two independent stock construction programs");
    auto* overflow = overflow_path ? AIP_load_AIP(overflow_path) : nullptr;

    engine.bind(0x0044F6B0U, &AIBuild_TeamExecuteConstructionProgram);
    engine.bind(0x0044F6F0U, &AIBuild_TeamClearConstructionProgram);
    const auto install = engine.find_function<decltype(&AIBuild_TeamExecuteConstructionProgram)>(0x0044F6B0U);
    const auto clear = engine.find_function<decltype(&AIBuild_TeamClearConstructionProgram)>(0x0044F6F0U);
    require(install && clear, "resolve typed program hooks");
    constexpr int side = 1;
    const auto team_ref = memory().allocate(AibuildTeamConstruction::team_size);
    auto* team = reinterpret_cast<AI_TEAM*>(memory().resolve(team_ref.value, AibuildTeamConstruction::team_size));
    data<int>(team_ref.value) = side;
    auto& construction = data<AibuildTeamConstruction>(team_ref.value + AibuildTeamConstruction::offset);
    ScenarioTeamFields::get<ScenarioTeamFields::credits>(side) = 1003;
    const auto flags = 0x0061AB88U + 32 * side;
    auto& reservations = data<std::array<std::uint8_t, 32>>(flags);
    reservations.fill(1);

    // Seed native actor links only to isolate the stock centroid rule.
    const auto unit = memory().allocate(sizeof(UNIT));
    auto& actor = data<UNIT>(unit.value);
    actor.team = side;
    actor.id = 10;
    actor.category = 3;
    actor.flags = unit_on_map;
    actor.tile_x = 17;
    actor.tile_y = 24;
    ScenarioTeamFields::get<0xE4 + 3 * 4>(side) = unit.value;
    ScenarioTeamFields::get<0x108>(side) = 1;
    const auto building = memory().allocate(sizeof(BUILDING));
    const auto second = memory().allocate(sizeof(BUILDING));
    auto& first_building = data<BUILDING>(building.value);
    auto& second_building = data<BUILDING>(second.value);
    first_building.id = 11;
    second_building.id = 12;
    first_building.team = second_building.team = side;
    first_building.tile_x = 12;
    second_building.tile_x = 15;
    first_building.tile_y = 4;
    second_building.tile_y = 9;
    first_building.team_next = &second_building;
    second_building.team_previous = &first_building;
    ScenarioTeamFields::get<0xF8>(side) = building.value;
    data<int>(0x00717920U) = 2;
    AIBuild_TeamInit(team);
    require(construction.base_x == 13 && construction.base_y == 6 && construction.balances[0] == 1003 &&
            !construction.has_budget && !construction.program && construction.queue.cursor == 1 &&
            !construction.queue.count && !construction.queue.requested && reservations[0] == 0 &&
            construction.lists[4].modified == -999, "stock construction init and building-first centroid");

    // Stock switch order: budget before borrowed program install.
    AIBuild_Budget(team, aip->budgets.get(), aip->reserves.get());
    require(!construction.program && construction.has_budget == 1 && construction.total_weight == 100.0f &&
            construction.weights[1] == 40 && construction.weights[2] == 60 &&
            construction.reserves[1] == 9500 && construction.balances[0] == 1003 &&
            construction.balances[1] == 402 && construction.balances[2] == 601, "stock budget shares and remainder");
    install(team, aip->program.get());
    const auto ref = memory().reference(aip->program.get());
    require(construction.program == ref && !construction.queue.count && !construction.queue.requested,
            "install borrows program without running production");
    const auto* account = aip->program->accounts[0].get();
    const auto first_node = account->levels[0].nodes[0];
    require(first_node.prereq == PREREQ_WhatIs("ih1") && first_node.amount == 1, "borrow original authored priority node");
    bool refused = false;
    try { install(team, aip); } catch (const std::logic_error&) { refused = true; }
    require(refused && construction.program == ref, "invalid replacement leaves borrowed program intact");
    clear(team);
    require(!construction.program && aip->program->accounts[0].get() == account && construction.balances[1] == 402,
            "clear changes only the borrowed program slot");
    install(team, next->program.get());
    engine.bind(0x0045B900U, &AI_Match_Team_Unit_Strength_Recalculate);
    AI_Match_Team_Init(team);
    using StrengthRow = std::array<float, unit_type_capacity>;
    const auto& strength = data<StrengthRow>(0x00631678U + side * sizeof(StrengthRow));
    const auto& basic = data<StrengthRow>(0x00633298U + side * sizeof(StrengthRow));
    const auto initial_strength = strength, initial_basic = basic;
    AI_Team_PreflightAssign_AIP(team, aip);
    require(strength == initial_strength && basic == initial_basic, "Valid preflight wrote the native strength rows");
    AI_Team_Assign_AIP(team, aip);
    require(team->profile.get() == aip && construction.program == ref &&
            construction.balances[1] == 402 && construction.balances[2] == 601 && strength != initial_strength,
            "Real stock AIP assignment changed the expected profile, program or budget shares");
    if (overflow) {
        require(overflow->budgets[1] == std::numeric_limits<int>::max() && overflow->budgets[2] == 60,
                "Authored overflow weights did not survive AIP compilation");
        std::array<std::byte, sizeof(AI_TEAM)> before{};
        std::memcpy(before.data(), team, before.size());
        const auto* original_program = aip->program.get();
        const auto* rejected_program = overflow->program.get();
        const auto previous_strength = strength, previous_basic = basic;
        const auto budget_refused = [&](auto attempt) {
            bool rejected = false;
            try { attempt(); } catch (const std::out_of_range& error) {
                rejected = std::string_view(error.what()) == "Invalid cold AIBuild budget totals";
            }
            require(rejected && !std::memcmp(before.data(), team, before.size()) &&
                        team->profile.get() == aip && memory().get(construction.program) == original_program &&
                        overflow->program.get() == rejected_program && rejected_program->accounts[0] &&
                        strength == previous_strength && basic == previous_basic,
                    "Authored overflow did not refuse before changing team or borrowed programs");
        };
        budget_refused([&] { AI_Team_PreflightAssign_AIP(team, overflow); });
        budget_refused([&] { AI_Team_Assign_AIP(team, overflow); });
        AIP_Delete(overflow);
        std::puts("PASS authored AIP: sum above INT_MAX rejected without changing the team or program");
    }
    AI_Team_PreflightAssign_AIP(team, next);
    AI_Team_Assign_AIP(team, next);
    construction.lists[0].count = 1;
    refused = false;
    try { AIBuild_TeamClose(team); } catch (const std::logic_error&) { refused = true; }
    require(refused && construction.program.value == memory().encode(next->program.get()),
            "cold close refuses a live production list before detaching");
    construction.lists[0].count = 0;
    const auto counts = data<LegacyWord>(0x00732F90U + 4 * side);
    require(counts != 0, "team owns its construction counter array");
    AIBuild_TeamClose(team);
    team->profile = nullptr;
    clear(team); // Stock team deletion clears again.
    require(!construction.program && !data<LegacyWord>(0x00732F90U + 4 * side) && next->program->accounts[0],
            "team close retires counters but not the borrowed program");
    bool retired = false;
    try { (void)memory().resolve(counts, 1); } catch (const std::out_of_range&) { retired = true; }
    require(retired, "construction counters freed");
    AIP_Delete(aip);
    AIP_Delete(next);

    ScenarioTeamFields::get<0xF8>(side) = 0;
    data<int>(0x00717920U) = 0;
    AIBuild_TeamInit(team);
    require(construction.base_x == 17 && construction.base_y == 24, "fallback to stock on-map unit categories");
    AIBuild_TeamClose(team);
    ScenarioTeamFields::get<0xE4 + 3 * 4>(side) = 0;
    ScenarioTeamFields::get<0x108>(side) = 0;
    for (auto block : {second, building, unit, team_ref}) memory().release(block);
    require(!data<int>(0x005EB7E4U), "AI remained cold");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2 && argc != 3) return 2;
    EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "initialize stock asset paths");
    Build_Init();
    Team_SetDefaults();
    definitions("$GAME\\deftxt\\UNITS.TXT", false);
    definitions("$GAME\\deftxt\\BUILD.TXT", true);
    PREREQ_Init();
    // The definition projection does not load art or weapon parts. Supply a
    // registered unarmed part so the real strength initializer can run.
    auto* part = Parts_NewPartType();
    require(part != nullptr, "register the fixture's unarmed part");
    for (int index = 0; index < Units_UnitTypeCount(); ++index) {
        auto* type = Units_GetTypePtr(index);
        type->part_count = 1;
        type->part_types[0] = part;
    }
    AI_Match_Init();
    check_program(engine, argc == 3 ? argv[2] : nullptr);
    AI_Match_Close();
    PREREQ_Done();
    Build_Close();
    Units_ResetTypeRegistry();
    Parts_ResetTypeRegistry();
    PackMan_Done();
    std::puts("PASS stock M01F cold construction: budget, borrowed program, team counters, and teardown");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native AIBuild: %s\n", error.what());
    return 1;
}
