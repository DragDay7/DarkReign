#include "ai/ai_match.h"
#include "ai/ai_parts.h"
#include "ai/ai_team.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "core/engine_math_state.h"
#include "core/id.h"
#include "io/iparse_records.h"
#include "core/line.h"
#include "world/map.h"
#include "world/stratmap.h"
#include "sim/team.h"
#include "io/tfbuild.h"
#include "io/tfparse.h"
#include "sim/unit_actor_record.h"
#include "sim/unitinit.h"

#include <array>
#include <bit>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

auto& memory() { return EnginePlatform::current().memory(); }
template<class T> T& at(LegacyWord word) { return *memory().get(LegacyRef<T>{word}); }
std::byte* squad_slot(UNIT* unit) { return memory().resolve(memory().encode(unit) + 0x1EC, 4); }

std::vector<LegacyWord> payloads(const AiTeamList& list) {
    std::vector<LegacyWord> result;
    LegacyWord previous = 0;
    for (auto word = load_word(&list.head); word;) {
        require(result.size() < static_cast<unsigned>(list.count), "list count or cycle");
        const auto& cell = at<C_LIST_CELL>(word);
        require(load_word(&cell.previous) == previous, "list backward link");
        result.push_back(load_word(&cell.data));
        previous = word;
        word = load_word(&cell.next);
    }
    require(previous == load_word(&list.tail) && result.size() == static_cast<unsigned>(list.count),
            "list tail or length");
    return result;
}

LegacyWord append_fixture_cell(AiTeamList& list, LegacyWord payload) {
    const auto ref = memory().allocate(sizeof(C_LIST_CELL));
    auto& cell = at<C_LIST_CELL>(ref.value);
    store_word(&cell.data, payload);
    cell.previous = list.tail;
    if (list.tail) store_word(&list.tail->next, ref.value);
    else store_word(&list.head, ref.value);
    store_word(&list.tail, ref.value);
    ++list.count;
    return ref.value;
}

struct FixtureSquad {
    explicit FixtureSquad(AI_TEAM* owner) : block(memory().allocate(0x4C)), members(at<AiTeamList>(block.value + 8)) {
        members = {-999, {}, 0, {}, {}};
        at<LegacyWord>(block.value + 0x48) = memory().encode(owner);
        at<int>(block.value + 0x34) = 92;
        at<int>(block.value + 0x38) = 37;
        at<int>(block.value + 0x3C) = 55;
    }
    void verify_strength() const {
        require(at<int>(block.value + 0x34) == 92 && at<int>(block.value + 0x38) == 37 &&
                at<int>(block.value + 0x3C) == 55, "retail list-only removal changed squad strength");
    }
    LegacyRef<void> block;
    AiTeamList& members;
};

void released(LegacyWord word) {
    bool gone = false;
    try { (void)memory().resolve(word, 1); } catch (const std::out_of_range&) { gone = true; }
    require(gone, "owned AI list cell remained live");
}

void consumer_definitions(BUILDING_TYPE* water, BUILDING_TYPE* mineral) {
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> input(
        Textfile_Open("$GAME\\deftxt\\BUILD.TXT", 0), Textfile_Close);
    require(bool(input), "open stock BUILD.TXT for consumer records");
    bool sale = false, supply = false;
    BUILDING_TYPE* current = nullptr;
    char token[128]{}, symbol[64]{};
    while ((!sale || !supply) && Textfile_NextToken(input.get(), token, sizeof(token))) {
        const std::string_view command(token);
        if (command == "DefineBuildingType") {
            require(Textfile_GetArgumentBegin(input.get()) &&
                    Textfile_GetString(input.get(), symbol, sizeof(symbol)) && Textfile_GetArgumentEnd(input.get()),
                    "read stock building symbol");
            current = std::string_view(symbol) == "fglp" ? water : std::string_view(symbol) == "fgpp" ? mineral : nullptr;
        } else if (current == water && command == "SetResourceSale") {
            require(Textfile_ParseSetResourceSale(water, input.get(), 1), "read actual launch pad sale directive");
            sale = true;
        } else if (current == mineral && command == "SupplyResource") {
            require(Textfile_ParseSupplyResource(mineral, input.get(), 1), "read actual power generator supply directive");
            supply = true;
        }
    }
    require(sale && supply && water->resources[0].sale_amount == 100 && mineral->resources[1].supplied == 2,
            "stock consumer records were not parsed");
}

std::vector<LegacyWord> consumers(const AibuildTeamList& list, std::vector<LegacyWord>* cells = nullptr) {
    std::vector<LegacyWord> ids;
    for (auto word = list.head.value; word; word = at<AibuildTeamListCell>(word).next.value) {
        require(ids.size() < static_cast<unsigned>(list.count), "consumer list count or cycle");
        ids.push_back(at<AibuildTeamListCell>(word).payload);
        if (cells) cells->push_back(word);
    }
    require(ids.size() == static_cast<unsigned>(list.count), "consumer list length");
    return ids;
}

std::vector<LegacyWord> check_buildings(EnginePlatform& engine, AI_TEAM& team, BUILDING& water, BUILDING& mineral) {
    const auto add = engine.find_function<decltype(&AI_Parts_AddBuildingToTeam)>(0x00458250U);
    require(add, "typed building enrollment hook");
    auto& water_list = team.construction.lists[AibuildTeamConstruction::consumer_water];
    auto& mineral_list = team.construction.lists[AibuildTeamConstruction::consumer_mineral];
    const auto target = [&](int y, int x) { return team.targets[y][x].get(); };
    auto* maximum = memory().resolve(memory().encode(&team) + 0x80, 4);
    const auto set_target = [&](int y, int x, float value) {
        store_word(&target(y, x)->priority_34, std::bit_cast<LegacyWord>(value));
    };
    const auto wid = static_cast<LegacyWord>(water.id), mid = static_cast<LegacyWord>(mineral.id);
    std::array<std::byte, sizeof(BUILDING)> original{};
    std::memcpy(original.data(), &water, original.size());
    set_target(4, 2, 6.0f);
    set_target(2, 4, 99.0f);
    set_target(1, 4, 3.0f);
    team.maximum_control_distance = 123;
    store_word(maximum, std::bit_cast<LegacyWord>(1.0f));
    add(&water);
    require(consumers(water_list) == std::vector{wid} && !mineral_list.count &&
            load_word(maximum) == std::bit_cast<LegacyWord>(6.0f) && team.maximum_control_distance == 123 &&
            load_word(&target(4, 2)->priority_34) == std::bit_cast<LegacyWord>(6.0f) &&
            std::memcmp(original.data(), &water, original.size()) == 0,
            "stock water consumer must sample the intended cell and leave actor and cell unchanged");
    add(&mineral);
    require(consumers(mineral_list) == std::vector{mid} && load_word(maximum) == std::bit_cast<LegacyWord>(6.0f),
            "stock mineral consumer must not lower an ordered maximum");
    store_word(maximum, 0x7FC00001U);
    add(&mineral);
    require(load_word(maximum) == std::bit_cast<LegacyWord>(3.0f), "unordered current maximum must be replaced");
    store_word(&target(4, 2)->priority_34, 0x7FC01234U);
    add(&water);
    require(load_word(maximum) == 0x7FC01234U, "unordered target must copy its raw NaN payload");
    store_word(maximum, 0x80000000U);
    set_target(4, 2, 0.0f);
    add(&water);
    require(load_word(maximum) == 0x80000000U, "equal signed zeros must leave the current maximum intact");

    const int x = water.tile_x, y = water.tile_y;
    water.tile_x = -1;
    set_target(4, 0, 9.0f);
    add(&water);
    require(load_word(maximum) == std::bit_cast<LegacyWord>(9.0f), "stock IDIV truncates sub-cell negative X to zero");
    const auto count = water_list.count;
    const auto reject = [&] {
        bool refused = false;
        try { add(&water); } catch (const std::logic_error&) { refused = true; }
        require(refused && water_list.count == count && load_word(maximum) == std::bit_cast<LegacyWord>(9.0f),
                "invalid target must refuse before enrolling a consumer");
    };
    water.tile_x = -8;
    reject();
    water.tile_x = team.columns * 8;
    reject();
    water.tile_x = x;
    water.tile_y = team.rows * 8;
    reject();
    water.tile_y = y;
    auto* slot = &team.targets[4].get()[2];
    const auto saved = *slot;
    *slot = nullptr;
    reject();
    *slot = saved;
    require(consumers(water_list) == std::vector{wid, wid, wid, wid} &&
            consumers(mineral_list) == std::vector{mid, mid}, "authored consumer IDs and counts");
    std::vector<LegacyWord> cells;
    (void)consumers(water_list, &cells);
    (void)consumers(mineral_list, &cells);
    return cells;
}

void probe(EnginePlatform& engine) {
    constexpr int side = 1, other_side = 2;
    (void)Map_LoadTerrainLayer("$GAME\\scenario\\FIXED\\M01F\\M01F.map");
    Team_SetDefaults();
    auto* map = Strategy_Map_New((map_width() + 7) / 8, (map_height() + 7) / 8, 8);
    auto& map_slot = at<StoredData<STRATEGY_MAP>>(0x005EB7E8U);
    map_slot = map;
    auto* type = Units_NewType();
    require(type, "start actual unit registry and AI construction counters");
    Build_Init();
    Id_Reset();
    auto* water_type = Build_NewType();
    auto* mineral_type = Build_NewType();
    require(water_type && mineral_type, "native building definition records");
    consumer_definitions(water_type, mineral_type);
    auto* team = AI_Team_New(map, side, 1);
    auto* other_team = AI_Team_New(map, other_side, 1);
    map->teams[side] = team;
    map->teams[other_side] = other_team;
    auto* water = Build_Alloc();
    auto* mineral = Build_Alloc();
    Build_InitActorFields(water, water_type, side, 700, 19, 35, true);
    Build_InitActorFields(mineral, mineral_type, side, 701, 35, 11, true);
    const auto owned_consumers = check_buildings(engine, *team, *water, *mineral);

    // Isolate the AI roster: use actual arena actors, not map placement,
    // which has its own terrain/FOG/renderer prerequisites.
    std::array<UNIT*, 3> actors{};
    for (unsigned i = 0; i < actors.size(); ++i) {
        auto* unit = Units_AllocateActorStorage();
        unit->type = type;
        unit->team = side;
        unit->id = 500 + i;
        actors[i] = unit;
    }
    const auto first = memory().encode(actors[0]), target = memory().encode(actors[1]), last = memory().encode(actors[2]);
    auto& roster = team->lists[0];
    const auto add = engine.find_function<decltype(&AI_Parts_AddUnitToTeam)>(0x004583C0U);
    const auto remove = engine.find_function<decltype(&AI_Parts_SubtractUnitFromTeam)>(0x004583E0U);
    require(add && remove, "typed roster hooks");
    std::array<std::byte, sizeof(UNIT)> initial{};
    std::memcpy(initial.data(), actors[1], initial.size());
    const auto first_cell = memory().encode(add(actors[0]));
    auto* target_cell = add(actors[1]);
    const auto target_cell_word = memory().encode(target_cell);
    const auto last_cell = memory().encode(add(actors[2]));
    roster.modified = 1;
    roster.cached_cell = target_cell;
    const auto duplicate = memory().encode(add(actors[1]));
    require(payloads(roster) == std::vector{target, last, target, first} &&
            load_word(&roster.head) == duplicate && load_word(&roster.tail) == first_cell &&
            roster.modified == -999 && roster.cached_cell.get() == target_cell &&
            std::memcmp(initial.data(), actors[1], initial.size()) == 0,
            "add must prepend a borrowed cell, permit stock duplicates, and leave the unit intact");
    remove(actors[1]);
    require(payloads(roster) == std::vector{last, target, first} && !roster.cached_cell &&
            roster.modified == -999, "cold inverse must remove the first match and clear the cache");
    released(duplicate);

    FixtureSquad linked(team), temporary(team);
    const auto linked_first = append_fixture_cell(linked.members, target);
    const auto linked_keep = append_fixture_cell(linked.members, first);
    const auto linked_last = append_fixture_cell(linked.members, target);
    const auto temp_first = append_fixture_cell(temporary.members, target);
    const auto temp_keep = append_fixture_cell(temporary.members, last);
    const auto temp_last = append_fixture_cell(temporary.members, target);
    const auto squad_cell1 = append_fixture_cell(team->lists[2], linked.block.value);
    const auto squad_cell2 = append_fixture_cell(team->lists[2], temporary.block.value);
    store_word(squad_slot(actors[1]), linked.block.value);
    require(memory().encode(AI_Parts_ReturnPartsSquad(actors[1])) == linked.block.value,
            "checked borrowed squad backlink");
    at<LegacyWord>(temporary.block.value + 0x48) = memory().encode(other_team);
    bool refused = false;
    try { remove(actors[1]); } catch (const std::logic_error&) { refused = true; }
    require(refused && load_word(squad_slot(actors[1])) == linked.block.value &&
            payloads(roster) == std::vector{last, target, first} &&
            payloads(linked.members) == std::vector{target, first, target} &&
            payloads(temporary.members) == std::vector{target, last, target},
            "foreign temporary squad must refuse before touching any membership");
    at<LegacyWord>(temporary.block.value + 0x48) = memory().encode(team);
    remove(actors[1]);
    require(!AI_Parts_ReturnPartsSquad(actors[1]) && payloads(roster) == std::vector{last, first} &&
            payloads(linked.members) == std::vector{first} && payloads(temporary.members) == std::vector{last} &&
            payloads(team->lists[2]) == std::vector{linked.block.value, temporary.block.value} &&
            at<int>(0x0072772CU) == 0xCE, "stock direct and temporary squad cleanup");
    linked.verify_strength();
    temporary.verify_strength();
    for (auto word : {target_cell_word, linked_first, linked_last, temp_first, temp_last}) released(word);
    remove(actors[1]); // No matching roster entry remains; retail still invalidates its cache.
    require(payloads(roster) == std::vector{last, first} && !roster.cached_cell, "absent roster removal");
    store_word(squad_slot(actors[0]), linked.block.value);
    store_word(squad_slot(actors[2]), temporary.block.value);
    AI_Parts_SubtractPartFromSquad(actors[0]);
    AI_Parts_SubtractPartFromSquad(actors[2]);
    require(!linked.members.head && !temporary.members.head && payloads(roster) == std::vector{last, first},
            "direct squad unlink must not change roster");
    for (auto word : {linked_keep, temp_keep}) released(word);
    linked.verify_strength();
    temporary.verify_strength();

    // These two synthetic squads were never published to the live scheduler.
    team->lists[2] = {-999, {}, 0, {}, {}};
    for (auto word : {squad_cell2, squad_cell1, temporary.block.value, linked.block.value}) memory().release({word});
    Strategy_Map_Delete(map);
    map_slot = nullptr;
    released(first_cell);
    released(last_cell);
    for (const auto word : owned_consumers) released(word);
    require(water->id == 700 && mineral->id == 701 &&
            water->type.get() == water_type && mineral->type.get() == mineral_type,
            "consumer list teardown must not own building actors");
    Build_Free(water);
    Build_Free(mineral);
    Build_Close();
    for (auto* actor : actors) {
        require(actor->id >= 500 && actor->type.get() == type, "AI team owned a borrowed unit");
        Units_RecycleDetachedActor(actor);
    }
    Units_FlushAvailList();
    Units_ResetTypeRegistry();
    Line_Closedown();
    require(!at<int>(0x005EB7E4U), "AI startup must stay inactive");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x0045BAB0U, &AI_Match_Team_Init);
    engine.bind(0x00477960U, &AI_Team_Delete);
    engine.bind(0x00458250U, &AI_Parts_AddBuildingToTeam);
    engine.bind(0x004583C0U, &AI_Parts_AddUnitToTeam);
    engine.bind(0x004583E0U, &AI_Parts_SubtractUnitFromTeam);
    probe(engine);
    std::puts("PASS cold AI roster and stock building consumers: influence, bounds, cleanup, and borrowed actors");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native AI parts: %s\n", error.what());
    return 1;
}
