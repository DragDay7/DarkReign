#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "io/packman.h"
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
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

template<class T> void write(void* target, std::size_t offset, const T& value) {
    std::memcpy(static_cast<std::byte*>(target) + offset, &value, sizeof(T));
}
template<class T> T& cell(LegacyWord address) {
    return *EnginePlatform::current().memory().get(LegacyRef<T>{address});
}

// Feed only the fields consumed by PREREQ from the real stock definition
// files. This isolates the graph from sprite, terrain and sound setup.
void load_inputs(const char* filename, bool building) {
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> file(Textfile_Open(filename, 0), Textfile_Close);
    require(bool(file), "Cannot open stock prerequisite input");
    char token[256]{}, symbol[64]{};
    void* type = nullptr;
    std::vector<std::pair<BUILDING_TYPE*, std::string>> upgrades;
    while (Textfile_NextToken(file.get(), token, sizeof(token))) {
        const std::string_view command(token);
        if (command == (building ? "DefineBuildingType" : "DefineUnitType")) {
            require(Textfile_GetArgumentBegin(file.get()) && Textfile_GetString(file.get(), symbol, sizeof(symbol)) &&
                    Textfile_GetArgumentEnd(file.get()), "Invalid stock definition name");
            if (building) {
                auto* b = Build_NewType();
                require(b != nullptr, "Cannot allocate building definition");
                std::strcpy(b->symbol, symbol);
                std::strcpy(b->display_name, symbol);
                type = b;
            } else {
                auto* u = Units_NewType();
                require(u != nullptr, "Cannot allocate unit definition");
                std::strcpy(u->name, symbol);
                std::strcpy(u->label, symbol);
                type = u;
            }
        } else if (type && command == "SetSide") {
            int side{};
            require(Textfile_ParseSetSide(file.get(), 1, &side), "Invalid stock faction");
            if (building) static_cast<BUILDING_TYPE*>(type)->placement = (unsigned(side) & 255U) << 8;
            else static_cast<UNIT_TYPE*>(type)->side = static_cast<std::uint8_t>(side);
        } else if (type && command == "SetRequirements") {
            PrereqId id{}, group{};
            std::array<PrereqId, 8> makers{}, required{};
            std::uint8_t tech{};
            require(Textfile_ParseSetRequirements(file.get(), 1, &id, makers.data(), required.data(), &group, &tech),
                    "Invalid stock prerequisite block");
            write(type, building ? 0x238 : 0xFA2, id);
            write(type, building ? 0x236 : 0xFC4, group);
            write(type, building ? 0x23A : 0xFA4, makers);
            write(type, building ? 0x24C : 0xFB4, required);
            write(type, building ? 0x24A : 0xFC6, tech);
        } else if (type && building && command == "IsUpgradeOf") {
            require(Textfile_GetArgumentBegin(file.get()) && Textfile_GetString(file.get(), symbol, sizeof(symbol)) &&
                    Textfile_GetArgumentEnd(file.get()), "Invalid stock upgrade name");
            upgrades.emplace_back(static_cast<BUILDING_TYPE*>(type), symbol);
        }
    }
    for (const auto& [type, name] : upgrades) {
        auto* parent = Build_FindType(name.c_str());
        require(parent != nullptr, "Stock upgrade parent missing");
        type->upgrade_of = parent;
        parent->upgrade = type;
    }
}

void check(const char* unit_file, const char* building_file, bool expansion) {
    auto& memory = EnginePlatform::current().memory();
    Build_Init();
    Team_SetDefaults();
    Team_SetSide(0, 0);
    Team_SetSide(1, 1);
    Team_ForceRelation(0, 0, 4);
    Team_ForceRelation(0, 1, 1);
    cell<int>(0x0074F284U) = 0;
    load_inputs(unit_file, false);
    load_inputs(building_file, true);
    auto* rig = Units_FindType("FGConstructionCrew");
    auto* hq = Build_FindType("fh1");
    auto* upgraded = Build_FindType("fh2");
    require(rig && hq && upgraded && upgraded->upgrade_of.get() == hq, "Stock prerequisite actors missing");

    // Populate the stock chain boundaries explicitly; no world-placement
    // services are mocked or invoked by this registry fixture.
    auto* placed = Units_AllocateActorStorage();
    auto* detached = Units_AllocateActorStorage();
    auto* building = Build_Alloc();
    placed->id = 101;
    placed->type = rig;
    placed->category = 3;
    placed->flags = unit_on_map;
    detached->id = 102;
    detached->type = rig;
    building->id = 103;
    building->type = upgraded;
    constexpr auto base = ScenarioTeamFields::base;
    auto& head = cell<LegacyRef<UNIT>>(base + 0xE4 + 3 * 4);
    auto& off_map = cell<LegacyRef<UNIT>>(base + 0xE0);
    auto& building_head = cell<LegacyRef<BUILDING>>(base + 0xF8);
    auto& global_building = cell<LegacyRef<BUILDING>>(0x0071792CU);
    auto& building_count = cell<int>(0x00717920U);
    auto& count = ScenarioTeamFields::get<0x108>(0);
    head = memory.reference(placed);
    off_map = memory.reference(detached);
    building_head = global_building = memory.reference(building);
    count = 3;
    building_count = 1;

    PREREQ_Add(0, 255);
    PREREQ_Remove(11, 0);
    bool bad_chain = false;
    try { PREREQ_Init(); }
    catch (const std::logic_error& e) {
        bad_chain = std::string_view(e.what()) == "Prerequisite TEAM unit count does not match published chains";
    }
    require(bad_chain && !PREREQ_IsValid(1) && !cell<LegacyWord>(0x00717A78U) &&
            *reinterpret_cast<const PrereqId*>(reinterpret_cast<const std::byte*>(rig) + 0xFA2) == 11,
            "Failed initialization mutated authored metadata or published records");
    count = 2;
    PREREQ_Init();
    const auto rig_id = PREREQ_WhatIs("fgconstructioncrew"), hq_id = PREREQ_WhatIs("fh1");
    const auto imp = PREREQ_WhatIs("IMPConstructionCrew"), upgraded_id = PREREQ_WhatIs("fh2");
    const auto total = cell<int>(0x00717A74U) - 1;
    require(total == (expansion ? 353 : 232) && rig_id && hq_id && imp && upgraded_id &&
            PREREQ_UnitTypePtr(rig_id) == rig && PREREQ_BuildingTypePtr(hq_id) == hq,
            "Stock definition mapping differs");
    require(PREREQ_HowMany(rig_id, 0) == 1 && PREREQ_HowMany(upgraded_id, 0) == 1 &&
            PREREQ_HowMany(hq_id, 0) == 1 && PREREQ_GetPrereqs(rig_id)[0] == hq_id &&
            PREREQ_GetAllPrereqs(rig_id)[0] == hq_id && PREREQ_CanMake(rig_id, 0) &&
            PREREQ_HavePlans(rig_id, 0) == !expansion, "Stock graph, parent count, or tech gate differs");
    require(PREREQ_TestEquivalent(rig_id, 0, imp) && PREREQ_GetEquivalent(rig_id, 1) == imp &&
            PREREQ_HowManyEquivalent(imp, 0) == 1, "Stock faction equivalence differs");
    PREREQ_Remove(upgraded_id, 0);
    require(!PREREQ_HavePrereqs(rig_id, 0) && !PREREQ_CanMake(rig_id, 0), "Remove did not refresh team availability");
    PREREQ_Add(upgraded_id, 0);
    require(PREREQ_HavePrereqs(rig_id, 0) && PREREQ_CanMake(rig_id, 0), "Add did not restore parent availability");
    PREREQ_StolePlans(rig_id, 1);
    require(PREREQ_HavePlans(rig_id, 1) && PREREQ_HaveStolen(rig_id, 1), "Steal did not publish plans");
    PREREQ_LostPlans(rig_id, 1);
    require(!PREREQ_HavePlans(rig_id, 1) && !PREREQ_HaveStolen(rig_id, 1), "Plan loss did not retire plans");

    const auto table = cell<LegacyWord>(0x00717A78U);
    PREREQ_Done();
    bool released = false;
    try { memory.resolve(table, 1); } catch (const std::out_of_range&) { released = true; }
    require(released && !PREREQ_IsValid(rig_id), "Prerequisite table remained live after teardown");
    PREREQ_Init();
    require(PREREQ_HowMany(PREREQ_WhatIs("FGConstructionCrew"), 0) == 1, "Authored inputs were not restored");
    PREREQ_Done();
    head = off_map = {};
    building_head = global_building = {};
    count = building_count = 0;
    placed->flags = 0;
    Units_RecycleDetachedActor(placed);
    Units_RecycleDetachedActor(detached);
    Units_FlushAvailList();
    Build_Free(building);
    Build_DeAlloc();
    Build_Close();
    Units_ResetTypeRegistry();
    std::printf("PASS %s: %d stock definitions, live-list counts, equivalence, plans, rollback and reinit\n",
                expansion ? "Expansion" : "Original", total);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "PackMan initialization failed");
    check("$GAME/DEFTXT/UNITS.TXT", "$GAME/DEFTXT/BUILD.TXT", false);
    check("$GAME/DEFTXTEX/UNITS.TXT", "$GAME/DEFTXTEX/BUILD.TXT", true);
    PackMan_Done();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
