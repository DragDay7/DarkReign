#include "re_test_original_data.h"

#include "render/video.h"
#include "render/video_display.h"

#include <SDL.h>

#include <cstdio>

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

using namespace dk;
using namespace dk::sdl_video;

#define REQUIRE(condition) do { \
    if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); return false; } \
} while (false)

static_assert(WindowZoomStep({640, 480}, {640, 480}, {1120, 500}, {1920, 1080}) == 2);
static_assert(WindowZoomStep({640, 480}, {640, 480}, {650, 735}, {1920, 1080}) == 2);
static_assert(WindowZoomStep({700, 500}, {1400, 1000}, {950, 1000}, {1920, 1080}, true, false) == 1);
static_assert(WindowZoomStep({640, 480}, {640, 480}, {1280, 960}, {1279, 960}) == 1);
static_assert(WindowZoomStep({640, 480}, {640, 480}, {800, 600}, {639, 480}) == 0);

bool test_resize(HWND handle) {
    auto* window = reinterpret_cast<SDL_Window*>(handle);
    REQUIRE(Video_Initialize(handle, 640, 480, 8, 1) == 0);
    REQUIRE(Video_PumpEvents(false, nullptr));
    // Let a real compositor finish mapping and focusing the test window before
    // simulating modifiers. A late keyboard-enter can replace SDL's mod state.
    SDL_Delay(100);
    REQUIRE(Video_PumpEvents(false, nullptr));
    const auto resize = [&](int width, int height) {
        SDL_SetWindowSize(window, width, height);
        return Video_PumpEvents(false, nullptr);
    };
    const auto settle = [](Resolution expected) {
        const auto deadline = SDL_GetTicks64() + 500;
        do {
            if (!Video_PumpEvents(false, nullptr)) return false;
            if (GetDisplaySettings().resolution == expected) return true;
            SDL_Delay(10);
        } while (SDL_GetTicks64() < deadline);
        return false;
    };

    SDL_SetModState(KMOD_LCTRL);
    REQUIRE(resize(840, 620) && settle({640, 480}));
    REQUIRE((GetDisplaySettings().resolution == Resolution{640, 480}));

    SDL_SetModState(KMOD_NONE);
    REQUIRE(resize(800, 600));
    Video_SetDynamicGameplayMode(true);
    REQUIRE(Video_OffScreenXSize() == 800 && Video_OffScreenYSize() == 600);

    SDL_SetModState(KMOD_LCTRL);
    REQUIRE(resize(900, 660));
    REQUIRE(!Video_PollGameplayResize(nullptr, nullptr));
    // A compositor resize grab can temporarily take focus from the client.
    SDL_Event focus{};
    focus.type = SDL_WINDOWEVENT;
    focus.window.windowID = SDL_GetWindowID(window);
    focus.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
    REQUIRE(SDL_PushEvent(&focus) == 1);
    REQUIRE(settle({800, 600}));
    REQUIRE((GetDisplaySettings().resolution == Resolution{800, 600}));
    REQUIRE(!Video_PollGameplayResize(nullptr, nullptr));

    SDL_SetModState(KMOD_NONE);
    REQUIRE(resize(840, 640));
    int width{}, height{};
    REQUIRE(Video_PollGameplayResize(&width, &height) && width == 840 && height == 640);

    SDL_Rect area{};
    int border_top{}, border_left{}, border_bottom{}, border_right{};
    SDL_GetWindowBordersSize(window, &border_top, &border_left, &border_bottom, &border_right);
    if (SDL_GetDisplayUsableBounds(GetDisplaySettings().screen, &area) == 0 &&
        area.w - border_left - border_right >= 1280 && area.h - border_top - border_bottom >= 960) {
        REQUIRE(resize(640, 480) && Video_ResizeFrame(640, 480));
        SDL_SetModState(KMOD_LCTRL);
        REQUIRE(resize(1080, 820));
        REQUIRE(!Video_PollGameplayResize(nullptr, nullptr));
        // Releasing Ctrl immediately after the drag also settles its last size.
        SDL_SetModState(KMOD_NONE);
        REQUIRE(Video_PumpEvents(false, nullptr));
        const auto display = GetDisplaySettings();
        REQUIRE((display.resolution == Resolution{1280, 960} && display.scale == 2));
        REQUIRE(!Video_PollGameplayResize(nullptr, nullptr));
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2 || !LoadTestOriginalData(argv[1])) return 1;
    const auto window = dk::Video_CreateWindow(nullptr, nullptr, "Linux Ctrl-resize test", 0);
    if (!window) return 1;
    const bool passed = test_resize(window);
    dk::Video_DestroyWindow();
    SDL_Quit();
    return passed ? 0 : 1;
}
