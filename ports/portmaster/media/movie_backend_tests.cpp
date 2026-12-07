#include "movie_backend.h"

#ifdef DARKREIGN_TEST_MOVIE_AUDIO
#include "audio_backend.h"
#include <SDL.h>
#endif

#include <array>
#include <cstdio>
#include <cstring>

namespace mv = dk::portmaster::movie;

namespace {

bool test_blit() {
    const std::array<std::uint8_t, 4> source{1, 2, 3, 4};
    std::array<std::uint8_t, 20> destination;
    destination.fill(0x77);
    const mv::Frame frame{source.data(), nullptr, 2, 2};
    const std::array<std::uint8_t, 20> expected{
        1, 2, 2, 0x77, 0x77, 3, 4, 4, 0x77, 0x77,
        3, 4, 4, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77,
    };
    return !mv::blit(frame, destination.data(), 4, 4, 3, -1, -1, 2, 2) &&
        mv::blit(frame, destination.data(), 4, 4, 5, -1, -1, 2, 2) && destination == expected;
}

std::uint64_t hash(const void* data, std::size_t size, std::uint64_t digest = 14695981039346656037ULL) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i) digest = (digest ^ bytes[i]) * 1099511628211ULL;
    return digest;
}

bool inspect(mv::Movie& movie) {
    std::uint64_t pixels = 14695981039346656037ULL, palette = pixels, pcm = pixels;
    const auto size = static_cast<std::size_t>(movie.width()) * movie.height();
    const auto first_pixels = hash(movie.frame().indices, size);
    const auto first_palette = hash(movie.frame().palette, 768);
    std::size_t bytes = 0;
    for (unsigned n = 0; n < movie.frames(); ++n) {
        const auto f = movie.frame();
        if (movie.index() != n || !f.indices || !f.palette) return false;
        pixels = hash(f.indices, size, pixels);
        palette = hash(f.palette, 768, palette);
        pcm = hash(f.pcm, f.pcm_bytes, pcm);
        bytes += f.pcm_bytes;
        if (movie.advance() != (n + 1 == movie.frames() ? mv::Movie::Step::end : mv::Movie::Step::frame))
            return false;
    }
    if (!movie.rewind() || movie.index() || first_pixels != hash(movie.frame().indices, size) ||
        first_palette != hash(movie.frame().palette, 768)) return false;
    std::printf("frames=%u interval_us=%lld indexed=%016llx palette=%016llx pcm=%016llx bytes=%zu\n",
                movie.frames(), static_cast<long long>(movie.frame_us()),
                static_cast<unsigned long long>(pixels), static_cast<unsigned long long>(palette),
                static_cast<unsigned long long>(pcm), bytes);
    return true;
}

#ifdef DARKREIGN_TEST_MOVIE_AUDIO
bool play_audio(mv::Movie& movie) {
    namespace audio = dk::portmaster::audio;
    if (!movie.rate() || !audio::open(false)) return false;
    bool pass = audio::begin_movie_audio(movie.rate(), movie.channels(), movie.bits());
    bool queued = false;
    for (unsigned n = 0; pass && n < movie.frames(); ++n) {
        const auto f = movie.frame();
        if (f.pcm_bytes) {
            pass = audio::queue_movie_audio(f.pcm, f.pcm_bytes);
            queued |= audio::movie_audio_pending();
        }
        // Preserve approximate media cadence; the engine uses absolute deadlines.
        SDL_Delay(static_cast<Uint32>((movie.frame_us() + 999) / 1000));
        if (pass) pass = movie.advance() != mv::Movie::Step::error;
    }
    if (pass) pass = audio::finish_movie_audio();
    const auto start = SDL_GetTicks();
    while (pass && audio::movie_audio_pending() && SDL_GetTicks() - start < 1500) SDL_Delay(5);
    pass = pass && queued && !audio::movie_audio_pending();
    if (!pass) std::fprintf(stderr, "%s\n", audio::last_error());
    audio::end_movie_audio();
    audio::close();
    std::printf("movie PCM %s\n", pass ? "queued and drained" : "failed");
    return pass;
}
#endif

} // namespace

int main(int argc, char** argv) {
    if (!test_blit()) return 1;
    if (argc == 1) {
        std::puts("PASS clipped doubled blit and padding bounds");
        return 0;
    }
    if (argc > 3) return 2;
    mv::Movie movie;
    const bool expect_failure = argc == 3 && !std::strcmp(argv[2], "--segue");
    const bool opened = movie.open(std::fopen(argv[1], "rb"), true);
    if (expect_failure) {
        std::fprintf(stderr, "%s: %s\n", argv[1], movie.error().c_str());
        return !opened && movie.error() == "frame 692: audio[0] record length 0 out of bounds (remaining 18056)" ? 1 : 2;
    }
    if (!opened || !inspect(movie)) {
        std::fprintf(stderr, "%s: %s\n", argv[1], movie.error().c_str());
        return 1;
    }
#ifdef DARKREIGN_TEST_MOVIE_AUDIO
    if (argc == 3 && !std::strcmp(argv[2], "--audio")) return play_audio(movie) ? 0 : 1;
#endif
    return argc == 2 ? 0 : 2;
}
