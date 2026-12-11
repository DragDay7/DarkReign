#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/buildid.h"
#include "core/engine_math_state.h"
#include "core/id.h"
#include "core/line.h"
#include "sim/unitinit.h"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <stdexcept>

namespace {
using namespace dk;

void require(bool valid, const char* detail) {
    if (!valid) throw std::runtime_error(detail);
}

template<class Error, class Action>
void rejects(Action action, const char* detail) {
    try { action(); }
    catch (const Error&) { return; }
    throw std::runtime_error(detail);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform engine(argv[1]);
    Build_Init();
    Id_Reset();
    auto* type = Build_NewType();
    require(type != nullptr, "register fixture building definition");
    type->placement = 6U << 16;
    type->bay = 2U | (3U << 4);
    type->flags = 0x1000;
    type->prerequisite_data[0] = 12;
    type->hitpoints = 950;
    auto* unit = Units_NewType();
    require(unit != nullptr, "register fixture unit definition");
    type->associated_unit = type->active_parts[1].type = unit;

    auto* constructing = Build_Alloc();
    rejects<std::logic_error>([&] { Build_InitActorFields(constructing, type, 2, -1, 3, 4, false); },
                              "construction allowed without map");
    require(constructing->id == -1 && !constructing->type && next_id() == 0, "preflight changed actor or IDs");
    map_width() = 16;
    map_height() = 12;
    require(Line_Init(), "initialize stock line geometry");
    rejects<std::out_of_range>([&] { Build_InitActorFields(constructing, type, 2, -1, 16, 2, false); },
                               "out-of-map origin accepted");
    rejects<std::overflow_error>([&] {
        Build_InitActorFields(constructing, type, 2, std::numeric_limits<int>::max() - 2, 3, 4, false);
    }, "wrapped reserved IDs");
    require(constructing->id == -1 && next_id() == 0, "invalid origin or ID changed initialization state");

    constructing->state_flags = 0x1F;
    Build_InitActorFields(constructing, type, 2, -1, 3, 4, false);
    BUILD_ID captured;
    BuildId_Setup(&captured, constructing);
    require(BuildId_Id(&captured) == 0 && next_id() == 3 && !Build_ID2Pointer(0) && !constructing->next &&
            !constructing->team_next && !constructing->grid_next, "reserve three IDs without publishing actor");
    require(constructing->type.get() == type && constructing->category == 2 && constructing->team == 2 &&
            constructing->tile_x == 3 && constructing->tile_y == 4 && constructing->sight == 3 &&
            constructing->rally_x == 5 && constructing->rally_y == 10 &&
            constructing->alternate_rally_x == 10 && constructing->alternate_rally_y == 7,
            "construction sight and unclipped stock rally coordinates");
    require(constructing->state_flags == 0x12 && !constructing->hp && constructing->pending_hp == 950 &&
            !constructing->pending_cost && !constructing->action_total_ticks && !constructing->action_remaining_ticks &&
            constructing->frame == -1 && constructing->action_animation == -1 && constructing->action_indicator == -1 &&
            constructing->rally_override_x == -1 && constructing->rally_override_y == -1 &&
            !constructing->held_units.count && !constructing->held_units.head && !constructing->held_units.tail &&
            constructing->associated_unit.id == -1 &&
            std::ranges::all_of(constructing->spies, [](const UNIT_ID& spy) { return !spy.pointer && spy.id == -1; }),
            "stock health, sentinels, state bits, and held units");
    rejects<std::logic_error>([&] { Build_InitActorFields(constructing, type, 2, -1, 3, 4, false); },
                              "initialized reservation accepted twice");

    auto* staged_completed = Build_Alloc();
    Build_InitActorFields(staged_completed, type, 1, 40, 15, 11, true);
    require(staged_completed->id == 40 && next_id() == 43 &&
            staged_completed->sight == 12 && staged_completed->rally_x == 15 && staged_completed->rally_y == 8 &&
            staged_completed->alternate_rally_x == 10 && staged_completed->alternate_rally_y == 11,
            "explicit ID, completed-branch sight and stock edge fallbacks");
    require(staged_completed->category == 2 && !staged_completed->hp && !staged_completed->overlays[0] &&
            !Build_ID2Pointer(40), "completed request is only initialization, not placement or completion");
    Build_Free(staged_completed);
    Build_Free(constructing);
    require(!BuildId_Ptr(&captured), "retiring an unpublished initialized actor invalidates its handle");
    Build_Close();
    Units_ResetTypeRegistry();
    Line_Closedown();
    std::puts("PASS stock building actor field initialization and nonpublication");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building actor initialization: %s\n", error.what());
    return 1;
}
