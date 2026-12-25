#include "re_test_original_data.h"

#include "core/dk_globals.h"
#include "io/cfile.h"
#include "io/tftact.h"
#ifndef _WIN32
#include "platform/dk_platform_posix.h"
#endif
#include "save/save.h"
#include "ui/shell.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

namespace fs = std::filesystem;
using namespace dk;

#define CHECK(expression) do { \
    if (!(expression)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); std::abort(); } \
} while (false)

std::string read_file(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void check_shell(const CampaignProgress& expected) {
    CHECK(shell_progress.mission_unlocked == expected.mission_unlocked);
    CHECK(std::ranges::equal(shell_progress.campaign_completion, expected.completion));
}

void restart(const CampaignProgress& expected) {
    shell_progress = {};
    shellLoadCampaignProgress();
    check_shell(expected);
}

void finish(int campaign, int mission, bool won, int mode = 0xEB) {
    shell_progress.scenario_mode = mode;
    shell_progress.campaign_selection = campaign;
    shell_progress.mission_selection = mission;
    shellSaveWin(won);
}

void write_manual_save(const char* filename, int shell_only, const CampaignProgress& progress) {
    shell_progress = {};
    shell_progress.scenario_mode = 0xEB;
    shell_progress.progress_only = static_cast<std::uint16_t>(shell_only);
    shell_progress.mission_selection = shell_progress.mission_highlight = 204;
    shell_progress.campaign_selection = shell_only ? 219 : 222;
    shell_progress.mission_unlocked = progress.mission_unlocked;
    std::ranges::copy(progress.completion, shell_progress.campaign_completion);
    set_campaign_mode_word(0);
    g_active_expansion_rules = !shell_only;
    g_scenario_directory_type = 0;
    scenario_paths.name[0] = '\0';
    if (!shell_only) std::snprintf(scenario_paths.name, sizeof(scenario_paths.name), "fgx1");
    auto* file = Cfile_Construct();
    CHECK(file && Cfile_Create(file, filename, 0));
    CHECK(Save_WriteHeader(file, shell_only));
    CHECK(Cfile_Close(file));
    Cfile_Destruct(file);
}

void restore_manual_save(const char* filename) {
    ShellProgressState info{};
    CHECK(Save_ReadShellInfo(filename, &info) == 0);
    shell_progress.expansion_authorized = 1;
    shellRestoreSaveProgress(info);
    CHECK(shell_progress.expansion_authorized == 1);
    CHECK(shell_progress.mission_selection == 204 && shell_progress.mission_highlight == 204);
}

void test_progress(const fs::path& root) {
    const auto conf = root / "conf";
    const auto saves = root / "save";
    fs::create_directories(conf);
    fs::create_directories(saves);
    const auto cfg = conf / "TACTICS.CFG";
    const auto older = saves / "older.sav";
    const auto further = saves / "further.sav";
#ifdef _WIN32
    const auto cfg_name = cfg.string();
    const auto older_name = older.string();
    const auto further_name = further.string();
#else
    posix::ConfigureRoots(root.string().c_str(), conf.string().c_str(), saves.string().c_str());
    const auto cfg_name = cfg.filename().string();
    const auto older_name = older.filename().string();
    const auto further_name = further.filename().string();
#endif

    constexpr char settings[] = "[MultiPlayer]\nPlayerName=Player\nActiveNetServer=localhost\n"
                                "[Other]\nKeepMe=123\n";
    std::ofstream(cfg) << settings;
    CHECK(Textfile_ParseINI(cfg_name.c_str()));
    CHECK(Textfile_LoadCampaignProgress() == CampaignProgress{});

    std::ofstream(cfg) << settings << "[Campaign]\nBaseMissionUnlocked=217\nBaseFreedomGuardWins=8192\n"
        "BaseImperiumWins=2wins\nExpansionFreedomGuardCompleted=-1\n";
    CHECK(Textfile_LoadCampaignProgress() == CampaignProgress{});
    std::ofstream(cfg) << settings << "[Campaign]\nBaseMissionUnlocked=203\nExpansionImperiumCompleted=8\n";
    CHECK(Textfile_LoadCampaignProgress() == CampaignProgress{});

    const CampaignProgress round_trip{216, {4097, 7, 8191, 3}};
    CHECK(Textfile_SaveCampaignProgress(round_trip));
    CHECK(Textfile_LoadCampaignProgress() == round_trip);
    CHECK(read_file(cfg).find("KeepMe=123") != std::string::npos);
    restart(round_trip);
    CHECK(shell_progress.mission_highlight == 215);

    std::ofstream(cfg) << settings;
    restart({});
    CHECK(shell_progress.mission_highlight == 204);
    finish(219, 204, false);
    finish(219, 204, true, 0xED); // Custom scenario.
    finish(219, 200, true);       // Training, not a campaign unlock.
    CHECK(read_file(cfg).find("[Campaign]") == std::string::npos);

    finish(219, 204, true);
    restart({205, {1, 0, 0, 0}});
    finish(220, 204, true); // Replay for the other faction without moving the frontier.
    finish(220, 205, true);
    finish(221, 204, true);
    finish(222, 204, true);
    finish(222, 205, true);
    const CampaignProgress earned{206, {1, 2, 3, 1}};
    restart(earned);
    CHECK(fs::is_empty(saves));

    write_manual_save(older_name.c_str(), 1, {204, {0, 1, 1, 0}});
    // A mid-mission header uses the same restoration path after its body is loaded.
    write_manual_save(further_name.c_str(), 0, {210, {4, 4, 8, 0}});
    const auto older_bytes = read_file(older);
    const auto further_bytes = read_file(further);
    restore_manual_save(older_name.c_str());
    check_shell(earned);
    restart(earned);
    restore_manual_save(further_name.c_str());
    const CampaignProgress merged{210, {5, 4, 11, 1}};
    check_shell(merged);
    restart(merged);
    CHECK(read_file(older) == older_bytes && read_file(further) == further_bytes);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3 || !LoadTestOriginalData(argv[1])) return 1;
    const fs::path root = argv[2];
    test_progress(root);
    fs::remove_all(root);
}
