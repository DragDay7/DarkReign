#include "audio_backend.h"

#include <SDL.h>
#include <SDL_mixer.h>

#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

namespace audio = dk::portmaster::audio;

namespace {

struct Counters {
    std::atomic<unsigned> left{}, right{};
};

void SDLCALL observe(void* context, Uint8* stream, int size) {
    auto& counters = *static_cast<Counters*>(context);
    unsigned left = 0, right = 0;
    for (int i = 0; i + 4 <= size; i += 4) {
        left += (stream[i] | stream[i + 1]) != 0;
        right += (stream[i + 2] | stream[i + 3]) != 0;
    }
    counters.left.fetch_add(left, std::memory_order_relaxed);
    counters.right.fetch_add(right, std::memory_order_relaxed);
}

void put32(unsigned char* out, unsigned value) {
    for (int i = 0; i < 4; ++i) out[i] = static_cast<unsigned char>(value >> (i * 8));
}

auto wave() {
    std::array<unsigned char, 44 + 4410 * 4> bytes{};
    auto* p = bytes.data();
    std::memcpy(p, "RIFF", 4);
    put32(p + 4, bytes.size() - 8);
    std::memcpy(p + 8, "WAVEfmt ", 8);
    put32(p + 16, 16);
    p[20] = 1;
    p[22] = 2;
    put32(p + 24, 44100);
    put32(p + 28, 44100 * 4);
    p[32] = 4;
    p[34] = 16;
    std::memcpy(p + 36, "data", 4);
    put32(p + 40, bytes.size() - 44);
    for (std::size_t i = 44; i < bytes.size(); i += 2) p[i + 1] = 16;
    return bytes;
}

bool require(bool condition, const char* test) {
    if (!condition) std::fprintf(stderr, "FAIL %s (%s)\n", test, audio::last_error());
    return condition;
}

bool wait_done(int channel) {
    const auto start = SDL_GetTicks();
    while (audio::voice_playing(channel) && SDL_GetTicks() - start < 2000) SDL_Delay(5);
    return !audio::voice_playing(channel);
}

bool test_voices() {
    const auto sample = wave();
    const auto start = [&](int channel, int plays, int pan) {
        return audio::start_voice(channel, sample.data(), sample.size(), plays, 127, pan);
    };

    bool pass = true;
    pass &= require(!audio::start_voice(0, sample.data(), sample.size() - 1, 1, 127, 64) &&
        !audio::start_voice(8, sample.data(), sample.size(), 1, 127, 64) &&
        !audio::start_voice(0, sample.data(), sample.size(), -1, 127, 64), "truncation/voice/loop bounds");
    Counters left;
    Mix_SetPostMix(observe, &left);
    pass &= require(start(0, 1, 0) && wait_done(0), "single play completes");
    Mix_SetPostMix(nullptr, nullptr);
    pass &= require(left.left > 0 && left.right == 0, "left panning");

    Counters right;
    Mix_SetPostMix(observe, &right);
    pass &= require(start(0, 2, 127) && wait_done(0), "two plays complete");
    Mix_SetPostMix(nullptr, nullptr);
    pass &= require(right.left == 0 && right.right == left.left * 2, "right panning and exact repeat");

    pass &= require(start(7, 0, 64) && start(3, 1, 64) && wait_done(3) &&
        audio::voice_playing(7), "overlap keeps the other channel alive");
    pass &= require(!audio::voice_playing(0) && !audio::voice_playing(3), "stable channel identity");
    audio::set_effects_volume(0);
    audio::set_music_volume(81);
    pass &= require(audio::effects_volume() == 0 && Mix_Volume(7, -1) == 0 &&
        audio::music_volume() == 81 && Mix_VolumeMusic(-1) > 0, "music independent of effects mute");
    audio::set_effects_volume(63);
    audio::set_music_volume(0);
    pass &= require(Mix_Volume(7, -1) == 63 && Mix_VolumeMusic(-1) == 0, "effects independent of music mute");
    audio::stop_voice(7);
    pass &= require(!audio::voice_playing(7), "explicit release of infinite loop");
    return pass;
}

bool test_music() {
    bool pass = true;
    pass &= require(audio::last_track() == 20 && audio::has_track(2) &&
        !audio::has_track(11) && audio::next_track(10, 2) == 12 &&
        audio::next_track(20, 2) == 2 && audio::next_track(20, 21) == 0, "numbered music, gap and wrap");
    pass &= require(!audio::start_music(11) && !audio::music_playing(), "missing track cannot start music");
    audio::set_music_volume(64);
    for (const auto track : {2u, 20u}) {
        Counters samples;
        Mix_SetPostMix(observe, &samples);
        const bool started = audio::start_music(track);
        const auto start = SDL_GetTicks();
        while (started && !samples.left && !samples.right &&
               SDL_GetTicks() - start < 3000) SDL_Delay(10);
        const bool played = started && audio::music_playing() && (samples.left || samples.right);
        audio::stop_music();
        Mix_SetPostMix(nullptr, nullptr);
        pass &= require(played && !audio::music_playing(), "numbered Ogg produces PCM and stops");
    }
    std::array<unsigned char, 22050 / 4> movie_pcm{};
    movie_pcm.fill(0x9f);
    const bool started_movie = audio::start_music(2) && audio::begin_movie_audio(22050, 1, 8);
    pass &= require(started_movie && Mix_PausedMusic() &&
        audio::queue_movie_audio(movie_pcm.data(), movie_pcm.size()) &&
        audio::movie_audio_pending(), "movie PCM uses mixer and pauses the active music");
    pass &= require(!audio::queue_movie_audio(movie_pcm.data(), 256 * 1024 + 1), "oversized movie PCM refused");
    audio::end_movie_audio();
    pass &= require(!audio::movie_audio_pending() && audio::music_playing() &&
        !Mix_PausedMusic(), "skip drops queued PCM and resumes the same music");
    audio::stop_music();
    return pass;
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) audio::set_asset_root(argv[1]); // optional private staged music root
    if (!require(audio::open(argc > 1), "open audio")) return 1;
    std::printf("SDL2_mixer audio backend driver=%s\n", audio::driver_name());
    bool pass = test_voices();
    if (argc > 1) pass &= test_music();
    for (int i = 2; i < argc; ++i) {
        std::ifstream stream(argv[i], std::ios::binary | std::ios::ate);
        const auto size = stream.tellg();
        if (size <= 0 || static_cast<std::uint64_t>(size) > audio::max_wave_bytes) return 1;
        std::vector<unsigned char> data(static_cast<std::size_t>(size));
        stream.seekg(0);
        stream.read(reinterpret_cast<char*>(data.data()), size);
        Counters samples;
        audio::set_effects_volume(127);
        Mix_SetPostMix(observe, &samples);
        const bool started = stream.good() && audio::start_voice(0, data.data(), data.size(), 1, 127, 64);
        const auto start = SDL_GetTicks();
        while (started && !samples.left && !samples.right && audio::voice_playing(0) &&
               SDL_GetTicks() - start < 1500) SDL_Delay(10);
        audio::stop_voice(0);
        Mix_SetPostMix(nullptr, nullptr);
        pass &= require(started && (samples.left || samples.right), argv[i]);
        if (started && (samples.left || samples.right)) std::printf("PCM %s mixed\n", argv[i]);
    }
    audio::close();
    pass &= require(audio::open(false), "reopen audio");
    audio::close();
    if (pass) std::puts("PASS audio backend");
    return pass ? 0 : 1;
}
