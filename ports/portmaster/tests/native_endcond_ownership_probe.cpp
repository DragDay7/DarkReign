#include "sim/endcond.h"
#include "core/genllist.h"
#include "world/region_record.h"

#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* detail) {
    if (!valid) throw std::runtime_error(detail);
}

struct Fixture {
    LegacyAddressSpace& memory;
    std::vector<LegacyWord> owned;
    template<class T> T* make() {
        const auto r = memory.allocate(sizeof(T));
        owned.push_back(r.value);
        return memory.get(LegacyRef<T>{r.value});
    }
    GLL* list() {
        auto* list = GLL_Create();
        require(list != nullptr, "GLL allocation failed");
        owned.push_back(memory.encode(list));
        return list;
    }
    void add(GLL* list, void* p) {
        GLL_Last(list);
        require(!GLL_Add(list, p), "GLL insertion failed");
        owned.push_back(load_word(&list->tail));
    }
    void add_number(GLL* list, int value) {
        GLL_Last(list);
        require(!GLL_AddInteger(list, value), "GLL integer insertion failed");
        owned.push_back(load_word(&list->tail));
    }
    template<class T> void field(END_CRITERIA* criterion, unsigned offset, T* p) {
        store_word(reinterpret_cast<std::byte*>(criterion) + offset, memory.encode(p));
    }
    void released() {
        for (const auto address : owned) {
            bool gone = false;
            try { memory.resolve(address, 1); } catch (const std::out_of_range&) { gone = true; }
            require(gone, "Owned END/FSM allocation survived retirement");
        }
        owned.clear();
    }
};
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    Fixture fixture{memory, {}};
    const auto region_address = memory.allocate(sizeof(REGION));
    auto* region = memory.get(LegacyRef<REGION>{region_address.value});
    region->id = 1241;
    auto* end = fixture.make<END_TREE>();
    Endcond_InitCondTree(end);
    require(end->current == 1 && !end->states, "Stock tree defaults differ");
    end->states = fixture.list();
    end->allocated_data = fixture.make<char>();
    auto* state = fixture.make<END_STATE>();
    fixture.add(end->states.get(), state);
    state->conditions = fixture.list();
    state->allocated_data = fixture.make<int>();
    for (auto& list : state->action_lists) list = fixture.list();
    for (unsigned i = 0; i < 8; ++i) {
        if (i == 4) fixture.add_number(state->action_lists[i].get(), static_cast<int>(region_address.value));
        else fixture.add(state->action_lists[i].get(), fixture.make<int>());
    }
    auto* condition = fixture.make<END_CONDITION>();
    fixture.add(state->conditions.get(), condition);
    auto* conjunction = fixture.make<END_CRITERIA>();
    condition->criteria = conjunction;
    auto* children = fixture.list();
    fixture.field(conjunction, 4, children);
    auto* negate = fixture.make<END_CRITERIA>();
    negate->kind = 2;
    auto* borrowed = fixture.make<END_CRITERIA>();
    borrowed->kind = 25;
    fixture.field(borrowed, 0xC, region);
    fixture.field(negate, 4, borrowed);
    fixture.add(children, negate);
    auto* named = fixture.make<END_CRITERIA>();
    named->kind = 24;
    fixture.field(named, 4, fixture.make<char>());
    fixture.add(children, named);
    auto* numbered = fixture.make<END_CRITERIA>();
    numbered->kind = 8;
    auto* ids = fixture.list();
    fixture.add_number(ids, static_cast<int>(region_address.value));
    fixture.field(numbered, 0xC, ids);
    fixture.add(children, numbered);

    Endcond_AdoptTree(end, 8, false);
    auto* fsm = fixture.make<END_TREE>();
    Endcond_InitCondTree(fsm);
    fsm->states = fixture.list();
    auto must_reject = [&](auto action) {
        bool rejected = false;
        try { action(); } catch (const std::logic_error&) { rejected = true; }
        require(rejected, "Invalid ownership was accepted");
    };
    must_reject([&] { Endcond_AdoptTree(fsm, 8, false); });
    must_reject([&] { Endcond_AdoptTree(end, 8, true); });
    must_reject([&] { Endcond_FreeCriteria(named); });
    must_reject([&] { Endcond_CloseCondTree(end); });
    Endcond_AdoptTree(fsm, 8, true);
    require(Endcond_GetTree(8, false) == end && Endcond_GetTree(8, true) == fsm &&
            load_word(memory.resolve(0x00719230U + 8 * 4, 4)) == memory.encode(end) &&
            load_word(memory.resolve(0x007191D0U + 8 * 4, 4)) == memory.encode(fsm),
            "END/FSM roots not published at checked four-byte slots");
    must_reject([&] { Endcond_GetTree(9, false); });
    Endcond_CloseInitialTrees();
    Endcond_CloseInitialTrees();
    fixture.released();
    require(!Endcond_GetTree(8, true) && !Endcond_GetTree(8, false) && region->id == 1241,
            "Retirement retained roots or freed a borrowed region");
    memory.release(region_address);

    auto* partial = fixture.make<END_TREE>();
    auto* partial_state = fixture.make<END_STATE>();
    auto* partial_condition = fixture.make<END_CONDITION>();
    auto* partial_criterion = fixture.make<END_CRITERIA>();
    partial_criterion->kind = 31;
    partial_condition->criteria = partial_criterion;
    partial_state->conditions = fixture.list();
    fixture.add(partial_state->conditions.get(), partial_condition);
    partial->states = fixture.list();
    fixture.add(partial->states.get(), partial_state);
    must_reject([&] { Endcond_AdoptTree(partial, 0, false); });
    require(!Endcond_GetTree(0, false), "Failed adoption published a partial tree");
    Endcond_CloseCondTree(partial);
    Endcond_FreeCriteria(fixture.make<END_CRITERIA>());
    Endcond_FreeCond(fixture.make<END_CONDITION>());
    Endcond_FreeCondState(fixture.make<END_STATE>());
    fixture.released();
    std::puts("PASS END/FSM ownership: checked roots, partial unwind, nested payloads and borrowed references");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
