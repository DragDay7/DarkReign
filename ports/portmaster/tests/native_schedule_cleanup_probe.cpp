#include "sim/schedule.h"
#include "io/iparse_records.h"

#include <cstdio>
#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

struct Fixture {
    LegacyAddressSpace& memory;
    std::vector<LegacyWord> owned;

    template<class T> T* make(std::size_t count = 1, bool track = true) {
        const auto address = memory.allocate(count * sizeof(T));
        if (track) owned.push_back(address.value);
        return memory.get(LegacyRef<T>{address.value});
    }

    ScheduleSortList* sorted(std::initializer_list<const void*> values) {
        auto* list = make<ScheduleSortList>();
        list->count = static_cast<int>(values.size());
        list->capacity = list->count + 1;
        auto* slots = make<ScheduleSortSlot>(list->capacity);
        list->entries = slots;
        int index = 0;
        for (const auto* value : values) {
            auto* entry = make<ScheduleSortEntry>();
            store_word(&entry->data, memory.encode(value));
            slots[index++] = entry;
        }
        return list;
    }

    AiTeamList* linked(std::initializer_list<const void*> values) {
        auto* list = make<AiTeamList>();
        list->modified = -999;
        for (const auto* value : values) {
            auto* cell = make<C_LIST_CELL>();
            store_word(&cell->data, memory.encode(value));
            cell->previous = list->tail;
            if (list->tail) list->tail->next = cell;
            else list->head = cell;
            list->tail = cell;
            ++list->count;
        }
        return list;
    }
};
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    Fixture fixture{engine.memory(), {}};
    auto& memory = fixture.memory;
    engine.bind(0x00496800U, &Schedule_Clean_Up);
    engine.bind(0x004967B0U, &Schedule_Planning_Status_Reset);
    const auto cleanup = engine.find_function<void (*)(AI_TEAM*)>(0x00496800U);
    const auto reset = engine.find_function<void (*)(AI_TEAM*)>(0x004967B0U);
    require(cleanup && reset, "Wrong native schedule signature");

    auto* team = fixture.make<AI_TEAM>(1, false);
    team->planning_phase = team->planning_clean = team->phase_ac = team->phase_b0 = team->squads_ready = 1;
    team->sub_ready = team->matches_ready = team->storage_ready = team->resources_ready = team->squads_updated = 2;
    team->phase_cc = team->assigned_strength = 3;
    team->goal_index = team->match_index = 4;
    reset(team);
    require(!team->planning_phase && !team->planning_clean && !team->phase_ac && !team->phase_b0 &&
                !team->squads_ready && !team->sub_ready && !team->matches_ready && !team->storage_ready &&
                !team->resources_ready && !team->squads_updated && !team->phase_cc && !team->assigned_strength &&
                team->goal_index == 4 && team->match_index == 4, "Wrong stock planning reset");
    cleanup(team);
    require(team->planning_clean == 1, "Cold teardown did not mark scheduler clean");
    reset(team);

    auto* goal = fixture.make<AiTeamTargetCell>(1, false);
    auto* retired_goal = fixture.make<AiTeamTargetCell>(1, false);
    auto* squad = fixture.make<std::byte>(0x4C, false);
    const auto squad_word = memory.encode(squad);
    store_word(squad + 0x48, memory.encode(team));
    auto* candidate = fixture.make<SCHEDULE_MATCH>();
    auto* retained = fixture.make<SCHEDULE_MATCH>();
    auto* active_only = fixture.make<SCHEDULE_MATCH>();
    auto* retired_destination = fixture.make<std::byte>(0x4C, false);
    store_word(&candidate->destination, squad_word);
    store_word(&retained->destination, memory.encode(retired_destination));
    retained->retained = 1;
    team->sorted_goals = fixture.sorted({goal, retired_goal});
    team->active_goals = fixture.linked({retired_goal, goal});
    team->sorted_matches = fixture.sorted({candidate, retained});
    team->active_matches = fixture.linked({nullptr, retained, active_only});
    memory.release({memory.encode(retired_goal)});
    memory.release({memory.encode(retired_destination)});
    team->squads_updated = 1;

    try {
        cleanup(team);
        throw std::runtime_error("Schedule retired an unattached squad without its real destructor");
    } catch (const std::logic_error& e) {
        require(std::string_view(e.what()).ends_with("Squad_Delete"), "Wrong native deterministic refusal");
    }
    require(team->sorted_goals && team->active_goals && team->sorted_matches && team->active_matches &&
                !team->planning_clean, "Missing Squad_Delete caused partial retirement");
    for (const auto word : fixture.owned) (void)memory.resolve(word, 1);

    // Stock match destruction keeps a destination that already has a goal,
    // while the active branch with squads_updated keeps borrowed destinations.
    store_word(squad + 0x2C, memory.encode(goal));
    auto* active = static_cast<AiTeamList*>(team->active_matches.get());
    active->tail->data = retained;
    try {
        cleanup(team);
        throw std::runtime_error("Schedule accepted a duplicate owned match");
    } catch (const std::logic_error& e) {
        require(std::string_view(e.what()) == "Duplicate active schedule match", "Wrong ownership refusal");
    }
    active->tail->data = active_only;
    require(!team->planning_clean && team->active_matches, "Malformed schedule mutated before refusal");
    Schedule_PreflightCleanUp(team);
    require(team->sorted_goals && team->active_matches && !team->planning_clean, "Preflight mutated state");
    cleanup(team);
    require(!team->sorted_goals && !team->active_goals && !team->sorted_matches && !team->active_matches &&
                team->planning_clean == 1 && team->squads_updated == 1, "Stock cleanup left roots or reset extra state");
    for (const auto word : fixture.owned) {
        bool retired = false;
        try { (void)memory.resolve(word, 1); } catch (const std::out_of_range&) { retired = true; }
        require(retired, "Schedule allocation survived teardown");
    }
    require(memory.allocation_size({memory.encode(goal)}) == 0x74 && memory.allocation_size({squad_word}) == 0x4C,
            "Schedule freed a borrowed payload");
    cleanup(team);
    memory.release({squad_word});
    memory.release({memory.encode(goal)});
    memory.release({memory.encode(team)});
    std::puts("PASS schedule: cold reset, owned containers and matches, borrowed references, and native refusal");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
