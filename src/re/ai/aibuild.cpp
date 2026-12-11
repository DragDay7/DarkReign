#include "ai/aibuild.h"
#include "core/dk_data.h"
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include "ai/ai.h"
#include "core/debug.h"
#include "core/linklist.h"
#include "save/save.h"
#include "save/saveget.h"
#include "core/tlog.h"

#include "sim/build.h"
#include "core/dk_globals.h"
#include "sim/iterate.h"
#include "core/line.h"
#include "sim/prereq.h"
#include "core/random.h"
#include "sim/unitact.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <algorithm>
#include <bit>

namespace dk {
namespace {

using ReservedArea = AiReservedArea;
using ReservedAreas = AiReservedAreas;
using ReservationFlags = AiReservationFlags;
using PriorityNode = AI_PRIORITY_NODE;
using PriorityLevel = AI_PRIORITY_LEVEL;
using AccountPrefix = AI_CONSTRUCTION_ACCOUNT;
using Program = AI_CONSTRUCTION_PROGRAM;
using Producer = AiResourceProducer;
static_assert(sizeof(PriorityNode) == 0xC && offsetof(PriorityNode, count) == 4);

int facilities_storage[9]{};
inline auto& facilities() noexcept { return facilities_storage; }
void* constructing_storage[9]{};
inline auto& constructing() noexcept { return constructing_storage; }
int construction_live_storage[9]{};
inline auto& construction_live() noexcept { return construction_live_storage; }
ReservedAreas reserved_areas_storage[9]{};
inline auto& reserved_areas() noexcept { return reserved_areas_storage; }
ReservationFlags reserved_flags_storage[9]{};
inline auto& reserved_flags() noexcept { return reserved_flags_storage; }
C_LINKED_LIST producers_storage[2]{};
inline auto& producers() noexcept { return producers_storage; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }



template<class... Args>
void trace(int level, int line, const char* file, const char* message, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(level, message, args...);
}

void require(bool valid, int line, const char* file, const char* expression) {
    if (!valid) ::dk::Debug_Assert(line, file, expression);
}

int* construction_counts(int team) { return static_cast<int*>(constructing()[team]); }
int construction_count_size() { return native_building_type_count() + Units_UnitTypeCount() + 1; }
auto& queue(AI_TEAM* team) { return team->build_queue; }
auto& program(AI_TEAM* team) { return team->construction_program; }

C_LINKED_LIST* unassigned_builders(AI_TEAM* team) { return &team->construction_units[0]; }
C_LINKED_LIST* unassigned_transports(AI_TEAM* team) { return &team->construction_units[1]; }
C_LINKED_LIST* assigned_transports(AI_TEAM* team) { return &team->construction_units[2]; }

template<class T = UNIT>
T* list_get(C_LINKED_LIST* list, int index) {
    return static_cast<T*>(::dk::C_Linked_List_Return_Data_By_Number(list, index));
}

template<class T>
void* list_value(T value) {
    if constexpr (std::is_integral_v<T>)
        return reinterpret_cast<void*>(static_cast<std::intptr_t>(value));
    else
        return static_cast<void*>(value);
}

template<class T>
void list_add(C_LINKED_LIST* list, T value) {
    ::dk::C_Linked_List_Add_Data(list, list_value(value));
}

template<class T>
void list_remove(C_LINKED_LIST* list, T value) {
    ::dk::C_Linked_List_Remove_Data(list, list_value(value));
}

template<class T>
int list_contains(C_LINKED_LIST* list, T value) {
    return ::dk::C_Linked_List_Already_In_List(list, list_value(value));
}

void list_init(C_LINKED_LIST* list) {
    ::dk::C_Linked_List_Init(list);
}

void list_empty(C_LINKED_LIST* list) {
    ::dk::C_Linked_List_Empty(list);
}

int signed_nibble(unsigned value) { return static_cast<int>((value & 0xFU) ^ 8U) - 8; }
int add(int a, int b) { return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b)); }
int sub(int a, int b) { return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b)); }

int ftol(long double value) {
    // The pinned _ftol thunk yields a signed 64-bit truncation; these callers use EAX only.
    constexpr long double lower = -9223372036854775808.0L;
    constexpr long double upper = 9223372036854775808.0L;
    if (!(value >= lower && value < upper)) return 0;
    return std::bit_cast<int>(static_cast<unsigned>(static_cast<std::int64_t>(value)));
}

int credits(int team) { return teams()[team].credits; }

bool area_in_bounds(int x, int y, int width, int height) {
    return x >= 0 && add(x, width) <= map_width() && y >= 0 && add(y, height) <= map_height();
}

int width(const BUILDING_TYPE* type) { return signed_nibble(type->placement >> 16); }
int height(const BUILDING_TYPE* type) { return signed_nibble(type->placement >> 20); }

int match_height(int x, int y, int width, int height) {
    const auto origin = Line_GetElement(x, y, original_data::str_005D8310, 0xC71)->height_word & 0x1FU;
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            if ((Line_GetElement(add(x, column), add(y, row), original_data::str_005D8334, 0xC76)->height_word & 0x1FU) != origin) return 0;
        }
    }
    return 1;
}

int can_build(const BUILDING_TYPE* type, int x, int y) {
    require(type != nullptr, 0xC0F, original_data::str_005D82C8, original_data::str_005D82C4);
    return (type->flags & 0x100U) ? AIBuild_CanBridgeBuildHere(type, x, y) : AIBuild_CanNonBridgeBuildHere(type, x, y);
}

bool footprint_cell_unoccupied(int x, int y) {
    if (Units_UnitAtMapLevel(1, x, y)) return false;
    const auto* unit = Units_UnitAtMapLevel(1, x, y);
    return !unit || !(unit->flags & 8U);
}

int redistribute(AI_TEAM* team, int amount) {
    auto& balances = team->balances;
    auto& weights = team->budget_weights;
    const float distribution = static_cast<float>(amount);
    for (int i = 1; i < 32; ++i) {
        const int share = ftol(static_cast<long double>(weights[i]) * distribution / team->budget_total);
        amount = sub(amount, share);
        balances[i] = add(balances[i], share);
    }
    return amount;
}

void add_remainder(AI_TEAM* team, int amount, int initial_selection) {
    auto& balances = team->balances;
    const auto& enabled = team->budget_weights;
    int selected = initial_selection, minimum{};
    bool found = false;
    for (int i = 1; i < 32; ++i) {
        if (enabled[i] && (!found || balances[i] < minimum)) {
            selected = i;
            minimum = balances[i];
            found = true;
        }
    }
    require(selected != 0, 0x1292, original_data::str_005D895C, original_data::str_005D8950);
    balances[selected] = add(balances[selected], amount);
}

void credit_add(AI_TEAM* team, int amount) {
    require(amount >= 0, 0x1242, original_data::str_005D892C, original_data::str_005D891C);
    if (!amount) return;
    auto& balance = team->balances[0];
    balance = add(balance, amount);
    if (!team->credit_distribution) return;
    amount = redistribute(team, amount);
    if (amount) add_remainder(team, amount, 0);
}

void rebalance_reserves(AI_TEAM* team, bool from_team_process) {
    if (!team->credit_distribution) return;
    auto& balances = team->balances;
    const auto& caps = team->reserve_caps;
    int excess{};
    for (int i = 1; i < 32; ++i) {
        if (!caps[i]) continue;
        const int surplus = sub(balances[i], caps[i]);
        if (surplus <= 0) continue;
        excess = add(excess, surplus);
        balances[i] = caps[i];
    }
    if (!excess) return;
    excess = redistribute(team, excess);
    if (excess) {
        if (from_team_process) AIBuild_CreditAddNonProportional(team, excess);
        else add_remainder(team, excess, 0);
    }
}

void generate_transports(AI_TEAM* team) {
    require(team != nullptr, 0x841, original_data::str_005D7E9C, original_data::str_005D7E90);
    const auto* aip = team->profile;
    if (!aip) return;
    const int id = aip->builder_prerequisite;
    if (id && team->requested_transports) AIBuild_BuildListNodeAdd(team, id, 0, team->requested_transports, 0, 0, 0);
}

void rebuild(AI_TEAM* team) {
    if (!program(team)) return;
    auto& entries = queue(team);
    entries.count = 0;
    AIBuild_BuildListGenerateAccount(team, 0);
    if (!entries.count) {
        AIBuild_BuildListGenerateUnitMatching(team);
        generate_transports(team);
        int account = entries.cursor;
        for (int i = 0; i < 31; ++i) {
            AIBuild_BuildListGenerateAccount(team, account);
            if (++account == 32) account = 1;
        }
        if (++entries.cursor == 32) entries.cursor = 1;
    }
    entries.requested = 0;
}

bool can_make_or_upgrade(AI_TEAM* team, std::uint16_t id) {
    return PREREQ_CanMake(id, static_cast<std::uint8_t>(team->index)) || AIBuild_CanUpgradeTo(id, team->index);
}

int number_owned(int team, std::uint16_t id) {
    const int pending = construction_counts(team)[id];
    return add(pending, PREREQ_HowMany(id, static_cast<std::uint8_t>(team)));
}

int generate_number(AI_TEAM* team, PriorityLevel* level, int account, bool to_build) {
    int unmet = 0;
    int index = 0;
    do {
        const auto& node = level->nodes[index];
        const auto id = static_cast<std::uint16_t>(node.id);
        const int needed = to_build ? node.third : sub(node.count, number_owned(team->index, id));
        if (needed <= 0) continue;
        unmet = 1;
        if (can_make_or_upgrade(team, id)) {
            AIBuild_BuildListNodeAdd(team, id, account, needed, to_build ? 1 : 0,
                                    to_build ? level->nodes : nullptr, to_build ? index : 0);
        }
    } while (++index < level->count);
    return unmet;
}

int generate_ratio(AI_TEAM* team, PriorityLevel* level, int account, bool to_build) {
    require(level != nullptr, to_build ? 0x936 : 0x8E3, to_build ? original_data::str_005D7F6C : original_data::str_005D7ED0,
        to_build ? original_data::str_005D7F5C : original_data::str_005D7EC0);
    require(level->count > 0 && level->count < 128, to_build ? 0x937 : 0x8E4,
        to_build ? original_data::str_005D7FD4 : original_data::str_005D7F38, to_build ? original_data::str_005D7F90 : original_data::str_005D7EF4);
    bool allowed[128]{};
    int eligible{}, worst{}, index{};
    float maximum{};
    do {
        const auto id = static_cast<std::uint16_t>(level->nodes[index].id);
        if (!can_make_or_upgrade(team, id)) continue;
        allowed[index] = true;
        const auto& node = level->nodes[index];
        const int current = to_build ? node.third : number_owned(team->index, id);
        const auto ratio = static_cast<float>(static_cast<long double>(current) / node.count);
        if (!eligible || ratio > maximum) {
            maximum = ratio;
            worst = index;
        }
        ++eligible;
    } while (++index < level->count);
    if (eligible) {
        for (int i = 0; i < level->count; ++i) {
            if (!allowed[i] || (i == worst && eligible != 1)) continue;
            AIBuild_BuildListNodeAdd(team, static_cast<std::uint16_t>(level->nodes[i].id), account, 1,
                to_build ? 2 : 3, to_build ? level->nodes : nullptr, to_build ? i : 0);
        }
    }
    return 1;
}


Producer* find_producer(C_LINKED_LIST* list, int index) {
    auto* result = list_get<Producer>(list, index);
    return result && Build_ID2Pointer(result->building_id) ? result : nullptr;
}

void list_dump(AI_TEAM* team, C_LINKED_LIST* list, int line, const char* file, const char* headline,
    int item_line, const char* item_file, const char* item_format) {
    const int count = list->count;
    trace(0x100, line, file, headline, team->index);
    for (int i = 0; i < count; ++i) trace(0x100, item_line, item_file, item_format, i, list_get(list, i));
}

UNIT* list_pick(AI_TEAM* team, C_LINKED_LIST* list, int line, const char* file, const char* found,
    int empty_line, const char* empty_file, const char* empty) {
    auto* unit = list_get(list, 0);
    if (unit) trace(0x100, line, file, found, team->index, unit->id);
    else trace(0x100, empty_line, empty_file, empty, team->index);
    return unit;
}

} // namespace

void AIBuild_ConstructionBegin(int team, int id) {
    ++construction_counts(team)[id];
    if (PREREQ_IsBuilding(static_cast<std::uint16_t>(id))) ++facilities()[team];
}

void AIBuild_ConstructionEnd(int team, int id) {
    require(construction_counts(team)[id] > 0, 0x23F, original_data::str_005D7438, original_data::str_005D7404);
    --construction_counts(team)[id];
    if (PREREQ_IsBuilding(static_cast<std::uint16_t>(id))) {
        require(facilities()[team] > 0, 0x243, original_data::str_005D7484, original_data::str_005D745C);
        --facilities()[team];
    }
}

void AIBuild_ConstructionNew(int team) {
    if (construction_live()[team]) {
        trace(1, 0x261, original_data::str_005D74E0, original_data::str_005D7504);
        return;
    }
    auto* counts = dk_calloc(construction_count_size(), sizeof(int));
    facilities()[team] = 0;
    construction_live()[team] = 1;
    constructing()[team] = counts;
}

void AIBuild_ConstructionDelete(int team) {
    if (construction_live()[team] != 1) {
        trace(1, 0x26D, original_data::str_005D753C, original_data::str_005D7560);
        return;
    }
    dk_free(&constructing()[team]);
    construction_live()[team] = 0;
}

void AIBuild_ConstructionDump(AI_TEAM* team) {
    trace(0x100, 0x27B, original_data::str_005D7590, original_data::str_005D75B4);
    for (int i = 0; i < construction_count_size(); ++i) {
        trace(0x100, 0x27D, original_data::str_005D75D0, original_data::str_005D75F4, i, construction_counts(team->index)[i]);
    }
}

bool AIBuild_AreFacilitiesUnderConstruction(int team) {
    return facilities()[team] > 0;
}

void AIBuild_UnassignedCCDump(AI_TEAM* team) {
    list_dump(team, unassigned_builders(team), 0x2A5, original_data::str_005D760C, original_data::str_005D7630, 0x2A9, original_data::str_005D764C, original_data::str_005D7670);
}

UNIT* AIBuild_UnassignedCCGet(AI_TEAM* team) {
    return list_pick(team, unassigned_builders(team), 0x2BD, original_data::str_005D7688, original_data::str_005D76AC, 0x2C0, original_data::str_005D76CC, original_data::str_005D76F0);
}

void AIBuild_UnassignedCCAdd(AI_TEAM* team, UNIT* unit) {
    trace(0x100, 0x2D1, original_data::str_005D7710, original_data::str_005D7734, team->index, unit->id);
    list_add(unassigned_builders(team), unit);
}

void AIBuild_UnassignedCCRemove(AI_TEAM* team, UNIT* unit) {
    trace(0x100, 0x2DF, original_data::str_005D775C, original_data::str_005D7780, team->index, unit->id);
    list_remove(unassigned_builders(team), unit);
}

void AIBuild_UnassignedTransportDump(AI_TEAM* team) {
    list_dump(team, unassigned_transports(team), 0x315, original_data::str_005D77AC, original_data::str_005D77D0, 0x319, original_data::str_005D77F4, original_data::str_005D7818);
}

UNIT* AIBuild_UnassignedTransportGet(AI_TEAM* team) {
    return list_pick(team, unassigned_transports(team), 0x32D, original_data::str_005D7830, original_data::str_005D7854, 0x330, original_data::str_005D7884, original_data::str_005D78A8);
}

void AIBuild_UnassignedTransportAdd(AI_TEAM* team, UNIT* unit) {
    trace(0x100, 0x341, original_data::str_005D78D8, original_data::str_005D78FC, team->index, unit->id);
    list_add(unassigned_transports(team), unit);
}

void AIBuild_UnassignedTransportRemove(AI_TEAM* team, UNIT* unit) {
    auto* transports = unassigned_transports(team);
    if (list_contains(transports, unit)) {
        trace(0x100, 0x353, original_data::str_005D7934, original_data::str_005D7958, team->index, unit->id);
        list_remove(transports, unit);
    }
}

void AIBuild_AssignedTransportDump(AI_TEAM* team) {
    list_dump(team, assigned_transports(team), 0x38C, original_data::str_005D7990, original_data::str_005D79B4, 0x390, original_data::str_005D79D4, original_data::str_005D79F8);
}

void AIBuild_AssignedTransportAdd(AI_TEAM* team, UNIT* unit) {
    trace(0x100, 0x3B8, original_data::str_005D7A10, original_data::str_005D7A34, team->index, unit->id);
    list_add(assigned_transports(team), unit);
}

void AIBuild_AssignedTransportRemove(AI_TEAM* team, UNIT* unit) {
    auto* transports = assigned_transports(team);
    if (!list_contains(transports, unit)) return;
    trace(0x100, 0x3CF, original_data::str_005D7A68, original_data::str_005D7A8C, team->index, unit->id);
    list_remove(transports, unit);
    auto* resources = &producers()[unit->resource_words[7]];
    for (int i = 0; auto* producer = find_producer(resources, i); ++i) {
        if (producer->building_id == std::bit_cast<int>(unit->resource_words[8])) {
            producer->teams[team->index].assigned = 0;
            break;
        }
    }
}

void AIBuild_AssignedTransportUnassignBuilding(int building_id) {
    for (int i = 0; i < 9; ++i) {
        auto* team = strategy_map()->teams[i];
        if (!team) continue;
        auto* transports = assigned_transports(team);
        for (int j = transports->count - 1; j >= 0; --j) {
            auto* unit = list_get(transports, j);
            require(unit != nullptr, 0x406, original_data::str_005D7AD0, original_data::str_005D7AC4);
            if (std::bit_cast<int>(unit->resource_words[8]) != building_id &&
                std::bit_cast<int>(unit->resource_words[9]) != building_id) continue;
            ::dk::Units_SOrderStop(unit);
            AIBuild_AssignedTransportRemove(strategy_map()->teams[unit->team], unit);
            AIBuild_UnassignedTransportAdd(strategy_map()->teams[unit->team], unit);
        }
    }
}

void AIBuild_ResourceConsumerAdd(AI_TEAM* team, BUILDING* building) {
    auto* consumers = team->resource_consumers;
    for (int i = 0; i < 2; ++i) {
        const auto& resource = building->type->resources[i];
        if (resource.sale_price > 0 || resource.supplied >= 0) list_add(consumers + i, building->id);
    }
}

void AIBuild_ResourceConsumerRemove(AI_TEAM* team, int building_id) {
    auto* consumers = team->resource_consumers;
    for (int i = 0; i < 2; ++i) {
        if (!list_contains(consumers + i, building_id)) continue;
        list_remove(consumers + i, building_id);
        AIBuild_AssignedTransportUnassignBuilding(building_id);
        break;
    }
}

int AIBuild_ResourceProducersControlled(int team, int resource) {
    int count = 0;
    for (int i = 0; auto* producer = find_producer(&producers()[resource], i); ++i) {
        if (!producer->teams[team].controlled) break;
        ++count;
    }
    return count;
}

void AIBuild_ResourceProducerRemove(int building_id) {
    AIBuild_AssignedTransportUnassignBuilding(building_id);
}

void AIBuild_ReservedAreaNew(int team) {
    reserved_flags()[team] = {};
}

int AIBuild_ReservedAreaAdd(int team, int x, int y, int width, int height) {
    for (int i = 0; i < 32; ++i) {
        auto& flag = reserved_flags()[team].entries[i];
        if (flag) continue;
        auto& area = reserved_areas()[team].entries[i];
        area.x = static_cast<std::int16_t>(x);
        area.y = static_cast<std::int16_t>(y);
        flag = 1;
        area.width = static_cast<std::int16_t>(width);
        area.height = static_cast<std::int16_t>(height);
        return i;
    }
    return -1;
}

void AIBuild_ReservedAreaRemove(int team, int index) {
    if (index >= 0 && index < 32) reserved_flags()[team].entries[index] = 0;
}

int AIBuild_ReservedAreaIsCellReserved(int team, int x, int y) {
    for (int i = 0; i < 32; ++i) {
        if (!reserved_flags()[team].entries[i]) continue;
        const auto& area = reserved_areas()[team].entries[i];
        if (x >= area.x && y >= area.y && x < area.x + area.width && y < area.y + area.height) return 1;
    }
    return 0;
}

int AIBuild_ReservedAreaIsAreaReserved(int team, int x, int y, int width, int height) {
    for (int i = 0; i < 32; ++i) {
        if (!reserved_flags()[team].entries[i]) continue;
        const auto& area = reserved_areas()[team].entries[i];
        if (x + width - 1 >= area.x && y + height - 1 >= area.y &&
            x < area.x + area.width && y < area.y + area.height) return 1;
    }
    return 0;
}

void AIBuild_ReservedAreaDump(int team) {
    trace(0x100, 0x568, original_data::str_005D7AF4, original_data::str_005D7B18);
    for (int i = 0; i < 32; ++i) {
        if (!reserved_flags()[team].entries[i]) continue;
        const auto& area = reserved_areas()[team].entries[i];
        trace(0x100, 0x571, original_data::str_005D7B30, original_data::str_005D7B54, area.x, area.y,
            area.x + area.width - 1, area.y + area.height - 1);
    }
}

void AIBuild_ResourceListNew() {
    for (auto& list : producers()) list_init(&list);
    ITERATOR iterator{};
    Iterate_BuildInit(&iterator, 0, 7);
    while (auto* building = Iterate_BuildNext(&iterator)) {
        const int resource = building->type->resources[0].generation ? 0 :
            building->type->resources[1].generation != 0 ? 1 : -1;
        if (resource < 0) continue;
        auto* producer = static_cast<Producer*>(dk_malloc(sizeof(Producer)));
        producer->first = building->tile_x + signed_nibble(building->type->bay);
        producer->second = building->tile_y + signed_nibble(building->type->bay >> 4);
        producer->building_id = building->id;
        for (auto& team : producer->teams) team = {};
        list_add(&producers()[resource], producer);
        trace(0x100, 0x5BD, original_data::str_005D7B6C, original_data::str_005D7B90, resource, producer->first, producer->second, producer->building_id);
    }
}

void AIBuild_ResourceListDelete() {
    trace(0x100, 0x5C9, original_data::str_005D7BC0, original_data::str_005D7BE4);
    for (int resource = 0; resource < 2; ++resource) {
        auto& list = producers()[resource];
        for (int i = 0; i < list.count; ++i) {
            void* producer = list_get<Producer>(&list, i);
            trace(0x100, 0x5CF, original_data::str_005D7BEC, original_data::str_005D7C10, resource, i, producer);
            dk_free(&producer);
        }
        trace(0x100, 0x5D4, original_data::str_005D7C40, original_data::str_005D7C64, resource);
        list_empty(&list);
    }
    trace(0x100, 0x5D8, original_data::str_005D7C84, original_data::str_005D7CA8);
}

void* AIBuild_ResourceListFind(int resource, int index) {
    return find_producer(&producers()[resource], index);
}

void* AIBuild_ResourceListFindBest(int team) {
    Producer* best{};
    int score{};
    for (auto& list : producers()) {
        for (int i = 0; auto* producer = find_producer(&list, i); ++i) {
            const auto& candidate = producer->teams[team];
            if (!candidate.controlled || candidate.assigned) continue;
            if (best && candidate.score <= score) continue;
            score = candidate.score;
            best = producer;
        }
    }
    return best;
}

void AIBuild_ResourceListDump(int resource) {
    trace(0x100, 0x629, original_data::str_005D7CB8, original_data::str_005D7CDC, resource);
    for (int i = 0; auto* producer = find_producer(&producers()[resource], i); ++i) {
        trace(0x100, 0x62E, original_data::str_005D7CF4, original_data::str_005D7D18, i, producer->first, producer->second, producer->building_id);
    }
}

int AIBuild_CostOfObject(int id) {
    const auto key = static_cast<std::uint16_t>(id);
    if (PREREQ_IsUnit(key)) return PREREQ_UnitTypePtr(key)->material_cost;
    if (PREREQ_IsBuilding(key)) return PREREQ_BuildingTypePtr(key)->cost;
    trace(1, 0x658, original_data::str_005D7D30, original_data::str_005D7D54, id);
    return 1000000000;
}

void AIBuild_BuildListUpdateRequest(AI_TEAM* team) {
    queue(team).requested = 1;
}

int AIBuild_BuildListUpdateRequested(AI_TEAM* team) {
    return queue(team).requested;
}

void AIBuild_BuildListInit(AI_TEAM* team) {
    auto& entries = queue(team);
    entries.cursor = 1;
    entries.count = 0;
    entries.requested = 0;
}

void AIBuild_BuildListNodeAdd(AI_TEAM* team, int id, int account, int count, int kind, void* nodes, int node) {
    auto& entries = queue(team);
    if (entries.count == 40) return;
    entries.nodes[entries.count] = {count, id, account, kind, static_cast<PriorityNode*>(nodes), node};
    ++entries.count;
}

void AIBuild_BuildListRebuild(AI_TEAM* team) {
    rebuild(team);
}

int AIBuild_CanThisUpgradeToThat(std::uint16_t from, int to) {
    const auto target = static_cast<std::uint16_t>(to);
    if (!PREREQ_IsBuilding(from) || !PREREQ_IsBuilding(target)) return 0;
    auto* base = PREREQ_BuildingTypePtr(from);
    return PREREQ_BuildingTypePtr(target)->upgrade_base == base;
}

int AIBuild_BuildListWhatToMakeWith(AI_TEAM* team, std::uint16_t maker, int upgrade, int* account, int* x, int* y) {
    auto& entries = queue(team);
    int remaining = entries.count;
    if (!remaining) return 0;
    int index = 0;
    if (remaining != 1) {
        index = std::bit_cast<int>(Random_Sync(static_cast<std::uint32_t>(remaining)));
        if (index < 0 || index >= remaining) trace(1, 0x76A, original_data::str_005D7D94, original_data::str_005D7DB8, index, remaining);
        require(index >= 0, 0x76B, original_data::str_005D7DD8, original_data::str_005D7DCC);
        require(index < remaining, 0x76C, original_data::str_005D7E0C, original_data::str_005D7DFC);
    }
    int result = 0;
    while (remaining && !result) {
        auto& entry = entries.nodes[index];
        if (entry.count > 0) {
            const int id = entry.id;
            const auto object = static_cast<std::uint16_t>(id);
            if (upgrade ? AIBuild_CanThisUpgradeToThat(maker, id) != 0 : PREREQ_CanThisMakeThat(maker, object, team->index)) {
                const int cost = AIBuild_CostOfObject(id);
                const int selected_account = entry.account;
                if (team->balances[selected_account] >= cost) {
                    bool allowed = true;
                    if (!upgrade && PREREQ_IsBuilding(object)) allowed = AIBuild_FindFacilityLocation(team, id, x, y) != 0;
                    if (allowed) {
                        AIBuild_ConstructionBegin(team->index, id);
                        ::dk::AI_SpentCreditSpend(team->index, selected_account, cost);
                        *account = selected_account;
                        auto& spending = team->spending;
                        spending = add(spending, cost);
                        entry.count = sub(entry.count, 1);
                        if (entry.kind == 1 || entry.kind == 2) {
                            auto& progress = entry.priority_nodes[entry.priority_index].third;
                            progress = add(progress, entry.kind == 1 ? -1 : 1);
                        }
                        entries.requested = 1;
                        result = id;
                    }
                }
            }
        }
        --remaining;
        if (++index == entries.count) index = 0;
    }
    return result;
}

int AIBuild_CanUpgradeTo(std::uint16_t id, int team) {
    if (!PREREQ_IsBuilding(id)) return 0;
    const auto* type = PREREQ_BuildingTypePtr(id);
    const auto* base = type->upgrade_base;
    if (!base) return 0;
    const int base_count = PREREQ_HowMany(base->prerequisite_id, static_cast<std::uint8_t>(team));
    return PREREQ_HowMany(type->prerequisite_id, static_cast<std::uint8_t>(team)) < base_count;
}

void AIBuild_BuildListGenerateUnitMatching(AI_TEAM* team) {
    require(team != nullptr, 0x80B, original_data::str_005D7E3C, original_data::str_005D7E30);
    if (!team->profile) return;
    for (int index = 0; index < 200; ++index) {
        const auto* aip = team->profile;
        const int wanted = ftol(static_cast<long double>(aip->enemy_weight[index]) + 0.5L);
        if (wanted <= 0) continue;
        const auto* type = Units_GetTypePtr(index);
        if (!type) continue;
        const auto id = type->prerequisite_id;
        require(id != 0, 0x81B, original_data::str_005D7E6C, original_data::str_005D7E60);
        const int current = number_owned(team->index, id);
        if (current < wanted && can_make_or_upgrade(team, id)) AIBuild_BuildListNodeAdd(team, id, 0, sub(wanted, current), 0, 0, 0);
    }
}

void AIBuild_BuildListGenerateTransports(AI_TEAM* team) {
    generate_transports(team);
}

int AIBuildListGeneratePriorityLevel_NUMBER_TO_HAVE(AI_TEAM* team, void* level, int account) {
    return generate_number(team, static_cast<PriorityLevel*>(level), account, false);
}

int AIBuildListGeneratePriorityLevel_NUMBER_TO_BUILD(AI_TEAM* team, void* level, int account) {
    return generate_number(team, static_cast<PriorityLevel*>(level), account, true);
}

int AIBuildListGeneratePriorityLevel_RATIO_TO_HAVE(AI_TEAM* team, void* level, int account) {
    return generate_ratio(team, static_cast<PriorityLevel*>(level), account, false);
}

int AIBuildListGeneratePriorityLevel_RATIO_TO_BUILD(AI_TEAM* team, void* level, int account) {
    return generate_ratio(team, static_cast<PriorityLevel*>(level), account, true);
}

void AIBuild_BuildListGenerateAccount(AI_TEAM* team, int account) {
    auto* entry = static_cast<AccountPrefix*>(program(team)->accounts[account]);
    if (!entry) return;
    int index = 0;
    do {
        auto* level = &entry->levels[index];
        switch (level->kind) {
        case 0: if (AIBuildListGeneratePriorityLevel_NUMBER_TO_HAVE(team, level, account)) return; break;
        case 1: if (generate_number(team, level, account, true)) return; break;
        case 2: if (AIBuildListGeneratePriorityLevel_RATIO_TO_BUILD(team, level, account)) return; break;
        case 3: if (AIBuildListGeneratePriorityLevel_RATIO_TO_HAVE(team, level, account)) return; break;
        default: trace(1, 0x9B4, original_data::str_005D7FF8, original_data::str_005D801C, account, index, level->kind); break;
        }
    } while (++index < entry->count);
}

void AIBuild_ProcessBuilding(AI_TEAM* team, BUILDING* building) {
    int account{}, position{};
    const auto id = AIBuild_BuildListWhatToMakeWith(team, building->type->prerequisite_id, 0,
        &account, &position, &position);
    if (!id) return;
    auto* type = PREREQ_UnitTypePtr(static_cast<std::uint16_t>(id));
    require(type != nullptr, 0xA39, original_data::str_005D8080, original_data::str_005D8070);
    building->upgrade_words[0] = static_cast<unsigned>(account);
    building->upgrade_words[1] = type->material_cost;
    Build_ConstructUnit(building, type);
}

void AIBuild_ProcessUnitConstruction(AI_TEAM* team) {
    ITERATOR iterator{};
    Iterate_BuildInit(&iterator, team->index, 0);
    while (auto* building = Iterate_BuildNext(&iterator)) {
        if ((building->type->flags & 0x40U) && !building->category) AIBuild_ProcessBuilding(team, building);
    }
}

int AIBuild_CanNonBridgeBuildHere(const BUILDING_TYPE* type, int x, int y) {
    const auto* mask = type->build_effect;
    require(mask != nullptr, 0xB07, original_data::str_005D80B4, original_data::str_005D80A4);
    if (!mask) return 0;
    require(mask->bits != nullptr, 0xB08, original_data::str_005D80EC, original_data::str_005D80D8);
    if (!mask->bits) return 0;
    const int left = sub(x, 1), top = sub(y, 1);
    if (add(mask->left, left) <= 0 || add(mask->top, top) <= 0 ||
        add(mask->right, left) > map_width() || add(mask->bottom, top) > map_height()) return 0;
    if (mask->first_x == -1) return 1;
    const int sample_x = add(left, mask->first_x), sample_y = add(top, mask->first_y);
    const unsigned elevation = Line_GetElement(sample_x, sample_y, original_data::str_005D8110, 0xB24)->height_word & 0x1FU;
    const int row_bytes = add(mask->width, 7) / 8;
    const auto* bits = static_cast<const std::uint8_t*>(mask->bits) + static_cast<std::ptrdiff_t>(row_bytes) * mask->top;
    const int last_row = add(top, mask->bottom);
    for (int row = add(top, mask->top); row < last_row; ++row) {
        int column = left;
        for (int remaining = row_bytes; remaining != 0; --remaining, ++bits, column = add(column, 8)) {
            if (column > map_width() || column <= -8) continue;
            int pos = (std::max)(0, column);
            unsigned occupied = *bits >> (column < 0 ? -column : 0);
            const auto* cell = Line_GetElement(pos, row, original_data::str_005D8134, 0xB50);
            if (cell->effect_run & occupied) return 0;
            for (; occupied && pos < map_width(); occupied >>= 1, ++pos, ++cell) {
                if ((occupied & 1U) && (cell->height_word & 0x1FU) != elevation) return 0;
            }
        }
    }
    const int end_x = add(x, width(type));
    const int end_y = (std::min)(add(y, height(type)), map_height());
    require(type->footprint != nullptr, 0xB6F, original_data::str_005D8164, original_data::str_005D8158);
    if (!type->footprint) return 0;
    const auto* tiles = static_cast<const std::uint8_t (*)[2]>(type->footprint->cells);
    require(tiles != nullptr, 0xB71, original_data::str_005D8190, original_data::str_005D8188);
    for (int row = y; row < end_y; ++row) {
        for (int column = x; column < end_x; ++column, ++tiles) {
            if ((*tiles)[0] != 0x1F && !footprint_cell_unoccupied(column, row)) return 0;
        }
    }
    return 1;
}

int AIBuild_CanBridgeBuildHere(const BUILDING_TYPE* type, int x, int y) {
    const int end_x = add(x, width(type)), end_y = add(y, height(type));
    if (x <= 0 || y <= 0 || end_x > map_width() || end_y > map_height()) return 0;
    require(type->footprint != nullptr, 0xBA6, original_data::str_005D81C0, original_data::str_005D81B4);
    if (!type->footprint) return 0;
    const auto* tiles = static_cast<const std::uint8_t (*)[2]>(type->footprint->cells);
    require(tiles != nullptr, 0xBA8, original_data::str_005D81EC, original_data::str_005D81E4);
    bool water = false, connection = false;
    int elevation = -1;
    const auto adjacent_bridge = [](int x, int y, const char* file, int line) {
        if (Line_GetElement(x, y, file, line)->tile_variants & 0xFU) return true;
        const auto* adjacent = Build_TileIsBuilding(x, y);
        return adjacent && (adjacent->type->flags & 0x100U);
    };
    for (int row = y; row < end_y; ++row) {
        for (int column = x; column < end_x; ++column, ++tiles) {
            if ((*tiles)[0] == 0x1F) continue;
            if (column <= 0 || column > map_width()) return 0;
            const auto* cell = Line_GetElement(column, row, original_data::str_005D8210, 0xBC1);
            if ((cell->height_word & 0x3E0U) != 0x3E0U) return 0;
            const int level = cell->height_word & 0x1F;
            if (elevation == -1) elevation = level;
            else if (elevation != level) return 0;
            if (!footprint_cell_unoccupied(column, row)) return 0;
            if (!water && !(cell->tile_variants & 0xFU)) water = true;
            if (connection) continue;
            if (column == x && column > 0) connection = adjacent_bridge(column - 1, row, original_data::str_005D8234, 0xBE1);
            else if (end_x - column == 1 && column < map_width() - 1)
                connection = adjacent_bridge(column + 1, row, original_data::str_005D8258, 0xBE9);
            else if (row == y && row > 0) connection = adjacent_bridge(column, row - 1, original_data::str_005D827C, 0xBF1);
            else if (end_y - row == 1 && row < map_height() - 1)
                connection = adjacent_bridge(column, row + 1, original_data::str_005D82A0, 0xBF9);
        }
    }
    return water && connection;
}

int AIBuild_CanBuildHere(const BUILDING_TYPE* type, int x, int y) {
    return can_build(type, x, y);
}

int AIBuild_IsAreaFreeOfBuildings(int x, int y, int width, int height) {
    if (!area_in_bounds(x, y, width, height)) return 0;
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            if ((Line_GetElement(x + column, y + row, original_data::str_005D82EC, 0xC59)->height_word & 0x3E0U) != 0x3E0U) return 0;
        }
    }
    return 1;
}

int AIBuild_IsAreaLevel(int x, int y, int width, int height) {
    return area_in_bounds(x, y, width, height) && match_height(x, y, width, height);
}

int AIBuild_IsSpaceAroundFacility(AI_TEAM*, const BUILDING_TYPE* type, int x, int y) {
    const int w = width(type), h = height(type);
    const int edge = sub(add(y, h), 1);
    if (!area_in_bounds(x, edge, w, 3) || !match_height(x, edge, w, 3)) return 0;
    return AIBuild_IsAreaFreeOfBuildings(sub(x, 2), sub(y, 2), add(w, 4), add(h, 4)) != 0;
}

int AIBuild_CanMineFitExactlyHere(int team, const BUILDING_TYPE* type, int x, int y) {
    return !AIBuild_ReservedAreaIsAreaReserved(team, x, y, width(type), height(type)) && can_build(type, x, y);
}

int AIBuild_CanMineFitHere(int team, const BUILDING_TYPE* type, int x, int y, int* result_x, int* result_y) {
    trace(0x100, 0xD1A, original_data::str_005D8358, original_data::str_005D837C);
    bool found = false;
    const auto check = [&](int px, int py) {
        if (!AIBuild_ReservedAreaIsAreaReserved(team, px, py, width(type), height(type)) && can_build(type, px, py)) {
            *result_x = px;
            *result_y = py;
            found = true;
        }
    };
    int radius = 1;
    do {
        for (int i = 0; i < radius && !found; ++i) check(add(x, i - radius / 2), sub(y, radius));
        for (int i = 0; i < radius && !found; ++i) check(add(x, i - radius / 2), add(y, radius));
        for (int i = 0; i < radius && !found; ++i) check(add(x, radius), add(y, i - radius / 2));
        for (int i = 0; i < radius && !found; ++i) check(sub(x, radius), add(y, i - radius / 2));
        ++radius;
    } while (!found && radius <= width(type) / 2 && radius <= height(type) / 2);
    trace(0x100, 0xD5E, original_data::str_005D839C, original_data::str_005D83C0);
    return found;
}

int AIBuild_CanUnitBuildHere(AI_TEAM* team, UNIT*, const BUILDING_TYPE* type, int x, int y) {
    return can_build(type, x, y) && !AIBuild_ReservedAreaIsAreaReserved(team->index, x, y, width(type), height(type));
}

int AIBuild_FindNormalFacilityLocation(AI_TEAM* team, int id, int* x, int* y) {
    const auto start = ::timeGetTime();
    const auto* type = PREREQ_BuildingTypePtr(static_cast<std::uint16_t>(id));
    auto& site = team->construction_sites[type->index];
    int radius = 1;
    if (site.searching) radius = site.radius;
    else site.searching = 1;
    int attempts{};
    int perimeter = std::bit_cast<int>(static_cast<unsigned>(radius) * 8U);
    int side = add(add(radius, radius), 1);
    const auto fits = [&](int px, int py) {
        if (!can_build(type, px, py) || AIBuild_ReservedAreaIsAreaReserved(team->index, px, py, width(type), height(type))) return false;
        *x = px;
        *y = py;
        return true;
    };
    for (;;) {
        const int left = sub(team->base_x, radius);
        const int right = add(team->base_x, radius);
        const int top = sub(team->base_y, radius);
        const int bottom = add(team->base_y, radius);
        const bool top_allowed = add(top, height(type)) >= 0;
        const bool left_allowed = add(left, width(type)) >= 0;
        const bool bottom_allowed = sub(bottom, height(type)) < map_height();
        const bool right_allowed = sub(right, width(type)) < map_width();
        bool found = false;
        for (int i = 0; i < side && !found; ++i) {
            found = (top_allowed && fits(add(left, i), top)) ||
                (bottom_allowed && fits(sub(right, i), bottom)) ||
                (left_allowed && fits(left, add(top, i))) ||
                (right_allowed && fits(right, sub(bottom, i)));
        }
        attempts = add(attempts, perimeter);
        perimeter = add(perimeter, 8);
        side = add(side, 2);
        radius = add(radius, 1);
        if (found) {
            site.searching = 0;
            trace_file() = original_data::str_005D83E0;
            trace_line() = 0xE95;
            const int found_x = *x, found_y = *y, team_id = team->index;
            const auto elapsed = ::timeGetTime() - start;
            ::dk::tlog(
                8, original_data::str_005D8404, timer_cycles(), elapsed, radius, team_id, found_x, found_y,
                type->description);
            return 1;
        }
        if (!(top_allowed || left_allowed || bottom_allowed || right_allowed) ||
            ((map_width() >> 1) <= radius && (map_height() >> 1) <= radius)) {
            site.searching = 0;
            site.timeout = 300;
            return 0;
        }
        if (attempts > 100) {
            site.radius = radius;
            const int duration = std::bit_cast<int>(static_cast<unsigned>(radius) * 8U) / 100;
            site.timeout = std::bit_cast<int>((static_cast<unsigned>(duration) + 1U) * 9U);
            return 0;
        }
    }
}

int AIBuild_FindFacilityLocation(AI_TEAM* team, int id, int* x, int* y) {
    trace(0x100, 0xECE, original_data::str_005D8434, original_data::str_005D8458);
    const int type = PREREQ_BuildingTypePtr(static_cast<std::uint16_t>(id))->index;
    if (team->construction_sites[type].timeout) return 0;
    return AIBuild_FindNormalFacilityLocation(team, id, x, y);
}

void AIBuild_ProcessFacilityConstruction(AI_TEAM* team) {
    int account{}, x{}, y{};
    while (auto* unit = AIBuild_UnassignedCCGet(team)) {
        const int id = AIBuild_BuildListWhatToMakeWith(team, unit->type->prerequisite_id, 0, &account, &x, &y);
        if (!id) break;
        const auto object = static_cast<std::uint16_t>(id);
        Units_SOrderConstruct(unit, PREREQ_MapPrereqIdToBuildingId(object), x, y);
        const auto* type = PREREQ_BuildingTypePtr(object);
        unit->resource_words[6] = static_cast<unsigned>(
            AIBuild_ReservedAreaAdd(team->index, sub(x, 2), sub(y, 2), add(width(type), 4), add(height(type), 4)));
        AIBuild_UnassignedCCRemove(team, unit);
        unit->resource_words[3] = static_cast<unsigned>(AIBuild_CostOfObject(id));
        unit->resource_words[2] = static_cast<unsigned>(id);
        unit->resource_words[5] = static_cast<unsigned>(account);
        AIBuild_BuildListUpdateRequest(team);
    }
}

void AIBuild_ProcessFacilityUpgrade(AI_TEAM* team) {
    ITERATOR iterator{};
    Iterate_BuildInit(&iterator, team->index, 0);
    int account{}, position{};
    while (auto* building = Iterate_BuildNext(&iterator)) {
        if (Build_CanUpgrade(building)) continue;
        if (!AIBuild_BuildListWhatToMakeWith(team, building->type->prerequisite_id, 1,
            &account, &position, &position)) continue;
        building->upgrade_words[0] = static_cast<unsigned>(account);
        building->upgrade_words[1] = static_cast<unsigned>(building->type->upgrade->cost);
        Build_UpgradeBuilding(building);
    }
}

void AIBuild_ProcessFacilityRepair(AI_TEAM* team) {
    require(team != nullptr, 0xF99, original_data::str_005D848C, original_data::str_005D8480);
    const auto* aip = team->profile;
    if (!aip || !aip->repair_buildings) return;
    ITERATOR iterator{};
    Iterate_BuildInit(&iterator, team->index, 0);
    while (auto* building = Iterate_BuildNext(&iterator)) {
        if (building->type->max_hp != building->hp) building->repairing = 1;
    }
}

void AIBuild_CheckPowerup(AI_TEAM* team) {
    auto& countdown = team->construction_countdown;
    if (countdown) {
        if (--countdown) return;
        ITERATOR iterator{};
        Iterate_BuildInit(&iterator, team->index, 0);
        while (auto* building = Iterate_BuildNext(&iterator)) {
            if (building->category == 9) Build_TogglePowerUse(building);
        }
    } else if (const auto* aip = team->profile) {
        ITERATOR iterator{};
        Iterate_BuildInit(&iterator, team->index, 0);
        while (auto* building = Iterate_BuildNext(&iterator)) {
            if (building->category == 9) {
                countdown = aip->construction_delay;
                break;
            }
        }
    }
}

void AIBuild_ProcessTransportsFindNumberToBuild(AI_TEAM* team) {
    require(team != nullptr, 0x1007, original_data::str_005D84BC, original_data::str_005D84B0);
    int desired{};
    const auto* consumers = team->resource_consumers;
    for (int resource = 0; resource < 2; ++resource) {
        int count{};
        const int owner = team->index;
        for (int i = 0; auto* producer = find_producer(&producers()[resource], i); ++i) {
            if (producer->teams[owner].controlled) ++count;
        }
        if (count > 0 && consumers[resource].count > 0) desired = add(desired, count);
    }
    int existing = add(unassigned_transports(team)->count, assigned_transports(team)->count);
    if (const auto* aip = team->profile) {
        if (const int id = aip->builder_prerequisite) existing = add(existing, construction_counts(team->index)[id]);
    }
    team->requested_transports = (std::max)(0, sub(desired, existing));
}

void AIBuild_TransportCheckLoadType(UNIT* transport, BUILDING* building) {
    int resource = -1;
    for (int i = 0; i < 2; ++i) {
        if (building->type->resources[i].generation > 0) resource = i;
    }
    transport->resource_words[7] = static_cast<unsigned>(resource);
    require(resource >= 0, 0x1042, original_data::str_005D84F4, original_data::str_005D84E0);
    require(resource < 2, 0x1043, original_data::str_005D853C, original_data::str_005D8518);
    auto& loads = transport->detection_state;
    for (int i = 0; i < 5; ++i) {
        if (i != resource) loads[i] = 0;
    }
}

void AIBuild_ProcessTransportsAssignUnassigned(AI_TEAM* team) {
    require(team != nullptr, 0x1066, original_data::str_005D856C, original_data::str_005D8560);
    const int owner = team->index;
    auto* unit = AIBuild_UnassignedTransportGet(team);
    if (!unit) return;
    auto* producer = static_cast<Producer*>(AIBuild_ResourceListFindBest(owner));
    auto* source = producer ? Build_ID2Pointer(producer->building_id) : nullptr;
    if (!source) return;
    auto* destination = Units_FindMatchedTransportBuilding(unit, source);
    if (!destination) return;
    AIBuild_TransportCheckLoadType(unit, source);
    Units_SetupBuildingTrail(unit, source, destination);
    AIBuild_UnassignedTransportRemove(team, unit);
    unit->resource_words[8] = static_cast<unsigned>(source->id);
    unit->resource_words[9] = static_cast<unsigned>(destination->id);
    AIBuild_AssignedTransportAdd(team, unit);
    producer->teams[owner].assigned = 1;
}

void AIBuild_ProcessTransports(AI_TEAM* team) {
    AIBuild_ProcessTransportsFindNumberToBuild(team);
    AIBuild_ProcessTransportsAssignUnassigned(team);
}

void AIBuild_TeamProcess(AI_TEAM* team) {
    require(team != nullptr, 0x10CF, original_data::str_005D859C, original_data::str_005D8590);
    AIBuild_CheckPowerup(team);
    auto& balances = team->balances;
    const auto check_total = [&](int line, const char* file, const char* expression) {
        require(sub(credits(team->index), team->spending) == balances[0], line, file, expression);
    };
    const auto check_accounts = [&](int line, const char* file, const char* expression) {
        if (!team->credit_distribution) return;
        int balance{};
        for (int i = 1; i < 32; ++i) balance = add(balance, balances[i]);
        require(balance == balances[0], line, file, expression);
    };
    check_total(0x10DA, original_data::str_005D8628, original_data::str_005D85C0);
    check_accounts(0x10E1, original_data::str_005D8674, original_data::str_005D864C);
    auto& sites = team->construction_sites;
    for (int i = 0; i < native_building_type_count(); ++i) {
        if (sites[i].timeout) sites[i].timeout = sub(sites[i].timeout, 1);
    }
    if (!program(team)) return;
    if (std::bit_cast<int>(static_cast<std::uint32_t>(timer_cycles())) % 9 == team->index) {
        AIBuild_ProcessFacilityRepair(team);
        AIBuild_ProcessTransports(team);
        rebuild(team);
        AIBuild_ProcessFacilityUpgrade(team);
        AIBuild_ProcessFacilityConstruction(team);
        AIBuild_ProcessUnitConstruction(team);
        rebalance_reserves(team, true);
    }
    check_accounts(0x111B, original_data::str_005D86C0, original_data::str_005D8698);
    check_total(0x111F, original_data::str_005D874C, original_data::str_005D86E4);
}

void AIBuild_CreditDump(AI_TEAM* team) {
    trace(0x100, 0x1141, original_data::str_005D8770, original_data::str_005D8794, team->index);
    const auto& balances = team->balances;
    for (int i = 0; i < 32; ++i) {
        if (balances[i]) trace(0x100, 0x1144, original_data::str_005D87BC, original_data::str_005D87E0, i, balances[i]);
    }
    trace(0x100, 0x1147, original_data::str_005D87EC, original_data::str_005D8810, team->spending);
    trace(0x100, 0x1148, original_data::str_005D882C, original_data::str_005D8850, credits(team->index));
}

void AIBuild_CreditDistribute(int team) {
    auto& balances = strategy_map()->teams[team]->balances;
    const int amount = balances[0];
    std::fill_n(balances, 32, 0);
    credit_add(strategy_map()->teams[team], amount);
}

void AIBuild_CreditSubtract(int team, int amount) {
    auto* ai = strategy_map()->teams[team];
    if (!amount) return;
    auto& balances = ai->balances;
    require(amount > 0, 0x119B, original_data::str_005D8874, original_data::str_005D8868);
    require(balances[0] >= amount, 0x119C, original_data::str_005D88C0, original_data::str_005D8898);
    if (!ai->credit_distribution) {
        balances[0] = sub(balances[0], amount);
        return;
    }
    const auto& weights = ai->budget_weights;
    while (amount > 0) {
        int total{};
        for (int i = 1; i < 32; ++i) {
            if (balances[i]) total = add(total, weights[i]);
        }
        const float denominator = static_cast<float>(total);
        require(total != 0, 0x11B2, original_data::str_005D88F8, original_data::str_005D88E4);
        const float distribution = static_cast<float>(amount);
        for (int i = 1; i < 32 && amount > 0; ++i) {
            int take = (std::max)(1, ftol(static_cast<long double>(weights[i]) / denominator * distribution));
            take = (std::min)(amount, (std::min)(balances[i], take));
            amount = sub(amount, take);
            balances[i] = sub(balances[i], take);
            balances[0] = sub(balances[0], take);
        }
    }
}

void AIBuild_CreditAdd(int team, int amount) {
    credit_add(strategy_map()->teams[team], amount);
}

int AIBuild_CreditAddProportional(AI_TEAM* team, int amount) {
    return redistribute(team, amount);
}

void AIBuild_CreditAddNonProportional(AI_TEAM* team, int amount) {
    add_remainder(team, amount, amount);
}

void AIBuild_CheckReserves(AI_TEAM* team) {
    rebalance_reserves(team, false);
}

void AIBuild_Budget(AI_TEAM* team, const int* weights, const int* caps) {
    require(team != nullptr, 0x12E2, original_data::str_005D898C, original_data::str_005D8980);
    auto& account_weights = team->budget_weights;
    auto& reserves = team->reserve_caps;
    for (int i = 1; i < 32; ++i) {
        account_weights[i] = weights[i];
        reserves[i] = caps[i];
    }
    int total{};
    for (int i = 1; i < 32; ++i) total = add(total, account_weights[i]);
    team->budget_total = static_cast<float>(total);
    team->credit_distribution = total != 0;
    if (!total) std::fill_n(team->balances + 1, 31, 0);
    AIBuild_CreditDistribute(team->index);
}

void AIBuild_LocateBase(AI_TEAM* team) {
    ITERATOR iterator{};
    int x{}, y{}, count{};
    Iterate_BuildInit(&iterator, team->index, 0);
    while (auto* building = Iterate_BuildNext(&iterator)) {
        x = add(x, building->tile_x);
        y = add(y, building->tile_y);
        ++count;
    }
    if (!count) {
        Iterate_UnitInit(&iterator, team->index, 0, 6);
        while (auto* unit = Iterate_UnitNext(&iterator)) {
            x = add(x, unit->tile_x);
            y = add(y, unit->tile_y);
            ++count;
        }
    }
    team->base_x = count ? x / count : 0;
    team->base_y = count ? y / count : 0;
    if (count) trace(0x100, 0x1345, original_data::str_005D89B0, original_data::str_005D89D4, team->index,
        team->base_x, team->base_y);
}

void AIBuild_Init() {
    AIBuild_ResourceListNew();
    AIBuild_ResourceListDump(0);
    AIBuild_ResourceListDump(1);
}

void AIBuild_Close() {
    AIBuild_ResourceListDelete();
}

void AIBuild_TeamInit(AI_TEAM* team) {
    require(team != nullptr, 0x136B, original_data::str_005D8A08, original_data::str_005D89FC);
    const int index = team->index;
    team->construction_countdown = 0;
    AIBuild_ConstructionNew(index);
    program(team) = nullptr;
    AIBuild_LocateBase(team);
    team->spending = 0;
    auto& balances = team->balances;
    auto& weights = team->budget_weights;
    auto& caps = team->reserve_caps;
    for (int i = 0; i < 32; ++i) {
        caps[i] = 0;
        weights[i] = 0;
        balances[i] = 0;
    }
    team->credit_distribution = 0;
    balances[0] = credits(team->index);
    for (auto& list : team->construction_units) list_init(&list);
    for (auto& list : team->resource_consumers) list_init(&list);
    AIBuild_BuildListInit(team);
    rebuild(team);
    AIBuild_ReservedAreaNew(team->index);
    for (auto& site : team->construction_sites) site = {};
}

void AIBuild_TeamClose(AI_TEAM* team) {
    require(team != nullptr, 0x13A3, original_data::str_005D8A38, original_data::str_005D8A2C);
    const int index = team->index;
    program(team) = nullptr;
    AIBuild_ConstructionDelete(index);
    for (auto& list : team->construction_units) list_empty(&list);
    for (auto& list : team->resource_consumers) list_empty(&list);
}

void AIBuild_AccountDump(AI_TEAM* team, int account) {
    require(team != nullptr, 0x13C9, original_data::str_005D8A68, original_data::str_005D8A5C);
    trace(0x100, 0x13CB, original_data::str_005D8A8C, original_data::str_005D8AB0, team->index, account);
    if (!program(team)) {
        trace(0x100, 0x13CE, original_data::str_005D8AD8, original_data::str_005D8AFC);
        return;
    }
    if (!program(team)->accounts[account]) {
        trace(0x100, 0x13D3, original_data::str_005D8B18, original_data::str_005D8B3C);
        return;
    }
    int index{};
    do {
        const auto& level = static_cast<AccountPrefix*>(program(team)->accounts[account])->levels[index];
        trace(0x100, 0x13E3, original_data::str_005D8B4C, original_data::str_005D8B70,
            index, level.first, level.count, original_data::production_priorities[level.kind]);
        int node{};
        do {
            trace(0x100, 0x13EC, original_data::str_005D8BA0, original_data::str_005D8BC4, node, level.nodes[node].count, level.nodes[node].third);
        } while (++node < level.count);
    } while (++index < static_cast<AccountPrefix*>(program(team)->accounts[account])->count);
}

void AIBuild_TeamExecuteConstructionProgram(AI_TEAM* team, void* next) {
    require(team != nullptr, 0x13FB, original_data::str_005D8BEC, original_data::str_005D8BE0);
    require(next != nullptr, 0x13FC, original_data::str_005D8C28, original_data::str_005D8C10);
    program(team) = static_cast<Program*>(next);
}

void AIBuild_TeamClearConstructionProgram(AI_TEAM* team) {
    require(team != nullptr, 0x1409, original_data::str_005D8C58, original_data::str_005D8C4C);
    program(team) = nullptr;
}

void AIBuild_TeamAddAccount(AI_TEAM* team, int index, void* account) {
    require(team != nullptr, 0x141D, original_data::str_005D8C88, original_data::str_005D8C7C);
    require(program(team) != nullptr, 0x141E, original_data::str_005D8CD4, original_data::str_005D8CAC);
    require(index >= 0 && index < 32, 0x141F, original_data::str_005D8D38, original_data::str_005D8CF8);
    require(account != nullptr, 0x1420, original_data::str_005D8D64, original_data::str_005D8D5C);
    AIBuild_AccountDelete(program(team)->accounts[index]);
    program(team)->accounts[index] = account;
}

void AIBuild_TeamRemoveAccount(AI_TEAM* team, int index) {
    require(team != nullptr, 0x1439, original_data::str_005D8D94, original_data::str_005D8D88);
    require(program(team) != nullptr, 0x143A, original_data::str_005D8DE0, original_data::str_005D8DB8);
    require(index >= 0 && index < 32, 0x143B, original_data::str_005D8E44, original_data::str_005D8E04);
    program(team)->accounts[index] = nullptr;
}

void* AIBuild_ConstructionProgramNew() {
    auto* result = static_cast<Program*>(dk_malloc(sizeof(Program)));
    require(result != nullptr, 0x145A, original_data::str_005D8E80, original_data::str_005D8E68);
    *result = {};
    return result;
}

void AIBuild_ConstructionProgramDelete(void* address) {
    require(address != nullptr, 0x146C, original_data::str_005D8EBC, original_data::str_005D8EA4);
    auto* program = static_cast<Program*>(address);
    for (auto& account : program->accounts) {
        if (!account) continue;
        AIBuild_AccountDelete(account);
        account = nullptr;
    }
    dk_free(&address);
}

void AIBuild_PriorityLevelInit(void* address) {
    auto* level = static_cast<PriorityLevel*>(address);
    if (level->kind == 1) {
        for (int i = 0; i < level->count; ++i) level->nodes[i].third = level->nodes[i].count;
    } else if (level->kind == 2) {
        for (int i = 0; i < level->count; ++i) level->nodes[i].third = 0;
    }
}

void AIBuild_ConstructionProgramAddAccount(void* address, int index, void* account) {
    require(address != nullptr, 0x14A1, original_data::str_005D8EF8, original_data::str_005D8EE0);
    require(account != nullptr, 0x14A2, original_data::str_005D8F24, original_data::str_005D8F1C);
    require(index >= 0 && index < 32, 0x14A3, original_data::str_005D8F88, original_data::str_005D8F48);
    static_cast<Program*>(address)->accounts[index] = account;
    auto* typed = static_cast<AccountPrefix*>(account);
    for (int i = 0; i < typed->count; ++i) AIBuild_PriorityLevelInit(&typed->levels[i]);
}

void AIBuild_ConstructionProgramRemoveAccount(void* address, int index) {
    require(address != nullptr, 0x14BA, original_data::str_005D8FC4, original_data::str_005D8FAC);
    require(index >= 0 && index < 32, 0x14BB, original_data::str_005D9028, original_data::str_005D8FE8);
    static_cast<Program*>(address)->accounts[index] = nullptr;
}

void* AIBuild_AccountNew(int levels) {
    require(levels > 0, 0x14D7, original_data::str_005D9060, original_data::str_005D904C);
    auto* account = static_cast<AccountPrefix*>(dk_malloc(sizeof(AccountPrefix)));
    require(account != nullptr, 0x14DB, original_data::str_005D908C, original_data::str_005D9084);
    account->count = levels;
    account->levels = static_cast<PriorityLevel*>(dk_malloc(static_cast<std::uint32_t>(levels) * sizeof(PriorityLevel)));
    require(account->levels != nullptr, 0x14E2, original_data::str_005D90C8, original_data::str_005D90B0);
    for (int i = 0; i < levels; ++i) account->levels[i] = {};
    return account;
}

void AIBuild_AccountDelete(void* address) {
    auto* account = static_cast<AccountPrefix*>(address);
    require(account != nullptr, 0x14FA, original_data::str_005D90F4, original_data::str_005D90EC);
    if (account->levels) {
        for (int i = 0; i < account->count; ++i) {
            auto& nodes = account->levels[i].nodes;
            if (nodes) dk_free(reinterpret_cast<void**>(&nodes));
        }
        dk_free(reinterpret_cast<void**>(&account->levels));
    }
    dk_free(&address);
}

void AIBuild_PriorityLevelIs(void* address, int level, int first, int count, int kind) {
    auto* account = static_cast<AccountPrefix*>(address);
    require(account != nullptr, 0x1521, original_data::str_005D9120, original_data::str_005D9118);
    require(level >= 0 && level < account->count, 0x1522, original_data::str_005D918C, original_data::str_005D9144);
    require(count > 0, 0x1523, original_data::str_005D91C4, original_data::str_005D91B0);
    require(first >= 0 && first <= 255, 0x1524, original_data::str_005D9220, original_data::str_005D91E8);
    require(kind >= 0 && kind <= 3, 0x1525, original_data::str_005D926C, original_data::str_005D9244);
    auto& entry = account->levels[level];
    entry.count = count;
    entry.kind = kind;
    entry.first = first;
    entry.nodes = static_cast<PriorityNode*>(dk_malloc(static_cast<std::uint32_t>(count) * sizeof(PriorityNode)));
    require(entry.nodes != nullptr, 0x152F, original_data::str_005D92C0, original_data::str_005D9290);
    for (int i = 0; i < count; ++i) {
        entry.nodes[i].id = 0;
        entry.nodes[i].count = 0;
    }
}

void AIBuild_PriorityLevelNodeIs(void* address, int level, int node, int id, int count) {
    auto* account = static_cast<AccountPrefix*>(address);
    require(account != nullptr, 0x1543, original_data::str_005D92EC, original_data::str_005D92E4);
    require(level >= 0 && level < account->count, 0x1544, original_data::str_005D9358, original_data::str_005D9310);
    auto& entry = account->levels[level];
    require(node >= 0 && node < entry.count, 0x1545, original_data::str_005D93D0, original_data::str_005D937C);
    const auto object = static_cast<std::uint16_t>(id);
    require(PREREQ_IsValid(object), 0x1546, original_data::str_005D9414, original_data::str_005D93F4);
    require(count > 0, 0x1547, original_data::str_005D9444, original_data::str_005D9438);
    entry.nodes[node].id = object;
    entry.nodes[node].count = count;
}

void AIBuild_PriorityLevelNodeChangeNumberToHave(void* address, int level, int node, int count) {
    auto* account = static_cast<AccountPrefix*>(address);
    require(account != nullptr, 0x1552, original_data::str_005D9470, original_data::str_005D9468);
    require(level >= 0 && level < account->count, 0x1553, original_data::str_005D94DC, original_data::str_005D9494);
    require(account->levels[level].kind == 0, 0x1554, original_data::str_005D9548, original_data::str_005D9500);
    require(node >= 0 && node < account->levels[level].count, 0x1555, original_data::str_005D95C0, original_data::str_005D956C);
    require(count > 0, 0x1556, original_data::str_005D95F8, original_data::str_005D95E4);
    account->levels[level].nodes[node].count = count;
}

void Aibuild_SaveLocal() {
    const auto save = &::dk::Save_Block_;
    save(1, facilities(), 3, sizeof(facilities()));
    save(1, construction_live(), 3, sizeof(construction_live()));
    for (auto& areas : reserved_areas()) save(1, &areas, ai_reserved_areas_save_tag, sizeof(areas));
    for (auto& flags : reserved_flags()) save(1, &flags, ai_reservation_flags_save_tag, sizeof(flags));
    Save_RegisterPointerArray(1, constructing(), std::size(constructing()), std::size(constructing()), 3);
    for (auto& counts : constructing()) {
        if (counts) save(0, counts, 3, construction_count_size() * sizeof(int));
    }
    for (auto& list : producers()) {
        save(1, &list, 0x8C, sizeof(C_LINKED_LIST));
        for (auto* cell = list.head; cell; cell = cell->next) {
            save(0, cell, 0x8D, sizeof(C_LIST_CELL));
            save(0, cell->data, 0x8E, sizeof(Producer));
        }
    }
}

} // namespace dk
