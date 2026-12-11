#include "game_input.h"

#include "sim/event.h"
#include "platform/key.h"
#include "platform/mouse.h"
#include "render/video.h"

#include <algorithm>
#include <stdexcept>

namespace dk::portmaster {
namespace {

PortMouseButton native_button(MouseButton button) {
    return button == MouseButton::left ? PortMouseButton::left : PortMouseButton::right;
}

// SDL scancodes describe USB positions, not the engine's legacy scan values.
struct KeyMapping { SDL_Scancode sdl; std::uint8_t scan, plain = 0, shifted = 0; };
constexpr KeyMapping keys[]{
    {SDL_SCANCODE_ESCAPE, 1, 27, 27},
    {SDL_SCANCODE_1, 2, '1', '!'}, {SDL_SCANCODE_2, 3, '2', '@'}, {SDL_SCANCODE_3, 4, '3', '#'},
    {SDL_SCANCODE_4, 5, '4', '$'}, {SDL_SCANCODE_5, 6, '5', '%'}, {SDL_SCANCODE_6, 7, '6', '^'},
    {SDL_SCANCODE_7, 8, '7', '&'}, {SDL_SCANCODE_8, 9, '8', '*'}, {SDL_SCANCODE_9, 10, '9', '('},
    {SDL_SCANCODE_0, 11, '0', ')'}, {SDL_SCANCODE_MINUS, 12, '-', '_'}, {SDL_SCANCODE_EQUALS, 13, '=', '+'},
    {SDL_SCANCODE_BACKSPACE, 14, 8, 8}, {SDL_SCANCODE_TAB, 15, '\t', '\t'},
    {SDL_SCANCODE_Q, 16, 'q', 'Q'}, {SDL_SCANCODE_W, 17, 'w', 'W'}, {SDL_SCANCODE_E, 18, 'e', 'E'},
    {SDL_SCANCODE_R, 19, 'r', 'R'}, {SDL_SCANCODE_T, 20, 't', 'T'}, {SDL_SCANCODE_Y, 21, 'y', 'Y'},
    {SDL_SCANCODE_U, 22, 'u', 'U'}, {SDL_SCANCODE_I, 23, 'i', 'I'}, {SDL_SCANCODE_O, 24, 'o', 'O'},
    {SDL_SCANCODE_P, 25, 'p', 'P'}, {SDL_SCANCODE_LEFTBRACKET, 26, '[', '{'},
    {SDL_SCANCODE_RIGHTBRACKET, 27, ']', '}'}, {SDL_SCANCODE_RETURN, 28, '\r', '\r'},
    {SDL_SCANCODE_LCTRL, 0x1D}, {SDL_SCANCODE_RCTRL, 0x9D},
    {SDL_SCANCODE_A, 30, 'a', 'A'}, {SDL_SCANCODE_S, 31, 's', 'S'}, {SDL_SCANCODE_D, 32, 'd', 'D'},
    {SDL_SCANCODE_F, 33, 'f', 'F'}, {SDL_SCANCODE_G, 34, 'g', 'G'}, {SDL_SCANCODE_H, 35, 'h', 'H'},
    {SDL_SCANCODE_J, 36, 'j', 'J'}, {SDL_SCANCODE_K, 37, 'k', 'K'}, {SDL_SCANCODE_L, 38, 'l', 'L'},
    {SDL_SCANCODE_SEMICOLON, 39, ';', ':'}, {SDL_SCANCODE_APOSTROPHE, 40, '\'', '"'},
    {SDL_SCANCODE_GRAVE, 41, '`', '~'}, {SDL_SCANCODE_LSHIFT, 0x2A},
    {SDL_SCANCODE_BACKSLASH, 43, '\\', '|'},
    {SDL_SCANCODE_Z, 44, 'z', 'Z'}, {SDL_SCANCODE_X, 45, 'x', 'X'}, {SDL_SCANCODE_C, 46, 'c', 'C'},
    {SDL_SCANCODE_V, 47, 'v', 'V'}, {SDL_SCANCODE_B, 48, 'b', 'B'}, {SDL_SCANCODE_N, 49, 'n', 'N'},
    {SDL_SCANCODE_M, 50, 'm', 'M'}, {SDL_SCANCODE_COMMA, 51, ',', '<'}, {SDL_SCANCODE_PERIOD, 52, '.', '>'},
    {SDL_SCANCODE_SLASH, 53, '/', '?'}, {SDL_SCANCODE_RSHIFT, 0x36},
    {SDL_SCANCODE_LALT, 0x38}, {SDL_SCANCODE_RALT, 0xB8}, {SDL_SCANCODE_SPACE, 57, ' ', ' '},
    {SDL_SCANCODE_F1, 0x3B}, {SDL_SCANCODE_F2, 0x3C}, {SDL_SCANCODE_F3, 0x3D}, {SDL_SCANCODE_F4, 0x3E},
    {SDL_SCANCODE_F5, 0x3F}, {SDL_SCANCODE_F6, 0x40}, {SDL_SCANCODE_F7, 0x41}, {SDL_SCANCODE_F8, 0x42},
    {SDL_SCANCODE_F9, 0x43}, {SDL_SCANCODE_F10, 0x44}, {SDL_SCANCODE_F11, 0x57}, {SDL_SCANCODE_F12, 0x58},
    {SDL_SCANCODE_HOME, 0xC7}, {SDL_SCANCODE_UP, 0xC8}, {SDL_SCANCODE_PAGEUP, 0xC9},
    {SDL_SCANCODE_LEFT, 0xCB}, {SDL_SCANCODE_RIGHT, 0xCD}, {SDL_SCANCODE_END, 0xCF},
    {SDL_SCANCODE_DOWN, 0xD0}, {SDL_SCANCODE_PAGEDOWN, 0xD1}, {SDL_SCANCODE_INSERT, 0xD2},
    {SDL_SCANCODE_DELETE, 0xD3}, {SDL_SCANCODE_PAUSE, 0xC5},
};

} // namespace

GameInput::GameInput(SDL_Window& window, GameInputActions& actions)
    : GameInput(SDL_GetWindowID(&window), actions) {}

GameInput::GameInput(std::uint32_t window_id, GameInputActions& actions) : actions_(actions) {
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0)
        throw std::runtime_error(std::string("SDL game controller: ") + SDL_GetError());
    try {
        sdl_.emplace(window_id, handheld_, &GameInput::project, this);
    } catch (...) {
        SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
        throw;
    }
    Mouse_Init();
    Key_Clear();
    synchronize_position();
    last_focus_ = sdl_->focused();
    previous_tick_ = std::chrono::steady_clock::now();
}

GameInput::~GameInput() {
    sdl_.reset();
    Mouse_Done();
    Key_Clear();
    Event_ResetEvents();
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
}

bool GameInput::pump(int wait_ms) {
    if (quit_) return false;
    PumpFrame frame{pump_frame_};
    pump_frame_ = &frame;
    struct RestoreFrame {
        PumpFrame*& slot;
        PumpFrame* previous;
        ~RestoreFrame() { slot = previous; }
    } restore{pump_frame_, frame.previous};
    synchronize_position();
    if (!sdl_->pump(wait_ms, &GameInput::other_event) || quit_) {
        if (!quit_) {
            quit_ = true;
            handheld_.reset();
        }
        if (camera_active_) {
            camera_active_ = false;
            actions_.pan_camera({}, {});
        }
        return false;
    }
    synchronize_position();
    const auto now = std::chrono::steady_clock::now();
    using Seconds = std::chrono::duration<double>;
    const auto elapsed = std::min(Seconds(now - previous_tick_), Seconds(0.05));
    previous_tick_ = now;
    const bool accepts = !frame.suppress && sdl_->focused() && actions_.accepts_camera();
    const auto camera = frame.suppress ? CameraIntent{} : handheld_.advance(elapsed, accepts);
    const bool active = camera.x != 0 || camera.y != 0;
    const bool deliver = active || camera_active_;
    camera_active_ = active;
    if (deliver) actions_.pan_camera(camera, elapsed);
    Video_ServicePendingPresent();
    return true;
}

void GameInput::synchronize_position() {
    LogicalPoint point{};
    Mouse_Current(&point.x, &point.y, nullptr);
    handheld_.synchronize_position(point);
}

bool GameInput::muted() const noexcept { return quit_ || (pump_frame_ && pump_frame_->suppress); }

bool GameInput::direction_repeat_enabled() const {
    return !muted() && actions_.direction_repeat_enabled();
}

void GameInput::motion(LogicalPoint point) {
    if (muted()) return;
    Mouse_NativeMotion(point.x, point.y);
    actions_.native_event_ready();
}

void GameInput::button(MouseButton button, bool down, LogicalPoint point) {
    if (muted()) return;
    if (!Mouse_NativeButton(native_button(button), down, point.x, point.y, sdl_->event_timestamp(),
                            static_cast<std::uint8_t>(Key_CustomKeyState()))) {
        cancel_held_input();
        throw std::runtime_error("Dark Reign mouse event queue overflow or inactive mouse");
    }
    actions_.native_event_ready();
}

void GameInput::action(PadAction action) {
    if (muted()) return;
    switch (action) {
    case PadAction::activate: actions_.activate_focus(); break;
    case PadAction::back: actions_.back(); break;
    case PadAction::up: actions_.move_focus(FocusDirection::up); break;
    case PadAction::down: actions_.move_focus(FocusDirection::down); break;
    case PadAction::left: actions_.move_focus(FocusDirection::left); break;
    case PadAction::right: actions_.move_focus(FocusDirection::right); break;
    case PadAction::previous_panel: actions_.cycle_panel(PanelDirection::previous); break;
    case PadAction::next_panel: actions_.cycle_panel(PanelDirection::next); break;
    case PadAction::toggle_pause: actions_.toggle_pause(); break;
    }
    synchronize_position();
}

void GameInput::cancel_pointer_button(MouseButton button) {
    Mouse_NativeCancelButton(native_button(button));
    Event_NativeCancelButton(native_button(button));
    actions_.cancel_pointer(button);
}

void GameInput::cancel_held_input() {
    clear_native_input();
}

void GameInput::clear_native_input() {
    handheld_.reset_direction_repeat();
    for (const auto& mapping : keys) {
        const auto scan = mapping.scan;
        blocked_keys_[scan] = blocked_keys_[scan] || Key_Pressed(scan);
    }
    Mouse_ResetButtons();
    Key_Clear();
    Event_ResetEvents();
    actions_.cancel_input();
}

void GameInput::flush_scene_input(bool suppress_current_batch) {
    if (suppress_current_batch) {
        for (auto* frame = pump_frame_; frame; frame = frame->previous) frame->suppress = true;
    }
    clear_native_input();
}

std::optional<LogicalPoint> GameInput::project(void*, int x, int y) {
    if (const auto point = Video_ClientToLogical(x, y)) return LogicalPoint{point->x, point->y};
    return std::nullopt;
}

void GameInput::other_event(void* context, const SDL_Event& event) {
    static_cast<GameInput*>(context)->event(event);
}

void GameInput::event(const SDL_Event& event) {
    if (event.type == SDL_WINDOWEVENT) {
        Video_HandleWindowEvent(event);
        const auto focus = sdl_->focused();
        if (focus != last_focus_) {
            last_focus_ = focus;
            actions_.focus_changed(focus);
            synchronize_position();
        }
    } else if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
        const auto* mapping = std::ranges::find(keys, event.key.keysym.scancode, &KeyMapping::sdl);
        if (mapping == std::end(keys)) return;
        auto& blocked = blocked_keys_[mapping->scan];
        const bool down = event.type == SDL_KEYDOWN;
        if (muted()) {
            blocked = down;
            return;
        }
        if (blocked) {
            if (!down) blocked = false;
            if (!down || event.key.repeat) return;
            blocked = false; // A fresh non-repeat press can rearm after focus loss.
        }
        const auto character = (Key_CustomKeyState() & 3) ? mapping->shifted : mapping->plain;
        if (!Key_NativeEvent(mapping->scan, character, down, event.key.repeat != 0)) {
            cancel_held_input();
            throw std::runtime_error("Dark Reign keyboard event queue overflow");
        }
        actions_.native_event_ready();
    }
}

} // namespace dk::portmaster
