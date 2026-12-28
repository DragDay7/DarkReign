#include "re_test_original_data.h"

#include "core/dk_globals.h"
#include "io/tftact.h"
#ifndef _WIN32
#include "platform/dk_platform_posix.h"
#endif
#include "render/video_display.h"
#include "ui/shell_chunks.h"
#include "ui/shell_redwin.h"
#include "ui/shell_settings_layout.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

namespace fs = std::filesystem;
using namespace dk;

#define CHECK(expression) do { \
    if (!(expression)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); std::abort(); } \
} while (false)

void test_zoom_persistence(const fs::path& cfg, const std::string& cfg_name) {
    std::ofstream file(cfg);
    file << "[MultiPlayer]\nPlayerName=Player\nActiveNetServer=localhost\n"
            "[Display]\nWidth=1280\nHeight=720\n";
    file.close();
    CHECK(file && Textfile_ParseINI(cfg_name.c_str()));

    sdl_video::DisplaySettings display;
    CHECK(Textfile_LoadDisplaySettings(display) && display.scale == 1);
    for (const int zoom : {sdl_video::auto_scale, 1, 2, 3, 4}) {
        display.scale = zoom;
        CHECK(Textfile_SaveDisplaySettings(display));
        sdl_video::DisplaySettings restored;
        CHECK(Textfile_LoadDisplaySettings(restored) && restored == display);
    }
}

void test_zoom_preview(const std::string& archive) {
    g_latin_fonts = 1;
    chunkStartup(archive.c_str());
    // Match FONT_0_NAME and FONT_10_NAME in the GOG SHELLCFG.H.
    constexpr int hint_font = 0, row_font = 10;
    redwinFontInit(hint_font, "font12");
    redwinFontInit(row_font, "font12n");
    const auto check_zoom = [](sdl_video::Resolution size, int scale, const char* value, const char* view) {
        const auto preview = shell_settings::zoom_preview({.resolution = size, .scale = scale});
        CHECK(std::string(preview.value) == value);
        CHECK(std::string(preview.hint).starts_with(view));
        int width{};
        redwinFontSize(hint_font, preview.hint, &width, nullptr);
        CHECK(width > 0 && width <= 408);
        redwinFontSize(row_font, preview.value, &width, nullptr);
        CHECK(width > 0 && width <= 155);
    };
    check_zoom({1280, 720}, 1, "1x", "1280 x 720 view. 2x needs");
    check_zoom({1920, 1080}, 2, "2x", "960 x 540 view.");
    check_zoom({1920, 1080}, 4, "2x (4x set)", "960 x 540 view.");
    check_zoom({3840, 2160}, sdl_video::auto_scale, "Auto (4x)", "960 x 540 view.");
    check_zoom({32768, 32768}, 1, "1x", "32768 x 32768 view.");
#ifdef _WIN32
    int hint_width{}, hint_height{};
    redwinFontSize(hint_font, shell_settings::resolution_resize_hint, &hint_width, &hint_height);
    CHECK(hint_width > 0 && hint_width <= 408 && hint_height > 0);
#endif
    redwinFontKill(row_font);
    redwinFontKill(hint_font);
    chunkShutdown();
}

} // namespace

int main(int argc, char** argv) {
    using namespace dk::sdl_video;
    static_assert(CycleGameScale(1, {1280, 720}, true) == auto_scale);
    static_assert(CycleGameScale(auto_scale, {1280, 720}, false) == 1);
    static_assert(CycleGameScale(auto_scale, {1920, 1080}, true) == 1);
    static_assert(CycleGameScale(1, {1920, 1080}, true) == 2);
    static_assert(CycleGameScale(2, {1920, 1080}, true) == auto_scale);
    static_assert(CycleGameScale(4, {1920, 1080}, false) == 2);
    if (argc != 3 || !LoadTestOriginalData(argv[1])) return 1;
    const auto assets = fs::absolute(argv[1]).parent_path();
    const auto scratch = fs::absolute(argv[2]);
    const auto conf = scratch / "conf";
    fs::create_directories(conf);
    const auto cfg = conf / "TACTICS.CFG";
    const fs::path archive = "dark/shell/SHELL.RLI";
#ifdef _WIN32
    test_zoom_persistence(cfg, cfg.string());
    test_zoom_preview((assets / archive).string());
#else
    const auto saves = scratch / "save";
    fs::create_directories(saves);
    posix::ConfigureRoots(assets.c_str(), conf.c_str(), saves.c_str());
    test_zoom_persistence(cfg, cfg.filename().string());
    test_zoom_preview(archive.string());
#endif
    fs::remove_all(scratch);
}
