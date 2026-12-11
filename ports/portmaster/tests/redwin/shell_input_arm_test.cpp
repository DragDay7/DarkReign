#include "shell_input.h"

#include "sim/event.h"
#include "ui/igidisp.h"
#include "ui/igievnt.h"
#include "platform/key.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_ui.h"
#include "ui/shell_chunks.h"
#include "ui/shell_redsmk.h"
#include "render/video.h"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace dk::portmaster {
StartupImage::StartupImage(const std::filesystem::path&)
    : storage_(data_end - data_begin), addresses_(data_begin, storage_) {}
} // namespace dk::portmaster

namespace {

using namespace dk;
using namespace dk::portmaster;

constexpr RedwinWord dialog_class = 0x54535430, button_class = 0x4254544E;
constexpr unsigned first = 243, second = 244, movie = 512;
std::array<std::uint8_t, 640 * 480> pixels{};
std::array<unsigned, 16> trace{};
std::size_t used{};
unsigned frame{}, skip_requests{};
constexpr std::uint32_t window_id = 1; // Synthetic window ID; do not open a frontend display.
SDL_JoystickID pad_id;
REDWIN_WINDOW* root;
bool movie_active;
bool scripted_present = true;
RedsmkPortMasterServices movie_services;

void check(bool result, const char* detail) {
    if (result) return;
    std::fprintf(stderr, "Shell input fixture: %s (%s)\n", detail, SDL_GetError());
    std::abort();
}

void push(SDL_Event event) { check(SDL_PushEvent(&event) == 1, "push synthetic SDL event"); }

void pad(std::uint8_t button, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
    event.cbutton.which = pad_id;
    event.cbutton.button = button;
    event.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
    push(event);
}

void press(std::uint8_t button) { pad(button, true); pad(button, false); }

void pointer(int x, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.windowID = window_id;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = 20;
    push(event);
}

void tap(int x) { pointer(x, true); pointer(x, false); }

void key(SDL_Scancode scan, bool down, bool repeat = false) {
    SDL_Event event{};
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.windowID = window_id;
    event.key.keysym.scancode = scan;
    event.key.repeat = repeat;
    push(event);
}

void focus(bool gained) {
    SDL_Event event{};
    event.type = SDL_WINDOWEVENT;
    event.window.windowID = window_id;
    event.window.event = gained ? SDL_WINDOWEVENT_FOCUS_GAINED : SDL_WINDOWEVENT_FOCUS_LOST;
    push(event);
}

void record(unsigned value) { trace.at(used++) = value; }

void mock_movie() {
    // Test the sink at REDSMK's movie boundary. No alternate SDL poll loop.
    check(!movie_active && movie_services.pump_events && movie_services.reset_input, "movie services installed");
    movie_active = true;
    movie_services.reset_input(movie_services.context, false);
    press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    press(SDL_CONTROLLER_BUTTON_A);
    pointer(20, true);
    key(SDL_SCANCODE_ESCAPE, true);
    for (int attempt = 0; attempt < 4 && !skip_requests; ++attempt) {
        check(movie_services.pump_events(movie_services.context, 0), "movie pump can remain active");
    }
    check(skip_requests == 1, "during movie, A requests skip while D-pad is consumed");
    check(trace.at(used - 1) == movie, "movie pointer and keys do not reach the shell");
    PortMouseEvent event{};
    check(Mouse_PeekBufferedEvent(&event) && Key_Pressed(1), "movie owns typed pointer and key queues");
    movie_services.reset_input(movie_services.context, true);
    movie_active = false;
    pointer(20, false);
    tap(60);
    press(SDL_CONTROLLER_BUTTON_B);
}

int dialog(REDWIN_WINDOW* window, unsigned message, RedwinWord a, RedwinWord b, RedwinWord c, RedwinWord d) {
    if (message == 0x30) {
        record(a);
        if (a == movie) mock_movie();
    } else if (message == 0x2C) {
        record(a);
        if (a == 27) window->data = 9;
    }
    return redwinProcDefault(window, message, a, b, c, d);
}

RedwinPortSurface surface(void*) { return {pixels.data(), 640, 640, 480}; }
void clear(void*) {}
void box(void*, const RedwinPortClip*, int, int, int, int, int, bool) {}
void no_blit(void*, const RedwinPortClip*, int, int, RedwinPortBitmap, int, int, int, int, bool) { std::abort(); }
int no_width(void*, const char*, int) { std::abort(); }
int no_height(void*, int) { std::abort(); }
void no_text(void*, int, int, const char*, int, const RedwinPortClip*) { std::abort(); }

void present(void* context) {
    check(context == &pixels, "render context still belongs to the caller");
    if (!scripted_present) return;
    switch (frame++) {
    case 0:
        focus(true);
        // Interleave two mouse taps and keyboard input within one SDL batch.
        tap(20); key(SDL_SCANCODE_X, true); key(SDL_SCANCODE_X, false); tap(60);
        press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT); // Acquire first focus.
        press(SDL_CONTROLLER_BUTTON_A);
        break;
    case 1:
        check(used == 4 && trace[0] == first && trace[1] == 'x' && trace[2] == second && trace[3] == first,
              "SDL batch replays two taps and key in order, and pad A takes native first-button route");
        press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
        press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
        press(SDL_CONTROLLER_BUTTON_A);
        break;
    case 2: {
        PortMouseEvent pending{};
        check(used == 5 && trace[4] == movie && skip_requests == 1 &&
              !Mouse_PeekBufferedEvent(&pending) && !Event_NativeHead() && !Key_Pressed(1),
              "movie exit flushes old raw input and mutes remainder of older shell batch");
        key(SDL_SCANCODE_ESCAPE, true, true); // Held skip key cannot back out of shell.
        key(SDL_SCANCODE_ESCAPE, false);
        pointer(20, true); pointer(700, false); // Release outside the logical viewport.
        pointer(20, true); focus(false); pointer(20, false); focus(true);
        tap(60); // Fresh pointer tap is active after either cancellation.
        break;
    }
    case 3:
        check(used == 6 && trace[5] == second, "viewport and focus cancellation cannot commit, fresh tap can");
        press(SDL_CONTROLLER_BUTTON_B);
        break;
    default: check(false, "dialog did not finish");
    }
}

} // namespace

namespace dk {

bool redsmkSetPortMasterServices(RedsmkPortMasterServices value) noexcept {
    movie_services = value;
    return !movie_active;
}
bool redsmkPlaybackActive() noexcept { return movie_active; }
bool redsmkRequestSkip() noexcept { return movie_active && ++skip_requests > 0; }

// Gameplay receives only quit cancellation, never navigation or camera input.
int gameplay_cancellations = 0;
void IGI_DoHandheldScroll(double, double, double) { std::abort(); }
bool IGI_CycleHandheldPanel(int) { std::abort(); }
void IGI_ToggleHandheldPause() { std::abort(); }
int __fastcall IGI_IsPopupWindowActive() { std::abort(); }
bool IGI_HandheldSliderEditing() { std::abort(); }
bool IGI_HandheldFocusInput(IGI_HandheldFocusAction) { std::abort(); }
void IGI_CancelHandheldFocusInput() { ++gameplay_cancellations; }

namespace mm_instant {
Desktop* DesktopControllerActive() { return nullptr; }
void DesktopControllerCancelInput(Desktop*) { std::abort(); }
bool DesktopControllerInput(Desktop*, DesktopControllerAction) { std::abort(); }
}

namespace mm_instant_ui {
bool controller_widget_edit_active() { std::abort(); }
}

void* chunkLoad(const char*, std::uint32_t, void*) { return nullptr; }
const void* chunkFind(const void*, std::uint32_t) { return nullptr; }
void chunkEnumDirectory(ShellDirectoryCallback, const char*, void*, int) { std::abort(); }
int Video_SetPalette(const void*, int, int) { return 0; }
void Video_StagePalette(const VideoPaletteEntry* palette) { Video_SetPalette(palette, 0, 256); }
void Video_HandleWindowEvent(const SDL_Event&) {}
void Video_ServicePendingPresent() {}
std::optional<video_gl::Point> Video_ClientToLogical(int x, int y) {
    if (x < 0 || x >= 640 || y < 0 || y >= 480) return std::nullopt;
    return video_gl::Point{x, y};
}

} // namespace dk

int main() {
    EnginePlatform engine(".");
    check(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) == 0, "start synthetic SDL fixture");
    const int virtual_pad = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX,
                                                      SDL_CONTROLLER_BUTTON_MAX, 0);
    check(virtual_pad >= 0, "create synthetic controller");
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_IsGameController(i)) {
            pad_id = SDL_JoystickGetDeviceInstanceID(i);
            break;
        }
    }
    const RedwinPortServices rendering{&pixels, nullptr, surface, present, clear, no_blit, box,
                                        no_width, no_height, no_text};
    {
        ShellInputSink sink(window_id, rendering);
        redwinStartup();
        check(redwinClassInit(dialog_class, dialog, 0) == 0, "register native dialog");
        root = redwinInit(dialog_class, nullptr, 0, 0, 0, 640, 480, 0, 0, 0, 0);
        for (unsigned i = 0; const auto action : {first, second, movie}) {
            check(redwinInit(button_class, root, 0, 10 + 40 * i++, 10, 20, 20, action, 0, 0, 0) != nullptr,
                  "register native button");
        }
        SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
        check(redwinDialogRun(root) == 9 && used == 7 && trace[6] == 27, "B takes the stock Escape route");
        redwinSendMsg(root, 2, 0, 0, 0, 0);
        sink.set_route(ShellInputSink::Route::instant_action);
        press(SDL_CONTROLLER_BUTTON_A);
        tap(20);
        check(sink.pump(0) && used == 7, "Instant Action route does not dispatch shell actions");
        PortMouseEvent first_edge{}, second_edge{};
        check(Mouse_GetBufferedEvent(&first_edge) && Mouse_GetBufferedEvent(&second_edge),
              "Instant Action route leaves the native queue for its owner");
        sink.set_route(ShellInputSink::Route::gameplay);
        SDL_Event quit{};
        quit.type = SDL_QUIT;
        push(quit);
        check(!sink.pump(0) && !sink.pump(0), "SDL quit is sticky");
        check(gameplay_cancellations == 1, "SDL quit cancels the gameplay owner once");
        scripted_present = false;
        redwinShutdown();
    }
    SDL_JoystickDetachVirtual(virtual_pad);
    SDL_Quit();
    std::puts("PASS shell SDL sink: ordered native focus/mouse, movie gating, cancellation and quit");
}
