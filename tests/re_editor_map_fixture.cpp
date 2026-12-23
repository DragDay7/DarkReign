#include "re_test_original_data.h"

#include "sim/ap.h"
#include "io/cfile.h"
#include "core/dk_globals.h"
#include "editor/me_edit.h"
#include "world/fog.h"
#include "core/genllist.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "editor/me.h"
#include "editor/me_brush_object.h"
#include "editor/me_brush_region.h"
#include "editor/me_brush_start.h"
#include "editor/me_menu_file.h"
#include "editor/me_controls.h"
#include "editor/me_terrain.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_scrolltext.h"
#include "world/pathsrch.h"
#include "save/save.h"
#include "save/save_archive.h"
#include "core/tactics.h"
#include "io/tfscen.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
#include <windows.h>

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

namespace fs = std::filesystem;

bool check(bool result, const char* phase) {
    if (!result) std::fprintf(stderr, "Construction Kit fixture failed: %s.\n", phase);
    return result;
}

void release_map() {
    dk::Fog_Done();
    dk::Mapgrid_Done();
    dk::Pathsrch_CloseCells();
    dk::Line_Closedown();
}

struct FixtureDirectory {
    fs::path path;
    ~FixtureDirectory() {
        std::error_code error;
        fs::remove(path / "roundtrip.map", error);
        fs::remove(path / "route.scn", error);
        fs::remove(path / "existing.sav", error);
        fs::remove(path / "original.sav", error);
        fs::remove(path / "expansion.sav", error);
        fs::remove(path / "progress.sav", error);
        fs::remove_all(path / "expansion-probe", error);
        for (const auto* directory : {"play-a", "play-b"}) {
            fs::remove(path / directory / "tactics-block.sav", error);
            fs::remove(path / directory, error);
        }
        fs::remove(path / "tactics.scn", error);
        fs::remove(path / "mission.map", error);
        fs::remove(path / "Brush.map", error);
        fs::remove(path / "Folder.map", error);
        fs::remove(path, error);
    }
};

bool saved_mission_assets(const fs::path& scratch) {
    using namespace dk;
    const auto set_path = [](char* destination, const std::string& path) {
        std::memcpy(destination, path.c_str(), path.size() + 1);
    };
    set_path(scenario_paths.directory, scratch.string() + "\\");
    set_path(scenario_paths.definition, (scratch / "mission.scn").string());
    set_path(scenario_paths.map, (scratch / "mission.map").string());
    std::ofstream(scratch / "tactics.scn").put('\n');
    const bool rejects_missing_map = !Textfile_ScenarioAssetsPresent();
    std::ofstream(scratch / "mission.map").put('\n');
    return rejects_missing_map && Textfile_ScenarioAssetsPresent();
}

bool rejected_save_keeps_existing_file(const fs::path& scratch) {
    const auto path = scratch / "existing.sav";
    constexpr char original[] = "existing save contents";
    std::ofstream(path, std::ios::binary).write(original, sizeof(original));
    auto* scenario = ::dk::scenario_paths.name;
    constexpr char too_long[] = "ThisScenarioIsTooLongForTheHeader";
    std::memcpy(scenario, too_long, sizeof(too_long));
    const bool rejected = dk::Save_WriteGame(path.string().c_str(), 0) == 0;
    std::memset(scenario, 0, sizeof(too_long));
    std::ifstream file(path, std::ios::binary);
    char actual[sizeof(original)]{};
    return rejected && file.read(actual, sizeof(actual)) && !std::memcmp(actual, original, sizeof(original));
}

bool expansion_capability_probe(const fs::path& scratch) {
    using namespace dk;
    auto* root = ::dk::tactics_save_state.data_directory;
    std::memcpy(root, "dark", sizeof("dark"));
    std::memcpy(::dk::tactics_save_state.media_directory, "dark\\graphics", sizeof("dark\\graphics"));
    std::memcpy(::dk::tactics_save_state.expansion_definitions, "dark\\deftxtEx", sizeof("dark\\deftxtEx"));
    Tactics_CheckExpansionCredentials(nullptr);
    if (!Tactics_ExpansionInstalled() || !Tactics_CDOk() ||
        !check(!Tactics_ExpansionEditionSelected(), "default to Original Game with Expansion installed")) return false;
    const auto probe = scratch / "expansion-probe";
    const auto missing_archive_path = probe.string();
    if (missing_archive_path.size() >= MAX_PATH) return false;
    const auto touch = [&](const fs::path& relative) {
        const auto path = probe / relative;
        fs::create_directories(path.parent_path());
        return static_cast<bool>(std::ofstream(path).put('x'));
    };
    if (!touch("PackmnEx.cfg") || !touch("sndfx/soundsEx.ftg")) return false;
    for (const auto* name : {"ANIMATE", "BUILD", "DAMAGE", "GENERAL", "OVERLAY", "OVLEFF", "TRNEFF", "UNITS", "WEAPON"}) {
        if (!touch(fs::path("deftxtEx") / (std::string(name) + ".TXT"))) return false;
    }
    for (const auto* prefix : {"FGX", "SH"}) {
        for (int number = 1; number <= 7; ++number) {
            const auto name = std::string(prefix) + std::to_string(number);
            const auto directory = fs::path("scenario/FIXED") / name;
            if (!touch(directory / (name + ".map")) || !touch(directory / (name + ".scn"))) return false;
        }
    }
    std::memcpy(root, missing_archive_path.c_str(), missing_archive_path.size() + 1);
    Tactics_CheckExpansionCredentials(nullptr);
    if (Tactics_ExpansionInstalled() || !Tactics_CDOk()) return false;
    Tactics_SelectEdition(true);
    if (!check(!Tactics_ExpansionEditionSelected(), "reject selecting unavailable Expansion") ||
        !touch("graphics/spriteEx.ftg")) return false;
    Tactics_CheckExpansionCredentials(nullptr);
    std::memcpy(root, "dark", sizeof("dark"));
    return Tactics_ExpansionInstalled() && Tactics_CDOk() &&
           !Tactics_ExpansionEditionSelected();
}

bool instant_action_edition_selection() {
    using namespace dk;
    auto& active_rules = ::dk::g_active_expansion_rules;
    auto& video_state = ::dk::g_video_state;
    auto& instant_action = ::dk::g_instant_action;
    instant_action = video_state = 1;
    Tactics_SetGameType();
    if (!check(!active_rules, "use Original rules for Instant Action by default")) return false;

    Tactics_SelectEdition(true);
    Tactics_SetGameType();
    if (!check(Tactics_ExpansionEditionSelected() && active_rules, "use Expansion rules for Instant Action"))
        return false;

    Tactics_SelectEdition(false);
    Tactics_SetGameType();
    instant_action = video_state = 0;
    return !Tactics_ExpansionEditionSelected() && !active_rules;
}

bool campaign_save_headers(const fs::path& scratch) {
    using namespace dk;
    auto& capability = ::dk::g_expansion_capability;
    auto& expansion_authorized = ::dk::g_expansion_authorized;
    auto& base_authorized = ::dk::g_original_authorized;
    auto& active_rules = ::dk::g_active_expansion_rules;
    auto& game_type = ::dk::g_scenario_directory_type;
    auto& video_state = ::dk::g_video_state;
    auto& instant_action = ::dk::g_instant_action;
    auto* scenario = ::dk::scenario_paths.name;
    auto& revision = shell_progress.scenario_mode;
    auto& progress_only = shell_progress.progress_only;
    const auto write_header = [](const std::string& path, int only_progress) {
        auto* file = Cfile_Construct();
        if (!file) return false;
        bool written = false;
        if (Cfile_Create(file, path.c_str(), 0)) {
            written = Save_WriteHeader(file, only_progress) != 0;
            Cfile_Close(file);
        }
        Cfile_Destruct(file);
        return written;
    };
    const auto edition = [](const std::string& path, std::uint32_t expected) {
        std::ifstream file(path, std::ios::binary);
        std::byte bytes[12]{};
        if (!file.read(reinterpret_cast<char*>(bytes), sizeof(bytes))) return false;
        const SaveReader reader(bytes);
        return reader.at_end() && reader.edition_flags() == expected;
    };

    capability = expansion_authorized = base_authorized = 1;
    revision = 0xEE;
    game_type = active_rules = progress_only = 0;
    const auto original = (scratch / "original.sav").string();
    const auto expansion = (scratch / "expansion.sav").string();
    const auto progress = (scratch / "progress.sav").string();
    Tactics_SelectCampaignRules(true); // Full saves follow active gameplay, not the shell.
    std::memcpy(scenario, "m01f", sizeof("m01f"));
    if (!check(!Tactics_ExpansionEditionSelected(), "keep Original preference while selecting Expansion campaign rules") ||
        !write_header(original, 0) || !edition(original, 0)) return false;
    Tactics_SelectCampaignRules(false);
    std::memcpy(scenario, "fgx1", sizeof("fgx1"));
    active_rules = 1;
    if (!write_header(expansion, 0) || !edition(expansion, 1) ||
        !Save_IsGameTypeAnyCampaign(original.c_str(), 0) ||
        !Save_IsGameTypeAnyCampaign(expansion.c_str(), 0) ||
        !Save_IsGameType(original.c_str(), 0) || Save_IsGameType(expansion.c_str(), 0)) return false;

    Tactics_SelectCampaignRules(true);
    active_rules = 0;
    progress_only = 1;
    game_type = 2;
    revision = 0xEA;
    std::uint8_t restored_progress[0x3B8]{};
    if (!write_header(progress, 1) || !edition(progress, 1) || !Save_IsGameShellOnly(progress.c_str()) ||
        !Save_IsGameTypeAnyCampaign(progress.c_str(), 0) ||
        Save_ReadShellInfo(progress.c_str(), restored_progress) != 0 || !Save_GameExpansion()) return false;
    int restored_mode{};
    std::memcpy(&restored_mode, restored_progress + 0xC, sizeof(restored_mode));
    if (restored_mode != 0xEB || revision != 0xEA) return false;

    Tactics_SelectEdition(true);
    Tactics_SelectCampaignRules(false);
    instant_action = video_state = 1;
    Tactics_SetGameType();
    game_type = 2;
    if (!active_rules || !write_header(progress, 1) || !edition(progress, 0) ||
        !Save_IsGameTypeAnyCampaign(progress.c_str(), 0)) return false;
    video_state = 7;
    Tactics_SetGameType();
    if (!check(!active_rules && Tactics_ExpansionEditionSelected(),
               "use Original saved rules without changing the Expansion preference")) return false;
    Tactics_SelectEdition(false);
    instant_action = video_state = 0;

    revision = 0xEC;
    const bool queued = Save_ReadGame(expansion.c_str(), 0) == 2 && Save_LoadPending() && revision == 0xEC;
    Save_CancelLoad();
    if (!queued || Save_LoadPending()) return false;
    capability = 0;
    const bool missing_content = Save_ReadGame(expansion.c_str(), 0) == 3 && !Save_LoadPending();
    const bool original_available = Save_ReadGame(original.c_str(), 0) == 2 && Save_LoadPending();
    Save_CancelLoad();
    Tactics_SelectCampaignRules(false);
    progress_only = 0;
    return missing_content && original_available && !Save_LoadPending();
}

bool copied_save_keeps_live_paths(const fs::path& scratch) {
    using namespace dk;
    auto* save_dir = ::dk::tactics_save_state.saves_directory;
    auto& root = tactics_save_state.definition_root;
    auto& capability = ::dk::g_expansion_capability;
    auto& active_rules = ::dk::g_active_expansion_rules;
    auto& mission_flag = ::dk::g_single_player;
    const auto first = scratch / "play-a";
    const auto second = scratch / "play-b";
    if (!fs::create_directory(first) || !fs::create_directory(second)) return false;
    const auto first_path = first.string();
    const auto second_path = second.string();
    if (first_path.size() >= MAX_PATH || second_path.size() >= MAX_PATH) return false;
    const auto source = (first / "tactics-block.sav").string();
    const auto copy = (second / "tactics-block.sav").string();

    auto* file = Cfile_Construct();
    if (!file) return false;
    std::memcpy(save_dir, first_path.c_str(), first_path.size() + 1);
    root = tactics_save_state.expansion_definitions;
    capability = 0;
    active_rules = 1;
    mission_flag = 1;
    bool read = false;
    if (Cfile_Create(file, source.c_str(), 0)) {
        const bool written = Save_WriteTacticsState(file);
        Cfile_Close(file);
        if (!written || !fs::copy_file(source, copy)) {
            Cfile_Destruct(file);
            return false;
        }
        std::memcpy(save_dir, second_path.c_str(), second_path.size() + 1);
        root = tactics_save_state.original_definitions;
        capability = 1;
        active_rules = 0;
        mission_flag = 0;
        if (Cfile_Open(file, copy.c_str())) {
            read = Save_ReadTacticsState(file);
            Cfile_Close(file);
        }
    }
    Cfile_Destruct(file);
    return read && second_path == save_dir && root == tactics_save_state.original_definitions &&
           capability == 1 && active_rules == 0 && mission_flag == 1;
}

bool production_slots_do_not_leak_across_missions() {
    using namespace dk;
    auto& queue = production_queues[9 * 200 - 1];
    auto& primary = queue.primary;
    auto& makers = queue.makers;
    auto& paused = queue.paused;
    auto& initialized = production_initialized;
    BUILDING old_primary{};
    primary = {&old_primary, 42};
    makers = GLL_Create();
    paused = GLL_Create();
    if (!makers || !paused) return false;
    initialized = 1;
    AP_Close();
    if (primary.pointer || primary.id != -1 || makers || paused || initialized) return false;
    primary = {&old_primary, 42};
    AP_Init();
    return !primary.pointer && primary.id == -1 && !makers && !initialized;
}

bool scenario_writer_route(const fs::path& scratch) {
    using namespace dk;
    WAYPOINT first{0, 94, 97, 0, nullptr, nullptr};
    WAYPOINT second{1, 80, 93, 12, nullptr, &first};
    first.next = &second;
    TRAIL trail{&first, &second};
    UNIT_TYPE type{};
    std::memcpy(reinterpret_cast<char*>(&type) + 4, "FGX_Gant", sizeof("FGX_Gant"));
    UNIT unit{};
    unit.type = &type;
    unit.id = 1343;
    unit.local_trail = &trail;
    unit.current_order.kind = 9;
    unit.current_order.data.trail.value = 1;
    teams()[0].unit_heads_by_category[0] = &unit;
    const auto path = scratch / "route.scn";
    auto* file = std::fopen(path.string().c_str(), "w");
    const bool written = file && Textfile_ScenWriteUnits(file);
    const bool closed = file && std::fclose(file) == 0;
    teams()[0].unit_heads_by_category[0] = nullptr;
    std::ifstream output(path);
    const std::string script{std::istreambuf_iterator<char>(output), std::istreambuf_iterator<char>()};
    return written && closed && script.find("AddWaypoint(1343 Move 94 97 0)\n"
        "AddWaypoint(1343 Fire 80 93 12)\nSetSOrderTrail(1343 Local Loop Forward)\n") != std::string::npos;
}

bool menu_state() {
    using namespace dk;
    using namespace dk::mm_instant;
    ME_MENU_BAR menu{};
    Layer first_storage{}, second_storage{};
    auto* first = ConstructIObj(&first_storage, nullptr, "First", nullptr);
    auto* second = ConstructIObj(&second_storage, nullptr, "Second", nullptr);
    me::ConstructMenuBar(&menu, nullptr, "Menu", nullptr);
    menu.object.child = first;
    first->next = second;
    int position = 9;
    menu.position = &position;
    menu.active = second;
    me::UpdateMenuBarPosition(&menu, nullptr);
    const bool selected = position == 1 && menu.toggle == 1;
    me::SetMenuBarToggle(&menu, nullptr, 0);
    menu.active = nullptr;
    me::UpdateMenuBarPosition(&menu, nullptr);
    const bool cleared = position == -1 && menu.toggle == 0;
    me::DeleteMenuBar(&menu, nullptr, 0);
    DestroyIObj(second, nullptr);
    DestroyIObj(first, nullptr);
    return selected && cleared;
}

bool brush_node_tables() {
    using namespace dk;
    me_brush_start::StartNode start_storage{};
    me_brush_region::RegionNode region_storage{};
    me_brush_start::StartPosition position{4, 5};
    REGION region{};
    auto* start = me_brush_start::ConstructNode(&start_storage, nullptr, &position);
    auto* area = me_brush_region::ConstructNode(&region_storage, nullptr, &region);
    const auto& base_table = me_brush::BaseNodeTable();
    for (auto* node : {reinterpret_cast<me_brush::ObjectNode*>(start),
                      reinterpret_cast<me_brush::ObjectNode*>(area)}) {
        const auto* table = node->table;
        // Object-brush duplicate and post-map draw dispatch through these inherited slots.
        for (const auto offset : {0x5C, 0x60, 0x64, 0x68}) {
            if (table[offset / 4] != base_table[offset / 4]) return false;
        }
        using DrawAllowed = int (*)(me_brush::ObjectNode*, void*);
        if (reinterpret_cast<DrawAllowed>(table[0x68 / 4])(node, nullptr) != 1) return false;
    }
    return true;
}

bool editor_initial_layout() {
    using namespace dk;
    auto* editor = me::InitializeEditorSingleton();
    if (editor != &me_editor_prefix() || editor->desktop) return false;
    // 004D9F00 initializes both viewport multipliers to 1 and starts with no list selection.
    return editor_big_map.zoom == 1 && editor_big_map.edge_speed == 1 && !map_editor.terrain_names.first && !map_editor.current_terrain &&
           !map_editor.entity_lists[me_edit::UnitList] && !map_editor.masks && !map_editor.textures;
}

bool file_picker(const fs::path& scratch) {
    using namespace dk;
    using namespace dk::mm_instant;
    const auto directory = scratch / "Folder.map";
    constexpr DWORD extra_attributes = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED;
    if (!fs::create_directory(directory) ||
        !SetFileAttributesW(directory.c_str(), extra_attributes)) return false;
    const auto real_attributes = GetFileAttributesW(directory.c_str());
    constexpr DWORD expected_attributes = FILE_ATTRIBUTE_DIRECTORY | extra_attributes;
    if (real_attributes == INVALID_FILE_ATTRIBUTES ||
        (real_attributes & expected_attributes) != expected_attributes) return false;
    std::ofstream(scratch / "Brush.map").put('\n');

    ScrollBox storage{};
    auto* layer = reinterpret_cast<Layer*>(&storage);
    const auto bounds = MakeNativeRect({0, 0, 32, 32});
    const ButtonPoint cell{MakeNativePoint(0, 0).vtable, 16, 16};
    InterfaceFont font{::dk::palette_remaps, 0, 0};
    map_editor.fonts[1] = &font;
    ConstructIOScrollBox(layer, nullptr, "FilePicker", nullptr, &bounds, &cell, 1, nullptr, nullptr);
    mm_instant_ui::object_set_invisible(reinterpret_cast<mm_instant_ui::Object*>(layer), nullptr);
    const auto pattern = (scratch / "*.map").string();
    me_menu_file::ScanWildcard(&me_editor_prefix(), nullptr, layer, pattern.c_str());
    const auto* row = storage.items.first;
    const auto* title = row ? &reinterpret_cast<const ScrollText*>(row)->text : nullptr;
    const bool only_file = title && std::strcmp(title->data, "Brush.map") == 0 && row->next == nullptr;
    DestroyIOScrollBox(layer, nullptr);
    map_editor.fonts[1] = nullptr;
    return only_file;
}

std::vector<dk::MAP_DISK_CELL> payload(const fs::path& path, bool require_eof) {
    std::ifstream stream(path, std::ios::binary);
    std::uint32_t header[5]{};
    if (!stream.read(reinterpret_cast<char*>(header), sizeof(header)) || header[0] != 0x5F50414DU ||
        header[1] != 0x300U || header[2] != 100 || header[3] != 100 || header[4] != 2) return {};
    std::vector<dk::MAP_DISK_CELL> cells(100 * 100);
    const auto bytes = static_cast<std::streamsize>(cells.size() * sizeof(cells[0]));
    if (!stream.read(reinterpret_cast<char*>(cells.data()), bytes) ||
        (require_eof && stream.peek() != std::char_traits<char>::eof()))
        return {};
    return cells;
}

bool run(const fs::path& runtime, const fs::path& scratch) {
    using namespace dk;
    const auto source = runtime / "dark/scenario/MULTI/2bah/2bah.map";
    // The stock file appends a CRE block after the terrain payload.
    const auto expected = payload(source, false);
    if (!check(!expected.empty(), "read stock map") ||
        !check(fs::is_regular_file(runtime / "dark/graphics/FOGTILE.FOG"), "find stock fog asset") ||
        !check(fs::create_directory(scratch), "create scratch directory")) return false;
    const FixtureDirectory fixture{scratch};
    fs::current_path(runtime);
    if (!check(scenario_writer_route(scratch), "write waypoint and patrol tokens") ||
        !check(rejected_save_keeps_existing_file(scratch), "preserve save on invalid context") ||
        !check(expansion_capability_probe(scratch), "probe complete and missing Expansion assets") ||
        !check(instant_action_edition_selection(), "select and switch Instant Action editions") ||
        !check(campaign_save_headers(scratch), "select save contexts without leaking pending loads") ||
        !check(copied_save_keeps_live_paths(scratch), "preserve live paths when loading a copied save block") ||
        !check(production_slots_do_not_leak_across_missions(), "clear inactive production queues") ||
        !check(editor_initial_layout(), "editor layout") ||
        !check(menu_state(), "menu state") || !check(brush_node_tables(), "brush node tables") ||
        !check(file_picker(scratch), "file picker") ||
        !check(saved_mission_assets(scratch), "check saved mission file fallbacks")) return false;

    const auto* graphics_dir = "dark\\graphics\\";
    std::memcpy(::dk::tactics_save_state.media_directory, graphics_dir, std::strlen(graphics_dir) + 1);
    const auto output = scratch / "roundtrip.map";
    if (!Map_GetMap(source.string().c_str()) || map_width() != 100 || map_height() != 100) return false;
    me_terrain::SetTile(20, 30, 11);
    if (!Map_SaveMap(output.string().c_str())) return false;
    release_map();

    const auto saved = payload(output, true);
    constexpr std::size_t changed = 30 * 100 + 20;
    if (saved.size() != expected.size() || (saved[changed].tile_variants & 0xFU) != 11 ||
        (expected[changed].tile_variants & 0xFU) == 11) return false;
    for (std::size_t index = 0; index < saved.size(); ++index) {
        auto before = expected[index];
        if (index == changed) before.tile_variants = static_cast<std::uint16_t>((before.tile_variants & 0xFFF0U) | 11U);
        if (std::memcmp(&before, &saved[index], sizeof(before)) != 0) return false;
    }

    if (!Map_GetMap(output.string().c_str())) return false;
    const bool reloaded = map_width() == 100 && map_height() == 100 &&
        (map_rows()[30][20].tile_variants & 0xFU) == 11;
    release_map();
    return reloaded && me_menu_file::IsDirectory(0x2010U) && !me_menu_file::IsDirectory(0x2000U);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fputs("Usage: re-editor-map-fixture <runtime> <new scratch directory>\n", stderr);
        return 2;
    }
    if (!LoadTestOriginalData((fs::path(argv[1]) / "dkreign.exe").string().c_str())) return 1;
    dk::original_data::RefreshGraphRuntimeData();
    dk::original_data::RefreshShellRuntimeData();
    if (!run(fs::absolute(argv[1]), fs::absolute(argv[2]))) {
        std::fputs("Construction Kit map round-trip mismatch.\n", stderr);
        return 1;
    }
    std::puts("PASS native scenario writer, campaign assets and saves, production cleanup, and editor map round-trip");
    return 0;
}
