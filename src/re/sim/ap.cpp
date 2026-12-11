#include "sim/ap.h"
#include "core/dk_data.h"
#include <cstdio>
#include "sim/build.h"
#include "core/debug.h"
#include "sim/orders.h"

#include "sim/buildid.h"
#include "core/dk_globals.h"
#include "core/genllist.h"
#include "sim/iterate.h"
#include "sim/prereq.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"
#include "core/utils.h"

#include <bit>
#include <cstring>

namespace dk {
namespace {

union RecycledId {
    BUILD_ID handle;
    RecycledId* next;
};

auto& queues() noexcept { return production_queues; }
inline auto& enabled() noexcept { return ::dk::primary_production_queue; }
auto& initialized() noexcept { return production_initialized; }
inline int& visible_team() noexcept { return ::dk::g_viewing_team; }
RecycledId* recycled_storage{};
inline auto& recycled() noexcept { return recycled_storage; }

struct NativeFile;

void require(bool condition, int line, const char* file, const char* expression) {
    if (!condition) ::dk::Debug_Assert(
        line, file, expression);
}

PrereqId product_id(const UNIT_TYPE* type) { return type->prerequisite_id; }
ProductionQueue& queue(int team, int type) { return queues()[team * 200 + type]; }

bool at_item(const GLL* list) { return list->count >= list->position && list->count != 0; }
BUILD_ID* current(GLL* list) { return static_cast<BUILD_ID*>(GLL_Get(list)); }
BUILDING* primary(ProductionQueue& entry) {
    return BuildId_Valid(&entry.primary) ? BuildId_Ptr(&entry.primary) : nullptr;
}

bool seek(GLL* list, int id) {
    if (!list) return false;
    for (GLL_First(list); at_item(list); GLL_Next(list))
        if (BuildId_Id(current(list)) == id) return true;
    return false;
}

void recycle(void* payload) {
    auto* node = static_cast<RecycledId*>(payload);
    node->next = recycled();
    recycled() = node;
}

void remove(GLL* list, int id) {
    if (seek(list, id)) recycle(GLL_Remove(list));
}

void destroy(GLL*& list) {
    if (!list) return;
    for (GLL_First(list); at_item(list); GLL_Next(list)) recycle(GLL_Remove(list));
    GLL_Destroy(list, reinterpret_cast<GLL_DestroyCallback>(~std::uintptr_t{0}));
    list = nullptr;
}

bool available(BUILDING* building) {
    return ::dk::Build_Available(building) != 0;
}

int efficiency(BUILDING* building) {
    return ::dk::Build_EfficiencyPercentage(building);
}

std::uint32_t bits(int value) { return std::bit_cast<std::uint32_t>(value); }
int signed_word(std::uint32_t value) { return std::bit_cast<int>(value); }

void check_queue(BUILDING* building) {
    if (building->team != visible_team() || (building->disable_flags & 0xFFU) || !available(building)) return;
    const int type = Units_GetFromConstructQueue(building);
    if (type != -1) ::dk::Orders_QueueConstructUnit(visible_team(), type, building);
}

BUILDING_TYPE* root_type(BUILDING_TYPE* type) {
    while (type->upgrade_base) type = type->upgrade_base;
    return type;
}

int progress(BUILDING* building) {
    const int duration = building->action_total_ticks;
    const int elapsed = signed_word(bits(duration) - bits(building->action_remaining_ticks));
    return signed_word(bits(elapsed / (duration >> 8)) << 8);
}

int paused(BUILDING* building, int type) {
    if (!building) return queue(visible_team(), type).general_paused;
    auto* main = primary(queue(visible_team(), type));
    if (main && main->id == building->id) return queue(visible_team(), type).primary_paused;
    return seek(queue(visible_team(), type).paused, building->id);
}

void update_pause_flags(int type) {
    auto& entry = queue(visible_team(), type);
    const int paused_count = entry.paused ? entry.paused->count : 0;
    const int maker_count = entry.makers ? entry.makers->count : 0;
    if (!paused_count) entry.general_paused = entry.primary_paused = 0;
    else if (maker_count == paused_count) entry.general_paused = entry.primary_paused = 1;
}

void dump_ids(GLL* list, char* buffer, const char* format) {
    if (!list) return;
    for (GLL_First(list); at_item(list); GLL_Next(list)) {
        const int id = BuildId_Id(current(list));
        std::sprintf(buffer + std::strlen(buffer), format, id);
    }
}

} // namespace

int AP_IsEnabled() {
    return enabled();
}

void AP_Init() {
    initialized() = 0;
    // The save walker traverses all 200 entries per team, not just the unit
    // types in this mission. Never carry pointers across different rule sets.
    for (auto& entry : queues()) entry = {{nullptr, -1}, nullptr, 0, 0, 0, nullptr};
    if (!enabled()) return;
    initialized() = 1;
    ITERATOR iterator{};
    Iterate_BuildInit(&iterator, 0, 7);
    while (auto* building = Iterate_BuildNext(&iterator)) {
        AP_AddBuilding(building);
        AP_SetPrimaryBuilding(building, 0, 0);
    }
    recycled() = nullptr;
}

void AP_Close() {
    if (!initialized()) return;
    for (auto& entry : queues()) {
        destroy(entry.makers);
        destroy(entry.paused);
        entry = {{nullptr, -1}, nullptr, 0, 0, 0, nullptr};
    }
    ITERATOR iterator{};
    Iterate_BuildInit(&iterator, 0, 7);
    while (auto* building = Iterate_BuildNext(&iterator)) destroy(building->assistants);
    for (auto* node = recycled(); node;) {
        auto* next = node->next;
        void* payload = node;
        dk_free(&payload);
        node = next;
    }
    recycled() = nullptr;
    initialized() = 0;
}

void AP_AddBuilding(BUILDING* building) {
    require(enabled() != 0, 0xFA, original_data::str_005D26D4, original_data::str_005D26C4);
    if (!initialized()) return;
    if (building->type->flags & 0x40U) {
        const int count = Units_UnitTypeCount();
        for (int type = 0; type < count; ++type) {
            auto* product = Units_GetTypePtr(type);
            if (!PREREQ_CanThisMakeThat(building->type->prerequisite_id, product_id(product), building->team)) continue;
            AP_AddBuildingToList(&queue(building->team, type).makers, building);
            auto& entry = queue(building->team, type);
            if (entry.general_paused) AP_AddBuildingToList(&entry.paused, building);
        }
    }
    building->assistants = nullptr;
    for (auto& value : building->priority_words) value = 0;
}

void AP_RemoveBuilding(BUILDING* building) {
    require(enabled() != 0, 0x142, original_data::str_005D2704, original_data::str_005D26F4);
    if (!initialized()) return;
    BUILDING* replacement = nullptr;
    if (building->primary_maker) {
        replacement = AP_FindReplacementPrimary(building);
        if (replacement) AP_SetReplacementPrimary(building, replacement);
    }
    const int count = Units_UnitTypeCount();
    for (int type = 0; type < count; ++type) {
        remove(queue(building->team, type).makers, building->id);
        if (BuildId_Id(&queue(building->team, type).primary) == building->id) {
            auto* makers = queue(building->team, type).makers;
            auto* product = Units_GetTypePtr(type);
            if (replacement && PREREQ_CanThisMakeThat(replacement->type->prerequisite_id, product_id(product), building->team)) {
                BuildId_Setup(&queue(building->team, type).primary, replacement);
            } else if (makers->count == 0) {
                BuildId_Clear(&queue(building->team, type).primary);
            } else {
                GLL_Last(makers);
                queue(building->team, type).primary = *current(makers);
            }
            queue(building->team, type).priority = 0;
        }
        remove(queue(building->team, type).paused, building->id);
    }
    destroy(building->assistants);
}

BUILDING* AP_FindReplacementPrimary(BUILDING* building) {
    ITERATOR iterator{};
    Iterate_BuildInit(&iterator, building->team, 0);
    while (auto* candidate = Iterate_BuildNext(&iterator)) {
        if (candidate->id != building->id && root_type(candidate->type) == root_type(building->type) &&
            (available(candidate) || candidate->category == 6)) return candidate;
    }
    return nullptr;
}

void AP_SetReplacementPrimary(BUILDING* building, BUILDING* replacement) {
    require(building != nullptr, 0x1C6, original_data::str_005D2730, original_data::str_005D2724);
    require(replacement != nullptr, 0x1C7, original_data::str_005D275C, original_data::str_005D2750);
    AP_SetPrimaryBuilding(replacement, 0, 1);
    check_queue(replacement);
}

void AP_SetPrimaryBuilding(BUILDING* building, int priority, int replace) {
    require(enabled() != 0, 0x1E2, original_data::str_005D278C, original_data::str_005D277C);
    if (!initialized()) return;
    bool changed = false;
    const int count = Units_UnitTypeCount();
    for (int type = 0; type < count; ++type) {
        auto* product = Units_GetTypePtr(type);
        if (auto* old = primary(queue(building->team, type))) {
            auto& entry = queue(building->team, type);
            if (!entry.general_paused) remove(entry.paused, old->id);
        }
        if (PREREQ_CanThisMakeThat(building->type->prerequisite_id, product_id(product), building->team)) {
            auto& entry = queue(building->team, type);
            if (priority || replace || !entry.priority) {
                building->priority_words[2] = priority;
                entry.priority = priority;
                BuildId_Setup(&entry.primary, building);
                changed = true;
            }
        }
        auto& entry = queue(building->team, type);
        if (entry.primary_paused) AP_AddBuildingToList(&entry.paused, building);
    }
    if (!changed) return;
    ::dk::Build_ResetPrimaries(building->team, building->type->prerequisite_id);
    building->primary_maker = 1;
    Units_TransferToPrimaryQueue(building);
}

void AP_CheckUnitQueues(BUILDING* building) {
    check_queue(building);
}

void AP_BeginConstructUnit(BUILDING* building, UNIT_TYPE* type) {
    require(enabled() != 0, 0x25C, original_data::str_005D27BC, original_data::str_005D27AC);
    require(initialized() != 0, 0x25D, original_data::str_005D27E8, original_data::str_005D27DC);
    auto* list = queue(building->team, type->index).makers;
    require(list != nullptr, 0x266, original_data::str_005D2810, original_data::str_005D2808);
    for (GLL_First(list); at_item(list); GLL_Next(list)) {
        auto* handle = current(list);
        if (BuildId_Id(handle) != building->id) AP_AddBuildingToList(&BuildId_Ptr(handle)->assistants, building);
    }
    building->priority_words[1] = 1;
}

void AP_EndConstructUnit(BUILDING* building, UNIT_TYPE* type) {
    require(enabled() != 0, 0x292, original_data::str_005D2840, original_data::str_005D2830);
    require(initialized() != 0, 0x293, original_data::str_005D286C, original_data::str_005D2860);
    auto* list = queue(building->team, type->index).makers;
    require(list != nullptr, 0x29C, original_data::str_005D2894, original_data::str_005D288C);
    for (GLL_First(list); at_item(list); GLL_Next(list)) {
        auto* handle = current(list);
        if (BuildId_Id(handle) != building->id) remove(BuildId_Ptr(handle)->assistants, building->id);
    }
    building->priority_words[0] = building->priority_words[1] = 0;
}

void AP_QueueStatus(BUILDING* building, int type, int* count, int* is_paused) {
    if (!building) {
        *count = Units_NumberOnConstructQueue(type);
        *is_paused = queue(visible_team(), type).general_paused;
        return;
    }
    auto* main = primary(queue(visible_team(), type));
    if (main && main->id == building->id) {
        *count = Units_NumberOnConstructQueueForBuilding(type, -1);
        *is_paused = paused(main, type);
    } else {
        *count = Units_NumberOnConstructQueueForBuilding(type, building->id);
        *is_paused = paused(building, type);
    }
}

void AP_PauseConstructQueue(BUILDING* building, int type) {
    if (!building) {
        if (queue(visible_team(), type).general_paused) {
            Units_DeleteUnitTypeFromConstructQueue(type);
            AP_UnpauseConstructQueue(nullptr, type);
        } else if (Units_NumberOnConstructQueue(type) > 0) {
            auto& entry = queue(visible_team(), type);
            auto* makers = entry.makers;
            entry.general_paused = entry.primary_paused = 1;
            if (makers) {
                for (GLL_First(makers); at_item(makers); GLL_Next(makers)) {
                    auto* maker = BuildId_Ptr(current(makers));
                    AP_AddBuildingToList(&queue(visible_team(), type).paused, maker);
                }
            }
        }
    } else if (auto* main = primary(queue(visible_team(), type)); main && main->id == building->id) {
        if (queue(visible_team(), type).primary_paused) {
            Units_DeleteUnitsForBuilding(type, -1);
            AP_UnpauseConstructQueue(main, type);
        } else if (Units_NumberOnConstructQueueForBuilding(type, -1) > 0) {
            auto& entry = queue(visible_team(), type);
            entry.primary_paused = 1;
            AP_AddBuildingToList(&entry.paused, main);
        }
    } else if (seek(queue(visible_team(), type).paused, building->id)) {
        Units_DeleteUnitsForBuilding(type, building->id);
        AP_UnpauseConstructQueue(building, type);
    } else if (Units_NumberOnConstructQueueForBuilding(type, building->id) > 0) {
        AP_AddBuildingToList(&queue(visible_team(), type).paused, building);
    }
    update_pause_flags(type);
}

void AP_UnpauseConstructQueue(BUILDING* building, int type) {
    if (!building) {
        auto& entry = queue(visible_team(), type);
        entry.general_paused = entry.primary_paused = 0;
        auto* list = entry.paused;
        if (!list) return;
        while (list->count > 0) {
            GLL_First(list);
            auto* handle = current(list);
            const int id = BuildId_Id(handle);
            auto* maker = BuildId_Ptr(handle);
            remove(list, id);
            check_queue(maker);
        }
        destroy(queue(visible_team(), type).paused);
        return;
    }
    auto* main = primary(queue(visible_team(), type));
    if (main && main->id == building->id) {
        auto& entry = queue(visible_team(), type);
        if (!entry.primary_paused) return;
        entry.general_paused = entry.primary_paused = 0;
        remove(entry.paused, main->id);
        check_queue(main);
    } else if (seek(queue(visible_team(), type).paused, building->id)) {
        auto& entry = queue(visible_team(), type);
        entry.general_paused = 0;
        remove(entry.paused, building->id);
        check_queue(building);
    }
}

int AP_IsConstructQueuePaused(BUILDING* building, int type) {
    return paused(building, type);
}

int AP_IsAnyConstructQueuePaused(int type) {
    const auto& entry = queue(visible_team(), type);
    return entry.general_paused || entry.primary_paused || (entry.paused && entry.paused->count > 0);
}

int AP_GetConstructionProgress(BUILDING* building, int type) {
    if (building) {
        if (building->category != 6 || building->product->index != type ||
            building->team != visible_team() || !building->action_remaining_ticks) return 0;
        return progress(building);
    }
    auto* list = queue(visible_team(), type).makers;
    if (!list) return 0;
    BUILDING* best = nullptr;
    for (GLL_First(list); at_item(list); GLL_Next(list)) {
        auto* candidate = BuildId_Ptr(current(list));
        if (candidate && candidate->category == 6 && candidate->product->index == type &&
            candidate->action_remaining_ticks < (best ? best->action_remaining_ticks : 0x7FFFFFFF)) best = candidate;
    }
    return best ? progress(best) : 0;
}

int AP_EfficiencyPercentage(BUILDING* building) {
    require(enabled() != 0, 0x416, original_data::str_005D28C4, original_data::str_005D28B4);
    require(initialized() != 0, 0x417, original_data::str_005D28F0, original_data::str_005D28E4);
    auto* list = queue(building->team, building->product->index).makers;
    require(list != nullptr, 0x41E, original_data::str_005D2918, original_data::str_005D2910);
    std::uint32_t total = 0;
    for (GLL_First(list); at_item(list); GLL_Next(list)) {
        auto* candidate = BuildId_Ptr(current(list));
        if (candidate->id == building->id) total += bits(efficiency(candidate));
        else if (available(candidate) && !candidate->priority_words[1]) {
            const int base = efficiency(candidate);
            const auto* assistants = candidate->assistants;
            total += bits(assistants && assistants->count > 1 ? base / assistants->count : base);
        }
    }
    building->priority_words[0] = total;
    return signed_word(total);
}

BUILDING* AP_PrimaryMakerOfThisUnitType(int team, int type) {
    return primary(queue(team, type));
}

int AP_AddBuildingToList(GLL** list, BUILDING* building) {
    require(building != nullptr, 0x494, original_data::str_005D293C, original_data::str_005D2938);
    if (!*list) {
        *list = GLL_Create();
        require(*list != nullptr, 0x49A, original_data::str_005D2968, original_data::str_005D295C);
    }
    if (seek(*list, building->id)) return 0;
    auto* node = recycled();
    if (node) recycled() = node->next;
    else node = static_cast<RecycledId*>(dk_malloc(sizeof(RecycledId)));
    BuildId_Setup(&node->handle, building);
    GLL_Last(*list);
    GLL_Add(*list, &node->handle);
    return 1;
}

GLL* AP_GetSpecificMakeList(int team, int type) {
    return queue(team, type).makers;
}

void AP_DumpDebugInfo() {
    char path[0x100]{};
    Utils_MakeFN(path, ::dk::tactics_save_state.working_directory, original_data::str_005D2998, original_data::str_005D2994, original_data::str_005D2990,
        original_data::str_005D2988);
    auto* output = std::fopen(path, original_data::str_005D299C);
    if (!output) return;
    const auto print = [output](const char* format, auto... args) {
        if constexpr (sizeof...(args) == 0) std::fputs(format, output);
        else std::fprintf(output, format, args...);
    };
    print(original_data::str_005D29A0);
    print(original_data::str_005D29B4);
    ITERATOR iterator{};
    Iterate_BuildInit(&iterator, visible_team(), 0);
    while (auto* building = Iterate_BuildNext(&iterator)) {
        print(original_data::str_005D29C8, building->id, building->type->description);
        const bool primary_maker = building->primary_maker != 0;
        const char* status = primary_maker ? original_data::str_005D29F0 :
            building->priority_words[1] ? original_data::str_005D29FC : original_data::str_005D2A08;
        const char* availability = available(building) ? original_data::str_005D29DC : original_data::str_005D29E8;
        print(original_data::str_005D2A14, status, availability);
        print(original_data::str_005D2A34, primary_maker && building->priority_words[2] ? original_data::str_005D2A2C : original_data::str_005D2A30);
        print(original_data::str_005D2A4C, building->category);
        print(original_data::str_005D2A64, efficiency(building));
        char ids[0x100]{};
        if (building->assistants) dump_ids(building->assistants, ids, original_data::str_005D2A88);
        else {
            const auto* empty = original_data::str_005D2A80;
            std::memcpy(ids, empty, std::strlen(empty) + 1);
        }
        print(original_data::str_005D2A8C, ids);
        print(original_data::str_005D2AA4, signed_word(building->priority_words[0]));
        print(original_data::str_005D2ABC);
    }
    print(original_data::str_005D2AF4);
    print(original_data::str_005D2B08);
    for (int i = 0; i < Units_UnitTypeCount(); ++i) {
        const auto* type = Units_GetTypePtr(i);
        print(original_data::str_005D2B1C, type->description);
        const int id = BuildId_Id(&queue(visible_team(), type->index).primary);
        print(original_data::str_005D2B2C, id);
        print(original_data::str_005D2B4C,
            queue(visible_team(), type->index).priority ? original_data::str_005D2B44 : original_data::str_005D2B48);
        char makers[0x100]{};
        dump_ids(queue(visible_team(), type->index).makers, makers, original_data::str_005D2B64);
        print(original_data::str_005D2B68, makers);
        print(original_data::str_005D2B88,
            queue(visible_team(), type->index).general_paused ? original_data::str_005D2B80 : original_data::str_005D2B84);
        print(original_data::str_005D2BA8,
            queue(visible_team(), type->index).primary_paused ? original_data::str_005D2BA0 : original_data::str_005D2BA4);
        char paused_ids[0x100]{};
        dump_ids(queue(visible_team(), type->index).paused, paused_ids, original_data::str_005D2BC0);
        print(original_data::str_005D2BC4, paused_ids);
        print(original_data::str_005D2BDC);
    }
    std::fclose(output);
}

} // namespace dk
