#include "render/video.h"
#include "render/enhanced_visuals.h"
#include "render/video_display.h"
#ifdef DARKREIGN_PORTMASTER
#include "platform/handheld_input.h"
#include "platform/handheld_options.h"
#include "platform/key.h"
#include "platform/video_touch.h"

#include <optional>
#endif
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/error.h"

#include "platform/mouse.h"
#include "platform/sdl_input.h"
#include "platform/sdl_video_options.h"
#include "platform/video_gl.h"

#ifdef _WIN32
#include <Windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

#pragma warning(push, 3)
#include <SDL.h>
#ifdef _WIN32
#include <SDL_syswm.h>
#endif
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <utility>
#include <vector>

namespace dk {
namespace {

// The pinned PE extractor scans this file for literal VAs. Keep the original
// video string inventory stable even though SDL2 no longer uses these strings.
// 0x005C7BB0 0x005C7BDC 0x005C7C00 0x005C7C04 0x005C7C24 0x005C7C50 0x005C7C64
// 0x005C7C84 0x005C7C9C 0x005C7CC0 0x005C7CC8 0x005C7CEC 0x005C7CF4 0x005C7D18 0x005C7D3C
// 0x005C7D44 0x005C7D68 0x005C7D90 0x005C7DA4 0x005C7DC8 0x005C7DF0 0x005C7E0C 0x005C7E30
// 0x005C7E38 0x005C7E5C 0x005C7E80 0x005C7E88 0x005C7EA0 0x005C7EC4 0x005C7ECC 0x005C7EE8
// 0x005C7F0C 0x005C7F14 0x005C7F30 0x005C7F54 0x005C7F5C 0x005C7F70 0x005C7F94 0x005C7F9C
// 0x005C7FB4 0x005C7FD8 0x005C7FE0 0x005C8004 0x005C800C 0x005C8030 0x005C8054 0x005C8080
// 0x005C80A4 0x005C80CC 0x005C80F8 0x005C8120 0x005C813C 0x005C8158 0x005C816C 0x005C8184
// 0x005C81A8 0x005C81B0 0x005C81D4 0x005C81DC 0x005C8200 0x005C822C 0x005C8250 0x005C8254
// 0x005C8278 0x005C82BC 0x005C82E0 0x005C834C 0x005C8370 0x005C83C0 0x005C83E4 0x005C8428
// 0x005C844C 0x005C8498 0x005C84BC 0x005C84FC 0x005C8520 0x005C8564 0x005C8588 0x005C85C8
// 0x005C85EC 0x005C8628 0x005C864C 0x005C86A4 0x005C86C8 0x005C8720 0x005C8744 0x005C8788
// 0x005C87AC 0x005C87E8 0x005C880C 0x005C8830 0x005C8854 0x005C8898 0x005C88BC 0x005C88EC
// 0x005C88FC

int video_error_storage{};
inline auto& video_error() noexcept { return video_error_storage; }
int width_storage{};
inline auto& width() noexcept { return width_storage; }
int height_storage{};
inline auto& height() noexcept { return height_storage; }
int pitch_storage{};
inline auto& pitch() noexcept { return pitch_storage; }
std::uint8_t* pixels_storage{};
inline auto& pixels() noexcept { return pixels_storage; }
int full_screen_storage{};
inline auto& full_screen() noexcept { return full_screen_storage; }
inline auto& brightness() noexcept { return ::dk::tactics_run_options.brightness; }
RECT window_rect_storage{};
inline auto& window_rect() noexcept { return window_rect_storage; }
HWND video_window_storage{};
inline auto& video_window() noexcept { return video_window_storage; }
inline auto& application_window() noexcept { return ::dk::g_game_window; }
int offscreen_locked_storage{};
inline auto& offscreen_locked() noexcept { return offscreen_locked_storage; }
int initialized_storage{};
inline auto& initialized() noexcept { return initialized_storage; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }

constexpr int kUnsupportedModeError = static_cast<int>(0x88760140U);
constexpr int kSmackerPixelFormatRgb565 = 0x235;
constexpr Uint64 kUnsyncedFrameIntervalMs = 16;

#ifdef _WIN32
struct ScaleDrag {
    RECT origin{};
    RECT work{};
    sdl_video::Resolution client{};
    sdl_video::Resolution frame{};
    int preference{};
};
#elif !defined(DARKREIGN_PORTMASTER)
struct ScaleDrag {
    sdl_video::Resolution observed{};
    sdl_video::Resolution origin{};
    sdl_video::Resolution frame{};
    Uint64 last_resize{};
    int preference{};
};
#endif

struct SdlState {
    std::mutex mutex;
    SDL_Window* window = nullptr;
    video_gl::Presenter presenter;
    HWND hwnd = nullptr;
#if defined(_WIN32) || !defined(DARKREIGN_PORTMASTER)
    ScaleDrag scale_drag;
#endif
#ifdef _WIN32
    WNDPROC window_proc = nullptr;
    bool title_drag_active = false;
    POINT title_drag_offset{};
    POINT title_drag_origin{};
    HMONITOR move_monitor = nullptr;
    bool move_pending = false;
    bool title_drag_finished = false;
#endif
    RECT cursor_viewport{};
#ifdef DARKREIGN_PORTMASTER
    std::optional<PadPoint> uncaptured_handheld_pointer;
#endif
    video_gl::Viewport viewport{};
    int drawable_width = 0;
    int drawable_height = 0;
    int client_width = 0;
    int client_height = 0;
    std::atomic<bool> mouse_capture_enabled{true};
    std::atomic<bool> camera_drag_relative_mouse{false};
    std::atomic<std::uint32_t> main_thread_id{0};
    std::atomic<bool> has_window{false};
    bool sdl_video_initialized = false;
    bool app_registered = false;
    bool borderless_fullscreen = false;
    int display_index = -1;
    int preferred_scale = 1;
    sdl_video::ScalingFilter scaling_filter = sdl_video::ScalingFilter::Off;
    sdl_video::DisplaySettings windowed_settings;
    std::atomic<bool> mouse_released{false};
    Uint8 recapture_button = 0;
    int offscreen_depth = 8;
    int frame_width = 0;
    int frame_height = 0;
    int frame_pitch = 0;
    bool dynamic_gameplay_mode = false;
#ifdef DARKREIGN_PORTMASTER
    void (*controller_event)(const SDL_Event&) = nullptr;
#endif
    VideoLiveResizeCallback live_resize_callback = nullptr;
    bool in_live_resize = false;
    bool gameplay_resize_pending = false;
    int pending_gameplay_width = 0;
    int pending_gameplay_height = 0;
    bool present_dirty = false;
    bool first_frame_presented = false;
    bool startup_present_failed = false;
    std::string startup_present_error;
    Uint64 last_present_ticks = 0;

    std::vector<std::uint8_t> offscreen_buffer;
    std::vector<std::uint8_t> back_buffer;
    std::vector<std::uint8_t> primary_buffer;
    std::vector<std::uint32_t> rgba_buffer;
    video_gl::EnhancedOverlay overlay{};
    bool composited_primary = false;
    bool output_indexed = false;
    std::array<std::uint32_t, 256> palette_argb{};
    bool palette_dirty = true;
};

SdlState g_sdl;

#ifdef DARKREIGN_PORTMASTER
SDL_GameController* controller{};
SDL_JoystickID controller_id = -1;
bool controller_subsystem{};
HandheldFocusCallbacks pad_focus;
CameraIntent camera_intent{};
Uint64 previous_controller_ticks{};
VideoTouch touch;
bool stick_owns_pointer{};

void MoveHandheldPointer(PadPoint point) {
    if (Video_UsesRelativeMouseCoordinates()) {
        int x{}, y{};
        unsigned buttons{};
        Mouse_Current(&x, &y, &buttons);
        Mouse_HandleMotion(point.x - x, point.y - y);
    } else if (!Video_MouseCaptureEnabled()) {
        std::lock_guard<std::mutex> lock(g_sdl.mutex);
        g_sdl.uncaptured_handheld_pointer = point;
    } else {
        Mouse_SetPosition(point.x, point.y);
    }
}

void PushOskKey(SDL_Keycode key) {
    if (!g_sdl.window) return;
    SDL_Event event{};
    event.key.type = SDL_KEYDOWN;
    event.key.timestamp = SDL_GetTicks();
    event.key.windowID = SDL_GetWindowID(g_sdl.window);
    event.key.state = SDL_PRESSED;
    event.key.keysym.sym = key;
    event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
    SDL_PushEvent(&event);
    event.key.type = SDL_KEYUP;
    event.key.state = SDL_RELEASED;
    SDL_PushEvent(&event);
}

HandheldInput handheld({
    [](PadPoint point) {
        stick_owns_pointer = true;
        if (pad_focus.pointer) pad_focus.pointer();
        MoveHandheldPointer(point);
    },
    [](bool left, bool down, PadPoint) {
        if (left && touch.active()) return;
        if (down && pad_focus.pointer) pad_focus.pointer();
        int x{}, y{};
        unsigned buttons{};
        Mouse_Current(&x, &y, &buttons);
        Mouse_HandleButton(left, down, SDL_GetTicks(), x, y);
    },
    [](PadAction action) {
        if (Input_TextFocused()) {
            switch (action) {
            case PadAction::up: PushOskKey(SDLK_UP); break;
            case PadAction::down: PushOskKey(SDLK_DOWN); break;
            case PadAction::left: PushOskKey(SDLK_LEFT); break;
            case PadAction::right: PushOskKey(SDLK_RIGHT); break;
            case PadAction::activate: PushOskKey(SDLK_RETURN); break;
            case PadAction::back: PushOskKey(SDLK_ESCAPE); break;
            case PadAction::next_panel: PushOskKey(SDLK_TAB); break;
            case PadAction::previous_panel: PushOskKey(SDLK_LSHIFT); break;
            default: break;
            }
            return;
        }
        if (pad_focus.action) pad_focus.action(action);
        else if (action == PadAction::activate || action == PadAction::back) {
            const auto scan = static_cast<std::uint8_t>(action == PadAction::activate ? 0x1C : 0x01);
            Key_HandleScan(scan, true);
            Key_HandleScan(scan, false);
        }
    },
    [] { return Input_TextFocused() || (pad_focus.repeat && pad_focus.repeat()); },
    [] {
        touch.reset();
        stick_owns_pointer = false;
        Mouse_ResetButtons();
    },
    Input_TextFocused,
    [] { PushOskKey(SDLK_F12); },
    [] { return pad_focus.focus_highlighted_text && pad_focus.focus_highlighted_text(); },
    // Movie and splash loops accept Enter. Without a scene handler, don't
    // carry a held skip button into the next scene as a mouse gesture.
    [] { return !pad_focus.action || (pad_focus.has_focus && pad_focus.has_focus()); },
    [] { return pad_focus.secondary_is_back(); },
});
HandheldController controller_mapping(handheld);

void OpenController(int index) {
    if (controller || !SDL_IsGameController(index)) return;
    controller = SDL_GameControllerOpen(index);
    if (controller) controller_id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller));
}

void CloseController() {
    if (controller) SDL_GameControllerClose(controller);
    controller = nullptr;
    controller_id = -1;
    controller_mapping.reset();
    camera_intent = {};
}

void HandleController(const SDL_Event& event) {
    if (event.type == SDL_CONTROLLERDEVICEADDED) {
        OpenController(event.cdevice.which);
    } else if (event.type == SDL_CONTROLLERDEVICEREMOVED && event.cdevice.which == controller_id) {
        CloseController();
        for (int i = 0; i < SDL_NumJoysticks() && !controller; ++i) OpenController(i);
    } else if (event.type == SDL_CONTROLLERDEVICEREMAPPED && event.cdevice.which == controller_id) {
        controller_mapping.reset();
    } else if (controller && event.type == SDL_CONTROLLERAXISMOTION && event.caxis.which == controller_id) {
        const auto axis = [](SDL_GameControllerAxis which) { return SDL_GameControllerGetAxis(controller, which); };
        switch (event.caxis.axis) {
        case SDL_CONTROLLER_AXIS_LEFTX: case SDL_CONTROLLER_AXIS_LEFTY:
            handheld.axis(false, axis(SDL_CONTROLLER_AXIS_LEFTX), axis(SDL_CONTROLLER_AXIS_LEFTY)); break;
        case SDL_CONTROLLER_AXIS_RIGHTX: case SDL_CONTROLLER_AXIS_RIGHTY:
            handheld.axis(true, axis(SDL_CONTROLLER_AXIS_RIGHTX), axis(SDL_CONTROLLER_AXIS_RIGHTY)); break;
        case SDL_CONTROLLER_AXIS_TRIGGERLEFT: case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:
            // SDL reports both analog triggers and buttons mapped as triggers as axis events.
            controller_mapping.trigger(event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT, event.caxis.value,
                                       HandheldOptionEnabled(HandheldOption::swap_shoulders));
            break;
        default: break;
        }
    } else if (controller && (event.type == SDL_CONTROLLERBUTTONDOWN || event.type == SDL_CONTROLLERBUTTONUP) &&
               event.cbutton.which == controller_id) {
        constexpr SDL_GameControllerButton buttons[]{
            SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_DPAD_UP,
            SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
            SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
            SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START,
            SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
        };
        static_assert(std::size(buttons) == static_cast<unsigned>(PadButton::count));
        for (unsigned i = 0; i < std::size(buttons); ++i) {
            if (event.cbutton.button == buttons[i]) {
                controller_mapping.button(static_cast<PadButton>(i), event.type == SDL_CONTROLLERBUTTONDOWN,
                                          HandheldOptionEnabled(HandheldOption::swap_shoulders),
                                          HandheldOptionEnabled(HandheldOption::swap_face_buttons));
                break;
            }
        }
    }
}

void AdvanceController() {
    const auto now = SDL_GetTicks64();
    const double seconds = previous_controller_ticks ? (now - previous_controller_ticks) / 1000.0 : 0.0;
    previous_controller_ticks = now;
    if (!controller || touch.active()) return;
    handheld.set_bounds(std::max(640, width()), std::max(480, height()));
    int x{}, y{};
    unsigned buttons{};
    Mouse_Current(&x, &y, &buttons);
    handheld.synchronize_position({x, y});
    camera_intent = handheld.advance(seconds, true);
}
#endif

struct LiveResizeGuard {
    LiveResizeGuard() { g_sdl.in_live_resize = true; }
    ~LiveResizeGuard() { g_sdl.in_live_resize = was_active; }

    const bool was_active = g_sdl.in_live_resize;
};

std::uint32_t current_video_thread() noexcept {
#ifdef _WIN32
    return GetCurrentThreadId();
#else
    return static_cast<std::uint32_t>(SDL_ThreadID());
#endif
}

#ifndef _WIN32
int MulDiv(int value, int numerator, int denominator) {
    if (!denominator) return -1;
    const auto product = static_cast<std::int64_t>(value) * numerator;
    const auto divisor = static_cast<std::int64_t>(denominator);
    const auto half = (divisor < 0 ? -divisor : divisor) / 2;
    const auto result = (product + (product < 0 ? -half : half)) / divisor;
    if (result < std::numeric_limits<int>::min() || result > std::numeric_limits<int>::max()) return -1;
    return static_cast<int>(result);
}
#endif

bool cursor_position(POINT* point) {
#ifdef _WIN32
    return GetCursorPos(point) != FALSE;
#else
    SDL_GetMouseState(&point->x, &point->y);
    return g_sdl.window != nullptr;
#endif
}

bool to_client(POINT* point) {
#ifdef _WIN32
    return ScreenToClient(g_sdl.hwnd, point) != FALSE;
#else
    (void)point; // SDL's pointer is already window-local.
    return g_sdl.window != nullptr;
#endif
}

bool to_desktop(POINT* point) {
#ifdef _WIN32
    return ClientToScreen(g_sdl.hwnd, point) != FALSE;
#else
    (void)point; // Keep cursor positions window-local for SDL_WarpMouseInWindow.
    return g_sdl.window != nullptr;
#endif
}

bool client_rect(RECT* client) {
#ifdef _WIN32
    return GetClientRect(g_sdl.hwnd, client) != FALSE;
#else
    if (!g_sdl.window) return false;
    *client = {};
    SDL_GetWindowSize(g_sdl.window, &client->right, &client->bottom);
    return true;
#endif
}

void warp_cursor(int x, int y) {
#ifdef _WIN32
    SetCursorPos(x, y);
#else
    SDL_WarpMouseInWindow(g_sdl.window, x, y);
#endif
}

bool is_main_thread() noexcept {
    const auto owner = g_sdl.main_thread_id.load(std::memory_order_acquire);
    return owner != 0 && owner == current_video_thread();
}

bool pointer_inside_client() {
    POINT point{};
    RECT client{};
#ifdef _WIN32
    return GetCursorPos(&point) && ScreenToClient(g_sdl.hwnd, &point) &&
           GetClientRect(g_sdl.hwnd, &client) && PtInRect(&client, point);
#else
    return cursor_position(&point) && to_client(&point) && client_rect(&client) &&
           point.x >= client.left && point.x < client.right &&
           point.y >= client.top && point.y < client.bottom;
#endif
}

void update_cursor_visibility(bool focused) {
    const bool show_system_cursor = Video_MouseReleased() || (!focused && !Video_MouseCaptureEnabled());
    SDL_ShowCursor(show_system_cursor ? SDL_ENABLE : SDL_DISABLE);
}

sdl_video::Resolution gameplay_frame_size_for_drawable(int drawable_w, int drawable_h) noexcept {
    return sdl_video::GameplayFrameSize({drawable_w, drawable_h}, g_sdl.preferred_scale);
}

bool update_window_rect_locked() {
    if (!g_sdl.window || (SDL_GetWindowFlags(g_sdl.window) & SDL_WINDOW_MINIMIZED)) return false;

    int drawable_w{}, drawable_h{};
    SDL_GL_GetDrawableSize(g_sdl.window, &drawable_w, &drawable_h);
    RECT client{};
    if (drawable_w <= 0 || drawable_h <= 0 || !client_rect(&client) ||
        client.right <= 0 || client.bottom <= 0) return false;

    const int frame_w = g_sdl.frame_width > 0 ? g_sdl.frame_width : 640;
    const int frame_h = g_sdl.frame_height > 0 ? g_sdl.frame_height : 480;
#ifdef DARKREIGN_PORTMASTER
    const auto viewport = g_sdl.dynamic_gameplay_mode
        ? video_gl::Viewport{0, 0, drawable_w, drawable_h}
        : video_gl::FitViewport(frame_w, frame_h, drawable_w, drawable_h);
#else
    const auto viewport = video_gl::FitViewport(frame_w, frame_h, drawable_w, drawable_h);
#endif
    if (!viewport.w || !viewport.h) return false;
    if (g_sdl.drawable_width != drawable_w || g_sdl.drawable_height != drawable_h) {
        if (g_sdl.presenter.HasFrame()) g_sdl.present_dirty = true;
    }
    g_sdl.drawable_width = drawable_w;
    g_sdl.drawable_height = drawable_h;
    g_sdl.client_width = client.right;
    g_sdl.client_height = client.bottom;
    g_sdl.viewport = viewport;

    if (!Video_MouseCaptureEnabled()) {
        // The uncaptured desktop cursor is projected onto the game frame.
        const auto map = [&](int x, int y) {
            return video_gl::LogicalToClient(viewport, x, y, frame_w, frame_h,
                                             drawable_w, drawable_h, client.right, client.bottom);
        };
        const auto start = map(0, 0);
        const auto end = map(frame_w, frame_h);
        POINT first{start.x, start.y}, last{end.x, end.y};
        if (to_desktop(&first) && to_desktop(&last)) {
            g_sdl.cursor_viewport = {first.x, first.y, last.x, last.y};
        }
    } else if (full_screen()) {
        window_rect() = {0, 0, frame_w, frame_h};
    } else {
        POINT first{0, 0}, last{client.right, client.bottom};
        if (to_desktop(&first) && to_desktop(&last)) {
            window_rect() = {first.x, first.y, last.x, last.y};
        }
    }
    return true;
}

#ifdef DARKREIGN_PORTMASTER
void HandleTouch(const SDL_TouchFingerEvent& event) {
    if (Video_MouseReleased()) return;
    int frame_w{}, frame_h{};
    touch.handle(event, [] { return !Input_TextFocused() && Video_WindowHasFocus(); },
        [&](float x, float y) -> std::optional<PadPoint> {
            std::lock_guard<std::mutex> lock(g_sdl.mutex);
            if (!update_window_rect_locked()) return std::nullopt;
            frame_w = g_sdl.frame_width;
            frame_h = g_sdl.frame_height;
            const auto point = video_gl::TouchToLogical(g_sdl.viewport, x, y, frame_w, frame_h,
                                                        g_sdl.drawable_width, g_sdl.drawable_height);
            if (!point) return std::nullopt;
            return PadPoint{point->x, point->y};
        },
        [&](PadPoint point, bool down) {
            if (down) {
                camera_intent = {};
                Handheld_PointerTakeover();
            }
            handheld.set_bounds(frame_w, frame_h);
            handheld.synchronize_position(point);
            MoveHandheldPointer(point);
        },
        [](bool down, Uint32 timestamp, PadPoint point) {
            Mouse_HandleButton(true, down, timestamp, point.x, point.y);
        });
}
#endif

// Both callers hold g_sdl.mutex.
void recapture_mouse() {
    g_sdl.recapture_button = 0;
    if (!Video_MouseReleased()) return;

    // Sample the desktop pointer before relative mode can move it.
    POINT point{};
    const bool have_position = g_sdl.presenter.HasFrame() && update_window_rect_locked() &&
                               cursor_position(&point) && to_client(&point);
    if (have_position) {
        const auto& viewport = g_sdl.viewport;
        const int dx = MulDiv(point.x, g_sdl.drawable_width, g_sdl.client_width) - viewport.x;
        const int dy = MulDiv(point.y, g_sdl.drawable_height, g_sdl.client_height) -
                       (g_sdl.drawable_height - viewport.y - viewport.h);
        point.x = std::clamp(MulDiv(dx, g_sdl.frame_width, viewport.w), 0, g_sdl.frame_width - 1);
        point.y = std::clamp(MulDiv(dy, g_sdl.frame_height, viewport.h), 0, g_sdl.frame_height - 1);
    }

    g_sdl.mouse_released.store(false, std::memory_order_relaxed);
    update_cursor_visibility(Video_WindowHasFocus());
    if (Video_WindowHasFocus()) Mouse_Acquire();
    if (have_position) Mouse_SetPosition(point.x, point.y);
    standalone_startup_stage("SDL2 mouse recaptured");
}

BOOL WINAPI get_uncaptured_cursor_position(POINT* point) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
#ifdef DARKREIGN_PORTMASTER
    if (const auto& pointer = g_sdl.uncaptured_handheld_pointer) {
        *point = {pointer->x, pointer->y};
        return TRUE;
    }
#endif
    if (!cursor_position(point)) return FALSE;
    const auto& viewport = g_sdl.cursor_viewport;
    if (g_sdl.frame_width > 0 && g_sdl.frame_height > 0 &&
        viewport.right > viewport.left && viewport.bottom > viewport.top) {
        point->x = MulDiv(point->x - viewport.left, g_sdl.frame_width, viewport.right - viewport.left);
        point->y = MulDiv(point->y - viewport.top, g_sdl.frame_height, viewport.bottom - viewport.top);
    }
    return TRUE;
}

using sdl_video::ScalingFilter;

bool linear_filter(ScalingFilter filter) noexcept {
    return filter == ScalingFilter::Off && sdl_video::GetConfig().linear_filter;
}

bool use_gpu_indexed_locked(ScalingFilter filter) noexcept {
#ifdef _WIN32
    (void)filter;
    return false;
#else
    return g_sdl.offscreen_depth == 8 && !linear_filter(filter);
#endif
}

bool use_gpu_indexed_locked() noexcept { return use_gpu_indexed_locked(g_sdl.scaling_filter); }

bool allocate_output_texture(int w, int h, ScalingFilter filter, std::string& error, bool force_argb = false) {
    const bool indexed = !force_argb && use_gpu_indexed_locked(filter);
    const auto format = indexed ? video_gl::FrameFormat::Indexed8 : video_gl::FrameFormat::Rgba;
    if (!g_sdl.presenter.AllocateFrame(w, h, linear_filter(filter), error, format)) return false;
    g_sdl.output_indexed = indexed;
    g_sdl.palette_dirty = true;
    return true;
}

bool present_locked(bool pace_flip, std::string* error = nullptr) {
    const bool indexed = use_gpu_indexed_locked() && !g_sdl.composited_primary;
    if (!g_sdl.presenter.HasFrame() ||
        (indexed ? g_sdl.primary_buffer.empty() : g_sdl.rgba_buffer.empty())) return false;
    if (!g_sdl.startup_present_error.empty()) return false;
    g_sdl.present_dirty = true;
    // Cursor workers only publish CPU pixels. A minimized window keeps the
    // pending frame and the last valid cursor transform until it is restored.
    if (!is_main_thread() || !update_window_rect_locked()) return true;
    if (pace_flip && g_sdl.presenter.SwapInterval() == 0) {
        const Uint64 now = SDL_GetTicks64();
        if (g_sdl.last_present_ticks != 0 && now - g_sdl.last_present_ticks < kUnsyncedFrameIntervalMs) {
            SDL_Delay(static_cast<Uint32>(kUnsyncedFrameIntervalMs - (now - g_sdl.last_present_ticks)));
        }
    }
    auto* detail = error;
    if (!detail && !g_sdl.first_frame_presented) detail = &g_sdl.startup_present_error;
    if (indexed != g_sdl.output_indexed) {
        std::string texture_error;
        if (!allocate_output_texture(g_sdl.frame_width, g_sdl.frame_height, g_sdl.scaling_filter, texture_error,
                                     g_sdl.composited_primary)) {
            if (detail) *detail = texture_error;
            SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "%s", texture_error.c_str());
            return false;
        }
    }
    video_gl::WorldShake shake{};
    if (!::dk::enhanced_visuals) {
        g_sdl.overlay = {};
    } else if (g_sdl.overlay.gameplay && g_sdl.overlay.mask) {
        const auto offset = atmosphere::presentation_shake();
        shake = {g_sdl.viewport, g_sdl.drawable_height, offset.x, offset.y};
    }
    if (g_sdl.overlay.mask) {
        std::string overlay_error;
        if (!g_sdl.presenter.PrepareOverlay(g_sdl.overlay, overlay_error, shake.active())) {
            if (detail) *detail = overlay_error;
            return false;
        }
    }
    const video_gl::FrameEffects effects{g_sdl.overlay.mask ? &g_sdl.overlay : nullptr, shake};
    const bool drawn = indexed
        ? g_sdl.presenter.DrawIndexed(g_sdl.primary_buffer.data(), g_sdl.palette_argb.data(),
                                      g_sdl.palette_dirty, g_sdl.viewport, g_sdl.drawable_height, detail, effects)
        : g_sdl.presenter.Draw(g_sdl.rgba_buffer.data(), g_sdl.viewport, g_sdl.drawable_height, detail, effects);
    if (indexed && drawn) g_sdl.palette_dirty = false;
    if (drawn && g_sdl.overlay.mask) g_sdl.presenter.DrawOverlay(g_sdl.overlay, shake);
    if (!drawn || !g_sdl.presenter.Swap(detail)) {
        if (detail == &g_sdl.startup_present_error) g_sdl.startup_present_failed = true;
        return false;
    }
    g_sdl.first_frame_presented = true;
    g_sdl.present_dirty = false;
    g_sdl.last_present_ticks = SDL_GetTicks64();
    return true;
}

using sdl_video::DisplayMode;
using sdl_video::DisplaySettings;
using sdl_video::Resolution;

DisplayMode window_mode() {
    const auto flags = SDL_GetWindowFlags(g_sdl.window);
    if (flags & SDL_WINDOW_FULLSCREEN) return DisplayMode::Fullscreen;
    return (flags & SDL_WINDOW_BORDERLESS) ? DisplayMode::Borderless : DisplayMode::Windowed;
}

int window_display() {
    return std::max(0, SDL_GetWindowDisplayIndex(g_sdl.window));
}

SDL_Rect client_area(int screen, DisplayMode mode) {
    SDL_Rect area{};
    if (mode == DisplayMode::Fullscreen || SDL_GetDisplayUsableBounds(screen, &area) != 0) {
        if (SDL_GetDisplayBounds(screen, &area) != 0) return {};
    }
    if (mode == DisplayMode::Windowed && g_sdl.window && window_mode() == DisplayMode::Windowed) {
        int top{}, left{}, bottom{}, right{};
        if (SDL_GetWindowBordersSize(g_sdl.window, &top, &left, &bottom, &right) == 0) {
            area.x += left;
            area.y += top;
            area.w -= left + right;
            area.h -= top + bottom;
        }
    }
    return area;
}

DisplaySettings current_display_settings() {
    DisplaySettings result;
    SDL_GetWindowSize(g_sdl.window, &result.resolution.width, &result.resolution.height);
    result.screen = window_display();
    result.mode = window_mode();
    result.scale = g_sdl.preferred_scale;
    result.filter = g_sdl.scaling_filter;
    return result;
}

void fit_window_to_display(bool contain_position, bool center_position = false) {
    const auto actual = current_display_settings();
    const auto area = client_area(actual.screen, actual.mode);
    if (area.w <= 0 || area.h <= 0) return;
    const bool screen_changed = actual.screen != g_sdl.display_index;
    g_sdl.display_index = actual.screen;
    const Resolution limit{area.w, area.h};
    auto fitted = sdl_video::FitResolution(actual.resolution, limit);
    if (actual.mode != DisplayMode::Fullscreen &&
        !(SDL_GetWindowFlags(g_sdl.window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED))) {
        int min_width{}, min_height{};
        SDL_GetWindowMinimumSize(g_sdl.window, &min_width, &min_height);
        const Resolution minimum{std::min(640, area.w), std::min(480, area.h)};
        if (minimum != Resolution{min_width, min_height})
            SDL_SetWindowMinimumSize(g_sdl.window, minimum.width, minimum.height);
        fitted.width = std::max(fitted.width, minimum.width);
        fitted.height = std::max(fitted.height, minimum.height);
        if (fitted != actual.resolution)
            SDL_SetWindowSize(g_sdl.window, fitted.width, fitted.height);
        if (center_position || contain_position || screen_changed || fitted != actual.resolution) {
            sdl_video::Position position{};
            SDL_GetWindowPosition(g_sdl.window, &position.x, &position.y);
            const auto inside = center_position
                ? sdl_video::CenterPosition({area.x, area.y}, limit, fitted)
                : sdl_video::FitPosition(position, {area.x, area.y}, limit, fitted);
            if (inside != position) SDL_SetWindowPosition(g_sdl.window, inside.x, inside.y);
        }
    }
}

void queue_gameplay_resize() {
    if (!g_sdl.dynamic_gameplay_mode) return;
    int dw{}, dh{};
    SDL_GL_GetDrawableSize(g_sdl.window, &dw, &dh);
    const auto [target_w, target_h] = gameplay_frame_size_for_drawable(dw, dh);
    g_sdl.pending_gameplay_width = target_w;
    g_sdl.pending_gameplay_height = target_h;
    g_sdl.gameplay_resize_pending = target_w != g_sdl.frame_width || target_h != g_sdl.frame_height;
}

#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
Resolution client_size() {
    Resolution size;
    SDL_GetWindowSize(g_sdl.window, &size.width, &size.height);
    return size;
}

void reset_scale_drag() {
    g_sdl.scale_drag = {.observed = client_size()};
}

// SDL2 notifies us after the compositor resizes the window. Keep the logical
// frame frozen while the pointer is moving, then request one snapped size.
bool settle_scale_drag(bool resized, bool resize_ctrl, bool ctrl_down, bool cancel) {
    constexpr Uint64 quiet_ms = 80;
    auto& drag = g_sdl.scale_drag;
    const auto flags = SDL_GetWindowFlags(g_sdl.window);
    if (cancel || !(flags & SDL_WINDOW_RESIZABLE) ||
        (flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) {
        reset_scale_drag();
        return false;
    }

    const auto now = SDL_GetTicks64();
    const auto size = client_size();
    if (resized && size != drag.observed) {
        const auto previous = std::exchange(drag.observed, size);
        if (!resize_ctrl || previous.width <= 0 || previous.height <= 0) {
            reset_scale_drag();
            return false;
        }
        if (!drag.frame.width) {
            drag.origin = previous;
            drag.frame = g_sdl.dynamic_gameplay_mode
                ? Resolution{g_sdl.frame_width, g_sdl.frame_height} : Resolution{640, 480};
            drag.preference = g_sdl.preferred_scale;
        }
        drag.last_resize = now;
    }

    if (!drag.frame.width) return false;
    if (ctrl_down && now - drag.last_resize < quiet_ms) return true;

    const auto area = client_area(window_display(), DisplayMode::Windowed);
    const int zoom = sdl_video::WindowZoomStep(drag.frame, drag.origin, size, {area.w, area.h});
    if (zoom) {
        const Resolution snapped{drag.frame.width * zoom, drag.frame.height * zoom};
        if (snapped != size) SDL_SetWindowSize(g_sdl.window, snapped.width, snapped.height);
        if (client_size() == snapped)
            g_sdl.preferred_scale = snapped == drag.origin ? drag.preference : zoom;
    }
    reset_scale_drag();
    return false;
}
#endif

#ifdef _WIN32
void finish_title_drag(HWND window) {
    g_sdl.title_drag_active = false;
    g_sdl.title_drag_finished = true;
    g_sdl.move_monitor = nullptr;
    if (GetCapture() == window) ReleaseCapture();
    if (g_sdl.move_pending) {
        g_sdl.move_pending = false;
        // SDL reads the actual rectangle; the flags avoid a duplicate WM_MOVE.
        WINDOWPOS position{window, nullptr, 0, 0, 0, 0,
                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE};
        CallWindowProcW(g_sdl.window_proc, window, WM_WINDOWPOSCHANGED, 0,
                        reinterpret_cast<LPARAM>(&position));
        standalone_startup_stage("SDL2 title-bar move synchronized");
    }
}

void move_title_bar_window(HWND window, LONG x, LONG y) {
    SetWindowPos(window, nullptr, x, y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
}

bool snap_scale_drag(HWND window, WPARAM edge, RECT& proposed) {
    auto& drag = g_sdl.scale_drag;
    if (!drag.frame.width) {
        MONITORINFO monitor{sizeof(MONITORINFO)};
        RECT client{};
        if (window_mode() != DisplayMode::Windowed || IsZoomed(window) ||
            !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) ||
            !GetWindowRect(window, &drag.origin) || !GetClientRect(window, &client)) return false;
        drag.work = monitor.rcWork;
        drag.client = {client.right, client.bottom};
        drag.preference = g_sdl.preferred_scale;
        // Freeze the logical view for the entire drag, including nonstandard gameplay sizes.
        drag.frame = g_sdl.dynamic_gameplay_mode
            ? gameplay_frame_size_for_drawable(client.right, client.bottom) : Resolution{640, 480};
    }

    const auto& start = drag.origin;
    const auto& work = drag.work;
    const int border_w = start.right - start.left - drag.client.width;
    const int border_h = start.bottom - start.top - drag.client.height;
    const auto [fw, fh] = drag.frame;
    const bool left = edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT;
    const bool right = edge == WMSZ_RIGHT || edge == WMSZ_TOPRIGHT || edge == WMSZ_BOTTOMRIGHT;
    const bool top = edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT;
    const bool bottom = edge == WMSZ_BOTTOM || edge == WMSZ_BOTTOMLEFT || edge == WMSZ_BOTTOMRIGHT;
    const int w = proposed.right - proposed.left - border_w;
    const int h = proposed.bottom - proposed.top - border_h;
    const int zoom = sdl_video::WindowZoomStep(drag.frame, drag.client, {w, h},
        {static_cast<int>(work.right - work.left - border_w), static_cast<int>(work.bottom - work.top - border_h)},
        left || right, top || bottom);
    if (!zoom) return false;
    const int width = fw * zoom + border_w;
    const int height = fh * zoom + border_h;
    // Anchor the opposite edge or corner, shifting only as needed to clear the taskbar.
    const LONG x = left ? start.right - width : right ? start.left : start.left + (start.right - start.left - width) / 2;
    const LONG y = top ? start.bottom - height : bottom ? start.top : start.top + (start.bottom - start.top - height) / 2;
    proposed.left = std::clamp(x, work.left, work.right - width);
    proposed.top = std::clamp(y, work.top, work.bottom - height);
    proposed.right = proposed.left + width;
    proposed.bottom = proposed.top + height;
    return true;
}

LRESULT CALLBACK video_window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_ENTERSIZEMOVE:
    case WM_EXITSIZEMOVE:
        g_sdl.scale_drag = {};
        break;
    case WM_SIZING:
        if (GetKeyState(VK_CONTROL) < 0 && snap_scale_drag(window, wparam, *reinterpret_cast<RECT*>(lparam)))
            return TRUE;
        g_sdl.scale_drag = {};
        break;
    case WM_SIZE: {
        const LRESULT result = CallWindowProcW(g_sdl.window_proc, window, message, wparam, lparam);
        const auto& drag = g_sdl.scale_drag;
        if (drag.frame.width && wparam == SIZE_RESTORED && !g_sdl.in_live_resize) {
            // Commit only a size Windows actually applied. Escape restores the original preference.
            const Resolution size{LOWORD(lparam), HIWORD(lparam)};
            const int zoom = size.width / drag.frame.width;
            if (size == drag.client) g_sdl.preferred_scale = drag.preference;
            else if (zoom >= 1 && zoom <= sdl_video::max_scale &&
                     size == Resolution{drag.frame.width * zoom, drag.frame.height * zoom})
                g_sdl.preferred_scale = zoom;
            // The logical frame is unchanged, so the usual resize callback won't redraw it.
            const LiveResizeGuard guard;
            std::lock_guard<std::mutex> lock(g_sdl.mutex);
            present_locked(false);
        }
        if (wparam != SIZE_MINIMIZED && g_sdl.dynamic_gameplay_mode &&
            g_sdl.live_resize_callback && !g_sdl.in_live_resize) {
            int dw{}, dh{};
            SDL_GL_GetDrawableSize(g_sdl.window, &dw, &dh);
            const auto [target_w, target_h] = gameplay_frame_size_for_drawable(dw, dh);
            if (target_w != g_sdl.frame_width || target_h != g_sdl.frame_height) {
                const LiveResizeGuard guard;
                g_sdl.live_resize_callback(target_w, target_h);
                std::lock_guard<std::mutex> lock(g_sdl.mutex);
                if (target_w == g_sdl.frame_width && target_h == g_sdl.frame_height)
                    g_sdl.gameplay_resize_pending = false;
            }
        }
        return result;
    }
    case WM_NCLBUTTONDOWN:
        if (wparam == HTCAPTION && Video_MouseReleased() && !IsZoomed(window)) {
            POINT cursor{};
            RECT bounds{};
            if (!GetCursorPos(&cursor) || !GetWindowRect(window, &bounds)) break;
            SetCapture(window);
            if (GetCapture() != window) break;

            // The default title-bar handler enters a throttled Win32 move
            // loop. Process pointer messages directly while the game is paused.
            g_sdl.title_drag_offset = {cursor.x - bounds.left, cursor.y - bounds.top};
            g_sdl.title_drag_origin = {bounds.left, bounds.top};
            g_sdl.move_monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
            g_sdl.title_drag_active = true;
            MSG msg{};
            BOOL status = 1;
            while (g_sdl.title_drag_active && (status = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (g_sdl.title_drag_active) finish_title_drag(window);
            if (status == 0) PostQuitMessage(static_cast<int>(msg.wParam));
            return 0;
        }
        break;
    case WM_MOUSEMOVE:
        if (g_sdl.title_drag_active) {
            POINT cursor{};
            if (GetCursorPos(&cursor)) {
                move_title_bar_window(window, cursor.x - g_sdl.title_drag_offset.x,
                                      cursor.y - g_sdl.title_drag_offset.y);
            }
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (g_sdl.title_drag_active) {
            finish_title_drag(window);
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (g_sdl.title_drag_active && wparam == VK_ESCAPE) {
            move_title_bar_window(window, g_sdl.title_drag_origin.x, g_sdl.title_drag_origin.y);
            finish_title_drag(window);
            return 0;
        }
        break;
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED:
    case WM_CLOSE:
        if (g_sdl.title_drag_active) finish_title_drag(window);
        break;
    case WM_WINDOWPOSCHANGED:
        if (g_sdl.title_drag_active) {
            const auto& position = *reinterpret_cast<const WINDOWPOS*>(lparam);
            constexpr UINT not_move_only = SWP_NOMOVE | SWP_SHOWWINDOW | SWP_HIDEWINDOW | SWP_FRAMECHANGED;
            if ((position.flags & (SWP_NOSIZE | SWP_NOZORDER)) == (SWP_NOSIZE | SWP_NOZORDER) &&
                !(position.flags & not_move_only) &&
                MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) == g_sdl.move_monitor) {
                // The compositor can move the existing frame. SDL otherwise
                // runs clip/display bookkeeping and invalidates it per sample.
                g_sdl.move_pending = true;
                return DefWindowProcW(window, message, wparam, lparam);
            }
            g_sdl.move_pending = false; // SDL reads the current geometry below.
            g_sdl.move_monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
        }
        break;
    }
    return CallWindowProcW(g_sdl.window_proc, window, message, wparam, lparam);
}
#endif

void convert_primary_to_rgba_locked() {
    if (use_gpu_indexed_locked() || g_sdl.rgba_buffer.empty() || g_sdl.primary_buffer.empty()) return;
    if (g_sdl.offscreen_depth == 8) {
        Video_ConvertIndexedToArgb(g_sdl.rgba_buffer.data(), g_sdl.primary_buffer.data(),
                                   g_sdl.frame_width, g_sdl.frame_height, g_sdl.frame_pitch,
                                   g_sdl.palette_argb.data());
    } else if (g_sdl.offscreen_depth == 16) {
        for (int y = 0; y < g_sdl.frame_height; ++y) {
            const auto* src_row = reinterpret_cast<const std::uint16_t*>(
                g_sdl.primary_buffer.data() + static_cast<std::size_t>(y) * g_sdl.frame_pitch);
            auto* dst_row = g_sdl.rgba_buffer.data() + static_cast<std::size_t>(y) * g_sdl.frame_width;
            for (int x = 0; x < g_sdl.frame_width; ++x) {
                const std::uint32_t p = src_row[x];
                const std::uint32_t r5 = (p >> 11) & 0x1FU;
                const std::uint32_t g6 = (p >> 5) & 0x3FU;
                const std::uint32_t b5 = p & 0x1FU;
                const std::uint32_t r8 = (r5 << 3) | (r5 >> 2);
                const std::uint32_t g8 = (g6 << 2) | (g6 >> 4);
                const std::uint32_t b8 = (b5 << 3) | (b5 >> 2);
                dst_row[x] = 0xFF000000U | (r8 << 16) | (g8 << 8) | b8;
            }
        }
    }
}

bool set_scaling_filter_locked(ScalingFilter filter, std::string& error) {
    const auto previous = g_sdl.scaling_filter;
    if (filter == previous) return true;
    const auto restore_previous = [&] {
        std::string ignored;
        g_sdl.presenter.SetScalingFilter(previous, ignored);
        return false;
    };
    if (!g_sdl.presenter.SetScalingFilter(filter, error)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "%s unavailable; using OFF: %s", sdl_video::ScalingFilterName(filter), error.c_str());
        filter = ScalingFilter::Off;
        std::string ignored;
        if (!g_sdl.presenter.SetScalingFilter(filter, ignored)) return restore_previous();
    }
    const bool indexed = use_gpu_indexed_locked(filter);
    if (g_sdl.presenter.HasFrame() &&
        (indexed != use_gpu_indexed_locked(previous) || linear_filter(filter) != linear_filter(previous))) {
        std::vector<std::uint32_t> rgba;
        if (!indexed && g_sdl.rgba_buffer.empty()) {
            try {
                rgba.resize(static_cast<std::size_t>(g_sdl.frame_width) * g_sdl.frame_height);
            } catch (const std::bad_alloc&) {
                error = "Could not allocate the RGBA frame buffer";
                return restore_previous();
            }
        }
        if (!allocate_output_texture(g_sdl.frame_width, g_sdl.frame_height, filter, error, g_sdl.composited_primary)) {
            return restore_previous();
        }
        if (!rgba.empty() || (indexed && !g_sdl.composited_primary)) g_sdl.rgba_buffer.swap(rgba);
    }
    g_sdl.scaling_filter = filter;
    if (!g_sdl.composited_primary) convert_primary_to_rgba_locked();
    return true;
}

void rebuild_palette_lut_locked(int first, int count) {
    const int level = brightness() > 0 ? static_cast<int>(brightness()) : 5;
    const int begin = std::clamp(first, 0, 256);
    const int end = std::clamp(first + count, begin, 256);
    for (int i = begin; i < end; ++i) {
        const auto& c = saved_video_palette[i];
        g_sdl.palette_argb[i] = Video_PackPaletteEntry(c.red, c.green, c.blue, level);
    }
    g_sdl.palette_dirty = true;
}

void present_palette_locked() {
    // A palette change also recolors the frame that is already on screen.
    if (initialized() && g_sdl.offscreen_depth == 8 && !g_sdl.primary_buffer.empty()) {
        // A palette update gets the new colors on the next gameplay flip; keep
        // the current composited frame intact rather than showing raw terrain.
        if (!g_sdl.composited_primary) convert_primary_to_rgba_locked();
        present_locked(false);
    }
}

void report_video_failure(HWND window, const std::string& detail) {
#ifdef _WIN32
    const auto message = "Desktop OpenGL 2.1 or later is required. Video startup failed during " + detail;
    standalone_startup_stage(message.c_str());
    MessageBoxA(window, message.c_str(), "Dark Reign - Video Error", MB_OK | MB_ICONERROR);
#else
    (void)window;
    standalone_startup_stage(detail.c_str());
    std::fprintf(stderr, "Dark Reign - Video Error: %s\n", detail.c_str());
#endif
}

void release_frame_locked() {
    if (is_main_thread()) visuals::discard_frame();
    g_sdl.presenter.ReleaseFrame();
    g_sdl.offscreen_buffer.clear();
    g_sdl.back_buffer.clear();
    g_sdl.primary_buffer.clear();
    g_sdl.rgba_buffer.clear();
    g_sdl.overlay = {};
    g_sdl.composited_primary = false;
    g_sdl.output_indexed = false;
    g_sdl.palette_dirty = true;
    g_sdl.frame_width = g_sdl.frame_height = g_sdl.frame_pitch = 0;
    g_sdl.dynamic_gameplay_mode = false;
    g_sdl.live_resize_callback = nullptr;
    g_sdl.gameplay_resize_pending = false;
    g_sdl.present_dirty = false;
    g_sdl.last_present_ticks = 0;
    g_sdl.first_frame_presented = false;
    g_sdl.startup_present_error.clear();
    initialized() = 0;
    offscreen_locked() = 0;
    video_window() = nullptr;
    pixels() = nullptr;
    width() = height() = pitch() = 0;
}

void destroy_window_locked() {
#ifdef DARKREIGN_PORTMASTER
    CloseController();
    if (controller_subsystem) {
        SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
        controller_subsystem = false;
        previous_controller_ticks = 0;
    }
#endif
    g_sdl.has_window.store(false, std::memory_order_release);
    Video_SetCameraDragRelativeMouse(false);
    g_sdl.presenter.Close();
    release_frame_locked();
    g_sdl.startup_present_failed = false;
    if (g_sdl.window) {
#if defined(_WIN32) || !defined(DARKREIGN_PORTMASTER)
        g_sdl.scale_drag = {};
#endif
#ifdef _WIN32
        if (g_sdl.window_proc) {
            SetWindowLongPtrW(g_sdl.hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_sdl.window_proc));
            g_sdl.window_proc = nullptr;
        }
#endif
        SDL_DestroyWindow(g_sdl.window);
        g_sdl.window = nullptr;
    }
    g_sdl.hwnd = nullptr;
    g_sdl.mouse_released.store(false, std::memory_order_relaxed);
    g_sdl.recapture_button = 0;
    g_sdl.cursor_viewport = {};
#ifdef DARKREIGN_PORTMASTER
    g_sdl.uncaptured_handheld_pointer.reset();
#endif
    g_sdl.viewport = {};
    g_sdl.drawable_width = g_sdl.drawable_height = g_sdl.client_width = g_sdl.client_height = 0;
    if (g_sdl.sdl_video_initialized) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        g_sdl.sdl_video_initialized = false;
    }
#ifdef _WIN32
    if (g_sdl.app_registered) {
        SDL_UnregisterApp();
        g_sdl.app_registered = false;
    }
#endif
    g_sdl.main_thread_id.store(0, std::memory_order_release);
}

} // namespace

// --- Pure testable pixel/palette helpers ---

std::uint32_t Video_PackPaletteEntry(std::uint8_t r, std::uint8_t g, std::uint8_t b, int brightness_level) noexcept {
    const auto scale = [brightness_level](std::uint8_t component) -> std::uint32_t {
        return static_cast<std::uint32_t>(std::clamp(static_cast<int>(component) * brightness_level / 5, 0, 255));
    };
    return 0xFF000000U | (scale(r) << 16) | (scale(g) << 8) | scale(b);
}

void Video_ConvertIndexedToArgb(std::uint32_t* dst, const std::uint8_t* src,
                                int w, int h, int src_pitch,
                                const std::uint32_t* palette_argb) noexcept {
    for (int y = 0; y < h; ++y) {
        const auto* in = src + static_cast<std::size_t>(y) * src_pitch;
        auto* out = dst + static_cast<std::size_t>(y) * w;
        for (int x = 0; x < w; ++x) {
            out[x] = palette_argb[in[x]];
        }
    }
}

void Video_ScaleRgb565RectToArgb(std::uint32_t* dst_argb, std::uint16_t* dst_rgb565,
                                 const std::uint8_t* src_bytes, int src_pitch,
                                 int dst_left, int dst_top, int dst_right, int dst_bottom,
                                 int src_left, int src_top, int src_right, int src_bottom,
                                 int frame_width, int frame_height) noexcept {
    const int dl = std::clamp(dst_left, 0, frame_width);
    const int dt = std::clamp(dst_top, 0, frame_height);
    const int dr = std::clamp(dst_right, dl, frame_width);
    const int db = std::clamp(dst_bottom, dt, frame_height);
    const int dw = dr - dl;
    const int dh = db - dt;
    const int sw = src_right - src_left;
    const int sh = src_bottom - src_top;
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;

    for (int dy = 0; dy < dh; ++dy) {
        const int sy = std::clamp(src_top + (dy * sh) / dh, 0, frame_height - 1);
        const auto* src_row = reinterpret_cast<const std::uint16_t*>(
            src_bytes + static_cast<std::size_t>(sy) * src_pitch);
        auto* argb_row = dst_argb + static_cast<std::size_t>(dt + dy) * frame_width + dl;
        auto* raw_row = dst_rgb565 ? (dst_rgb565 + static_cast<std::size_t>(dt + dy) * frame_width + dl) : nullptr;
        for (int dx = 0; dx < dw; ++dx) {
            const int sx = std::clamp(src_left + (dx * sw) / dw, 0, frame_width - 1);
            const std::uint16_t p = src_row[sx];
            if (raw_row) raw_row[dx] = p;
            const std::uint32_t r5 = (p >> 11) & 0x1FU;
            const std::uint32_t g6 = (p >> 5) & 0x3FU;
            const std::uint32_t b5 = p & 0x1FU;
            const std::uint32_t r8 = (r5 << 3) | (r5 >> 2);
            const std::uint32_t g8 = (g6 << 2) | (g6 >> 4);
            const std::uint32_t b8 = (b5 << 3) | (b5 >> 2);
            argb_row[dx] = 0xFF000000U | (r8 << 16) | (g8 << 8) | b8;
        }
    }
}

void Video_ScaleIndexedRectToArgb(std::uint32_t* dst_argb, std::uint8_t* dst_indexed,
                                  const std::uint8_t* src_bytes, int src_pitch,
                                  int dst_left, int dst_top, int dst_right, int dst_bottom,
                                  int src_left, int src_top, int src_right, int src_bottom,
                                  int frame_width, int frame_height,
                                  const std::uint32_t* palette_argb) noexcept {
    const int dl = std::clamp(dst_left, 0, frame_width);
    const int dt = std::clamp(dst_top, 0, frame_height);
    const int dr = std::clamp(dst_right, dl, frame_width);
    const int db = std::clamp(dst_bottom, dt, frame_height);
    const int dw = dr - dl;
    const int dh = db - dt;
    const int sw = src_right - src_left;
    const int sh = src_bottom - src_top;
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;

    for (int dy = 0; dy < dh; ++dy) {
        const int sy = std::clamp(src_top + (dy * sh) / dh, 0, frame_height - 1);
        const auto* src_row = src_bytes + static_cast<std::size_t>(sy) * src_pitch;
        auto* raw_row = dst_indexed ? (dst_indexed + static_cast<std::size_t>(dt + dy) * frame_width + dl) : nullptr;
        auto* argb_row = dst_argb ? dst_argb + static_cast<std::size_t>(dt + dy) * frame_width + dl : nullptr;
        for (int dx = 0; dx < dw; ++dx) {
            const int sx = std::clamp(src_left + (dx * sw) / dw, 0, frame_width - 1);
            const std::uint8_t idx = src_row[sx];
            if (raw_row) raw_row[dx] = idx;
            if (argb_row) argb_row[dx] = palette_argb[idx];
        }
    }
}

// --- SDL2 Window & Event Lifecycle ---

HWND__* Video_CreateWindow(HINSTANCE__* instance, const char* class_name, const char* title, int show) {
    std::unique_lock<std::mutex> lock(g_sdl.mutex);
    if (Video_MainThreadId() != 0 && !is_main_thread()) return nullptr;
    g_sdl.main_thread_id.store(current_video_thread(), std::memory_order_release);

    if (g_sdl.window) return g_sdl.hwnd;

    const auto fail = [&](const std::string& detail) -> HWND {
        destroy_window_locked();
        lock.unlock();
        report_video_failure(nullptr, detail);
        return nullptr;
    };
    SDL_SetMainReady();
#ifdef _WIN32
    if (class_name && *class_name && !g_sdl.app_registered) {
        if (SDL_RegisterApp(const_cast<char*>(class_name), CS_VREDRAW | CS_HREDRAW, instance) == 0) {
            g_sdl.app_registered = true;
        }
    }
#else
    (void)instance;
    (void)class_name;
    (void)show;
#endif
    if (!g_sdl.sdl_video_initialized) {
#ifdef DARKREIGN_PORTMASTER
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
#endif
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
            return fail(std::string("SDL_InitSubSystem(SDL_INIT_VIDEO): ") + SDL_GetError());
        }
        g_sdl.sdl_video_initialized = true;
    }

    const auto& cfg = sdl_video::GetConfig();
    const int scale = std::clamp(cfg.scale, 1, 4);
    SDL_SetHintWithPriority(SDL_HINT_MOUSE_AUTO_CAPTURE, Video_MouseCaptureEnabled() ? "1" : "0", SDL_HINT_OVERRIDE);
    Uint32 flags = SDL_WINDOW_SHOWN;
    if (cfg.borderless && !cfg.fullscreen) {
        flags |= SDL_WINDOW_BORDERLESS;
    } else {
        flags |= SDL_WINDOW_RESIZABLE;
        if (cfg.fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    }

    const Resolution requested{640 * scale, 480 * scale};
    const auto area = client_area(0, cfg.borderless ? DisplayMode::Borderless : DisplayMode::Windowed);
    const auto initial = area.w > 0 && area.h > 0
        ? sdl_video::FitResolution(requested, {area.w, area.h}) : requested;
    std::string info, error;
    g_sdl.window = video_gl::Presenter::CreateGlWindow(
        (title && *title) ? title : "Dark Reign", initial.width, initial.height, flags, error);
    if (!g_sdl.window || !g_sdl.presenter.Open(g_sdl.window, info, error)) return fail(error);
    standalone_startup_stage(info.c_str());
#ifdef DARKREIGN_PORTMASTER
    SDL_StopTextInput();
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0) {
        controller_subsystem = true;
        for (int i = 0; i < SDL_NumJoysticks() && !controller; ++i) OpenController(i);
    } else {
        std::fprintf(stderr, "SDL game controller: %s\n", SDL_GetError());
    }
#endif

    g_sdl.borderless_fullscreen = cfg.fullscreen;
    g_sdl.display_index = -1;
    g_sdl.preferred_scale = scale;
    g_sdl.scaling_filter = ScalingFilter::Off;
    g_sdl.windowed_settings = {initial, cfg.borderless ? DisplayMode::Borderless : DisplayMode::Windowed,
                              scale, window_display()};

#ifdef _WIN32
    SDL_SysWMinfo wm{};
    SDL_VERSION(&wm.version);
    if (!SDL_GetWindowWMInfo(g_sdl.window, &wm)) {
        return fail(std::string("SDL_GetWindowWMInfo: ") + SDL_GetError());
    }

    g_sdl.hwnd = wm.info.win.window;
    g_sdl.window_proc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        g_sdl.hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&video_window_proc)));
    if (!g_sdl.window_proc) {
        return fail("SetWindowLongPtrW: Win32 error " + std::to_string(GetLastError()));
    }
    if (instance && g_sdl.hwnd) {
        if (HICON icon = LoadIconA(instance, original_data::str_005C63D8)) {
            SendMessageA(g_sdl.hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
            SendMessageA(g_sdl.hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
        }
        if (show == SW_SHOWMINIMIZED || show == SW_MINIMIZE) {
            SDL_MinimizeWindow(g_sdl.window);
        }
    }
#else
    g_sdl.hwnd = reinterpret_cast<HWND>(g_sdl.window);
#endif
    update_cursor_visibility(Video_WindowHasFocus());
    fit_window_to_display(true);
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
    reset_scale_drag();
#endif
    update_window_rect_locked();
    g_sdl.has_window.store(true, std::memory_order_release);
    return g_sdl.hwnd;
}

void Video_DestroyWindow() {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!is_main_thread()) return;
    destroy_window_locked();
}

bool Video_HasSDLWindow() noexcept {
    return g_sdl.has_window.load(std::memory_order_acquire);
}

std::uint32_t Video_MainThreadId() noexcept {
    return g_sdl.main_thread_id.load(std::memory_order_acquire);
}

bool Video_WindowHasFocus() noexcept {
    if (!is_main_thread() || !g_sdl.window) return false;
    return (SDL_GetWindowFlags(g_sdl.window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

bool Video_MouseReleased() noexcept {
    return g_sdl.mouse_released.load(std::memory_order_relaxed);
}

bool Video_MouseCaptureEnabled() noexcept {
    return g_sdl.mouse_capture_enabled.load(std::memory_order_acquire);
}

void Video_SetMouseCapture(bool enabled) {
    if (g_sdl.window && !is_main_thread()) return;
    if (Video_MouseCaptureEnabled() == enabled) return;
    if (!g_sdl.window) {
        g_sdl.mouse_capture_enabled.store(enabled, std::memory_order_release);
        return;
    }

    // Keep the game cursor at the same point when switching between
    // relative movement and the projected desktop pointer.
    const bool preserve_position = Video_WindowHasFocus() && full_screen() &&
                                   Mouse_Installed() && !Video_MouseReleased();
    int x{}, y{};
    unsigned buttons{};
    if (preserve_position) Mouse_Current(&x, &y, &buttons);

    POINT desktop{};
    bool warp = false;
    {
        std::lock_guard<std::mutex> lock(g_sdl.mutex);
        g_sdl.mouse_capture_enabled.store(enabled, std::memory_order_release);
        g_sdl.mouse_released.store(false, std::memory_order_relaxed);
        g_sdl.recapture_button = 0;
#ifdef DARKREIGN_PORTMASTER
        g_sdl.uncaptured_handheld_pointer.reset();
#endif
        if (update_window_rect_locked() && !enabled && preserve_position && g_sdl.presenter.HasFrame()) {
            const auto client = video_gl::LogicalToClient(
                g_sdl.viewport, std::clamp(x, 0, g_sdl.frame_width - 1),
                std::clamp(y, 0, g_sdl.frame_height - 1), g_sdl.frame_width, g_sdl.frame_height,
                g_sdl.drawable_width, g_sdl.drawable_height, g_sdl.client_width, g_sdl.client_height);
            desktop = {client.x, client.y};
            warp = to_desktop(&desktop);
        }
    }

    SDL_SetHintWithPriority(SDL_HINT_MOUSE_AUTO_CAPTURE, enabled ? "1" : "0", SDL_HINT_OVERRIDE);
    if (!enabled) {
        Video_SetRelativeMouse(false);
        SDL_SetWindowMouseGrab(g_sdl.window, SDL_FALSE);
        SDL_CaptureMouse(SDL_FALSE);
        if (warp) warp_cursor(desktop.x, desktop.y);
    } else if (preserve_position) {
        Mouse_SetPosition(x, y);
    }
    const bool focused = Video_WindowHasFocus();
    update_cursor_visibility(focused);
    if (focused) Mouse_Acquire();
}

void set_palette_locked(const PALETTEENTRY* entries, int first, int count) {
    if (entries && count > 0) {
        const int begin = std::clamp(first, 0, 256);
        const int end = std::clamp(first + count, begin, 256);
        bool colors_changed = false;
        for (int i = begin; i < end; ++i) {
            const auto& entry = entries[i];
            const auto& previous = saved_video_palette[i];
            colors_changed |= previous.red != entry.peRed || previous.green != entry.peGreen ||
                              previous.blue != entry.peBlue;
            saved_video_palette[i] = {entry.peRed, entry.peGreen, entry.peBlue, entry.peFlags};
        }
        if (colors_changed) foliage::invalidate_poses();
        rebuild_palette_lut_locked(begin, end - begin);
    } else {
        rebuild_palette_lut_locked(0, 256);
    }
}

int flip_pages_locked() {
    if (g_sdl.back_buffer.empty() || g_sdl.primary_buffer.size() != g_sdl.back_buffer.size()) {
        video_error() = E_FAIL;
        return E_FAIL;
    }
    const bool main = is_main_thread();
    const bool enhanced = main && g_sdl.offscreen_depth == 8 && visuals::has_composite_frame();
    video_gl::EnhancedOverlay overlay;
    if (enhanced && g_sdl.presenter.OverlayAvailable()) {
        overlay = visuals::prepare_overlay(g_sdl.back_buffer.data(), g_sdl.frame_width,
                                           g_sdl.frame_height, g_sdl.frame_pitch);
        std::string error;
        if (overlay.mask && !g_sdl.presenter.PrepareOverlay(overlay, error)) {
            if (!error.empty()) SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "%s; using CPU enhanced visuals", error.c_str());
            overlay = {};
        }
    }
    const bool composite = enhanced && !overlay.mask;
    overlay.gameplay = enhanced && visuals::has_gameplay_frame();
    if (composite) {
        try {
            g_sdl.rgba_buffer.resize(static_cast<std::size_t>(g_sdl.frame_width) * g_sdl.frame_height);
        } catch (const std::bad_alloc&) {
            visuals::discard_frame();
            video_error() = E_FAIL;
            return E_FAIL;
        }
    }
    g_sdl.primary_buffer.swap(g_sdl.back_buffer);
    g_sdl.overlay = overlay;
    g_sdl.composited_primary = composite;
    if (composite) {
        Video_ConvertIndexedToArgb(g_sdl.rgba_buffer.data(), g_sdl.primary_buffer.data(),
                                   g_sdl.frame_width, g_sdl.frame_height, g_sdl.frame_pitch,
                                   g_sdl.palette_argb.data());
        visuals::composite_argb(g_sdl.rgba_buffer.data(), g_sdl.primary_buffer.data(),
                                g_sdl.frame_width, g_sdl.frame_height, g_sdl.frame_pitch);
    } else {
        convert_primary_to_rgba_locked();
    }
    present_locked(true);
    if (main) visuals::discard_frame();
    video_error() = 0;
    return 0;
}

void Video_SetRelativeMouse(bool enabled) {
    if (is_main_thread() && g_sdl.window && (SDL_GetRelativeMouseMode() == SDL_TRUE) != enabled)
        SDL_SetRelativeMouseMode(enabled ? SDL_TRUE : SDL_FALSE);
}

bool Video_SetCameraDragRelativeMouse(bool enabled) {
    if (!is_main_thread() || !g_sdl.window) return false;
    if (g_sdl.camera_drag_relative_mouse.load(std::memory_order_acquire) == enabled) return enabled;
    if (enabled && (Video_MouseCaptureEnabled() || Video_MouseReleased() ||
                    SDL_SetRelativeMouseMode(SDL_TRUE) != 0)) return false;
    g_sdl.camera_drag_relative_mouse.store(enabled, std::memory_order_release);
    if (!enabled) Video_SetRelativeMouse(false);
    return enabled;
}

bool Video_UsesRelativeMouseCoordinates() noexcept {
    return g_sdl.camera_drag_relative_mouse.load(std::memory_order_acquire) ||
           (Video_MouseCaptureEnabled() && full_screen());
}

bool Video_GetMouseCursor(POINT* point) {
    if (!Video_MouseCaptureEnabled()) return get_uncaptured_cursor_position(point) != FALSE;
    return cursor_position(point);
}

void Video_SetMouseCursor(int x, int y) {
    if (Video_MouseCaptureEnabled()) warp_cursor(x, y);
}

bool Video_ReleaseMouse() {
    if (!is_main_thread() || !g_sdl.window || g_sdl.borderless_fullscreen ||
        !Video_MouseCaptureEnabled() || !full_screen() || Video_MouseReleased()) return false;

    // Read the logical cursor before handing the pointer back to the desktop.
    POINT desktop_cursor{};
    bool move_pointer = false;
    int x{}, y{};
    unsigned buttons{};
    Mouse_Current(&x, &y, &buttons);
    {
        std::lock_guard<std::mutex> lock(g_sdl.mutex);
        if (g_sdl.presenter.HasFrame() && update_window_rect_locked()) {
            const auto client = video_gl::LogicalToClient(
                g_sdl.viewport, std::clamp(x, 0, g_sdl.frame_width - 1),
                std::clamp(y, 0, g_sdl.frame_height - 1), g_sdl.frame_width, g_sdl.frame_height,
                g_sdl.drawable_width, g_sdl.drawable_height, g_sdl.client_width, g_sdl.client_height);
            desktop_cursor = {client.x, client.y};
            move_pointer = to_desktop(&desktop_cursor);
        }
    }

    g_sdl.mouse_released.store(true, std::memory_order_relaxed);
    g_sdl.recapture_button = 0;
#ifdef DARKREIGN_PORTMASTER
    touch.reset();
#endif
    Mouse_Unacquire();
    Mouse_ResetButtons();
    SDL_SetWindowMouseGrab(g_sdl.window, SDL_FALSE);
    SDL_CaptureMouse(SDL_FALSE);
    if (move_pointer) warp_cursor(desktop_cursor.x, desktop_cursor.y);
    update_cursor_visibility(Video_WindowHasFocus());
    standalone_startup_stage("SDL2 mouse released");
    return true;
}

namespace sdl_video {

std::vector<Screen> GetScreens() {
    std::vector<Screen> screens;
    for (int i = 0, count = SDL_GetNumVideoDisplays(); i < count; ++i) {
        SDL_DisplayMode desktop{};
        const char* name = SDL_GetDisplayName(i);
        SDL_GetDesktopDisplayMode(i, &desktop);
        screens.push_back({name ? name : "", {desktop.w, desktop.h}});
    }
    return screens;
}

std::vector<Resolution> GetResolutions(int screen, DisplayMode mode) {
    const auto area = client_area(screen, mode);
    SDL_DisplayMode desktop{};
    const bool native_mode = mode == DisplayMode::Fullscreen && SDL_GetDesktopDisplayMode(screen, &desktop) == 0;
    const Resolution limit = native_mode ? Resolution{desktop.w, desktop.h} : Resolution{area.w, area.h};
    const Resolution minimum = mode == DisplayMode::Fullscreen
        ? Resolution{1, 1} : Resolution{std::min(640, limit.width), std::min(480, limit.height)};
    std::vector<Resolution> sizes;
    const auto add = [&](Resolution resolution) {
        if (resolution.width >= minimum.width && resolution.height >= minimum.height &&
            FitResolution(resolution, limit) == resolution) sizes.push_back(resolution);
    };
    for (int i = 0, count = SDL_GetNumDisplayModes(screen); i < count; ++i) {
        SDL_DisplayMode available{};
        if (SDL_GetDisplayMode(screen, i, &available) == 0) add({available.w, available.h});
    }
    if (mode == DisplayMode::Fullscreen) {
        if (native_mode) add({desktop.w, desktop.h});
    } else {
        for (int scale = 1; scale <= 4; ++scale) add({640 * scale, 480 * scale});
        add(limit);
    }
    std::sort(sizes.begin(), sizes.end(), [](auto a, auto b) {
        return std::pair{a.width, a.height} < std::pair{b.width, b.height};
    });
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    return sizes;
}

DisplaySettings GetDisplaySettings() {
    if (!is_main_thread() || !g_sdl.window) return {};
    return current_display_settings();
}

namespace {

bool set_display(DisplaySettings settings, DisplaySettings previous) {
    auto* window = g_sdl.window;
    const bool fullscreen = settings.mode == DisplayMode::Fullscreen;
    const bool windowed = settings.mode == DisplayMode::Windowed;
    SDL_DisplayMode desktop{}, selected{};
    Uint32 fullscreen_flag{};
    if (fullscreen) {
        if (SDL_GetDesktopDisplayMode(settings.screen, &desktop) != 0) return false;
        fullscreen_flag = SDL_WINDOW_FULLSCREEN_DESKTOP;
        const Resolution native{desktop.w, desktop.h};
        if (settings.resolution != native && FitResolution(settings.resolution, native) == settings.resolution) {
            for (int i = 0, count = SDL_GetNumDisplayModes(settings.screen); i < count; ++i) {
                SDL_DisplayMode available{};
                if (SDL_GetDisplayMode(settings.screen, i, &available) == 0 &&
                    settings.resolution == Resolution{available.w, available.h}) {
                    selected = available;
                    fullscreen_flag = SDL_WINDOW_FULLSCREEN;
                    break;
                }
            }
        }
    }
    if (previous.mode == DisplayMode::Fullscreen && SDL_SetWindowFullscreen(window, 0) != 0) return false;
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(window);
    SDL_SetWindowBordered(window, windowed ? SDL_TRUE : SDL_FALSE);
    SDL_SetWindowResizable(window, windowed ? SDL_TRUE : SDL_FALSE);
    if (!fullscreen || settings.screen != previous.screen) {
        const auto area = client_area(settings.screen, fullscreen ? DisplayMode::Borderless : settings.mode);
        const auto fitted = FitResolution(settings.resolution, {area.w, area.h});
        if (fitted.width <= 0 || fitted.height <= 0) return false;
        Position position{};
        SDL_GetWindowPosition(window, &position.x, &position.y);
        const auto inside = settings.screen != previous.screen || settings.resolution != previous.resolution
            ? CenterPosition({area.x, area.y}, {area.w, area.h}, fitted)
            : FitPosition(position, {area.x, area.y}, {area.w, area.h}, fitted);
        SDL_SetWindowMinimumSize(window, std::min(640, fitted.width), std::min(480, fitted.height));
        SDL_SetWindowSize(window, fitted.width, fitted.height);
        if (inside != position) SDL_SetWindowPosition(window, inside.x, inside.y);
    }
    if (fullscreen && (SDL_SetWindowDisplayMode(window, selected.w ? &selected : nullptr) != 0 ||
                       SDL_SetWindowFullscreen(window, fullscreen_flag) != 0)) return false;
    return true;
}

} // namespace

bool ApplyDisplaySettings(DisplaySettings settings) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!g_sdl.window || !is_main_thread()) return false;
    const int count = SDL_GetNumVideoDisplays();
    if (settings.screen < 0 || settings.screen >= count || !ScalingFilterAvailable(settings.filter)) return false;
    const LiveResizeGuard guard; // SDL can synchronously send WM_SIZE.
    const auto previous = current_display_settings();
    const bool geometry_changed = previous.screen != settings.screen || previous.resolution != settings.resolution;
    const bool changed = previous.mode != settings.mode || geometry_changed;
    std::string error;
    const bool applied = (!changed || set_display(settings, previous)) && set_scaling_filter_locked(settings.filter, error);
    if (applied) {
        if (previous.mode != DisplayMode::Fullscreen && settings.mode == DisplayMode::Fullscreen)
            g_sdl.windowed_settings = previous;
        g_sdl.preferred_scale = std::clamp(settings.scale, auto_scale, max_scale);
    } else {
        SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "Could not apply display settings: %s",
                    error.empty() ? SDL_GetError() : error.c_str());
        if (changed) set_display(previous, current_display_settings());
    }
    g_sdl.borderless_fullscreen = window_mode() == DisplayMode::Fullscreen;
    fit_window_to_display(true, applied && geometry_changed);
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
    reset_scale_drag();
#endif
    if (g_sdl.borderless_fullscreen) recapture_mouse();
    queue_gameplay_resize();
    present_locked(false);
    return applied;
}

} // namespace sdl_video

void Video_ToggleFullscreen() {
    if (!is_main_thread() || !g_sdl.window) return;
    const auto current = current_display_settings();
    auto next = current;
    if (current.mode == DisplayMode::Fullscreen) {
        next = g_sdl.windowed_settings;
        next.screen = current.screen;
        next.scale = current.scale;
        next.filter = current.filter;
    } else {
        SDL_DisplayMode desktop{};
        if (SDL_GetDesktopDisplayMode(current.screen, &desktop) != 0) return;
        next.mode = DisplayMode::Fullscreen;
        next.resolution = {desktop.w, desktop.h};
    }
    sdl_video::ApplyDisplaySettings(next);
}

void Video_ServicePendingPresent() {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
#ifdef DARKREIGN_PORTMASTER
    if (Input_TextFocused() && is_main_thread() &&
        SDL_GetTicks64() - g_sdl.last_present_ticks >= 16) {
        present_locked(false);
        return;
    }
#endif
    if (g_sdl.present_dirty && is_main_thread()) {
        present_locked(false);
    }
}

bool Video_PumpEvents(bool wait_for_focus, void (*on_focus_change)(bool focused)) {
    if (!is_main_thread() || !g_sdl.window) return true;

    bool quit_requested = false;
    bool need_present = false;
    bool geometry_changed = false;
    bool contain_window = false;
    bool toggle_fullscreen = false;
    int move_screen = 0;
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
    bool resized = false, resize_ctrl = false, cancel_scale_drag = false;
    bool ctrl_down = (SDL_GetModState() & KMOD_CTRL) != 0;
#endif
    const auto window_id = SDL_GetWindowID(g_sdl.window);
    const auto route_button = [&](const SDL_Event& event) {
        int x = event.button.x;
        int y = event.button.y;
        if (!Video_MouseCaptureEnabled() && !Video_UsesRelativeMouseCoordinates()) {
            std::lock_guard<std::mutex> lock(g_sdl.mutex);
#ifdef DARKREIGN_PORTMASTER
            g_sdl.uncaptured_handheld_pointer.reset();
#endif
            if (!update_window_rect_locked()) return;
            const auto& viewport = g_sdl.viewport;
            const int dx = MulDiv(x, g_sdl.drawable_width, g_sdl.client_width) - viewport.x;
            // SDL window coordinates and the game frame both start at the top.
            const int dy = MulDiv(y, g_sdl.drawable_height, g_sdl.client_height) -
                           (g_sdl.drawable_height - viewport.y - viewport.h);
            if (event.type == SDL_MOUSEBUTTONDOWN &&
                (dx < 0 || dy < 0 || dx >= viewport.w || dy >= viewport.h)) return;
            x = MulDiv(dx, g_sdl.frame_width, viewport.w);
            y = MulDiv(dy, g_sdl.frame_height, viewport.h);
        }
        Input_HandleSdlEvent(event, x, y);
    };

    const auto handle_event = [&](const SDL_Event& event) {
        switch (event.type) {
        case SDL_QUIT:
            quit_requested = true;
            break;
        case SDL_DISPLAYEVENT:
            geometry_changed = need_present = contain_window = true;
            break;
        case SDL_WINDOWEVENT:
            if (event.window.windowID != window_id) break;
            switch (event.window.event) {
            case SDL_WINDOWEVENT_CLOSE:
                quit_requested = true;
                break;
            case SDL_WINDOWEVENT_FOCUS_GAINED:
            case SDL_WINDOWEVENT_RESTORED:
                update_cursor_visibility(event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED || Video_WindowHasFocus());
                if (on_focus_change) on_focus_change(true);
                need_present = true;
                geometry_changed = true;
                break;
            case SDL_WINDOWEVENT_FOCUS_LOST:
            case SDL_WINDOWEVENT_MINIMIZED:
                g_sdl.recapture_button = 0;
                update_cursor_visibility(false);
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
                cancel_scale_drag = true;
#endif
#ifdef DARKREIGN_PORTMASTER
                controller_mapping.reset();
                camera_intent = {};
#endif
                if (on_focus_change) on_focus_change(false);
                break;
            case SDL_WINDOWEVENT_MOVED:
                geometry_changed = true;
                break;
            case SDL_WINDOWEVENT_RESIZED:
            case SDL_WINDOWEVENT_SIZE_CHANGED:
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
                resized = true;
                resize_ctrl = ctrl_down;
#endif
                [[fallthrough]];
            case SDL_WINDOWEVENT_DISPLAY_CHANGED:
                contain_window = true;
                geometry_changed = true;
                need_present = true;
                break;
            case SDL_WINDOWEVENT_EXPOSED:
                need_present = true;
                break;
            default:
                break;
            }
            break;
        case SDL_KEYDOWN:
        case SDL_KEYUP:
            if (event.key.windowID != window_id) break;
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
            ctrl_down = (event.key.keysym.mod & KMOD_CTRL) != 0;
#endif
            if ((event.key.keysym.mod & KMOD_ALT) && (event.key.keysym.mod & KMOD_SHIFT) &&
                (event.key.keysym.sym == SDLK_LEFT || event.key.keysym.sym == SDLK_RIGHT)) {
                if (!event.key.repeat && event.type == SDL_KEYDOWN)
                    move_screen = event.key.keysym.sym == SDLK_LEFT ? -1 : 1;
                break;
            }
            if (!event.key.repeat &&
                event.type == SDL_KEYDOWN &&
                (event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_KP_ENTER) &&
                (event.key.keysym.mod & KMOD_ALT) != 0) {
                toggle_fullscreen = true;
            }
            Input_HandleSdlEvent(event);
            break;
#ifdef DARKREIGN_PORTMASTER
        case SDL_TEXTINPUT:
            if (event.text.windowID == window_id) Input_HandleSdlEvent(event);
            break;
#endif
        case SDL_MOUSEMOTION:
            if (event.motion.windowID == window_id && event.motion.which != SDL_TOUCH_MOUSEID &&
                !Video_MouseReleased()) {
#ifdef DARKREIGN_PORTMASTER
                if (!Video_MouseCaptureEnabled()) {
                    std::lock_guard<std::mutex> lock(g_sdl.mutex);
                    g_sdl.uncaptured_handheld_pointer.reset();
                }
#endif
                Input_HandleSdlEvent(event);
            }
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (event.button.windowID != window_id || event.button.which == SDL_TOUCH_MOUSEID) break;
#ifdef DARKREIGN_PORTMASTER
            if (touch.active() && event.button.button == SDL_BUTTON_LEFT) break;
#endif
            if (Video_MouseReleased()) {
                if (pointer_inside_client()) g_sdl.recapture_button = event.button.button;
            } else if (event.button.button == SDL_BUTTON_MIDDLE && pointer_inside_client()) {
                Video_ReleaseMouse();
            } else {
                route_button(event);
            }
            break;
        case SDL_MOUSEBUTTONUP:
            if (event.button.which == SDL_TOUCH_MOUSEID) break;
#ifdef DARKREIGN_PORTMASTER
            if (touch.active() && event.button.button == SDL_BUTTON_LEFT) break;
#endif
            if (Video_MouseReleased()) {
                if (g_sdl.recapture_button == event.button.button) {
                    g_sdl.recapture_button = 0;
                    // This click only restores capture; it does not reach the game.
                    if (event.button.windowID == window_id && pointer_inside_client()) {
                        std::lock_guard<std::mutex> lock(g_sdl.mutex);
                        recapture_mouse();
                    }
                }
            } else if (event.button.windowID == window_id) {
                route_button(event);
            }
            break;
#ifdef DARKREIGN_PORTMASTER
        case SDL_FINGERDOWN:
        case SDL_FINGERMOTION:
        case SDL_FINGERUP:
            // Linux evdev can deliver touch without an associated window.
            if (event.tfinger.touchId != SDL_MOUSE_TOUCHID &&
                (event.tfinger.windowID == 0 || event.tfinger.windowID == window_id)) HandleTouch(event.tfinger);
            break;
        case SDL_CONTROLLERDEVICEADDED:
        case SDL_CONTROLLERDEVICEREMOVED:
        case SDL_CONTROLLERDEVICEREMAPPED:
        case SDL_CONTROLLERAXISMOTION:
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
            handheld.set_bounds(std::max(640, width()), std::max(480, height()));
            HandleController(event);
            if (g_sdl.controller_event) g_sdl.controller_event(event);
            break;
#endif
        default:
            break;
        }
    };

    SDL_Event event{};
    if (wait_for_focus) {
        if (SDL_WaitEventTimeout(&event, 16)) {
            handle_event(event);
            while (SDL_PollEvent(&event)) handle_event(event);
        }
    } else {
        while (SDL_PollEvent(&event)) handle_event(event);
    }

#ifdef _WIN32
    if (std::exchange(g_sdl.title_drag_finished, false))
        geometry_changed = contain_window = true;
#endif
#ifdef DARKREIGN_PORTMASTER
    if (!quit_requested) AdvanceController();
#endif
    if (toggle_fullscreen && !quit_requested) {
        Video_ToggleFullscreen();
        geometry_changed = true;
    }
    if (move_screen && !quit_requested) {
        const int count = SDL_GetNumVideoDisplays();
        if (count > 1) {
            auto next = sdl_video::GetDisplaySettings();
            next.screen = (next.screen + move_screen + count) % count;
            sdl_video::ApplyDisplaySettings(next);
            geometry_changed = true;
        }
    }
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
    const bool snap_pending = g_sdl.scale_drag.frame.width != 0;
#else
    constexpr bool snap_pending = false;
#endif
    if (!quit_requested && (need_present || geometry_changed || snap_pending)) {
        std::lock_guard<std::mutex> lock(g_sdl.mutex);
        bool freeze_frame = false;
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
        const LiveResizeGuard snap_guard;
        freeze_frame = settle_scale_drag(resized, resize_ctrl, ctrl_down, cancel_scale_drag);
#endif
        const bool snap_finished = snap_pending && !freeze_frame;
        if (geometry_changed || snap_finished) {
            const LiveResizeGuard guard;
            if (!freeze_frame) {
                fit_window_to_display(contain_window);
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
                reset_scale_drag();
#endif
            }
            update_window_rect_locked();
            if (freeze_frame) g_sdl.gameplay_resize_pending = false;
            else queue_gameplay_resize();
        }
        if (need_present || snap_finished || g_sdl.present_dirty) present_locked(false);
    } else if (!quit_requested) {
        Video_ServicePendingPresent();
    }
    if (!quit_requested) {
        std::unique_lock<std::mutex> lock(g_sdl.mutex);
        if (!g_sdl.startup_present_error.empty()) {
            const auto error = g_sdl.startup_present_error;
            const HWND owner = g_sdl.hwnd;
            lock.unlock();
            report_video_failure(owner, error);
            return false;
        }
    }
    return !quit_requested;
}

#ifdef DARKREIGN_PORTMASTER
void Video_SetControllerEventCallback(void (*callback)(const SDL_Event&)) {
    g_sdl.controller_event = callback;
}
HandheldFocusCallbacks Handheld_GetFocusCallbacks() { return pad_focus; }
void Handheld_SetFocusCallbacks(HandheldFocusCallbacks callbacks) { pad_focus = callbacks; }

void Handheld_SetFocusCallbacks(void (*action)(PadAction), bool (*repeat)(), void (*pointer)(),
                                bool (*focus_highlighted_text)(), bool (*has_focus)()) {
    Handheld_SetFocusCallbacks({action, repeat, pointer, focus_highlighted_text, has_focus});
}
void Handheld_PointerTakeover() {
    stick_owns_pointer = false;
    if (pad_focus.pointer) pad_focus.pointer();
}
bool Handheld_ControllerActive() { return controller != nullptr; }
bool Handheld_StickOwnsPointer() { return stick_owns_pointer; }
CameraIntent Handheld_CameraIntent(bool enabled) { return enabled ? camera_intent : CameraIntent{}; }
#endif

void Video_SetDynamicGameplayMode(bool enabled) {
    if (!is_main_thread()) return;
#ifdef DARKREIGN_PORTMASTER
    enabled = enabled && !HandheldOptionEnabled(HandheldOption::fixed_resolution);
#endif

    int dw{}, dh{};
    {
        std::lock_guard<std::mutex> lock(g_sdl.mutex);
        g_sdl.dynamic_gameplay_mode = enabled;
        g_sdl.gameplay_resize_pending = false;
        if (!g_sdl.window || !initialized()) return;
#if !defined(_WIN32) && !defined(DARKREIGN_PORTMASTER)
        reset_scale_drag();
#endif
        if (enabled) SDL_GL_GetDrawableSize(g_sdl.window, &dw, &dh);
    }

    const auto [w, h] = gameplay_frame_size_for_drawable(dw, dh);
    if (!Video_ResizeFrame(w, h)) {
        Error_ReportAt(__FILE__, __LINE__, 4, "Could not resize the gameplay framebuffer to %dx%d.", w, h);
    }
}

bool Video_DynamicGameplayMode() noexcept {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    return g_sdl.dynamic_gameplay_mode;
}

void Video_SetLiveResizeCallback(VideoLiveResizeCallback callback) {
    if (is_main_thread()) g_sdl.live_resize_callback = callback;
}

bool Video_PollGameplayResize(int* out_width, int* out_height) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!g_sdl.gameplay_resize_pending) return false;
    g_sdl.gameplay_resize_pending = false;
    if (out_width) *out_width = g_sdl.pending_gameplay_width;
    if (out_height) *out_height = g_sdl.pending_gameplay_height;
    return true;
}

bool Video_ResizeFrame(int w, int h) {
    if (!is_main_thread()) return false;
    std::unique_lock<std::mutex> lock(g_sdl.mutex);
    if (!g_sdl.window || !initialized()) return false;
    w = (std::max)(640, w);
    h = (std::max)(480, h);
    if (w == g_sdl.frame_width && h == g_sdl.frame_height) return true;

    const int bytes_per_pixel = g_sdl.offscreen_depth / 8;
    if (w > (std::numeric_limits<int>::max)() / bytes_per_pixel) return false;
    const int new_pitch = w * bytes_per_pixel;
    const auto rows = static_cast<std::size_t>(h);
    const bool indexed = use_gpu_indexed_locked();
    if (rows > g_sdl.rgba_buffer.max_size() / w ||
        rows > g_sdl.offscreen_buffer.max_size() / new_pitch) return false;

    // Prepare the CPU buffers before replacing the current frame texture.
    std::vector<std::uint8_t> offscreen, back, primary;
    std::vector<std::uint32_t> rgba;
    try {
        const auto surface_bytes = static_cast<std::size_t>(new_pitch) * rows;
        offscreen.resize(surface_bytes);
        back.resize(surface_bytes);
        primary.resize(surface_bytes);
        if (!indexed) {
            const auto clear_color = g_sdl.offscreen_depth == 8 ? g_sdl.palette_argb[0] : 0xFF000000U;
            rgba.assign(static_cast<std::size_t>(w) * rows, clear_color);
        }
    } catch (const std::bad_alloc&) {
        return false;
    }

    std::string error;
    if (!allocate_output_texture(w, h, g_sdl.scaling_filter, error)) return false;

    g_sdl.offscreen_buffer.swap(offscreen);
    g_sdl.back_buffer.swap(back);
    g_sdl.primary_buffer.swap(primary);
    g_sdl.rgba_buffer.swap(rgba);
    g_sdl.overlay = {};
    g_sdl.composited_primary = false;
    visuals::discard_frame();
    width() = g_sdl.frame_width = w;
    height() = g_sdl.frame_height = h;
    pitch() = g_sdl.frame_pitch = new_pitch;
    pixels() = g_sdl.offscreen_buffer.data();

    // During live resize the callback presents the redraw, not the empty buffer.
    if (g_sdl.in_live_resize) update_window_rect_locked();
    else present_locked(false);
    return true;
}

// --- Engine Video API ---

int Video_Init(HWND window, int w, int h, int depth, int mode) {
    if (Video_MainThreadId() != 0 && !is_main_thread()) return 0;
    video_error() = Video_Initialize(window, w, h, depth, mode);
    return video_error() == 0;
}

bool Video_StartupPresentFailed() {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    return g_sdl.startup_present_failed;
}


int Video_Initialize(HWND window, int w, int h, int depth, int mode) {
    if (Video_MainThreadId() != 0 && !is_main_thread()) return E_FAIL;
    Video_Uninitialize(window);
    if (depth != 8 && depth != 16) return kUnsupportedModeError;
    if (w <= 0 || h <= 0 || w > (std::numeric_limits<int>::max)() / (depth / 8)) return E_INVALIDARG;

    // Ensure an SDL window exists even if Video_Initialize is invoked directly.
#ifdef _WIN32
    if (!Video_HasSDLWindow() &&
        !Video_CreateWindow(GetModuleHandleA(nullptr), nullptr, nullptr, SW_SHOWNORMAL)) return E_FAIL;
#else
    if (!Video_HasSDLWindow() &&
        !Video_CreateWindow(nullptr, nullptr, nullptr, 0)) return E_FAIL;
#endif

    std::unique_lock<std::mutex> lock(g_sdl.mutex);
    if (!is_main_thread() || !g_sdl.window) return E_FAIL;

    std::string error;
    const auto fail = [&](int code) {
        const HWND owner = g_sdl.hwnd;
        release_frame_locked();
        lock.unlock();
        report_video_failure(owner, error);
        return code;
    };
    const int effective_depth = mode ? depth : 8;
    g_sdl.offscreen_depth = effective_depth;
    const bool indexed = use_gpu_indexed_locked();
    if (!allocate_output_texture(w, h, g_sdl.scaling_filter, error)) {
        return fail(E_FAIL);
    }

    video_window() = window ? window : g_sdl.hwnd;
    full_screen() = mode;
    g_sdl.frame_width = w;
    g_sdl.frame_height = h;
    g_sdl.frame_pitch = w * (g_sdl.offscreen_depth / 8);

    width() = g_sdl.frame_width;
    height() = g_sdl.frame_height;
    pitch() = g_sdl.frame_pitch;

    const auto rows = static_cast<std::size_t>(h);
    if (rows > g_sdl.rgba_buffer.max_size() / w ||
        rows > g_sdl.offscreen_buffer.max_size() / g_sdl.frame_pitch) {
        error = "CPU framebuffer size validation";
        return fail(E_OUTOFMEMORY);
    }
    try {
        const auto surface_bytes = static_cast<std::size_t>(g_sdl.frame_pitch) * rows;
        g_sdl.offscreen_buffer.assign(surface_bytes, 0);
        g_sdl.back_buffer.assign(surface_bytes, 0);
        g_sdl.primary_buffer.assign(surface_bytes, 0);
        if (!indexed) g_sdl.rgba_buffer.assign(static_cast<std::size_t>(w) * rows, 0xFF000000U);
    } catch (const std::bad_alloc&) {
        error = "CPU framebuffer allocation: out of memory";
        return fail(E_OUTOFMEMORY);
    }

    g_sdl.palette_dirty = true;
    rebuild_palette_lut_locked(0, 256);
    if (!present_locked(false, &error)) return fail(E_FAIL);
    pixels() = g_sdl.offscreen_buffer.data();
    initialized() = 1;
    return 0;
}

void Video_Uninitialize(HWND) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!is_main_thread()) return;
    release_frame_locked();
    // Keep g_sdl.window alive: Video_Change_BitDepth calls Video_Close + Video_Init.
}

void Video_Close(HWND window) {
    Video_Uninitialize(window);
}

int Video_LockOffScreen() {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (offscreen_locked()) return 0;
    if (g_sdl.offscreen_buffer.empty()) {
        video_error() = E_FAIL;
        return E_FAIL;
    }
    pixels() = g_sdl.offscreen_buffer.data();
    pitch() = g_sdl.frame_pitch;
    width() = g_sdl.frame_width;
    height() = g_sdl.frame_height;
    offscreen_locked() = 1;
    video_error() = 0;
    return 0;
}

int Video_UnlockOffScreen() {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!offscreen_locked()) return 0;
    offscreen_locked() = 0;
    video_error() = 0;
    return 0;
}

int Video_BlitOffScreen() {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (g_sdl.offscreen_buffer.empty() || g_sdl.back_buffer.size() != g_sdl.offscreen_buffer.size()) {
        video_error() = E_FAIL;
        return E_FAIL;
    }
    std::memcpy(g_sdl.back_buffer.data(), g_sdl.offscreen_buffer.data(), g_sdl.offscreen_buffer.size());
    video_error() = 0;
    return 0;
}

int Video_FlipPages() {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    return flip_pages_locked();
}

int Video_FlipMovieFrame(const PALETTEENTRY* colors) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (is_main_thread()) visuals::discard_frame();
    // Apply the palette to the new frame without presenting the old frame again.
    set_palette_locked(colors, 0, 256);
    return flip_pages_locked();
}

void Video_Set_Brightness_Level(int value) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    brightness() = static_cast<std::int8_t>(std::clamp(value, 1, 9));
    rebuild_palette_lut_locked(0, 256);
    present_palette_locked();
    video_error() = 0;
}

int Video_SetPalette(const void* colors, int first, int count) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    set_palette_locked(static_cast<const PALETTEENTRY*>(colors), first, count);
    present_palette_locked();
    video_error() = 0;
    return 0;
}

int Video_Get_Brightness_Level() {
    return brightness();
}

int Video_Get_Brightness_Adjusted_Palette_Element(int value) {
    const auto product = std::bit_cast<int>(static_cast<unsigned>(brightness()) * static_cast<unsigned>(value));
    return std::clamp(product / 5, 0, 255);
}

int Video_Error() { return video_error(); }
int Video_Ok() { return video_error() == 0; }
int Video_OffScreenXSize() { return width(); }
int Video_OffScreenYSize() { return height(); }
int Video_OffScreenPitch() { return pitch(); }
std::uint8_t* Video_OffScreenPtr() { return pixels(); }
bool Video_UsesFullscreenMovieMode() noexcept { return full_screen() != 0; }
void Video_WindowRect(RECT* rect) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    *rect = !Video_MouseCaptureEnabled()
        ? RECT{0, 0, g_sdl.frame_width > 0 ? g_sdl.frame_width : 640,
                     g_sdl.frame_height > 0 ? g_sdl.frame_height : 480}
        : window_rect();
}

void Video_ClearPrimary() {
    if (!initialized()) return;
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (g_sdl.primary_buffer.empty()) return;
    if (is_main_thread()) visuals::discard_frame();
    g_sdl.composited_primary = false;
    g_sdl.overlay = {};
    std::memset(g_sdl.primary_buffer.data(), 0, g_sdl.primary_buffer.size());
    if (!use_gpu_indexed_locked() && !g_sdl.rgba_buffer.empty()) {
        const std::uint32_t clear_color = g_sdl.offscreen_depth == 8 ? g_sdl.palette_argb[0] : 0xFF000000U;
        std::fill(g_sdl.rgba_buffer.begin(), g_sdl.rgba_buffer.end(), clear_color);
    }
    present_locked(false);
}

void Video_ClearBack() {
    if (!initialized()) return;
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!g_sdl.back_buffer.empty()) std::memset(g_sdl.back_buffer.data(), 0, g_sdl.back_buffer.size());
}

void Video_ClearOffScreen() {
    if (!initialized()) return;
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!g_sdl.offscreen_buffer.empty()) std::memset(g_sdl.offscreen_buffer.data(), 0, g_sdl.offscreen_buffer.size());
}

void Video_Direct(VideoDirectDraw draw, void* context) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!draw || !initialized() || g_sdl.primary_buffer.empty()) return;
    g_sdl.composited_primary = false;
    g_sdl.overlay = {};
    draw(g_sdl.primary_buffer.data(), g_sdl.frame_pitch, g_sdl.frame_height, context);
    convert_primary_to_rgba_locked();
    present_locked(false);
}

void Video_DirectOffScreen(VideoDirectDraw draw, void* context) {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!draw || !initialized() || g_sdl.offscreen_buffer.empty()) return;
    draw(g_sdl.offscreen_buffer.data(), g_sdl.frame_pitch, g_sdl.frame_height, context);
}

int Video_x2() {
    std::lock_guard<std::mutex> lock(g_sdl.mutex);
    if (!initialized() || g_sdl.offscreen_buffer.empty() || g_sdl.primary_buffer.empty()) {
        video_error() = E_FAIL;
        return E_FAIL;
    }
    if (is_main_thread()) visuals::discard_frame();
    g_sdl.composited_primary = false;
    g_sdl.overlay = {};
    const auto& dest_rect = original_data::fullscreen_blit_rects[0];
    const auto& src_rect = original_data::fullscreen_blit_rects[1];
    if (g_sdl.offscreen_depth == 16) {
        Video_ScaleRgb565RectToArgb(
            g_sdl.rgba_buffer.data(),
            reinterpret_cast<std::uint16_t*>(g_sdl.primary_buffer.data()),
            g_sdl.offscreen_buffer.data(), g_sdl.frame_pitch,
            dest_rect.left, dest_rect.top, dest_rect.right, dest_rect.bottom,
            src_rect.left, src_rect.top, src_rect.right, src_rect.bottom,
            g_sdl.frame_width, g_sdl.frame_height);
    } else {
        Video_ScaleIndexedRectToArgb(
            use_gpu_indexed_locked() ? nullptr : g_sdl.rgba_buffer.data(), g_sdl.primary_buffer.data(),
            g_sdl.offscreen_buffer.data(), g_sdl.frame_pitch,
            dest_rect.left, dest_rect.top, dest_rect.right, dest_rect.bottom,
            src_rect.left, src_rect.top, src_rect.right, src_rect.bottom,
            g_sdl.frame_width, g_sdl.frame_height, g_sdl.palette_argb.data());
    }
    present_locked(false);
    video_error() = 0;
    return 0;
}

void Video_Change_BitDepth(int depth) {
    if (!is_main_thread()) return;
    Video_Close(application_window());
    if (Video_Init(application_window(), 640, 480, depth, 1)) return;
    const auto indexed = depth == 8;
    error_file() = indexed ? original_data::str_005C8920 : original_data::str_005C8964;
    error_line() = indexed ? 0x582 : 0x58A;
    ::dk::_error(
        4, indexed ? original_data::str_005C8944 : original_data::str_005C8988);
}

int Video_Get_Pixel_Format() {
    return kSmackerPixelFormatRgb565;
}

} // namespace dk
