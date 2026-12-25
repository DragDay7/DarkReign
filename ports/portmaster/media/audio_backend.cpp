#include "audio_backend.h"

#include "../../../src/re/platform/buffered_ogg.h"
#include "../runtime/asset_path.h"

#include <SDL.h>
#include <SDL_mixer.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <system_error>
#include <unistd.h>

namespace dk::portmaster::audio {
namespace {

constexpr unsigned track_slots = 100;
constexpr int max_level = 127;
constexpr std::uint64_t max_decoded_bytes = 8 * 1024 * 1024;
constexpr std::uint64_t max_conversion_bytes = 16 * 1024 * 1024;

struct Voice {
    Mix_Chunk* chunk{};
    int volume{max_level};
};

std::filesystem::path asset_root;
std::array<Voice, voice_count> voices;
std::array<bool, track_slots> tracks;
Mix_Music* music{};
std::vector<std::uint8_t> music_bytes;
audio_detail::OggPrefetcher music_prefetch;
std::atomic<bool> music_active{};
bool audio_open{}, owns_subsystem{}, owns_codecs{};
int effects_level = max_level, music_level = 64, device_rate{};
unsigned highest_track{};
char error_message[512]{};

constexpr std::uint32_t movie_capacity = 1u << 20;
struct MovieAudio {
    std::array<Uint8, movie_capacity> data{};
    std::atomic<std::uint32_t> head{}, tail{};
    std::atomic<int> volume{};
    SDL_AudioStream* converter{};
    Mix_Music* paused_music{};
    unsigned source_rate{}, stride{};
} movie;
static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
static_assert(std::atomic<int>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);

bool fail(const char* message, const char* detail = "") noexcept {
    std::snprintf(error_message, sizeof(error_message), "%s%s", message, detail);
    return false;
}

int level(int value) noexcept { return std::clamp(value, 0, max_level); }
int mixer_level(int value) noexcept { return (value * MIX_MAX_VOLUME + max_level / 2) / max_level; }

void SDLCALL music_finished() { music_active.store(false, std::memory_order_release); }

void SDLCALL mix_movie(void*, Uint8* output, int size) {
    auto tail = movie.tail.load(std::memory_order_relaxed);
    const auto head = movie.head.load(std::memory_order_acquire);
    auto count = std::min(head - tail, static_cast<std::uint32_t>(size)) & ~3u;
    const auto volume = movie.volume.load(std::memory_order_relaxed);
    while (count) {
        const auto start = tail & (movie_capacity - 1);
        const auto part = std::min(count, movie_capacity - start);
        SDL_MixAudioFormat(output, movie.data.data() + start, AUDIO_S16SYS, part, volume);
        output += part;
        tail += part;
        count -= part;
    }
    movie.tail.store(tail, std::memory_order_release);
}

bool enqueue_converted() {
    const int available = SDL_AudioStreamAvailable(movie.converter);
    const auto tail = movie.tail.load(std::memory_order_acquire);
    auto head = movie.head.load(std::memory_order_relaxed);
    if (available < 0 || available % 4 ||
        static_cast<unsigned>(available) > movie_capacity - (head - tail))
        return fail("Movie PCM conversion exceeded the bounded queue");
    auto pending = static_cast<unsigned>(available);
    while (pending) {
        const auto start = head & (movie_capacity - 1);
        const auto part = std::min(pending, movie_capacity - start);
        if (SDL_AudioStreamGet(movie.converter, movie.data.data() + start, part) != static_cast<int>(part))
            return fail("Read converted movie PCM: ", SDL_GetError());
        head += part;
        pending -= part;
    }
    movie.head.store(head, std::memory_order_release);
    return true;
}

void update_channel(int channel) noexcept {
    constexpr int divisor = max_level * max_level;
    Mix_Volume(channel, (voices[channel].volume * effects_level * MIX_MAX_VOLUME + divisor / 2) / divisor);
}

void track_path(unsigned track, char (&path)[32]) noexcept {
    std::snprintf(path, sizeof(path), "music/Track%02u.ogg", track);
}

bool find_tracks() {
    if (asset_root.empty()) return fail("No staged asset root configured for Ogg music");
    for (unsigned n = 1; n < track_slots; ++n) {
        char path[32];
        track_path(n, path);
        try {
            ::close(open_asset(asset_root, path));
            tracks[n] = true;
            highest_track = n;
        } catch (const std::system_error& e) {
            if (e.code() != std::errc::no_such_file_or_directory) return fail("Music inventory: ", e.what());
        } catch (const std::exception& e) {
            return fail("Music inventory: ", e.what());
        }
    }
    return highest_track != 0 || fail("No numbered Ogg music found under the staged asset root");
}

unsigned read16(const unsigned char* p) noexcept {
    return p[0] | static_cast<unsigned>(p[1]) << 8;
}

std::uint32_t read32(const unsigned char* p) noexcept {
    return read16(p) | static_cast<std::uint32_t>(read16(p + 2)) << 16;
}

std::size_t wave_extent(const void* source, std::size_t size) noexcept {
    if (!source || size < 12 || size > max_wave_bytes) return 0;
    const auto* bytes = static_cast<const unsigned char*>(source);
    if (std::memcmp(bytes, "RIFF", 4) || std::memcmp(bytes + 8, "WAVE", 4)) return 0;
    const std::uint64_t end = std::uint64_t{read32(bytes + 4)} + 8;
    if (end < 12 || (end != size &&
        !((end & 1) && end + 1 == size && bytes[size - 1] == 0))) return 0;

    unsigned stride = 0, rate = 0;
    for (std::size_t pos = 12; end - pos >= 8;) {
        const auto* chunk = bytes + pos;
        const auto count = read32(chunk + 4);
        pos += 8;
        if (count > end - pos) return 0;
        if (!std::memcmp(chunk, "fmt ", 4)) {
            if (stride || count < 16 || read16(bytes + pos) != 1) return 0;
            const unsigned channels = read16(bytes + pos + 2);
            const unsigned bits = read16(bytes + pos + 14);
            rate = read32(bytes + pos + 4);
            stride = read16(bytes + pos + 12);
            if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16) ||
                rate < 8000 || rate > 48000 || stride != channels * bits / 8 ||
                read32(bytes + pos + 8) != rate * stride) return 0;
        } else if (!std::memcmp(chunk, "data", 4)) {
            if (!stride || !count || count % stride) return 0;
            const auto samples = std::uint64_t{count / stride};
            const auto output = (samples * device_rate + rate - 1) / rate;
            // SDL owns conversion to the open 16-bit stereo device. Limit its
            // worst-case intermediate buffer, not only the final sample count.
            const auto worst = samples * (static_cast<unsigned>(device_rate) / rate + 2);
            if (4 * output > max_decoded_bytes || 8 * worst > max_conversion_bytes) return 0;
            // Ignore stock bytes beyond the first bounded PCM payload rather
            // than interpreting them as a second RIFF chunk. SDL accepts RIFF
            // input limited at the end of its sample data.
            return pos + count;
        }
        pos += count;
        if (count & 1) {
            if (pos == end) return 0;
            ++pos;
        }
    }
    return 0;
}

} // namespace

void set_asset_root(const std::filesystem::path& root) { asset_root = root; }

bool open(bool enable_music) {
    if (audio_open) return fail("Game audio is already open");
    if (Mix_QuerySpec(nullptr, nullptr, nullptr)) return fail("SDL_mixer is already owned by another service");
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return fail("SDL audio initialization: ", SDL_GetError());
    owns_subsystem = true;
    if (enable_music) {
        owns_codecs = true;
        if (!(Mix_Init(MIX_INIT_OGG) & MIX_INIT_OGG)) {
            fail("SDL_mixer Ogg Vorbis initialization: ", Mix_GetError());
            close();
            return false;
        }
        if (!find_tracks()) {
            close();
            return false;
        }
    }
    if (Mix_OpenAudioDevice(44100, AUDIO_S16SYS, 2, 1024, nullptr, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE) != 0) {
        fail("SDL_mixer open device: ", Mix_GetError());
        close();
        return false;
    }
    audio_open = true;
    Uint16 format{};
    int channels{};
    if (!Mix_QuerySpec(&device_rate, &format, &channels) || device_rate < 8000 ||
        device_rate > 192000 || format != AUDIO_S16SYS || channels != 2 ||
        Mix_AllocateChannels(voice_count) != voice_count) {
        fail("SDL_mixer could not provide a 16-bit stereo device with eight voices");
        close();
        return false;
    }
    Mix_HookMusicFinished(music_finished);
    effects_level = max_level;
    set_music_volume(64);
    return true;
}

void close() noexcept {
    music_prefetch.clear();
    if (audio_open) {
        end_movie_audio();
        for (int i = 0; i < voice_count; ++i) stop_voice(i);
        stop_music();
        Mix_HookMusicFinished(nullptr);
        Mix_CloseAudio();
        audio_open = false;
    }
    if (owns_codecs) {
        Mix_Quit();
        owns_codecs = false;
    }
    if (owns_subsystem) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        owns_subsystem = false;
    }
    tracks.fill(false);
    highest_track = 0;
    device_rate = 0;
}

const char* last_error() noexcept { return error_message; }
const char* driver_name() noexcept { return audio_open ? SDL_GetCurrentAudioDriver() : nullptr; }
std::uint32_t milliseconds() noexcept { return SDL_GetTicks(); }

bool start_voice(int channel, const void* wav, std::size_t size, int plays, int volume, int pan) {
    if (!audio_open || channel < 0 || channel >= voice_count || plays < 0)
        return fail("Invalid game audio voice or loop count");
    const auto extent = wave_extent(wav, size);
    if (!extent) return fail("Invalid, unsupported or oversized PCM WAVE");
    auto* input = SDL_RWFromConstMem(wav, static_cast<int>(extent));
    if (!input) return fail("SDL PCM stream: ", SDL_GetError());
    auto* chunk = Mix_LoadWAV_RW(input, 1);
    if (!chunk) return fail("SDL_mixer load PCM: ", Mix_GetError());
    if (!chunk->alen || chunk->alen > max_decoded_bytes) {
        Mix_FreeChunk(chunk);
        return fail("SDL_mixer decoded PCM outside bounds");
    }
    stop_voice(channel);
    auto& voice = voices[channel];
    voice = {chunk, level(volume)};
    update_channel(channel);
    const int p = level(pan);
    const int left = p <= 64 ? 255 : (127 - p) * 255 / 63;
    const int right = p >= 64 ? 255 : p * 255 / 64;
    if (!Mix_SetPanning(channel, static_cast<Uint8>(left), static_cast<Uint8>(right)) ||
        Mix_PlayChannel(channel, chunk, plays == 0 ? -1 : plays - 1) != channel) {
        fail("SDL_mixer start voice: ", Mix_GetError());
        stop_voice(channel);
        return false;
    }
    return true;
}

bool voice_playing(int channel) noexcept {
    if (!audio_open || channel < 0 || channel >= voice_count) return false;
    if (!voices[channel].chunk) return false;
    if (Mix_Playing(channel)) return true;
    stop_voice(channel);
    return false;
}

void stop_voice(int channel) noexcept {
    if (!audio_open || channel < 0 || channel >= voice_count || !voices[channel].chunk) return;
    Mix_HaltChannel(channel);
    Mix_FreeChunk(voices[channel].chunk);
    voices[channel] = {};
}

void set_effects_volume(int value) noexcept {
    effects_level = level(value);
    movie.volume.store(mixer_level(effects_level), std::memory_order_relaxed);
    if (audio_open)
        for (int channel = 0; channel < voice_count; ++channel) update_channel(channel);
}

int effects_volume() noexcept { return effects_level; }

unsigned last_track() noexcept { return highest_track; }
bool has_track(unsigned track) noexcept { return track < tracks.size() && tracks[track]; }

unsigned next_track(unsigned current, unsigned minimum) noexcept {
    minimum = std::max(1u, minimum);
    if (minimum > highest_track) return 0;
    for (auto n = current < highest_track ? std::max(current + 1, minimum) : minimum;
         n <= highest_track; ++n) {
        if (has_track(n)) return n;
    }
    for (auto n = minimum; n <= highest_track && n <= current; ++n) {
        if (has_track(n)) return n;
    }
    return 0;
}

void prefetch_music(unsigned track) noexcept {
    if (!audio_open || !has_track(track)) return;
    char path[32];
    track_path(track, path);
    auto root = asset_root;
    std::string rel(path);
    music_prefetch.start(track, [root = std::move(root), rel = std::move(rel)]() -> SDL_RWops* {
        int fd{};
        try {
            fd = open_asset(root, rel.c_str());
        } catch (...) {
            return nullptr;
        }
        auto* file = fdopen(fd, "rb");
        if (!file) {
            ::close(fd);
            return nullptr;
        }
        auto* stream = SDL_RWFromFP(file, SDL_TRUE);
        if (!stream) {
            std::fclose(file);
            return nullptr;
        }
        return stream;
    });
}

bool start_music(unsigned track) {
    if (!audio_open || !has_track(track)) return fail("Requested numbered Ogg track is absent");
    std::vector<std::uint8_t> bytes;
    if (!music_prefetch.take(track, bytes)) {
        char path[32];
        track_path(track, path);
        int fd{};
        try {
            fd = open_asset(asset_root, path);
        } catch (const std::exception& e) {
            return fail("Open numbered Ogg track: ", e.what());
        }
        auto* file = fdopen(fd, "rb");
        if (!file) {
            const int code = errno;
            ::close(fd);
            return fail("Open Ogg stream: ", std::strerror(code));
        }
        auto* stream = SDL_RWFromFP(file, SDL_TRUE);
        if (!stream) {
            std::fclose(file);
            return fail("SDL Ogg stream: ", SDL_GetError());
        }
        if (!audio_detail::read_ogg(stream, bytes)) return fail("Read Ogg track: ", SDL_GetError());
    }
    auto* input = SDL_RWFromConstMem(bytes.data(), static_cast<int>(bytes.size()));
    if (!input) return fail("SDL Ogg memory stream: ", SDL_GetError());
    auto* track_music = Mix_LoadMUSType_RW(input, MUS_OGG, 1);
    if (!track_music) return fail("SDL_mixer load Ogg: ", Mix_GetError());
    stop_music();
    // The callback can finish the new track immediately after playback starts.
    music_active.store(true, std::memory_order_release);
    if (Mix_PlayMusic(track_music, 0) != 0) {
        music_active.store(false, std::memory_order_release);
        fail("SDL_mixer play Ogg: ", Mix_GetError());
        Mix_FreeMusic(track_music);
        return false;
    }
    music = track_music;
    music_bytes.swap(bytes);
    return true;
}

bool music_playing() noexcept { return music_active.load(std::memory_order_acquire); }

void stop_music() noexcept {
    if (!audio_open || !music) return;
    if (movie.paused_music == music) movie.paused_music = nullptr;
    Mix_HaltMusic();
    music_active.store(false, std::memory_order_release);
    Mix_FreeMusic(music);
    music = nullptr;
    std::vector<std::uint8_t>{}.swap(music_bytes);
}

void set_music_volume(int value) noexcept {
    music_level = level(value);
    if (audio_open) Mix_VolumeMusic(mixer_level(music_level));
}

int music_volume() noexcept { return music_level; }

bool begin_movie_audio(int rate, int channels, int bits) {
    if (!audio_open || movie.converter || rate < 1000 || rate > 192000 ||
        (channels != 1 && channels != 2) || (bits != 8 && bits != 16))
        return fail("Invalid movie PCM format or mixer ownership");
    movie.converter = SDL_NewAudioStream(bits == 8 ? AUDIO_U8 : AUDIO_S16LSB,
        static_cast<Uint8>(channels), rate, AUDIO_S16SYS, 2, device_rate);
    if (!movie.converter) return fail("Create movie PCM converter: ", SDL_GetError());
    movie.source_rate = rate;
    movie.stride = channels * bits / 8;
    movie.head.store(0, std::memory_order_relaxed);
    movie.tail.store(0, std::memory_order_relaxed);
    movie.volume.store(mixer_level(effects_level), std::memory_order_relaxed);
    if (music_playing() && !Mix_PausedMusic()) {
        Mix_PauseMusic();
        movie.paused_music = music;
    }
    Mix_SetPostMix(mix_movie, nullptr);
    return true;
}

bool queue_movie_audio(const void* pcm, std::size_t bytes) {
    if (!movie.converter || !pcm || bytes > 256 * 1024 || bytes % movie.stride)
        return fail("Invalid bounded movie PCM chunk");
    if (!bytes) return true;
    const auto tail = movie.tail.load(std::memory_order_acquire);
    const auto head = movie.head.load(std::memory_order_relaxed);
    const auto frames = std::uint64_t{bytes / movie.stride};
    const auto output = (frames * device_rate + movie.source_rate - 1) / movie.source_rate;
    if ((output + 4096) * 4 > movie_capacity - (head - tail))
        return fail("Movie PCM queue is full");
    if (SDL_AudioStreamPut(movie.converter, pcm, static_cast<int>(bytes)) < 0)
        return fail("Convert movie PCM: ", SDL_GetError());
    return enqueue_converted();
}

bool finish_movie_audio() {
    if (!movie.converter) return fail("No active movie PCM converter");
    if (SDL_AudioStreamFlush(movie.converter) < 0)
        return fail("Flush movie PCM: ", SDL_GetError());
    return enqueue_converted();
}

bool movie_audio_pending() noexcept {
    return movie.converter && movie.head.load(std::memory_order_relaxed) !=
        movie.tail.load(std::memory_order_acquire);
}

void end_movie_audio() noexcept {
    if (!movie.converter) return;
    Mix_SetPostMix(nullptr, nullptr);
    SDL_FreeAudioStream(movie.converter);
    movie.converter = nullptr;
    if (movie.paused_music && movie.paused_music == music && Mix_PausedMusic()) Mix_ResumeMusic();
    movie.paused_music = nullptr;
}

} // namespace dk::portmaster::audio
