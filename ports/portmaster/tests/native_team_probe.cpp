#include "ai/ai.h"
#include "io/pack.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"
#include "io/tfscen.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class T>
T& cell(LegacyAddressSpace& memory, LegacyWord address) {
    return *memory.get(LegacyRef<T>{address});
}

std::byte* team(LegacyAddressSpace& memory, unsigned index) {
    return memory.resolve(0x007611a0 + 0x274 * index, 0x274);
}

void check_init(LegacyAddressSpace& memory) {
    Team_SetDefaults();
    for (int i = 0; i < 9; ++i) {
        const auto* record = team(memory, i);
        require(load_word(record) == 2 && load_word(record + 4) == 2 &&
                load_word(record + 0x8c) == 15000 && load_word(record + 0x114) == unsigned(i & 7) &&
                load_word(record + 0x118) == 0x27 + 8 * cell<std::uint32_t>(memory, 0x005c2068 + 4 * (i & 7)) &&
                load_word(record + 0x24c) == UINT32_MAX && load_word(record + 0x250) == UINT32_MAX,
                "team defaults, starting coordinates and palette index");
        for (int j = 0; j < 9; ++j)
            require(Team_GetRelation(i, j) == (j == 8 ? 2 : j == i ? 4 : 1), "initial relation matrix");
    }

    constexpr int viewer = 3;
    cell<int>(memory, 0x0074d664) = viewer;
    using Fields = ScenarioTeamFields;
    Fields::get<Fields::side>(viewer) = 4;
    Fields::get<Fields::credits>(viewer) = 2345;
    Fields::get<Fields::override_credits>(viewer) = 2390;
    Fields::get<Fields::cpu>(viewer) = 123;
    Fields::get<Fields::start_x>(viewer) = 920;
    Fields::get<Fields::start_y>(viewer) = 337;
    Team_SetRelation(viewer, 1, 4);
    std::array<std::array<std::byte, 0x274>, 9> expected{};
    for (int i = 0; i < 9; ++i) {
        auto* record = team(memory, i);
        std::memset(record + 0xe0, 0xdf, 0x2c);
        std::memset(record + 0x11c, 0xa5, 0x130);
        auto& copy = expected[i];
        std::memcpy(copy.data(), record, copy.size());
        if (i == viewer) {
            store_word(copy.data(), 1);
            store_word(copy.data() + 4, 1);
        }
        store_word(copy.data() + 0x18, i);
        store_word(copy.data() + 0x1c, 0);
        std::memset(copy.data() + 0xe0, 0, 0x2c);
        copy[0x11c] = std::byte{};
        std::memset(copy.data() + 0x120, 0, 0x12c); // 30 trails and fifteen statistic words.
        for (int offset : {0x254, 0x258, 0x25c}) store_word(copy.data() + offset, 1);
    }
    Team_InitTeamData();
    for (int i = 0; i < 9; ++i)
        require(std::memcmp(team(memory, i), expected[i].data(), expected[i].size()) == 0,
                "team initialization writes exactly the legacy fields, preserving inherited state");
}

void check_relations(LegacyAddressSpace& memory) {
    require(Team_GetRelation(3, 1) == 4 && Team_GetRelation(1, 3) == 1 &&
            Team_GetLowestCommonRelation(1, 3) == 1 && !Team_AgreedRelation(1, 3, 4), "directional relations");
    cell<std::uint8_t>(memory, 0x0074f176) = 1;
    Team_SetRelation(1, 3, 4);
    require(Team_GetRelation(1, 3) == 1, "alliance lock");
    cell<std::uint8_t>(memory, 0x0074f170) = 1;
    Team_SetRelation(1, 3, 4);
    require(Team_AgreedRelation(1, 3, 4), "alliance override");
    cell<std::uint8_t>(memory, 0x0074f176) = cell<std::uint8_t>(memory, 0x0074f170) = 0;
    Team_ForceRelation(1, 1, 1);
    Team_ForceRelation(8, 8, 4);
    Team_ForceRelation(1, 8, 4);
    require(Team_GetRelation(1, 1) == 4 && Team_GetRelation(1, 8) == 2 && Team_GetRelation(8, 8) == 2,
            "self and special-team rules");

    const auto live_ref = memory.allocate(4);
    for (int offset : {0xe4, 0xf4, 0xf8}) {
        auto* occupied = team(memory, 3) + offset;
        store_word(occupied, live_ref.value);
        bool refused = false;
        try { Team_SetRelation(1, 3, 2); }
        catch (const std::runtime_error&) { refused = true; }
        require(refused && Team_GetRelation(1, 3) == 4, "no publication without required live refresh");
        store_word(occupied, 0);
    }
    memory.release(live_ref);
}

void check_stock_scenario(EnginePlatform& platform) {
    auto& memory = platform.memory();
    platform.bind(0x00401bb0, &Team_SetRelation);
    platform.bind(0x0048b780, &AI_FSMAdd);
    install_pack_io(platform);
    AI_FSMInit();
    Team_SetDefaults();
    using Fields = ScenarioTeamFields;
    Fields::get<Fields::side>(0) = 4;
    cell<int>(memory, 0x0074d664) = -1; // This fixture stops before entering the map view.
    cell<int>(memory, 0x0074f288) = 100;
    std::strcpy(cell<char[260]>(memory, 0x0074e81c), "dark\\scenario\\FIXED\\M01F");
    std::strcpy(cell<char[260]>(memory, 0x0074e718), "M01F");
    auto scenario = Textfile_OpenScenario();
    require(Textfile_ApplyScenarioTech(scenario.parser.get()) != 0, "M01F tech");
    Textfile_ResetScenarioTeams();
    require(Textfile_ReadScenarioTeams(scenario.parser.get()) != 0, "M01F stock team blocks");
    require(Team_GetRelation(0, 1) == 1 && Team_GetRelation(0, 2) == 2 &&
            Team_GetRelation(2, 0) == 2 && Team_GetRelation(8, 0) == 2 && Team_GetRelation(0, 0) == 4,
            "M01F parsed alliance changes through real Team_SetRelation");
    require(Fields::get<Fields::side>(0) == 4 && Fields::get<Fields::side>(1) == 1 &&
            Fields::get<Fields::credits>(0) == 4000 && Fields::get<Fields::cpu>(0) == 2350 &&
            Fields::get<Fields::start_x>(0) == 225 && Fields::get<Fields::start_y>(0) == 1160,
            "M01F inherits selected side and applies scenario credits, CPU and start fields");
    AI_FSMClose();
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform platform(argv[1]);
    check_init(platform.memory());
    check_relations(platform.memory());
    check_stock_scenario(platform);
    std::puts("PASS native TEAM defaults/init, directional relations, and stock M01F team blocks");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
