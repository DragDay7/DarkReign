#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "render/video.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {

using namespace dk;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

struct Cleanup {
    ~Cleanup() { Video_DestroyWindow(); SDL_Quit(); }
};

constexpr auto red = 0xffff0000U;
constexpr auto green = 0xff00ff00U;
constexpr auto blue = 0xff0000ffU;
constexpr std::array palette{0xff000000U, red, green, blue};

void pixel_paths() {
    const std::array<std::uint8_t, 6> pitched{1, 2, 255, 3, 0, 255};
    std::array<std::uint32_t, 4> converted{};
    Video_ConvertIndexedToArgb(converted.data(), pitched.data(), 2, 2, 3, palette.data());
    require(converted == std::array{red, green, blue, palette[0]}, "indexed pitch conversion");
    std::array<std::uint8_t, 4> raw{};
    Video_ScaleIndexedRectToArgb(converted.data(), raw.data(), pitched.data(), 3,
                                 0, 0, 2, 2, 1, 0, 2, 1, 2, 2, palette.data());
    require(converted == std::array{green, green, green, green} && raw == std::array<std::uint8_t, 4>{2, 2, 2, 2},
            "indexed rectangle conversion");
    const std::array<std::uint8_t, 5> rgb565{0xff, 0x00, 0xf8, 0x1f, 0x00};
    std::array<std::uint16_t, 4> raw565{};
    Video_ScaleRgb565RectToArgb(converted.data(), raw565.data(), rgb565.data() + 1, 4,
                               0, 0, 2, 2, 0, 0, 2, 1, 2, 2);
    require(converted == std::array{red, blue, red, blue} &&
            raw565 == std::array<std::uint16_t, 4>{0xf800, 0x001f, 0xf800, 0x001f},
            "unaligned RGB565 rectangle conversion");
    require(Video_Get_Brightness_Level() == 5 && Video_PackPaletteEntry(255, 80, 10, 3) == 0xff993006U,
            "brightness conversion");
}

void check_event_retained(bool window_event, SDL_Window* window = nullptr) {
    const auto marker = SDL_RegisterEvents(1);
    require(marker != Uint32(-1), "SDL_RegisterEvents");
    SDL_Event event{};
    event.type = marker;
    require(SDL_PushEvent(&event) == 1, "SDL_PushEvent");
    if (window_event) {
        SDL_Event exposed{};
        exposed.type = SDL_WINDOWEVENT;
        exposed.window.windowID = SDL_GetWindowID(window);
        exposed.window.event = SDL_WINDOWEVENT_EXPOSED;
        Video_HandleWindowEvent(exposed);
    }
    Video_ServicePendingPresent();
    require(SDL_PeepEvents(&event, 1, SDL_GETEVENT, marker, marker) == 1,
            "presenter consumed an input-owned SDL event");
}

void headless() {
    pixel_paths();
    require(!Video_HasSDLWindow() && !Video_OffScreenPtr(), "unexpected initial frame state");
    require(Video_Initialize(nullptr, 640, 480, 24, 1) < 0, "unsupported depth accepted");
    require(Video_Initialize(nullptr, 0, 480, 8, 1) < 0, "zero width accepted");
    require(Video_LockOffScreen() < 0 && Video_FlipPages() < 0, "usable frame reported before initialization");

    SDL_SetMainReady();
    const Cleanup cleanup;
    const auto dummy_available = [] {
        for (int i = 0; i < SDL_GetNumVideoDrivers(); ++i)
            if (std::string_view(SDL_GetVideoDriver(i)) == "dummy") return true;
        return false;
    }();
    if (dummy_available) {
        require(SDL_setenv("SDL_VIDEODRIVER", "dummy", 1) == 0, "cannot set test-only dummy driver");
        require(SDL_Init(SDL_INIT_VIDEO) == 0, SDL_GetError());
        require(!Video_CreateWindow("Dark Reign video refusal"), "dummy driver created a GL window");
        require(Video_StartupPresentFailed() &&
                Video_LastPresentationError().find("SDL_CreateWindow") != std::string::npos,
                "missing context diagnostic");
        require(!Video_HasSDLWindow() && SDL_WasInit(SDL_INIT_VIDEO) == SDL_INIT_VIDEO,
                "failed video startup tore down caller-owned SDL");
    } else {
        require(SDL_Init(SDL_INIT_EVENTS) == 0, SDL_GetError());
        require(SDL_setenv("SDL_VIDEODRIVER", "darkreign-no-such-driver", 1) == 0, "cannot set test driver");
        require(!Video_CreateWindow("Dark Reign video refusal"), "invalid SDL driver created a window");
        require(Video_StartupPresentFailed() &&
                Video_LastPresentationError().find("SDL_InitSubSystem") != std::string::npos,
                "missing driver diagnostic");
        require(!Video_HasSDLWindow() && SDL_WasInit(SDL_INIT_EVENTS) == SDL_INIT_EVENTS,
                "failed video startup tore down caller-owned events");
    }
    check_event_retained(false);
    std::puts("PASS video pixel paths, startup refusal, and SDL ownership");
}

void windowed() {
    const Cleanup cleanup;
    auto* window = Video_CreateWindow("Dark Reign PortMaster video runtime");
    require(window != nullptr, Video_LastPresentationError());
    const auto initialized = Video_Init(window, 640, 480, 8, 1);
    require(initialized && Video_OffScreenPitch() == 640, "indexed frame initialization: " + Video_LastPresentationError());
    require(Video_LockOffScreen() == 0 && Video_OffScreenPtr(), "off-screen lock");
    std::fill_n(Video_OffScreenPtr(), 640 * 480, std::uint8_t{1});
    require(Video_UnlockOffScreen() == 0 && Video_BlitOffScreen() == 0 && Video_FlipPages() == 0,
            "indexed blit/flip");
    std::array<VideoPaletteEntry, 2> entries{{{}, {255, 0, 0, 0}}};
    require(Video_SetPalette(entries.data(), 1, 1) == 0 && Video_LastPresentationError().empty(),
            "palette redraw");
    Video_Set_Brightness_Level(3);
    require(Video_Get_Brightness_Level() == 3 && Video_LastPresentationError().empty(), "brightness redraw");
    check_event_retained(true, window);
    require(Video_x2() < 0, "movie scaling accepted without audited geometry");
    Video_SetMovieScaleRects({0, 0, 640, 480}, {0, 0, 320, 240});
    require(Video_x2() == 0, "movie scaling");
    Video_Change_BitDepth(16);
    require(Video_OffScreenPitch() == 1280 && Video_Ok() && !Video_StartupPresentFailed(), "RGB565 frame reallocation");
    Video_Close(window);
    require(Video_HasSDLWindow() && !Video_OffScreenPtr(), "frame close destroyed the SDL window");
    Video_DestroyWindow();
    require(!Video_HasSDLWindow(), "window teardown");
    std::puts("PASS Linux video window, indexed lifecycle, and event ownership");
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 1) headless();
        else if (argc == 2 && std::string_view(argv[1]) == "--window") windowed();
        else throw std::runtime_error("usage: darkreign-video-runtime-probe [--window]");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
