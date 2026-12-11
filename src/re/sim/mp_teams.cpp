#include "sim/mp_teams.h"
#include "core/dk_data.h"
#include "sim/build.h"
#include "core/error.h"
#include "net/net.h"
#include "core/tlog.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include "world/cre.h"
#include "core/dk_globals.h"
#include "core/linklist.h"
#include "core/random.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace dk {
namespace {

constexpr int kSideCount = 6;
constexpr int kTypeCount = 200;
constexpr int kTeamCount = 9;

struct StartingUnit {
    UNIT_TYPE* type;
    int count;
};
using EquivalenceRow = void*[kSideCount];

std::uint8_t initialised_storage{};
inline auto& initialised() noexcept { return initialised_storage; }
EquivalenceRow building_equivalences_storage[kTypeCount]{};
inline auto& building_equivalences() noexcept { return building_equivalences_storage; }
int starting_sides_storage[kTeamCount]{};
inline auto& starting_sides() noexcept { return starting_sides_storage; }
int unit_names_pending_storage{};
inline auto& unit_names_pending() noexcept { return unit_names_pending_storage; }
EquivalenceRow unit_equivalences_storage[kTypeCount]{};
inline auto& unit_equivalences() noexcept { return unit_equivalences_storage; }
int building_names_pending_storage{};
inline auto& building_names_pending() noexcept { return building_names_pending_storage; }
int building_equivalence_count_storage[kTypeCount]{};
inline auto& building_equivalence_count() noexcept { return building_equivalence_count_storage; }
int unit_equivalence_count_storage[kTypeCount]{};
inline auto& unit_equivalence_count() noexcept { return unit_equivalence_count_storage; }
C_LINKED_LIST* starting_units_storage[kSideCount]{};
inline auto& starting_units() noexcept { return starting_units_storage; }
inline auto& use_starting_units() noexcept { return ::dk::game_rule_flags[5]; }
inline int& filter_team_type() noexcept { return ::dk::g_instant_action; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


void lookup_error(const char* name, int line, const char* file, const char* format) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(4, format, name);
}

int random_offset(int start) {
    return std::bit_cast<int>(static_cast<unsigned>(start / 24) + Random_Sync(10) - 5U);
}

C_LINKED_LIST*& team_starting_units(int team) {
    return starting_units()[starting_sides()[team]];
}

int place_starting_units(int team) {
    if (!team_starting_units(team)) return -1;
    for (int i = 0; i < team_starting_units(team)->count; ++i) {
        auto* entry = static_cast<StartingUnit*>(C_Linked_List_Return_Data_By_Number(team_starting_units(team), i));
        for (int n = 0; n < entry->count; ++n) MP_Teams_Place_Unit(team, entry->type);
    }
    return 0;
}

void add_equivalences(EquivalenceRow& row, int& saved_count, const char (*names)[64], int count) {
    saved_count = (std::min)(count, kSideCount);
    for (int i = 0; i < saved_count; ++i) {
        const auto* end = static_cast<const char*>(std::memchr(names[i], '\0', sizeof(names[i])));
        const auto length = end ? static_cast<std::size_t>(end - names[i]) : sizeof(names[i]);
        // Account for the terminator, which the native allocation omits.
        auto* name = static_cast<char*>(dk_malloc(static_cast<std::uint32_t>(length + 1)));
        if (name) {
            std::memcpy(name, names[i], length);
            name[length] = '\0';
        }
        row[i] = name;
    }
}

template<class Type, class Side>
void convert_equivalences(EquivalenceRow (&table)[kTypeCount], int& pending,
    Type* (* lookup)(const char*), Side side,
    int line, const char* file, const char* format) {
    if (pending == 1) {
        for (auto& row : table) {
            EquivalenceRow converted{};
            for (auto& entry : row) {
                if (!entry) continue;
                auto* type = lookup(static_cast<const char*>(entry));
                if (!type) lookup_error(static_cast<const char*>(entry), line, file, format);
                converted[side(type)] = type;
                dk_free(&entry);
            }
            std::memcpy(row, converted, sizeof(row));
        }
    }
    pending = 0;
}

} // namespace

void MP_Teams_Init() {
    for (auto& list : starting_units()) list = nullptr;
    unit_names_pending() = 1;
    building_names_pending() = 1;
    for (auto& count : unit_equivalence_count()) count = 0;
    for (auto& row : unit_equivalences()) for (auto& cell : row) cell = nullptr;
    for (auto& count : building_equivalence_count()) count = 0;
    for (auto& row : building_equivalences()) for (auto& cell : row) cell = nullptr;
    initialised() = 1;
}

void MP_Teams_Add_Starting_Unit_Type(int side, UNIT_TYPE* type, int count) {
    if (!type || count <= 0 || side < 0 || side >= kSideCount) return;
    auto& list = starting_units()[side];
    if (!list) list = C_Linked_List_New();
    auto* entry = static_cast<StartingUnit*>(dk_malloc(sizeof(StartingUnit)));
    *entry = {type, count};
    C_Linked_List_Add_Data(list, entry);
}

void MP_Teams_Place_Unit(int team, UNIT_TYPE* type) {
    const auto mobility = type->movement_effects->index;
    const auto occupied = &::dk::Units_UnitAtMapLevel;
    const auto create = &::dk::Units_NewAt;
    for (int attempt = 0; attempt < 100; ++attempt) {
        int x = -1, y = -1;
        while (x <= 0 || x >= map_width()) x = random_offset(teams()[team].start.x);
        while (y <= 0 || y >= map_height()) y = random_offset(teams()[team].start.y);
        if (!occupied(type->map_level, x, y) && CRE_X_Y_Valid_For_Mobility(mobility, x, y) &&
            create(type, team, -1, x, y)) {
            break;
        }
    }
}

int MP_Teams_Place_Starting_Units(int team) {
    return place_starting_units(team);
}

void MP_Teams_Place_All_Teams_Default_Starting_Units() {
    if (!initialised()) return;
    trace_file() = original_data::str_005DA178;
    trace_line() = 0x166;
    ::dk::tlog(
        4, original_data::str_005DA1B8, use_starting_units() ? original_data::str_005DA1A0 : original_data::str_005DA1A8);
    if (!use_starting_units()) return;
    const auto multiplay = &::dk::NET_multiplay;
    for (int i = 0; i < kTeamCount; ++i) {
        auto& team = teams()[i];
        if ((multiplay() || filter_team_type()) && team.type == 0) continue;
        if (starting_sides()[i] == -1 || team.start.x <= 0 || team.start.y == 0) continue;
        place_starting_units(i);
    }
}

void MP_Teams_Add_Equivalent_Units(const UNIT_TYPE* type, const char (*names)[64], int count) {
    const auto index = type->index;
    add_equivalences(unit_equivalences()[index], unit_equivalence_count()[index], names, count);
}

void MP_Teams_Remove_Equivalent_Units(const UNIT_TYPE* type) {
    auto& count = unit_equivalence_count()[type->index];
    const auto old_count = count;
    count = 0;
    for (int i = 0; i < old_count; ++i) {
        dk_free(&unit_equivalences()[type->index][i]);
        unit_equivalences()[type->index][i] = nullptr;
    }
}

void MP_Teams_Convert_Equivalents_To_Unittypeptrs() {
    convert_equivalences(unit_equivalences(), unit_names_pending(),
        &::dk::Units_SymToTypePtr,
        [](const UNIT_TYPE* type) { return type->side; },
        0x204, original_data::str_005DA1CC, original_data::str_005DA1F4);
}

UNIT_TYPE* MP_Teams_Get_Equivalent_Unit_Type(const UNIT_TYPE* type, int side) {
    return static_cast<UNIT_TYPE*>(unit_equivalences()[type->index][side]);
}

void MP_Teams_Add_Equivalent_Buildings(const BUILDING_TYPE* type, const char (*names)[64], int count) {
    const auto index = type->equivalence_index;
    add_equivalences(building_equivalences()[index], building_equivalence_count()[index], names, count);
}

void MP_Teams_Convert_Equivalents_To_Buildingtypeptrs() {
    convert_equivalences(building_equivalences(), building_names_pending(),
        &::dk::Build_SymbolToType,
        [](const BUILDING_TYPE* type) {
            // The native shift pair uses signed low-16 bits after clearing bits 6 and 7.
            const auto encoded = type->placement & 0xFF3FU;
            return std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(encoded)) >> 6;
        }, 0x2A4, original_data::str_005DA21C, original_data::str_005DA244);
}

int MP_Teams_Get_Equivalent_Building_Type(int type_index, int side) {
    const auto index = building_definitions[type_index].equivalence_index;
    const auto* type = static_cast<const BUILDING_TYPE*>(building_equivalences()[index][side]);
    return type ? type->equivalence_index : -1;
}

void MP_Teams_Delete() {
    if (!initialised()) return;
    for (auto& list : starting_units()) {
        if (!list) continue;
        for (int i = 0; i < list->count; ++i) {
            auto* entry = C_Linked_List_Return_Data_By_Number(list, i);
            dk_free(&entry);
        }
        C_Linked_List_Delete(list);
        list = nullptr;
    }
    if (unit_names_pending() == 1) {
        for (auto& row : unit_equivalences()) for (auto& entry : row) if (entry) dk_free(&entry);
    }
    if (building_names_pending() == 1) {
        for (auto& row : building_equivalences()) for (auto& entry : row) if (entry) dk_free(&entry);
    }
}

} // namespace dk
