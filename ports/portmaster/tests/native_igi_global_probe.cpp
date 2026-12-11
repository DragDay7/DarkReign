#include "sim/building_id_record.h"
#include "ui/igi_global_records.h"
#include "ui/igiinit.h"
#include "ui/igizone.h"
#include "core/mlstring.h"
#include "sim/scenario_team_fields.h"
#include "sim/team.h"
#include "render/trail.h"
#include "sim/unitlist.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

constexpr LegacyWord groups_va = 0x00743D08U, selection_va = 0x00743CFCU;
constexpr LegacyWord comms_va = 0x007474A8U, trail_va = 0x00747284U;
using Teams = ScenarioTeamFields;

auto& memory() { return EnginePlatform::current().memory(); }

template<class T> T& cell(LegacyWord va) { return *memory().get(LegacyRef<T>{va}); }
IGI_CommsRow& row(int i) { return cell<IGI_CommsRow>(comms_va + i * sizeof(IGI_CommsRow)); }
UNIT_LIST& group(int i) { return cell<UNIT_LIST>(groups_va + i * sizeof(UNIT_LIST)); }

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void verify_localization() {
    MLString_Init();
    const auto check = [](bool table_loaded) {
        int translated = 0;
        for (int i = 0; i < 58; ++i) {
            const auto* key = cell<StoredData<const char>>(0x005C9250U + i * 4).get();
            const auto* original = MLString_KeyLookupPtrDef(key, 0, key);
            const auto word = cell<LegacyWord>(0x00743BF0U + i * 4);
            require(word == memory().encode(original), "Localization did not store a four-byte borrowed reference");
            if (key != original) ++translated;
        }
        require(table_loaded ? translated > 0 : translated == 0, "Stock IGI translations or fallback not exercised");
    };
    IGI_InitMLSupport();
    check(false);
    require(MLString_Open("$GAME/LOCAL/MLSTRING.CFG", 0, 1), "Cannot open stock localization");
    IGI_InitMLSupport();
    check(true);
}

void verify_refusal() {
    constexpr auto first = 0x00743BF0U, bytes = 0x00747984U - first;
    const auto* global = memory().resolve(first, bytes);
    const std::vector<std::byte> before(global, global + bytes);
    bool rejected = false;
    try { IGI_InitGlobalInfo(); }
    catch (const std::logic_error& error) {
        rejected = std::string_view(error.what()) == "Missing native IGI_SetCommsMessageBox for global initialization";
    }
    require(rejected && !std::memcmp(before.data(), global, bytes),
            "Unavailable stock comms left partial IGI global state");
}

void verify_globals() {
    Team_SetDefaults();
    constexpr int viewer = 3;
    for (int i = 0; i < 8; ++i) Teams::get<Teams::type>(i) = i == viewer ? 1 : 0;
    Team_SetCredits(viewer, 12345);
    cell<int>(0x0074D664U) = viewer;
    cell<int>(0x0060F4F4U) = 1;
    cell<std::uint8_t>(0x0074F2AFU) = 0x6A;
    cell<std::uint8_t>(0x00747914U) = 0xFF;
    cell<std::uint8_t>(0x00747915U) = 0xAD;
    cell<int>(0x005D3DF0U) = 567;
    cell<int>(0x005D3DF4U) = 891;
    cell<int>(0x005C9248U) = 0x1234;
    cell<BUILD_ID>(0x00743D88U).id = 77;
    for (int i = 0; i < 7; ++i) row(i) = {1, 99, 5};
    IGI_InitGlobalInfo(); // No active remote teams, even with NET_multiplay set.
    require(cell<int>(0x0074729CU) == -1, "Empty comms guard selected a row");
    for (int i = 0; i < 7; ++i)
        require(!row(i).active && row(i).team == 99 && row(i).checked == 5,
                "Inactive comms row lost its stock retained fields");

    Teams::get<Teams::type>(1) = 2;
    Teams::get<Teams::type>(6) = 3;
    verify_refusal();
    cell<int>(0x0060F4F4U) = 0;
    verify_refusal(); // Single-player checked state would trigger a real zone update.
    EnginePlatform::current().bind(0x004AE700U, &IGI_SetCommsMessageBox);
    igi_zones()[0x45].update = 0;
    IGI_InitGlobalInfo();
    require(cell<int>(0x0074729CU) == 0 && row(0).active == 1 && row(0).team == 1 &&
            row(1).active == 1 && row(1).team == 6 && !row(0).checked && !row(1).checked &&
            !row(2).active && row(2).checked == 5 && igi_zones()[0x45].update,
            "Single-player comms series did not preserve stock row ordering or guard");
    const auto& building = cell<BUILD_ID>(0x00743D88U);
    require(cell<int>(0x005C9248U) == 0x1234 && !building.pointer && building.id == -1 &&
            cell<std::uint8_t>(0x00743D90U) == viewer && cell<int>(0x00747080U) == 12345 &&
            cell<int>(0x007472A0U) == 5 && cell<int>(0x00747274U) == 2 &&
            cell<std::uint16_t>(0x00747270U) == 1 && cell<int>(0x00747280U) == -1 &&
            cell<std::uint8_t>(0x00747168U) == 0x6A && cell<std::uint8_t>(0x00747293U) == 0x6A &&
            !cell<std::uint8_t>(0x00747914U) && cell<std::uint8_t>(0x00747915U) == 0xAC &&
            cell<int>(0x0074797CU) == 567 && cell<int>(0x00747980U) == 891,
            "Global defaults, live TEAM credit snapshot, or untouched IGI stage marker differed");
    for (auto va = 0x00747918U; va < 0x00747934U; va += 4)
        require(!cell<int>(va), "Global flag word not reset");
    for (auto va = 0x00747934U; va < 0x0074797CU; va += 4)
        require(cell<int>(va) == -1, "Global unset coordinate not reset");

    auto& selection = cell<UNIT_LIST>(selection_va);
    auto& trail = cell<TRAIL>(trail_va);
    require(Units_ListEmpty(&selection) && !trail.head && !trail.tail, "Selection or editing trail not initialized");
    // Restore placeholders exercise real list ownership without creating synthetic actors.
    Units_ListAppend(&selection, nullptr, 100);
    for (int i = 0; i < 10; ++i) {
        require(Units_ListEmpty(&group(i)), "Unit group not initialized");
        Units_ListAppend(&group(i), nullptr, 200 + i);
    }
    require(Trail_AddWaypoint(&trail, 1, 100, 200, 0), "Cannot allocate a genuine editing waypoint");
    IGI_FreeGlobalInfo();
    IGI_FreeGlobalInfo();
    require(Units_ListEmpty(&selection) && !trail.head && !trail.tail,
            "Global free did not clear selection or editing trail");
    for (int i = 0; i < 10; ++i)
        require(Units_ListEmpty(&group(i)), "Global free did not close a unit group");
    require(cell<int>(0x005D9E48U) == 11 && cell<int>(0x005DB548U) == 1,
            "Global free did not return list nodes and waypoint to the pools");
    Units_FlushUnitIdAvailList();
    Trail_Close();
    require(!cell<int>(0x005D9E48U) && !cell<int>(0x005DB548U), "IGI global ownership leaked");
    IGI_InitGlobalInfo();
    IGI_FreeGlobalInfo();
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    verify_localization();
    verify_globals();
    MLString_Shutdown();
    std::puts("PASS stock IGI localization, global initialization, comms preflight and teardown");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
