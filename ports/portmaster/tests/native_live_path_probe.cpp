#include "ai/ai_team.h"
#include "world/cre.h"
#include "core/dk_numeric.h"
#include "render/effect_records.h"
#include "render/effects.h"
#include "core/line.h"
#include "world/map.h"
#include "world/path.h"
#include "world/pathsrch.h"
#include "world/pathsrch_astar_budget.h"
#include "world/pathsrch_records.h"
#include "sim/scenario_team_fields.h"
#include "world/stratmap.h"
#include "io/tfovl.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;

auto& memory() { return EnginePlatform::current().memory(); }
template<class T> T& at(LegacyWord address) { return *memory().get(LegacyRef<T>{address}); }
MAPCELL& tile(int x, int y) { return *Line_GetElement(x, y, __FILE__, __LINE__); }

void require(bool test, const char* message) {
    if (!test) throw std::runtime_error(message);
}

void check_budget_order() {
    unsigned work = 0;
    const auto run = [&](unsigned goal) {
        return Pathsrch_RunAStarBudget([&] { return std::optional{work + 1}; },
            [&](unsigned node) { return node == goal; }, [&] { ++work; },
            [&] { return work == 2; }, [&] { return work == 2; });
    };
    require(run(3) == AStarBudgetResult::pending && work == 2,
            "per-call budget yields before the matching per-unit cutoff");
    work = 0;
    require(run(2) == AStarBudgetResult::finished && work == 2,
            "a goal popped at the budget boundary still completes");
}

UNIT* publish(UNIT_TYPE* type, int id, int x, int y) {
    auto* unit = Units_AllocateActorStorage();
    unit->id = id;
    unit->type = type;
    unit->team = 1;
    unit->category = unit->map_level = 1;
    unit->tile_x = x;
    unit->tile_y = y;
    unit->flags = unit_on_map;
    // Publish only the occupancy fields consumed by this isolated search.
    store_word(tile(x, y).pad_0x00, memory().encode(unit));
    return unit;
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x0046CC50U, &Units_UnitAtMapLevel);
    engine.bind(0x00405820U, &Path_Clear);
    engine.bind(0x00405890U, &Path_Push);
    engine.bind(0x00407220U, &Pathsrch_ProcessQueue);
    const auto dispatch = engine.find_function<decltype(&Pathsrch_ProcessQueue)>(0x00407220U);
    require(dispatch, "typed dispatcher");

    Effects_Init();
    require(Textfile_LoadEffectTypes("$GAME\\deftxt\\TRNEFF.TXT", 0), "unmodified stock terrain rules");
    const auto* effect = Effects_FindSymbol("Foot");
    require(effect, "stock Foot mobility");
    constexpr char map[] = "dark\\scenario\\FIXED\\M01F\\M01F.map";
    Map_LoadTerrainLayer(map);
    std::memcpy(memory().resolve(0x0074EA24U, sizeof(map)), map, sizeof(map));
    CRE_Init();
    Path_Init();
    Pathsrch_Init(50, 50, 200);
    Pathsrch_Reset();
    auto* type = Units_NewType();
    require(type, "native unit type storage");
    store_word(reinterpret_cast<std::byte*>(type) + 0xEC, memory().encode(effect));

    // Locate a real, level, uniform Foot corridor; do not repaint the terrain.
    int sx = 0, sy = 0;
    for (int y = 2; y < map_height() - 2 && !sx; ++y) {
        for (int x = 2; x < map_width() - 5 && !sx; ++x) {
            const auto region = CRE_Get_Region_For_X_Y(effect->index, x, y);
            const auto height = tile(x, y).height_word & 31U;
            const auto speed = Units_GetTileEffects(type, x, y, nullptr, nullptr);
            bool same = region && speed > 0;
            for (int dx = 1; dx <= 3 && same; ++dx) {
                same = (tile(x + dx, y).height_word & 31U) == height &&
                       Units_GetTileEffects(type, x + dx, y, nullptr, nullptr) == speed &&
                       CRE_Get_Region_For_X_Y(effect->index, x + dx, y) == region;
            }
            if (same) { sx = x; sy = y; }
        }
    }
    require(sx && sy, "stock flat Foot corridor");
    auto* walker = publish(type, 73, sx, sy);
    const auto ref = memory().encode(walker);
    auto& path = at<PATH>(ref + 0x1A8);
    Path_New(&path);
    walker->path_target_x = sx + 3;
    walker->path_target_y = sy;
    require(!Pathsrch_PrepareLine(walker), "stock mode-3 request producer");
    auto& ring = at<PATH_UNIT_QUEUE[9]>(0x0074F534U)[1];
    auto& marks = at<LegacyRef<std::uint8_t>>(0x0074F4ECU);
    check_budget_order();
    auto* blocker = publish(type, 74, sx + 1, sy);
    require(!engine.find_function<decltype(&Units_GetTileEffects)>(0x0046CFA0U),
            "terrain callback deliberately unbound: search must use linked terrain logic");
    dispatch();
    int step_x{}, step_y{};
    require(!ring.count && path.count >= 3, "stock A* must route around a blocked neighbor");
    while (path.count) {
        require(Path_Pop(&path, &step_x, &step_y) && (step_x != sx + 1 || step_y != sy),
                "ordinary stationary occupant is not traversable");
    }
    require(step_x == sx + 3 && step_y == sy, "blocked-neighbor detour reaches the exact goal");
    Pathsrch_PrepareLine(walker);
    const auto second_read = ring.read_index;
    const auto second_mark = memory().get(marks)[sy];
    // A stock move-state-1 occupant is explicitly traversable by A*.
    store_word(reinterpret_cast<std::byte*>(blocker) + 0x188, 1);
    dispatch();
    require(!ring.count && ring.read_index == second_read + 1 && at<std::uint8_t>(ref + 0x1E8) == 1 &&
            at<unsigned>(ref + 0x188) == 3 && walker->tile_x == sx && walker->tile_y == sy &&
            path.count >= 3 && at<unsigned>(0x0074F520U) >= 4 && memory().get(marks)[sy] != second_mark &&
            !at<LegacyWord>(0x0074F4F0U), "stock result 3 publishes path, work, ready byte, but does not move the actor");
    int previous_x = sx, previous_y = sy;
    while (path.count) {
        int x{}, y{};
        require(Path_Pop(&path, &x, &y) && std::abs(x - previous_x) <= 1 && std::abs(y - previous_y) <= 1 &&
                (x != previous_x || y != previous_y), "reconstructed path pops in adjacent travel order");
        previous_x = x;
        previous_y = y;
    }
    require(previous_x == sx + 3 && previous_y == sy, "reconstructed path reaches exact goal");

    const auto normal_budget = at<unsigned>(0x0074F52CU);
    at<unsigned>(0x0074F52CU) = 100;
    Pathsrch_PrepareLine(walker);
    const auto read = ring.read_index;
    const auto completed_mark = memory().get(marks)[sy];
    dispatch();
    require(ring.count == 1 && ring.read_index == read && !path.count &&
            !at<std::uint8_t>(ref + 0x1E8) && memory().get(marks)[sy] == completed_mark,
            "dispatcher reserves its final 100 work units and leaves the queue intact");
    at<unsigned>(0x0074F52CU) = normal_budget;
    dispatch();
    require(!ring.count && path.count >= 3 && at<std::uint8_t>(ref + 0x1E8),
            "restoring the dispatch budget completes the deferred request");
    Path_Clear(&path);
    auto& controller = ScenarioTeamFields::get<ScenarioTeamFields::type>(1);
    const auto original_controller = controller;
    auto& strategy_slot = at<StoredData<STRATEGY_MAP>>(0x005EB7E8U);
    require(!strategy_slot, "human searches completed with no strategy map");
    auto* strategy = Strategy_Map_New((map_width() + 7) / 8, (map_height() + 7) / 8, 8);
    const auto ai_ref = memory().allocate(sizeof(AI_TEAM));
    auto* ai_team = memory().get(LegacyRef<AI_TEAM>{ai_ref.value});
    *ai_team = {};
    ai_team->index = 1;
    AITeam_TargetsNew(ai_team, strategy->field_0x28, strategy->field_0x24);
    strategy->teams[1] = ai_team;
    strategy_slot = strategy;
    controller = 2;
    auto* destination_row = ai_team->targets.get()[sy / 8].get();
    auto& destination = *destination_row[(sx + 3) / 8].get();
    const auto hyps = Line_GetHyps(3, 0, __FILE__, __LINE__);
    const auto inverse = at<float[16 * 256]>(0x00747BD0U)[effect->maximum_passable];
    const auto base = static_cast<float>(static_cast<double>(hyps) * inverse * 0x1.47ae14p-7f);
    const auto check_weight = [&](float weight, float scale) {
        destination.death_differential = weight;
        const auto bits = std::bit_cast<unsigned>(weight);
        Pathsrch_PrepareLine(walker);
        dispatch();
        const auto* cells = at<StoredData<StoredData<PATH_CELL>>>(0x0074F4E8U).get()[sy].get();
        require(!ring.count && path.count >= 3 && at<std::uint8_t>(ref + 0x1E8) == 1 &&
                cells[sx].score == static_cast<std::uint16_t>(ftol_low_word(scale * base)) &&
                std::bit_cast<unsigned>(destination.death_differential) == bits,
                "AI search applies the stock unsigned weight test without mutating the strategy map");
        Path_Clear(&path);
    };
    check_weight(std::bit_cast<float>(0x7FC00000U), 1.0F);
    check_weight(-2.0F, 2.0F);
    strategy->teams[1] = nullptr;
    AITeam_TargetsDelete(ai_team);
    memory().release(ai_ref);
    Strategy_Map_Delete(strategy);
    strategy_slot = nullptr;
    controller = original_controller;

    for (auto* actor : {blocker, walker}) {
        store_word(tile(actor->tile_x, actor->tile_y).pad_0x00, 0);
        actor->flags = 0;
        Units_RecycleDetachedActor(actor);
    }
    Units_FlushAvailList();
    Pathsrch_Shutdown();
    Path_Shutdown();
    CRE_Shutdown();
    Line_Closedown();
    Effects_Shutdown();
    std::puts("PASS stock M01F mode-3 A*: linked terrain, detours, exact paths, dispatch budget and strategy weighting");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native live path: %s\n", error.what());
    return 1;
}
