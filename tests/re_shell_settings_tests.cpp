#include "re_test_original_data.h"

#include "core/dk_globals.h"
#include "io/tftact.h"
#ifndef _WIN32
#include "platform/dk_platform_posix.h"
#endif
#include "ui/shell_chunks.h"
#include "ui/shell_redwin.h"
#include "ui/shell_settings_layout.h"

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
using namespace dk::shell_settings;

#define CHECK(expression) do { \
    if (!(expression)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); std::abort(); } \
} while (false)

void test_persistence(const fs::path& cfg, const std::string& cfg_name) {
    const auto seed = [&](const char* value) {
        std::ofstream file(cfg);
        file << "[MultiPlayer]\nPlayerName=Player\nActiveNetServer=localhost\n"
                "[Display]\nWidth=1280\nHeight=720\n";
        if (value) file << "EnhancedVisuals=" << value << '\n';
        file.close();
        CHECK(file);
    };
    const auto reload = [&](bool expected) {
        enhanced_visuals = !expected;
        CHECK(Textfile_ParseINI(cfg_name.c_str()));
        CHECK(enhanced_visuals == expected);
    };

    CHECK(!enhanced_visuals);
    seed(nullptr);
    reload(false);
    for (const bool enabled : {true, false}) {
        enhanced_visuals = enabled;
        CHECK(Textfile_SaveUserSettings());
        std::ifstream file(cfg);
        CHECK(file);
        const std::string contents{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        CHECK(contents.find(enabled ? "EnhancedVisuals=1" : "EnhancedVisuals=0") != std::string::npos);
        CHECK(contents.find("Width=1280") != std::string::npos);
        reload(enabled);
    }

    seed("42");
    reload(true);
    seed("-3");
    reload(false);
    seed("invalid");
    reload(false);
    seed("");
    reload(false);
}

void test_layout(const std::string& archive) {
    g_latin_fonts = 1;
    chunkStartup(archive.c_str());
    // Match FONT_0_NAME, FONT_10_NAME, and FONT_13_NAME in the GOG SHELLCFG.H.
    redwinFontInit(hint_font, "font12");
    redwinFontInit(row_font, "font12n");
    redwinFontInit(status_font, "font12");
    int row_height{}, hint_height{}, status_height{};
    redwinFontSize(row_font, "8 / 9", nullptr, &row_height);
    redwinFontSize(hint_font, "Middle-click to release the mouse in windowed mode.", nullptr, &hint_height);
    redwinFontSize(status_font, "Settings saved", nullptr, &status_height);
    CHECK(row_height > 0 && hint_height > 0 && status_height > 0);

    CHECK(row_count(Tab::Display) == 7);
    for (const auto tab : {Tab::Gameplay, Tab::Audio, Tab::Display}) {
        const auto layout = layout_panel(tab);
        CHECK(layout.rows.front().top > panel_top);
        CHECK(layout.status_center + status_height - status_height / 2 < panel_bottom);
        CHECK(layout.rows[row_count(tab) - 1].bottom() < layout.status_center - status_height / 2);
        if (tab == Tab::Gameplay) {
            CHECK(layout.rows[mouse_capture_row].hint_height == hint_height);
            CHECK(layout.rows[mouse_capture_row].height > layout.rows[edge_scroll_row].height);
        }
        for (int row = 0; row < row_count(tab); ++row) {
            const auto& box = layout.rows[row];
            const int stepper_top = box.control_top();
            const int stepper_bottom = stepper_top + control_height;
            CHECK(box.top < stepper_top && stepper_bottom < box.top + box.height);
            if (row > 0) {
                const auto& previous = layout.rows[row - 1];
                CHECK(previous.bottom() < box.top);
                CHECK(previous.control_top() + control_height < stepper_top);
            }
            if (has_slider(tab, row)) {
                const int value_top = box.slider_value_top(row_height);
                const int track_top = box.slider_track_top(row_height);
                CHECK(box.top < value_top && value_top + row_height < track_top);
                CHECK(track_top + slider_track_height < box.top + box.height);
            }
        }
    }
    redwinFontKill(status_font);
    redwinFontKill(row_font);
    redwinFontKill(hint_font);
    chunkShutdown();
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3 || !LoadTestOriginalData(argv[1])) return 1;
    const auto assets = fs::absolute(argv[1]).parent_path();
    const auto scratch = fs::absolute(argv[2]);
    const auto conf = scratch / "conf";
    fs::create_directories(conf);
    const auto cfg = conf / "TACTICS.CFG";
    const fs::path archive = "dark/shell/SHELL.RLI";
#ifdef _WIN32
    test_persistence(cfg, cfg.string());
    test_layout((assets / archive).string());
#else
    const auto saves = scratch / "save";
    fs::create_directories(saves);
    posix::ConfigureRoots(assets.c_str(), conf.c_str(), saves.c_str());
    test_persistence(cfg, cfg.filename().string());
    test_layout(archive.string());
#endif
    fs::remove_all(scratch);
}
