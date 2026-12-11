#include "sim/ap.h"
#include "sim/ap_record.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/building_type_records.h"
#include "sim/buildid.h"
#include "sim/prereq.h"
#include "sim/scenario_team_fields.h"
#include "shell_session.h"
#include "tactics_setup.h"
#include "sim/team.h"
#include "io/tfscen.h"
#include "sim/unitinit.h"
#include "sim/unitact.h"
#include "core/line.h"
#include "sim/unitmisc.h"
#include "sim/unit_type_record.h"

#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class T> T& cell(LegacyWord address) {
    return *EnginePlatform::current().memory().get(LegacyRef<T>{address});
}

template<class F> void refuses(F run, std::string_view expected) {
    try { run(); }
    catch (const std::logic_error& error) {
        require(std::string_view(error.what()) == expected, "Unexpected AP refusal");
        return;
    }
    throw std::runtime_error("AP call unexpectedly succeeded");
}

std::vector<BUILDING*> team_buildings(int team) {
    std::vector<BUILDING*> actors;
    if (!(Team_GetRelation(0, team) & 7)) return actors;
    const auto head = ScenarioTeamFields::base + ScenarioTeamFields::stride * team + 0xF8U;
    for (auto* actor = cell<StoredData<BUILDING>>(head).get(); actor; actor = actor->team_next.get())
        actors.push_back(actor);
    return actors;
}

const AP_MakerSlot& slot(int team, int type) {
    return cell<AP_MakerSlot>(0x00732FC0U + (team * ap_unit_capacity + type) * sizeof(AP_MakerSlot));
}

void verify_closed() {
    require(!cell<int>(0x005D26BCU) && !cell<LegacyWord>(0x005D26C0U), "AP lifecycle cells retained state");
    for (int team = 0; team < ScenarioTeamFields::count; ++team)
        for (int type = 0; type < ap_unit_capacity; ++type) {
            const auto& queue = slot(team, type);
            require(!queue.primary.pointer && queue.primary.id == -1 && !queue.makers && !queue.paused &&
                    !queue.priority && !queue.general_paused && !queue.primary_paused,
                    "Closed AP slot retained mission state");
        }
}

void check(EnginePlatform& engine) {
    auto& enabled = cell<std::int8_t>(0x0074F161U);
    enabled = 0;
    AP_Init();
    require(!AP_IsEnabled() && !cell<int>(0x005D26BCU), "Disabled AP initialized");
    AP_Close();
    enabled = 1;
    refuses([] { AP_Init(); }, "AP requires initialized prerequisites");
    require(AP_IsEnabled() == 1 && !cell<int>(0x005D26BCU), "Cold AP changed its lifecycle state");

    engine.bind(0x004730C0U, &Units_NewAt);
    engine.bind(0x004C5480U, &Build_NewAtCompleted);
    engine.bind(0x004A1E00U, &Units_SOrderFollowLocalTrail);
    Tactics_ApplyScenarioEdition(false);
    Tactics_SetScenarioDir(0);
    Tactics_SetScenarioName("M01F");
    Tactics_PrepareScenarioTeams(0, 0);
    Textfile_LoadInitialScenario(nullptr);
    struct CloseWorld { ~CloseWorld() { Textfile_CloseInitialScenario(); } } close_world;
    PREREQ_Init();
    struct CloseSystems { ~CloseSystems() { PREREQ_Done(); AP_Close(); } } close_systems;

    AP_Init();
    BUILDING* duplicate_of = nullptr;
    for (int team = 0; team < ScenarioTeamFields::count && !duplicate_of; ++team)
        for (int type = 0; type < Units_UnitTypeCount() && !duplicate_of; ++type)
            if (const auto* list = AP_GetSpecificMakeList(team, type); list && list->head)
                duplicate_of = BuildId_Ptr(engine.memory().get(LegacyRef<BUILD_ID>{list->head->data_word}));
    require(duplicate_of, "M01F did not enroll any stock AP maker");
    AP_Close();
    // The stock opening has makers but no matching pair for the primary-order fixture.
    // Add one real instance of a stock maker without changing the authored SCN file.
    BUILDING* duplicate = nullptr;
    for (int y = 1; y < map_height() - 1 && !duplicate; ++y)
        for (int x = 1; x < map_width() - 1 && !duplicate; ++x)
            if (Build_CanBuildHere(duplicate_of->type.get(), x, y, nullptr, nullptr))
                duplicate = Build_NewAtCompleted(duplicate_of->type.get(), duplicate_of->team, -1, x, y);
    require(duplicate, "No valid tile for the stock competing-maker fixture");

    for (int attempt = 0; attempt < 2; ++attempt) {
        AP_Init();
        refuses([] { AP_Init(); }, "AP is already initialized");
        require(cell<int>(0x005D26BCU) == 1, "Enabled AP did not initialize");
        unsigned covered = 0, excluded = 0;
        BUILDING* first = nullptr;
        BUILDING* last = nullptr;
        int chosen = -1;
        LegacyWord freed_list = 0, freed_handle = 0;
        for (int team = 0; team < ScenarioTeamFields::count; ++team) {
            const auto actors = team_buildings(team);
            for (int type = 0; type < Units_UnitTypeCount(); ++type) {
                const auto product = PREREQ_WhatIs(Units_GetTypePtr(type)->name);
                std::vector<BUILDING*> expected;
                BUILDING* expected_primary = nullptr;
                for (auto* actor : actors) {
                    const auto maker = PREREQ_WhatIs(actor->type->symbol);
                    if (!PREREQ_CanThisMakeThat(maker, product, team)) continue;
                    expected_primary = actor;
                    if (actor->type->flags & 0x40U) expected.push_back(actor);
                }
                auto* list = AP_GetSpecificMakeList(team, type);
                require(AP_PrimaryMakerOfThisUnitType(team, type) == expected_primary &&
                        (!list || list->count == static_cast<int>(expected.size())) &&
                        (list != nullptr) == !expected.empty(), "Stock AP maker selection differs");
                if (!list) { ++excluded; continue; }
                ++covered;
                auto* node = list->head.get();
                for (auto* actor : expected) {
                    require(node, "Short AP maker list");
                    auto* id = engine.memory().get(LegacyRef<BUILD_ID>{node->data_word});
                    require(BuildId_Ptr(id) == actor, "AP did not preserve stock TEAM-list order or identity");
                    node = node->next.get();
                }
                require(!node, "Long AP maker list");
                if (expected.size() > 1 && expected.front()->type.get() == expected.back()->type.get() && !first) {
                    first = expected.front();
                    last = expected.back();
                    chosen = type;
                    freed_list = engine.memory().encode(list);
                    freed_handle = list->head->data_word;
                }
            }
        }
        require(covered && excluded && first && last && chosen >= 0, "Stock AP fixture did not cover competing makers");
        const auto original_count = AP_GetSpecificMakeList(first->team, chosen)->count;
        AP_AddBuilding(first);
        require(AP_GetSpecificMakeList(first->team, chosen)->count == original_count, "AP added a duplicate maker");
        require(Units_AddToConstructQueue(chosen, first->id) == 1, "Cannot queue a real construction order");
        refuses([&] { AP_SetPrimaryBuilding(first, 1, 0); }, "AP startup cannot transfer pending building orders");
        require(AP_PrimaryMakerOfThisUnitType(first->team, chosen) == last &&
                Units_QueuedOrdersForBuilding(first->id) == 1, "AP refusal changed the primary or order");
        Units_ClearConstructQueue();
        AP_SetPrimaryBuilding(first, 1, 0);
        AP_SetPrimaryBuilding(last, 0, 0);
        require(AP_PrimaryMakerOfThisUnitType(first->team, chosen) == first &&
                slot(first->team, chosen).priority == 1 && first->primary && !last->primary,
                "AP ignored primary priority or failed to clear an equivalent maker");
        AP_SetPrimaryBuilding(last, 0, 1);
        require(AP_PrimaryMakerOfThisUnitType(first->team, chosen) == last && !first->primary && last->primary,
                "AP did not replace and clear the earlier primary");
        if (attempt == 1) PREREQ_Done(); // Stock teardown may close PREREQ first.
        AP_Close();
        AP_Close();
        verify_closed();
        for (const auto address : {freed_list, freed_handle}) {
            try {
                (void)engine.memory().allocation_size({address});
                throw std::runtime_error("AP leaked a maker list or handle");
            } catch (const std::out_of_range&) {}
        }
        std::printf("M01F pass %d: %u stocked slots, %u empty slots\n", attempt + 1, covered, excluded);
    }
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    ShellSession shell;
    shell.open();
    check(engine);
    std::puts("PASS stock AP startup, maker order, primary priority, refusal and teardown");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
