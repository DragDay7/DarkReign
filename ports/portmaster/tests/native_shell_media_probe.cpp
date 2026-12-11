#include "engine_platform.h"
#include "render/backbuf.h"
#include "render/graph.h"
#include "ui/shell_chunks.h"
#include "ui/shell_redsmk.h"
#include "ui/shell_redwin.h"
#include "shell_session.h"
#include "render/video.h"

#include <SDL.h>
#include <array>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace {
void check_menu_transition_speed() {
    using namespace dk;
    using Clock = std::chrono::steady_clock;
    constexpr char clip[] = "$GAME/shell/cube02.smk"; // 56 frames at 100 ms, with 22,050 Hz PCM.
    const auto normal_start = Clock::now();
    redsmkPlayMovie(clip, 0, 0);
    const auto normal_time = Clock::now() - normal_start;
    const auto normal = redsmkPlaybackStats();
    const auto fast_start = Clock::now();
    const auto ok = redsmkPlayMenuTransition(clip);
    const auto fast_time = Clock::now() - fast_start;
    const auto fast = redsmkPlaybackStats();
    const auto ms = [](auto duration) {
        return std::chrono::duration<double, std::milli>(duration).count();
    };
    std::printf("CUBE02.SMK: standard %.3f ms, 3x %.3f ms; %u/%u frames, %llu/%llu decoded PCM bytes, %d/%d Hz\n",
                ms(normal_time), ms(fast_time), normal.frames_presented, fast.frames_presented,
                static_cast<unsigned long long>(normal.pcm_bytes_queued),
                static_cast<unsigned long long>(fast.pcm_bytes_queued), normal.pcm_sample_rate, fast.pcm_sample_rate);
    if (!ok || !normal.reached_end || !fast.reached_end ||
        normal.frames_presented != 56 || fast.frames_presented != 56 ||
        !normal.pcm_bytes_queued || fast.pcm_bytes_queued != normal.pcm_bytes_queued ||
        normal.pcm_sample_rate != 22'050 || fast.pcm_sample_rate != 66'150 ||
        ms(normal_time) < 5'500 || ms(normal_time) > 5'900 ||
        fast.elapsed_us < 1'810'000 || fast.elapsed_us > 1'990'000)
        throw std::runtime_error("Menu transition frame count, PCM rate or elapsed time was incorrect");
    const auto& frames = fast.presentations;
    std::array<std::uint64_t, 55> intervals{};
    bool valid = true;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& frame = frames[i];
        const auto gap = i && frame.at_us >= frames[i - 1].at_us ? frame.at_us - frames[i - 1].at_us : 0;
        std::printf("frame=%llu present_us=%llu interval_us=%llu swaps=%llu\n",
                    static_cast<unsigned long long>(frame.frame), static_cast<unsigned long long>(frame.at_us),
                    static_cast<unsigned long long>(gap), static_cast<unsigned long long>(frame.swaps));
        valid &= frame.frame == i && frame.swaps == 1;
        if (i) {
            intervals[i - 1] = gap;
            valid &= gap >= 18'000 && gap <= 51'000;
        }
    }
    std::ranges::sort(intervals);
    const auto median = intervals[intervals.size() / 2];
    const auto mean = (frames.back().at_us - frames.front().at_us) / static_cast<double>(intervals.size());
    const auto last_hold = fast.elapsed_us >= frames.back().at_us ? fast.elapsed_us - frames.back().at_us : 0;
    std::printf("CUBE02.SMK cadence: min %.3f ms, median %.3f ms, mean %.3f ms, max %.3f ms; final hold %.3f ms\n",
                intervals.front() / 1e3, median / 1e3, mean / 1e3, intervals.back() / 1e3, last_hold / 1e3);
    if (!valid || median < 29'000 || median > 38'000 || mean < 31'000 || mean > 36'000 ||
        last_hold < 15'000 || last_hold > 100'000)
        throw std::runtime_error("Menu transition stalled, burst, or skipped/repeated a frame");
}

void check_atomic_movie_swaps() {
    using namespace dk;
    struct Capture {
        std::array<std::uint32_t, 4> pixels{};
        unsigned count{};
    } capture;
    Video_SetPresentObserver(+[](const std::uint32_t* rgba, int width, int height, void* context) noexcept {
        auto& result = *static_cast<Capture*>(context);
        if (result.count < result.pixels.size())
            result.pixels[result.count] = width > 100 && height > 100 ? rgba[100 * width + 100] : 0;
        ++result.count;
    }, &capture);
    struct ClearObserver { ~ClearObserver() { Video_SetPresentObserver(nullptr, nullptr); } } unobserve;

    std::array<VideoPaletteEntry, 256> first{}, second{};
    first[1] = {220, 30, 10, 0};
    second[1] = {60, 120, 240, 0}; // Distinct wrong color if old pixels survive.
    second[2] = {10, 220, 30, 0};
    const auto rgb = [](VideoPaletteEntry color) {
        return Video_PackPaletteEntry(color.peRed, color.peGreen, color.peBlue, Video_Get_Brightness_Level());
    };
    const auto draw = +[](void* pixels, int pitch, int height, void* index) {
        std::memset(pixels, *static_cast<const std::uint8_t*>(index), static_cast<std::size_t>(pitch) * height);
    };
    std::uint8_t index = 1;
    Video_DirectMovieFrame(draw, &index, first.data());
    index = 2;
    auto* back = Backbuf_GetBackbuffer();
    draw(back->pixels, back->width, back->height, &index);
    Graph_PageUpdateMovie(second.data());
    if (capture.count != 2 || capture.pixels[0] != rgb(first[1]) || capture.pixels[1] != rgb(second[2]))
        throw std::runtime_error("Movie presentation showed a mismatched palette/frame or an extra swap");
    if (Video_SetPalette(first.data(), 0, 256) || capture.count != 3 || capture.pixels[2] != rgb(first[2]))
        throw std::runtime_error("Non-movie palette update did not present immediately");
    std::puts("PASS every swap captured: movie pixels and palette change together; normal palette still presents immediately");
}
} // namespace

int main(int argc, char** argv) try {
    const bool palette_only = argc == 3 && std::string_view(argv[2]) == "--palette-only";
    const bool transition_only = argc == 3 && std::string_view(argv[2]) == "--transition-only";
    if (argc != 2 && !palette_only && !transition_only) {
        std::fputs("usage: native-shell-media-probe <gamedata> [--palette-only|--transition-only]\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::portmaster::ShellSession session;
    session.open();
    dk::chunkStartup("$GAME/shell/shell.rli");
    struct Media {
        ~Media() {
            dk::redsmkShutdown();
            dk::redwinShutdown();
            dk::chunkShutdown();
        }
    } cleanup;
    if (dk::redwinStartup() != 0 || dk::redsmkStartup() != 0)
        throw std::runtime_error("Cannot initialize stock shell runtime classes");
    if (transition_only) {
        check_menu_transition_speed();
        return 0;
    }
    check_atomic_movie_swaps();
    if (palette_only) return 0;
    if (!dk::redsmkPlayIntro("$GAME/movies/hello.smk") || !dk::Video_LastPresentationError().empty() ||
        dk::redsmkPlaybackActive())
        throw std::runtime_error("Stock HELLO.SMK presentation failed");
    const auto stats = dk::redsmkPlaybackStats();
    if (!stats.reached_end || stats.frames_presented != 1018 || !stats.pcm_bytes_queued)
        throw std::runtime_error("Stock HELLO.SMK exited early or produced no PCM");
    std::printf("PASS stock HELLO.SMK: %u displayed frames, %llu PCM bytes via SDL2_mixer and desktop GL\n",
                stats.frames_presented, static_cast<unsigned long long>(stats.pcm_bytes_queued));
    if (SDL_InitSubSystem(SDL_INIT_TIMER) != 0)
        throw std::runtime_error(SDL_GetError());
    struct Timer {
        SDL_TimerID id = SDL_AddTimer(500, [](Uint32, void*) -> Uint32 {
            SDL_Event quit{};
            quit.type = SDL_QUIT;
            SDL_PushEvent(&quit);
            return 0;
        }, nullptr);
        ~Timer() {
            if (id) SDL_RemoveTimer(id);
            SDL_QuitSubSystem(SDL_INIT_TIMER);
        }
    } timer;
    if (!timer.id) throw std::runtime_error(SDL_GetError());
    const auto completed = dk::redsmkPlayIntro("$GAME/movies/hello.smk");
    const auto stopped = dk::redsmkPlaybackStats();
    if (completed || !dk::redwinPortCloseRequested() || dk::redsmkPlaybackActive() ||
        !stopped.frames_presented || stopped.reached_end)
        throw std::runtime_error("SDL quit did not stop the active stock intro");
    std::puts("PASS SDL quit during stock intro stays sticky and releases movie ownership");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
