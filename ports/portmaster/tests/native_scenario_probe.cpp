#include "io/packman.h"
#include "sim/scenario_team_fields.h"
#include "io/tfparse.h"
#include "io/tfscen.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class T>
T& slot(portmaster::LegacyWord va) {
    return *portmaster::EnginePlatform::current().memory().get(portmaster::LegacyRef<T>{va});
}

using Path = char[260];

void check_scenario(const char* root, const char* name, const char* terrain, const char* config,
                    const char* terrain_root, int tech, bool solo) {
    auto& selected_scn = slot<Path>(0x0074E920U);
    auto& selected_map = slot<Path>(0x0074EA24U);
    selected_scn[0] = selected_map[0] = '\0';
    std::strcpy(slot<Path>(0x0074E81CU), root);
    std::strcpy(slot<Path>(0x0074E718U), name);
    slot<int>(0x0074F288U) = 100;
    slot<int>(0x0074F284U) = -1;
    require(Textfile_ScenarioAssetsPresent(), "Missing scenario asset pair");
    auto scenario = Textfile_OpenScenario();
    char resolved[260]{};
    require(scenario.terrain == std::string_view(terrain) &&
            PackMan_GetTerrainDir("dark", config, scenario.terrain, resolved, sizeof(resolved)) &&
            resolved == std::string_view(terrain_root), "Wrong scenario terrain or terrain pack directory");
    require(Textfile_ApplyScenarioTech(scenario.parser.get()) && slot<int>(0x0074F284U) == tech,
            "Stock scenario did not apply its tech level");
    std::printf("%s: opened %s with %s; terrain=%s, tech=%d\n", name, selected_scn, selected_map, resolved, tech);
    if (!solo) return;

    using Team = ScenarioTeamFields;
    slot<int>(0x0074F294U) = 1; // The solo lobby owns allocations and alliances.
    slot<int>(0x0074D664U) = -1; // No active map view in this parser-stage probe.
    slot<std::uint8_t>(0x0074F179U) = 0;
    for (int team = 0; team < Team::count; ++team) {
        Team::get<Team::side>(team) = -1;
        Team::get<Team::group>(team) = -1;
        Team::get<Team::credits>(team) = -1;
        Team::get<Team::cpu>(team) = -1;
    }
    Textfile_ResetScenarioTeams();
    require(Textfile_ReadScenarioTeams(scenario.parser.get()), "Stock solo team blocks failed");
    for (int team = 0; team < Team::count; ++team) {
        require(Team::get<Team::group>(team) == team && Team::get<Team::credits>(team) == 15000 &&
                Team::get<Team::cpu>(team) == 0, "Solo team rules not applied");
    }
    require(Team::get<Team::side>(0) == 0 && Team::get<Team::side>(1) == 1 && Team::get<Team::side>(8) == 2,
            "Solo team sides not applied");
    require(Team::get<Team::start_x>(0) == 569 && Team::get<Team::start_y>(0) == 201 &&
            Team::get<Team::start_x>(1) == 1697 && Team::get<Team::start_y>(1) == 2122 &&
            Team::get<Team::start_x>(8) == -1 && Team::get<Team::start_y>(8) == -1, "Solo start locations not applied");
    char token[64]{};
    slot<int>(0x00717A88U) = -1;
    require(Textfile_ParseSetDefaultTeam(scenario.parser.get(), 0) && slot<int>(0x00717A88U) == 0 &&
            Textfile_PeekNextToken(scenario.parser.get(), token, sizeof(token)) &&
            token == std::string_view("PutUnitAt"), "Solo team stage did not hand off to stock unit placement");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-scenario-probe <private-gamedata-root>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_pack_io(platform);
    dk::install_packman_io(platform);
    dk::seed_packman_probe_paths();
    check_scenario("dark\\scenario\\FIXED\\M01F", "M01F", "Snow", "PACKMAN.CFG", "dark\\graphics\\snow", 0, false);
    check_scenario("dark\\scenario\\FIXED\\FGX1", "FGX1", "Alien", "PackmnEx.cfg", "dark\\graphics\\alien", 60, false);
    check_scenario("dark\\scenario\\MULTI\\2bah", "2bah", "Snow", "PACKMAN.CFG", "dark\\graphics\\snow", 100, true);
    std::puts("PASS stock scenario file, terrain and tech stages; solo 2bah also applied nine teams");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
