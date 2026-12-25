#include "re_test_original_data.h"

#include "audio/sound.h"
#include "platform/audio_backend.h"

#include <SDL.h>

#include <cstdio>
#include <filesystem>

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

namespace fs = std::filesystem;
using namespace dk;

#define REQUIRE(condition) do { \
    if (!(condition)) { \
        std::fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #condition, audio::last_error()); \
        return false; \
    } \
} while (false)

bool check_track_gaps() {
    REQUIRE(Sound_Init(0, 1));
    REQUIRE(Sound_GetCDTrackCount() == 20);
    REQUIRE(!audio::start_music(1) && !audio::start_music(11));

    const auto plays = [](unsigned requested, unsigned expected) {
        REQUIRE(Sound_PlayCD(requested) == expected);
        REQUIRE(Sound_CdTrack() == expected && audio::music_playing());
        return true;
    };
    REQUIRE(plays(1, 2));
    Sound_StopCD();
    REQUIRE(plays(11, 12));
    REQUIRE(plays(Sound_CdTrack() - 1, 10));
    REQUIRE(plays(Sound_CdTrack() + 1, 12));
    REQUIRE(plays(20, 20));
    REQUIRE(plays(Sound_CdTrack() + 1, 2));
    REQUIRE(plays(Sound_CdTrack() - 1, 20));

    Sound_SetMinCDTrack(12);
    REQUIRE(plays(21, 12));
    REQUIRE(plays(Sound_CdTrack() - 1, 20));
    Sound_SetMinCDTrack(21);
    REQUIRE(Sound_PlayCD(21) == 0);
    REQUIRE(Sound_CdTrack() == 20 && audio::music_playing());
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 1;
    const fs::path assets = argv[1];
    if (!LoadTestOriginalData((assets / "dkreign.exe").string().c_str())) return 1;
    SDL_SetMainReady();

    const fs::path scratch = argv[2];
    bool passed = false;
    try {
        const auto music = scratch / "music";
        fs::create_directories(music);
        const auto source = assets / "music" / "Track02.ogg";
        for (const auto* name : {"Track02.ogg", "Track10.ogg", "Track12.ogg", "Track20.ogg"})
            fs::copy_file(source, music / name, fs::copy_options::overwrite_existing);
        audio::set_asset_root(scratch);
        passed = check_track_gaps();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    Sound_Close();
    std::error_code cleanup_error;
    fs::remove_all(scratch, cleanup_error);
    return passed ? 0 : 1;
}
