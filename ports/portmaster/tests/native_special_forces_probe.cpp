#include "ai/ai.h"
#include "core/engine_math_state.h"
#include "core/id.h"
#include "io/packman.h"
#include "world/region.h"
#include "sim/scenario_team_fields.h"
#include "sim/special_forces_record.h"
#include "io/tfendcnd.h"
#include "io/tfparse.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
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

struct Group { int id, team; std::vector<int> members; };

void check(EnginePlatform& engine, const char* scenario, const char* actions,
           const std::vector<Group>& expected, unsigned triggers) {
    auto& memory = engine.memory();
    auto* list = memory.get(LegacyRef<SpecialForceList>{0x00718A90U});
    Region_Init();
    AI_SpecialForcesInit();
    Id_Reset();
    const auto parse = engine.find_function<int (*)(TextfileParser*)>(0x004986A0U);
    require(parse != nullptr, "Missing typed parser");

    // Project only the relevant stock PutUnitAt identities into checked TEAM
    // chains with the real pool. This fixture does not run actor placement.
    std::map<int, UNIT*> actors;
    std::ifstream stock(engine.gamedata() / scenario);
    require(stock.is_open(), "Stock scenario unavailable");
    int team = -1;
    UNIT* withheld = nullptr;
    const auto chain_head = [&](int owner) -> LegacyRef<UNIT>& {
        const auto address = ScenarioTeamFields::base + owner * ScenarioTeamFields::stride + 0xF0U;
        return *memory.get(LegacyRef<LegacyRef<UNIT>>{address});
    };
    const auto enroll = [&](UNIT* actor) {
        auto& head = chain_head(actor->team);
        actor->next = head;
        if (auto* previous = memory.get(head)) previous->previous = memory.reference(actor);
        head = memory.reference(actor);
    };
    for (std::string line; std::getline(stock, line);) {
        if (std::sscanf(line.c_str(), "SetDefaultTeam(%d)", &team) == 1) continue;
        int member{}, x{}, y{};
        char name[64]{};
        if (std::sscanf(line.c_str(), "PutUnitAt(%d %63s %d %d)", &member, name, &x, &y) != 4) continue;
        for (const auto& group : expected) {
            if (std::ranges::find(group.members, member) == group.members.end()) continue;
            require(group.team == team, "Stock unit ownership differs");
            auto* actor = Units_AllocateActorStorage();
            actor->id = member;
            actor->team = static_cast<std::uint8_t>(team);
            actor->category = 3;
            actor->flags = unit_on_map;
            actor->tile_x = x;
            actor->tile_y = y;
            require(actors.emplace(member, actor).second, "Duplicate stock member placement");
            if (member == expected.front().members.back()) withheld = actor;
            else enroll(actor);
        }
    }
    require(withheld != nullptr, "Missing stock rollback member");
    const auto open = [&] {
        auto* file = Textfile_Open(scenario, 0);
        require(file != nullptr, "Cannot open stock parser input");
        return std::unique_ptr<TextfileParser, decltype(&Textfile_Close)>(file, Textfile_Close);
    };
    auto input = open();
    char token[256]{};
    while (Textfile_NextToken(input.get(), token, sizeof(token)) && std::string_view(token) != "DefineSpecialForces") {}
    const auto next_before = next_id();
    bool missing = false;
    try { parse(input.get()); }
    catch (const std::logic_error& error) {
        missing = std::string_view(error.what()) == "Special-forces member is not a live unit on the declared team";
    }
    require(missing && !list->count && !list->head && next_id() == next_before, "Missing actor partially published");
    enroll(withheld);
    input = open();
    unsigned count = 0;
    while (Textfile_NextToken(input.get(), token, sizeof(token))) {
        if (std::string_view(token) == "DefineRegion") require(Textfile_ParseDefineRegion(input.get(), 1), "Region failed");
        if (std::string_view(token) == "DefineSpecialForces") require(parse(input.get()) && ++count <= expected.size(),
                                                                     "Stock special force failed");
    }
    require(count == expected.size() && list->count == static_cast<int>(count), "Stock force count differs");
    std::vector<LegacyWord> allocations;
    auto cell = list->head;
    for (auto it = expected.rbegin(); it != expected.rend(); ++it) {
        require(bool(cell), "Missing stock group cell");
        allocations.push_back(cell.value);
        const auto* node = memory.get(cell);
        const auto* group = AI_IdToSpecialForces(it->id);
        require(group && memory.encode(group) == node->data && group->team == it->team &&
                group->state == -1 && !group->arguments[0] && !group->arguments[1] && !group->arguments[2] &&
                group->units.count == static_cast<int>(it->members.size()) && group->units.modified == -999,
                "Stock group record or order differs");
        allocations.push_back(node->data);
        auto member = group->units.head;
        LegacyRef<SpecialForceCell> previous{};
        for (auto id = it->members.rbegin(); id != it->members.rend(); ++id) {
            require(bool(member), "Missing member cell");
            const auto* m = memory.get(member);
            require(m->data == static_cast<unsigned>(*id) && m->previous == previous &&
                    Units_IdToUnitPtr(*id, it->team) == actors.at(*id), "Stock member identity, order or backlink differs");
            allocations.push_back(member.value);
            previous = member;
            member = m->next;
        }
        require(!member && previous == group->units.tail, "Member tail differs");
        cell = node->next;
    }
    require(!cell, "Unexpected group cell");
    const auto max_id = std::ranges::max_element(expected, {}, &Group::id)->id;
    require(next_id() == std::max(max_id + 1, std::string_view(scenario).ends_with("M01F.scn") ? 1244 : 3283),
            "Stock numeric ID claim differs");

    std::ifstream program(engine.gamedata() / actions);
    require(program.is_open(), "Stock FSM/end actions unavailable");
    unsigned resolved = 0;
    for (std::string line; std::getline(program, line);) {
        const auto start = line.find_first_not_of(" \t");
        int force{}, region{};
        if (start == std::string::npos ||
            std::sscanf(line.c_str() + start, "TriggerSpecialForces( %d %d )", &force, &region) != 2) continue;
        auto* group = AI_IdToSpecialForces(force);
        auto* area = Region_FindRegionID(region);
        require(group && group->state == -1 && area && !(area->type & 255U),
                "Stock trigger group or region did not resolve");
        ++resolved;
    }
    require(resolved == triggers, "Unexpected stock trigger count");
    AI_SpecialForcesClose();
    AI_SpecialForcesClose();
    require(!list->count && !list->head && !AI_IdToSpecialForces(expected.front().id), "Registry survived retirement");
    for (auto address : allocations) {
        bool retired = false;
        try { memory.resolve(address, 1); } catch (const std::out_of_range&) { retired = true; }
        require(retired, "Special-force allocation survived retirement");
    }
    Region_Shutdown();
    for (const auto& [id, actor] : actors) {
        (void)id;
        chain_head(actor->team) = {};
        actor->flags = 0;
        actor->next = actor->previous = {};
        Units_RecycleDetachedActor(actor);
    }
    Units_FlushAvailList();
    std::printf("PASS %s: %u stock forces, %zu member identities, %u trigger region references, rollback and teardown\n",
                scenario, count, actors.size(), resolved);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "Cannot initialize PackMan");
    engine.bind(0x004986A0U, &Textfile_ParseDefineSpecialForces);
    check(engine, "dark/scenario/FIXED/M01F/M01F.scn", "dark/scenario/FIXED/M01F/M01F.FSM",
          {{500, 1, {1239}}, {501, 1, {1237, 1235}}}, 3);
    check(engine, "dark/scenario/FIXED/FGX1/FGX1.scn", "dark/scenario/FIXED/FGX1/fgx1sh.end", {
        {2222, 5, {1421, 1454, 1451, 1436, 1448, 1445, 1442, 1439, 1424, 1403, 1409, 1415, 1400,
                   1406, 1457, 1412, 1418, 1385, 1379, 1376, 1397, 1391, 1388, 1373, 1394}},
        {1111, 5, {1367, 1370, 1352, 1358, 1334, 1361, 1340, 1337, 1343, 1355, 1331}},
        {4444, 1, {3283, 3285, 3287, 3289}},
    }, 1);
    PackMan_Done();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
