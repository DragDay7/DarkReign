#include "ai/ai_parts.h"
#include "ai/aibuild.h"
#include "core/debug.h"
#include "core/tlog.h"

#include "core/dk_globals.h"
#include "core/linklist.h"
#include "sim/schedule.h"

#include <bit>
#include <cmath>

namespace dk {
namespace {

inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }


void require(bool ok, int line, const char* file, const char* expression) {
    if (!ok) ::dk::Debug_Assert(line, file, expression);
}

void unlink_squad(UNIT* unit) {
    require(unit != nullptr, 0x107, original_data::str_005DEB0C, original_data::str_005DEAFC);
    auto& squad = unit->squad;
    if (squad) {
        C_Linked_List_Remove_Data(&squad->units, unit);
        squad = nullptr;
    }
}

void check_cell(const AI_TEAM& grid, int x, int y, bool adding) {
    if (adding) {
        require(y >= 0, 0x3E, original_data::str_005DE780, original_data::str_005DE76C);
        require(x >= 0, 0x3F, original_data::str_005DE7C0, original_data::str_005DE7A8);
        require(y < grid.rows, 0x40, original_data::str_005DE81C, original_data::str_005DE7E8);
        require(x < grid.columns, 0x41, original_data::str_005DE87C, original_data::str_005DE844);
    } else {
        require(y >= 0, 0x66, original_data::str_005DE8B8, original_data::str_005DE8A4);
        require(x >= 0, 0x67, original_data::str_005DE8F8, original_data::str_005DE8E0);
        require(y < grid.rows, 0x68, original_data::str_005DE954, original_data::str_005DE920);
        require(x < grid.columns, 0x69, original_data::str_005DE9B4, original_data::str_005DE97C);
    }
}

} // namespace

void AI_Parts_AddBuildingToTeam(BUILDING* building) {
    auto* team = strategy_map()->teams[building->team];
    ::dk::AIBuild_ResourceConsumerAdd(team, building);
    const auto scale = int(strategy_map()->field_0x2C);
    const auto y = building->tile_y / scale;
    const auto x = building->tile_x / scale;
    check_cell(*team, x, y, true);
    const float influence = std::bit_cast<float>(team->targets[y][x]->priority_34);
    const float maximum = std::bit_cast<float>(team->targeting_words[2]);
    // The x87 comparison checks C0, which is also set for an unordered pair.
    if (maximum < influence || std::isunordered(maximum, influence))
        team->targeting_words[2] = std::bit_cast<int>(influence);
}

void AI_Parts_SubtractBuildingFromTeam(BUILDING* building) {
    const auto* map = strategy_map();
    const auto& grid = *map->teams[building->team];
    const auto scale = int(map->field_0x2C);
    check_cell(grid, building->tile_x / scale, building->tile_y / scale, false);
}

C_LIST_CELL* AI_Parts_AddUnitToTeam(UNIT* unit) {
    return C_Linked_List_Add_Data(&strategy_map()->teams[unit->team]->lists[0], unit);
}

void AI_Parts_SubtractUnitFromTeam(UNIT* unit) {
    require(unit != nullptr, 0xB3, original_data::str_005DE9EC, original_data::str_005DE9DC);
    auto* team = strategy_map()->teams[unit->team];
    require(team != nullptr, 0xB7, original_data::str_005DEA1C, original_data::str_005DEA14);
    unlink_squad(unit);
    C_Linked_List_Remove_Data(&team->lists[0], unit);
    for (auto* entry = team->lists[2].head; entry; entry = entry->next) {
        auto* squad = static_cast<AI_SQUAD*>(entry->data);
        require(squad != nullptr, 0xC9, original_data::str_005DEA50, original_data::str_005DEA44);
        const int removed = C_Linked_List_Remove_Data_Multiple(&squad->units, unit);
        if (removed) {
            log_file() = original_data::str_005DEA78;
            log_line() = 0xCE;
            ::dk::tlog(1, original_data::str_005DEAA0, unit->id, removed);
        }
    }
}

AI_SQUAD* AI_Parts_ReturnPartsSquad(const UNIT* unit) {
    return unit->squad;
}

void AI_Parts_AddPartToSquad(UNIT*, AI_SQUAD*) {
    require(false, 0xF4, original_data::str_005DEAD4, original_data::str_005DEACC);
}

void AI_Parts_SubtractPartFromSquad(UNIT* unit) {
    unlink_squad(unit);
}

} // namespace dk
