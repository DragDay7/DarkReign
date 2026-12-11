#include "ai/aip.h"
#include "ai/ai.h"
#include "sim/build.h"
#include "sim/endcond.h"
#include "core/genllist.h"
#include "io/packman.h"
#include "sim/prereq.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"
#include "io/textfile.h"
#include "io/tfparse.h"
#include "sim/unitinit.h"

#include <array>
#include <cmath>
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

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

auto& memory() { return EnginePlatform::current().memory(); }

void path(LegacyWord slot, const char* value) {
    const auto bytes = std::strlen(value) + 1;
    std::memcpy(memory().resolve(slot, bytes), value, bytes);
}

template<class T> void write(void* record, std::size_t offset, const T& value) {
    std::memcpy(static_cast<std::byte*>(record) + offset, &value, sizeof(value));
}

// As in native_prereq_probe, extract the actual stock symbol, side,
// requirements and upgrade records without unrelated art or sound loading.
void load_prereq_inputs(const char* filename, bool building) {
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> file(Textfile_Open(filename, 0), Textfile_Close);
    require(bool(file), "Cannot open stock definition input");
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
                type = b;
            } else {
                auto* u = Units_NewType();
                require(u != nullptr, "Cannot allocate unit definition");
                std::strcpy(u->name, symbol);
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

void check(const char* filename, int period, int budget, int reserve, const char* transport, const char* first_item,
           int first_nodes) {
    const auto load = EnginePlatform::current().find_function<decltype(&AIP_load_AIP)>(0x00412610U);
    const auto retire = EnginePlatform::current().find_function<decltype(&AIP_Delete)>(0x00412A80U);
    require(load && retire && !load("$GAME\\aip\\absent-native-profile.aip"), "typed entry points and missing file");
    auto* aip = load(filename);
    const auto name = std::string_view(filename).substr(std::string_view(filename).find_last_of('\\') + 1);
    require(aip && aip->name == name && aip->recompute_strategy_period == period &&
            aip->inverted_strategy_period == ~period && aip->danger_diminishment == 1.0f, "stock scalar fields and basename");
    require((transport && aip->transport_prereq == PREREQ_WhatIs(transport)) || (!transport && !aip->transport_prereq),
            "stock transport prerequisite");
    require(aip->budgets[0] == 0 && aip->reserves[0] == 0 &&
            aip->budgets[1] == budget && aip->reserves[1] == reserve, "budget and reserve table");
    const auto* program = aip->program.get();
    const auto* first = program->accounts[0].get();
    require(first && first->levels[0].priority == 19 && first->levels[0].kind == 0 &&
            first->levels[0].count == first_nodes &&
            first->levels[0].nodes[0].prereq == PREREQ_WhatIs(first_item), "first ordered account level and node");
    require(static_cast<bool>(program->accounts[1]) == (budget > 0) && !program->accounts[3],
            "ordered account slots");
    if (period == 20) {
        const auto fg = PREREQ_MapPrereqIdToUnitId(PREREQ_WhatIs("FGMercenary"));
        require(std::abs(aip->unit_weights[fg] - 1.1f) < .00001f && aip->recon_period == 150 &&
                aip->repair_buildings == 1 && aip->max_matching_force_ratio == 1.4, "base matching and scalar defaults");
    } else if (!budget) {
        const auto fg = PREREQ_MapPrereqIdToBuildingId(PREREQ_WhatIs("fg"));
        require(aip->building_positions[fg] == 2 && aip->building_weights[fg] == 1.0f && aip->tactical_ai == 2 &&
                aip->generic_ground_ratio == -1.0, "expansion matching positions and typed scalar fallback");
    }

    const auto aip_ref = memory().encode(aip), nodes_ref = memory().encode(first->levels[0].nodes.get());
    const auto saved = aip->reserves;
    aip->reserves = aip->budgets;
    bool refused = false;
    try { retire(aip); } catch (const std::invalid_argument&) { refused = true; }
    require(refused && memory().allocation_size({aip_ref}) == sizeof(AIP), "duplicate ownership must not partially retire");
    aip->reserves = saved;
    retire(aip);
    for (auto ref : {aip_ref, nodes_ref}) {
        bool released = false;
        try { (void)memory().resolve(ref, 1); } catch (const std::out_of_range&) { released = true; }
        require(released, "AIP or a child allocation leaked");
    }
    require(PREREQ_WhatIs(first_item) != 0, "AIP retirement touched borrowed definitions");
    std::printf("PASS stock AIP %.*s: scalars, matches, accounts and ownership\n", static_cast<int>(name.size()), name.data());
}

void check_extra_rows(bool expansion) {
    constexpr const char* filename = "aip_profile_rows.aip";
    if (!expansion) {
        bool rejected = false;
        try { (void)AIP_load_AIP(filename); }
        catch (const std::runtime_error& error) {
            rejected = std::string_view(error.what()) == "Unknown AIP construction symbol: SHGroundTransporter";
        }
        require(rejected, "unresolved account symbol must refuse, not substitute prerequisite ID 1");
        return;
    }
    auto* aip = AIP_load_AIP(filename);
    auto* other = AIP_load_AIP(filename);
    require(aip && other, "load authored nonempty matchup and construction rows");
    const auto* account = aip->program->accounts[0].get();
    const auto& first = account->levels[0];
    const auto& second = account->levels[1];
    require(account->count == 2 && first.kind == 1 && first.nodes[0].remaining == 3 &&
            second.kind == 2 && second.nodes[0].remaining == 0, "stock node initialization by build type");
    const auto index = PREREQ_MapPrereqIdToUnitId(PREREQ_WhatIs("IMPSPA"));
    auto* borrowed = PREREQ_UnitTypePtr(PREREQ_WhatIs("FGConstructionCrew"));
    require(aip->opposing_units[index].get() == borrowed && aip->opposing_amounts[index] == 2.25f,
            "match-up stores the real opposing definition as a weak reference");
    const auto original = aip->reserves;
    aip->reserves = other->reserves;
    bool rejected = false;
    try { AIP_Delete(aip); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && other->reserves[0] == 0, "retirement must not free a different profile's allocation");
    aip->reserves = original;
    AIP_Delete(aip);
    AIP_Delete(other);
    require(PREREQ_UnitTypePtr(PREREQ_WhatIs("FGConstructionCrew")) == borrowed,
            "retirement must not free a borrowed opposing definition");
    std::puts("PASS authored AIP matchup, build kinds and cross-profile ownership");
}

void definitions(const char* edition) {
    Build_Init();
    Team_SetDefaults();
    const std::string root = std::string("$GAME\\") + edition + '\\';
    load_prereq_inputs((root + "UNITS.TXT").c_str(), false);
    load_prereq_inputs((root + "BUILD.TXT").c_str(), true);
    PREREQ_Init();
}

void release_definitions() {
    PREREQ_Done();
    Build_Close();
    Units_ResetTypeRegistry();
}

void check_registry() {
    AI_AIPInit();
    const auto set_name = [](END_STATE* state, const char* name) {
        std::strcpy(reinterpret_cast<char*>(state->unknown_0x24), name);
    };
    auto* tree = static_cast<END_TREE*>(dk_calloc(1, sizeof(END_TREE)));
    Endcond_InitCondTree(tree);
    tree->states = GLL_Create();
    auto* first = static_cast<END_STATE*>(dk_calloc(1, sizeof(END_STATE)));
    auto* second = static_cast<END_STATE*>(dk_calloc(1, sizeof(END_STATE)));
    set_name(first, "aip_warning.aip");
    set_name(second, "absent.aip");
    require(!GLL_Add(tree->states.get(), first) && !GLL_Add(tree->states.get(), second), "Build AIP preload fixture");
    Endcond_AdoptTree(tree, 1, true);
    ScenarioTeamFields::get<ScenarioTeamFields::type>(1) = 2;
    const auto profile_word = [](const END_STATE* state) { return load_word(state->unknown_0x24 + 0x10); };
    const auto count = [] { return load_word(memory().resolve(0x00718AB8U, 4)); };
    auto* expansion_warning = memory().get(LegacyRef<int>{0x0074D708U});
    auto* base_warning = memory().get(LegacyRef<int>{0x0074D70CU});
    *expansion_warning = 23;
    *base_warning = 0;
    bool refused = false;
    try { Endcond_LoadAIPs(); }
    catch (const std::runtime_error& error) {
        refused = std::string_view(error.what()) == "Missing condition AIP: absent.aip";
    }
    require(refused && !count() && !profile_word(first) && !profile_word(second) &&
            *expansion_warning == 23 && !*base_warning, "Failed AIP preload was not atomic");
    set_name(second, "m01f.aip");
    Endcond_LoadAIPs();
    const auto first_ref = profile_word(first), second_ref = profile_word(second);
    require(count() == 2 && first_ref && second_ref && first_ref != second_ref &&
            *expansion_warning == 23 && *base_warning == 1,
            "Authored states did not receive independently owned profiles");
    Endcond_CloseInitialTrees();
    AI_AIPClose();
    require(!count(), "AIP registry retained profiles after close");
    for (const auto profile : {first_ref, second_ref}) {
        bool released = false;
        try { (void)memory().resolve(profile, 1); } catch (const std::out_of_range&) { released = true; }
        require(released, "AIP registry close leaked a profile");
    }
    *expansion_warning = *base_warning = 0;
    std::puts("PASS stock AIP registry: failed preload rollback, retry, independent profiles and teardown");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x00412610U, &AIP_load_AIP);
    engine.bind(0x00412A80U, &AIP_Delete);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "PackMan initialization failed");
    path(0x0074D7CEU, ".");
    path(0x0074DFF4U, "$GAME\\aip");
    path(0x0074E81CU, "$GAME\\scenario\\FIXED\\M01F");
    definitions("deftxt");
    check("$GAME\\scenario\\FIXED\\M01F\\m01f.aip", 20, 40, 9500, nullptr, "ih1", 2);
    check_extra_rows(false);
    check_registry();
    release_definitions();
    store_word(memory().resolve(0x0074D704U, 4), 1);
    path(0x0074E81CU, "$GAME\\scenario\\FIXED\\FGX1");
    definitions("deftxtex");
    check("$GAME\\scenario\\FIXED\\FGX1\\fgx1shfu.aip", 40, 20, 3000, "SHGroundTransporter", "shh1", 2);
    check("$GAME\\scenario\\FIXED\\FGX1\\gbehave.aip", 40, 0, 0, "FGGroundTransporter", "FGConstructionCrew", 1);
    check_extra_rows(true);
    release_definitions();
    PackMan_Done();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native AIP: %s\n", error.what());
    return 1;
}
