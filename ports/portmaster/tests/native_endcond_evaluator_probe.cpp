#include "sim/endcond.h"
#include "core/engine_math_state.h"
#include "core/genllist.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;

auto& memory() { return EnginePlatform::current().memory(); }
void require(bool value, const char* detail) {
    if (!value) throw std::runtime_error(detail);
}
template<class T> T* make() {
    return memory().get(LegacyRef<T>{memory().allocate(sizeof(T)).value});
}
template<class T> T& cell(LegacyWord word) { return *memory().get(LegacyRef<T>{word}); }
void write(END_CRITERIA* criterion, unsigned offset, LegacyWord value) {
    store_word(reinterpret_cast<std::byte*>(criterion) + offset, value);
}
LegacyWord read(END_CRITERIA* criterion, unsigned offset) {
    return load_word(reinterpret_cast<const std::byte*>(criterion) + offset);
}
END_CRITERIA* criterion(unsigned kind, LegacyWord value = 0) {
    auto* c = make<END_CRITERIA>();
    c->kind = static_cast<std::uint16_t>(kind);
    write(c, 4, value);
    return c;
}
void append(StoredData<GLL>& slot, void* value) {
    if (!slot) slot = GLL_Create();
    require(bool(slot), "Cannot allocate a condition list");
    GLL_Last(slot);
    require(!GLL_Add(slot, value), "Cannot append a condition list payload");
}
END_CONDITION* condition(END_STATE* state, END_CRITERIA* test, int target, int delay = 0, int limit = 0) {
    auto* c = make<END_CONDITION>();
    c->criteria = test;
    c->arguments[0] = target;
    c->arguments[1] = delay;
    c->arguments[2] = limit;
    append(state->conditions, c);
    return c;
}
struct Flag { int index, value; };
struct Alliances { int mask[8]; };
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x00401B10U, &Team_ForceRelation);
    engine.bind(0x0047FD10U, &Endcond_ProcessCondTree);
    const auto tick = engine.find_function<int (*)(END_TREE*, int, int)>(0x0047FD10U);
    require(tick != nullptr, "Missing typed per-tree tick");
    Team_SetDefaults();
    Team_SetCredits(1, 150);
    cell<std::uint8_t>(0x0074F16BU) = 0;
    require(tick(nullptr, 0, 1) == 0, "Empty AI tree differs");
    try {
        tick(nullptr, 0, 0);
        throw std::runtime_error("Missing default win callback was accepted");
    } catch (const std::logic_error& e) {
        require(std::string_view(e.what()).ends_with("Endcond_CheckDefaultWinCond"), "Wrong fallback refusal");
    }

    auto* empty = make<END_TREE>();
    Endcond_InitCondTree(empty);
    Endcond_AdoptTree(empty, 2, false);
    auto& empty_delay = cell<int>(0x00719200U + 2 * sizeof(int));
    empty_delay = 8;
    empty->unknown_0x0C = 28;
    require(tick(empty, 2, 0) == 2 && empty->unknown_0x08 == 28 && !empty->unknown_0x0C && !empty_delay &&
            empty->current == 1 && !empty->states, "Empty END did not time out before default win");
    empty_delay = 6;
    try {
        tick(empty, 2, 0);
        throw std::runtime_error("Empty END accepted a missing default win callback");
    } catch (const std::logic_error& e) {
        require(std::string_view(e.what()).ends_with("Endcond_CheckDefaultWinCond"), "Wrong post-timeout refusal");
    }
    require(empty->unknown_0x08 == 28 && empty_delay == 6, "Missing default win changed elapsed or delay");

    engine.bind(0x0047DF70U, &Endcond_CheckBuildBuilding);
    engine.bind(0x0047E0B0U, &Endcond_CheckBeginBuildBuilding);
    require(!cell<std::uint8_t>(0x005FA66CU), "Prerequisites must be cold for the preflight regression");
    auto* cold = make<END_TREE>();
    Endcond_InitCondTree(cold);
    auto* cold_state = make<END_STATE>();
    append(cold->states, cold_state);
    StoredData<GLL> cold_children;
    auto* cold_once = criterion(31, memory().encode(criterion(28, 0)));
    append(cold_children, cold_once); // HaveCredits(0) is true for team 1.
    auto* cold_build = criterion(5);
    auto* product = static_cast<char*>(static_cast<void*>(memory().resolve(memory().allocate(6).value, 6)));
    std::strcpy(product, "Depot");
    write(cold_build, 0xC, memory().encode(product));
    write(cold_build, 0x14, 1);
    append(cold_children, cold_build);
    condition(cold_state, criterion(1, memory().encode(cold_children.get())), 0);
    Endcond_AdoptTree(cold, 1, false);
    auto& cold_delay = cell<int>(0x00719200U + sizeof(int));
    cold_delay = 5;
    GLL_Last(cold_children);
    const auto before = *cold_children;
    for (const auto kind : {5, 27}) {
        cold_build->kind = kind;
        try {
            tick(cold, 1, 0);
            throw std::runtime_error("Bound building leaf accepted cold prerequisites");
        } catch (const std::logic_error& e) {
            require(std::string_view(e.what()).ends_with("initialized prerequisites"), "Wrong cold building refusal");
        }
        require(!read(cold_once, 8) && !read(cold_build, 0x10) && cold->current == 1 &&
                !cold->unknown_0x08 && cold_delay == 5 &&
                std::memcmp(&before, cold_children.get(), sizeof(before)) == 0,
                "Cold building preflight changed the latch, cache, tree, delay, or list cursor");
    }

    engine.bind(0x0047E8D0U, &Endcond_CheckKillTeamUnits);
    engine.bind(0x0047E910U, &Endcond_CheckDestroyTeamBuildings);
    for (const auto kind : {13, 15}) {
        auto* invalid = criterion(kind, 9);
        append(cold_children, invalid);
        GLL_First(cold_children);
        GLL_Next(cold_children);
        require(GLL_Remove(cold_children.get()) == cold_build, "Could not replace the cold building criterion");
        GLL_Last(cold_children);
        const auto invalid_before = *cold_children;
        bool refused = false;
        try { tick(cold, 1, 0); }
        catch (const std::out_of_range&) { refused = true; }
        require(refused && !read(cold_once, 8) && !cold->unknown_0x08 && cold_delay == 5 &&
                std::memcmp(&invalid_before, cold_children.get(), sizeof(invalid_before)) == 0,
                "Invalid named TEAM criterion changed the latch, elapsed time, delay, or cursor");
        GLL_Remove(cold_children.get());
        Endcond_FreeCriteria(invalid);
        append(cold_children, cold_build);
    }

    auto* tree = make<END_TREE>();
    Endcond_InitCondTree(tree);
    auto* first = make<END_STATE>();
    auto* second = make<END_STATE>();
    append(tree->states, first);
    append(tree->states, second);
    auto* relative = criterion(22, 10);
    auto* once = criterion(31, memory().encode(relative));
    auto* flag = criterion(34);
    write(flag, 8, 9);
    auto* negate = criterion(2, memory().encode(flag));
    auto* team_override = criterion(33, memory().encode(criterion(28, 100)));
    write(team_override, 0xC, 1);
    auto* boolean = criterion(1);
    StoredData<GLL> boolean_list;
    append(boolean_list, negate);
    append(boolean_list, team_override);
    append(boolean_list, once);
    write(boolean, 4, memory().encode(boolean_list.get()));
    auto* disabled = criterion(23, 0);
    condition(first, disabled, 0, 0, 36); // Expired at the first 36-cycle evaluation.
    condition(first, boolean, 2, 50);

    auto* flag_action = make<Flag>();
    *flag_action = {9, 1};
    append(second->action_lists[1], flag_action);
    auto* alliance = make<Alliances>();
    for (auto& value : alliance->mask) value = 2;
    alliance->mask[1] = 4;
    second->allocated_data = alliance;
    auto* absolute = criterion(23, 120);
    auto* entry_timer = criterion(22, 9);
    auto* disjunction = criterion(0);
    StoredData<GLL> or_list;
    append(or_list, absolute);
    append(or_list, entry_timer);
    write(disjunction, 4, memory().encode(or_list.get()));
    auto* terminal = condition(second, disjunction, 0);
    Endcond_AdoptTree(tree, 0, false);
    timer_cycles() = 100;
    Endcond_EnterState(first, 0, 0);
    require(read(relative, 8) == 110 && !read(once, 8), "Relative timer reset or initial latch differs");
    store_word(reinterpret_cast<std::byte*>(second) + 0x4C, 1);
    timer_cycles() = 110;
    require(tick(tree, 0, 0) == 0 && tree->current == 1 && tree->unknown_0x08 == 36 && !read(once, 8),
            "Strict timer polled a future state's unavailable action");

    const auto previous_states = *tree->states;
    const auto previous_conditions = *first->conditions;
    timer_cycles() = 111;
    try {
        tick(tree, 0, 0);
        throw std::runtime_error("Unsupported reachable action was accepted");
    } catch (const std::logic_error& e) {
        require(std::string_view(e.what()).ends_with("Sound_StopAllVoices"), "Wrong action preflight refusal");
    }
    store_word(reinterpret_cast<std::byte*>(second) + 0x4C, 0);
    const auto prior_kind = absolute->kind;
    absolute->kind = 3;
    try {
        tick(tree, 0, 0);
        throw std::runtime_error("Unbound reachable leaf was accepted");
    } catch (const std::logic_error& e) {
        require(std::string_view(e.what()).ends_with("Endcond_CheckHoldRegion"), "Wrong leaf preflight refusal");
    }
    absolute->kind = prior_kind;
    auto& placed_head = cell<LegacyWord>(ScenarioTeamFields::base + ScenarioTeamFields::stride + 0xE4U);
    placed_head = memory().encode(first);
    try {
        tick(tree, 0, 0);
        throw std::runtime_error("Alliance action with live actors was accepted");
    } catch (const std::logic_error& e) {
        require(std::string_view(e.what()).ends_with("live fog/render refresh"), "Wrong live alliance refusal");
    }
    placed_head = 0;
    require(tree->current == 1 && tree->unknown_0x08 == 36 && !read(once, 8) && !read(entry_timer, 8),
             "Preflight advanced the tree or consumed a latch");
    require(!std::memcmp(&previous_states, tree->states.get(), sizeof(previous_states)) &&
            !std::memcmp(&previous_conditions, first->conditions.get(), sizeof(previous_conditions)),
            "Refused transition moved the original state or condition cursor");
    require(tick(tree, 0, 0) == 0 && tree->current == 2 && tree->unknown_0x08 == 72 &&
            read(once, 8) == 1 && read(entry_timer, 8) == 120 &&
            Endcond_CheckFlag(0, flag) && Team_GetRelation(0, 1) == 4,
            "One-based transition did not reset timers or dispatch real state actions");
    Endcond_CriteriaResetTimerTime(once, 0);
    require(read(once, 8) == 1 && read(relative, 8) == 121, "ONCE latch was reset on timer reset");
    timer_cycles() = 120;
    require(tick(tree, 0, 0) == 0 && tree->unknown_0x08 == 72 &&
            tick(tree, 0, 0) == 0 && tree->unknown_0x08 == 94,
            "Shared team delay or strict absolute/game timer differs");
    timer_cycles() = 121;
    tree->unknown_0x0C = 130;
    require(tick(tree, 0, 0) == 2 && !tree->unknown_0x0C &&
            tick(tree, 0, 0) == 1 && tree->current == 2,
            "Stock timeout result or terminal target differs");
    terminal->arguments[0] = 3;
    try {
        tick(tree, 0, 0);
        throw std::runtime_error("Out-of-range transition was accepted");
    } catch (const std::out_of_range&) {}
    terminal->arguments[0] = 0;
    engine.bind(0x0047E380U, &Endcond_CheckDestroyBuilding);
    auto* numeric_tree = make<END_TREE>();
    Endcond_InitCondTree(numeric_tree);
    auto* numeric_first = make<END_STATE>();
    auto* numeric_second = make<END_STATE>();
    append(numeric_tree->states, numeric_first);
    append(numeric_tree->states, numeric_second);
    auto* destroyed = criterion(8);
    auto* ids = GLL_Create();
    require(ids && !GLL_AddInteger(ids, 123456), "Cannot stage a stock numeric actor criterion");
    write(destroyed, 0xC, memory().encode(ids));
    condition(numeric_first, destroyed, 2, 8);
    store_word(reinterpret_cast<std::byte*>(numeric_second) + 0x4C, 1);
    const auto original_ids = *ids;
    bool numeric_refused = false;
    try { tick(numeric_tree, 3, 1); }
    catch (const std::logic_error& error) {
        numeric_refused = std::string_view(error.what()).ends_with("Sound_StopAllVoices");
    }
    require(numeric_refused && numeric_tree->current == 1 && !numeric_tree->unknown_0x08 &&
            !std::memcmp(ids, &original_ids, sizeof(original_ids)),
            "Refused transition consumed a matching stock actor ID");
    store_word(reinterpret_cast<std::byte*>(numeric_second) + 0x4C, 0);
    require(!tick(numeric_tree, 3, 1) && numeric_tree->current == 2 && !ids->count,
            "Successful transition did not commit its staged actor ID removal");
    Endcond_CloseCondTree(numeric_tree);
    engine.bind(0x0047E420U, &Endcond_CheckTeamDestroyBuilding);
    engine.bind(0x0047E6F0U, &Endcond_CheckTeamDestroyUnit);
    for (unsigned kind : {35U, 36U}) {
        Endcond_ResetDeadItems();
        Endcond_DeadItemAdd(13, 1);
        Endcond_DeadItemAdd(14, 1);
        auto* watched_tree = make<END_TREE>();
        Endcond_InitCondTree(watched_tree);
        auto* watching = make<END_STATE>();
        auto* target = make<END_STATE>();
        append(watched_tree->states, watching);
        append(watched_tree->states, target);
        auto* watched = criterion(kind);
        auto* pending = GLL_Create();
        require(pending && !GLL_AddInteger(pending, 13) && !GLL_AddInteger(pending, 14),
                "Cannot append adjacent watched IDs");
        write(watched, 0xC, memory().encode(pending));
        write(watched, 0x18, 1);
        condition(watching, watched, 2);
        store_word(reinterpret_cast<std::byte*>(target) + 0x4C, 1);
        require(!tick(watched_tree, 4, 1) && watched_tree->current == 1 && pending->count == 1,
                "Adjacent watched IDs both disappeared on the same stock poll");
        const auto still_watched = *pending;
        bool refused = false;
        try { tick(watched_tree, 4, 1); }
        catch (const std::logic_error& error) {
            refused = std::string_view(error.what()).ends_with("Sound_StopAllVoices");
        }
        require(refused && watched_tree->current == 1 && watched_tree->unknown_0x08 == 36 &&
                !std::memcmp(pending, &still_watched, sizeof(still_watched)) && pending->head->data_word == 14,
                "Refusal consumed an adjacent watched ID or changed its cursor");
        store_word(reinterpret_cast<std::byte*>(target) + 0x4C, 0);
        require(!tick(watched_tree, 4, 1) && watched_tree->current == 2 && !pending->count,
                "Successful watched-ID transition did not retire its node");
        Endcond_CloseCondTree(watched_tree);
    }
    Endcond_ResetDeadItems();
    Endcond_CloseInitialTrees();
    std::puts("PASS END/FSM evaluator: order, timers, Boolean/ONCE, transitions, real actions and preflight");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
