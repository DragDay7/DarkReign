#ifdef DARKREIGN_TEST_LEGACY_AUDIO
#include "../ports/portmaster/media/audio_backend.h"
namespace audio = dk::portmaster::audio;
#else
#include "platform/audio_backend.h"
namespace audio = dk::audio;
#endif

#include <SDL.h>
#include <SDL_mixer.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <semaphore>
#include <thread>

namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

#define REQUIRE(condition) do { \
    if (!(condition)) { \
        std::fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #condition, audio::last_error()); \
        return false; \
    } \
} while (false)

struct CallbackGate {
    std::binary_semaphore entered{0}, resume{0};
    std::atomic<bool> armed{true}, timed_out{};

    static void SDLCALL mix(void* context, Uint8*, int) {
        auto& gate = *static_cast<CallbackGate*>(context);
        if (!gate.armed.exchange(false)) return;
        gate.entered.release();
        gate.timed_out = !gate.resume.try_acquire_for(1s);
    }
};

bool check_music(const fs::path& source, const fs::path& track) {
    REQUIRE(!audio::music_playing());
    REQUIRE(audio::start_music(2) && audio::music_playing());
    REQUIRE(!audio::start_music(3) && audio::music_playing());

    // The test owns this copy. Truncating it invalidates a disk-backed decoder
    // even on systems that allow another process to unlink an open file.
    fs::resize_file(track, 0);
    REQUIRE(fs::remove(track));
    const double duration = Mix_MusicDuration(nullptr);
    REQUIRE(duration > 1 && Mix_SetMusicPosition(duration / 2) == 0);

    CallbackGate gate;
    Mix_SetPostMix(CallbackGate::mix, &gate);
    const bool entered = gate.entered.try_acquire_for(2s);
    const bool playing = entered && audio::music_playing();
    gate.resume.release();
    Mix_SetPostMix(nullptr, nullptr);
    REQUIRE(entered && playing && !gate.timed_out);

    REQUIRE(audio::begin_movie_audio(22050, 1, 8));
    REQUIRE(Mix_PausedMusic() && audio::music_playing());
    const auto paused_position = Mix_GetMusicPosition(nullptr);
    std::this_thread::sleep_for(50ms);
    REQUIRE(paused_position >= 0 && Mix_GetMusicPosition(nullptr) == paused_position && audio::music_playing());
    audio::end_movie_audio();
    REQUIRE(!Mix_PausedMusic() && audio::music_playing());
    REQUIRE(Mix_SetMusicPosition(duration - 0.1) == 0);

    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (audio::music_playing() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(10ms);
    REQUIRE(!audio::music_playing());
    REQUIRE(!audio::start_music(2));
    REQUIRE(fs::copy_file(source, track));
    // Verify background prefetch serves the next track without touching disk on start_music().
    audio::prefetch_music(2);
    // Allow the background worker to finish reading Track02.ogg, then delete it from disk.
    std::this_thread::sleep_for(200ms);
    REQUIRE(fs::remove(track));
    REQUIRE(audio::start_music(2) && audio::music_playing());
    audio::stop_music();
    REQUIRE(!audio::music_playing());
    REQUIRE(fs::copy_file(source, track));
    REQUIRE(audio::start_music(2) && audio::music_playing());
    audio::close();
    REQUIRE(!audio::music_playing() && audio::open(true));
    return !audio::music_playing();
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 1;
    SDL_SetMainReady();
    const fs::path scratch = argv[2];
    bool passed = false;
    try {
        const auto source = fs::path(argv[1]) / "music" / "Track02.ogg";
        const auto music = scratch / "music";
        fs::create_directories(music);
        const auto track = music / "Track02.ogg";
        fs::copy_file(source, track, fs::copy_options::overwrite_existing);
        const auto oversized = music / "Track03.ogg";
        std::ofstream(oversized, std::ios::binary).close();
        fs::resize_file(oversized, 64 * 1024 * 1024 + 1);
        audio::set_asset_root(scratch);
        if (audio::open(true)) passed = check_music(source, track);
        else std::fprintf(stderr, "Audio open failed: %s\n", audio::last_error());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    audio::close();
    std::error_code cleanup_error;
    fs::remove_all(scratch, cleanup_error);
    return passed ? 0 : 1;
}
