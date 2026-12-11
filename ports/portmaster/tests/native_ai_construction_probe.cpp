#include "ai/ai.h"
#include "ai/aibuild.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/prereq.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"
#include "io/textfile.h"
#include "io/tfparse.h"
#include "sim/unitinit.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using Word = portmaster::LegacyWord;
constexpr int team = 1;

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

bool rejects(const auto& action) {
    try { action(); }
    catch (const std::logic_error&) { return true; }
    return false;
}

void load_id(const char* path, std::uint8_t* slot, PrereqId expected) {
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> parser(Textfile_Open(path, 0), Textfile_Close);
    require(bool(parser), "Stock rules could not be opened");
    char token[256];
    while (Textfile_NextToken(parser.get(), token, sizeof(token))) {
        if (std::string_view(token) != "SetRequirements") continue;
        PrereqId id{}, group{};
        std::uint8_t level{};
        std::array<PrereqId, 8> makers{}, needed{};
        require(Textfile_ParseSetRequirements(parser.get(), 1, &id, makers.data(), needed.data(), &group, &level) &&
                id == expected, "Unexpected stock construction prerequisite ID");
        std::memcpy(slot, &id, sizeof(id));
        return;
    }
    throw std::runtime_error("No stock requirements block found");
}

void check(portmaster::EnginePlatform& platform) {
    auto& memory = platform.memory();
    auto& initialized = *memory.get(portmaster::LegacyRef<int>{0x005EB7E4U});
    auto& live = *memory.get(portmaster::LegacyRef<int>{0x005D73A0U + team * 4});
    auto& facilities = *memory.get(portmaster::LegacyRef<int>{0x00732F60U + team * 4});
    auto& table = *memory.get(portmaster::LegacyRef<portmaster::LegacyRef<int>>{0x00732F90U + team * 4});
    auto& trace_line = *memory.get(portmaster::LegacyRef<int>{0x0072772CU});
    platform.bind(0x004898B0U, &AI_BuildingRemoveUnderConstruction);
    platform.bind(0x0044A4F0U, &AIBuild_ConstructionEnd);
    const auto remove = orig_fn<void (*)(BUILDING*)>(0x004898B0U);
    const auto end = orig_fn<void (*)(int, int)>(0x0044A4F0U);
    require(!initialized && !live && !table, "Expected cold stock construction state");
    remove(nullptr);
    AI_PreflightBuildingRemoveUnderConstruction(nullptr);
    require(!table && !facilities, "Cold AI removal wrote counters");

    Build_Init();
    Team_SetDefaults();
    auto* type = Build_NewType();
    auto* unit = Units_NewType();
    require(type && unit, "Could not reserve stock definition fields");
    // Populate just the authored IDs used by this counter slice, then run
    // the actual prerequisite layer to turn them into dense runtime IDs.
    load_id("dark\\deftxt\\BUILD.TXT", type->prerequisite_data + 4, 10001);
    load_id("dark\\deftxt\\UNITS.TXT", reinterpret_cast<std::uint8_t*>(unit) + 0xFA2, 11);
    BUILDING building{};
    building.id = 221;
    building.team = team;
    building.type = type;
    initialized = 1; // Fixture models a running AI without starting its scheduler.
    require(rejects([&] { remove(&building); }) && !table && !facilities,
            "Unresolved authored ID was not rejected");
    PREREQ_Init();
    require(PREREQ_BuildingTypePtr(2) == type && PREREQ_UnitTypePtr(1) == unit &&
            rejects([&] { remove(&building); }), "Dense prerequisite or missing counter preflight differs");

    AIBuild_ConstructionNew(team);
    const auto original = table;
    require(live == 1 && table && memory.allocation_size({table.value}) == 3 * sizeof(int),
            "Counter pool has the wrong stock size or live flag");
    auto* counts = memory.get(table);
    require(!counts[1] && !counts[2] && !facilities && rejects([&] { remove(&building); }),
            "Empty live counter was not protected");
    AIBuild_ConstructionBegin(team, 1);
    AIBuild_ConstructionBegin(team, 2);
    AIBuild_ConstructionBegin(team, 2);
    AIBuild_ConstructionNew(team);
    require(table == original && counts[1] == 1 && counts[2] == 2 && facilities == 2,
            "Duplicate init discarded counters or unit increment affected facilities");

    ScenarioTeamFields::get<0>(team) = 1;
    remove(&building);
    require(counts[2] == 2 && facilities == 2, "Non-AI team decremented construction");
    ScenarioTeamFields::get<0>(team) = 2;
    facilities = 0;
    const int before_trace = trace_line;
    require(rejects([&] { AI_PreflightBuildingRemoveUnderConstruction(&building); }) &&
            rejects([&] { remove(&building); }) && counts[2] == 2 && !facilities && trace_line == before_trace,
            "Facility underflow was not rejected before logging or decrement");
    facilities = 2;
    AI_PreflightBuildingRemoveUnderConstruction(&building);
    require(counts[2] == 2 && facilities == 2, "World preflight changed valid counters");
    remove(&building);
    require(counts[2] == 1 && facilities == 1 && counts[1] == 1 && AIBuild_AreFacilitiesUnderConstruction(team),
            "Building removal did not decrement both original counters");
    end(team, 1);
    require(!counts[1] && facilities == 1, "Unit completion changed facility count");
    remove(&building);
    require(!counts[2] && !facilities && !AIBuild_AreFacilitiesUnderConstruction(team) &&
            rejects([&] { remove(&building); }), "Last completion or duplicate removal differs");
    AIBuild_ConstructionDelete(team);
    AIBuild_ConstructionDelete(team);
    require(!table && !live && rejects([&] { memory.get(original); }), "AI counter retirement left a live allocation");
    initialized = 0;
    PREREQ_Done();
    Units_ResetTypeRegistry();
    Build_Close();
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    check(platform);
    std::puts("PASS native AI construction cold guard, resolved counters, preflight, and retirement");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
