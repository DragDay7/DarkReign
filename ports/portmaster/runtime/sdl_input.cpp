#include "sdl_input.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace dk::portmaster {
namespace {

std::optional<MouseButton> mouse_button(std::uint8_t button) {
    if (button == SDL_BUTTON_LEFT) return MouseButton::left;
    if (button == SDL_BUTTON_RIGHT) return MouseButton::right;
    return std::nullopt;
}

std::optional<PadButton> pad_button(SDL_GameControllerButton button) {
    switch (button) {
    case SDL_CONTROLLER_BUTTON_A: return PadButton::a;
    case SDL_CONTROLLER_BUTTON_B: return PadButton::b;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return PadButton::up;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PadButton::down;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PadButton::left;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PadButton::right;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return PadButton::l1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return PadButton::r1;
    case SDL_CONTROLLER_BUTTON_BACK: return PadButton::select;
    case SDL_CONTROLLER_BUTTON_START: return PadButton::start;
    default: return std::nullopt;
    }
}

bool trigger_axis(unsigned axis) {
    return axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
}

bool neutral(unsigned axis, int value) {
    return trigger_axis(axis) ? value <= 8192 : std::abs(value) <= 4096;
}

} // namespace

SdlInput::SdlInput(std::uint32_t window_id, HandheldInput& input, Project project, void* context)
    : window_id_(window_id), input_(input), project_(project), context_(context) {
    if (!window_id || !project || !SDL_WasInit(SDL_INIT_GAMECONTROLLER))
        throw std::invalid_argument("SDL input requires a window, projection and controller subsystem");
    if (auto* window = SDL_GetWindowFromID(window_id_)) {
        const auto flags = SDL_GetWindowFlags(window);
        focused_ = (flags & SDL_WINDOW_INPUT_FOCUS) && !(flags & SDL_WINDOW_MINIMIZED);
    }
    open_controller();
}

SdlInput::~SdlInput() { close_controller(); }

void SdlInput::close_controller() {
    if (controller_) SDL_GameControllerClose(controller_);
    controller_ = nullptr;
    instance_ = -1;
}

void SdlInput::open_controller() {
    if (controller_) return;
    const int count = SDL_NumJoysticks();
    for (int index = 0; index < count; ++index) {
        if (!SDL_IsGameController(index)) continue;
        auto* controller = SDL_GameControllerOpen(index);
        if (!controller) continue;
        const auto id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller));
        if (id < 0) {
            SDL_GameControllerClose(controller);
            continue;
        }
        controller_ = controller;
        instance_ = id;
        break;
    }
    sync_neutral();
}

void SdlInput::sync_neutral() {
    // SDL may update its current state for the entire batch before the first
    // queued event is read. Do not infer a Start press from this mixed epoch.
    suppress_start_for_batch_ = true;
    axes_.fill(0);
    ignore_axis_.fill(false);
    ignore_button_.fill(false);
    if (!controller_) return;
    for (unsigned i = 0; i < axes_.size(); ++i)
        ignore_axis_[i] = !neutral(i, SDL_GameControllerGetAxis(controller_, static_cast<SDL_GameControllerAxis>(i)));
    for (unsigned i = 0; i < ignore_button_.size(); ++i)
        ignore_button_[i] = SDL_GameControllerGetButton(controller_, static_cast<SDL_GameControllerButton>(i)) != 0;
    // Back/Select is not an action. Preserve it strictly for Start overlap
    // classification even when it was already held before focus/controller gain.
    constexpr auto select = SDL_CONTROLLER_BUTTON_BACK;
    input_.pad_button(PadButton::select, ignore_button_[select]);
    ignore_button_[select] = false;
}

void SdlInput::axis(const SDL_ControllerAxisEvent& event) {
    if (event.axis >= axes_.size()) return;
    if (ignore_axis_[event.axis]) {
        if (neutral(event.axis, event.value)) ignore_axis_[event.axis] = false;
        return;
    }
    axes_[event.axis] = event.value;
    switch (event.axis) {
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: input_.trigger(MouseButton::right, event.value); break;
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: input_.trigger(MouseButton::left, event.value); break;
    case SDL_CONTROLLER_AXIS_LEFTX:
    case SDL_CONTROLLER_AXIS_LEFTY:
        input_.axis(false, axes_[SDL_CONTROLLER_AXIS_LEFTX], axes_[SDL_CONTROLLER_AXIS_LEFTY]);
        break;
    case SDL_CONTROLLER_AXIS_RIGHTX:
    case SDL_CONTROLLER_AXIS_RIGHTY:
        input_.axis(true, axes_[SDL_CONTROLLER_AXIS_RIGHTX], axes_[SDL_CONTROLLER_AXIS_RIGHTY]);
        break;
    }
}

void SdlInput::button(const SDL_ControllerButtonEvent& event) {
    if (event.button >= ignore_button_.size()) return;
    const bool down = event.state == SDL_PRESSED;
    if (event.button == SDL_CONTROLLER_BUTTON_START && suppress_start_for_batch_) {
        ignore_button_[event.button] = down;
        return;
    }
    if (ignore_button_[event.button]) {
        if (!down) ignore_button_[event.button] = false;
        return;
    }
    if (const auto mapping = pad_button(static_cast<SDL_GameControllerButton>(event.button)))
        input_.pad_button(*mapping, down);
}

bool SdlInput::dispatch(const SDL_Event& event, OtherEvent other) {
    event_timestamp_ = event.common.timestamp;
    switch (event.type) {
    case SDL_QUIT:
        return false;
    case SDL_WINDOWEVENT:
        if (event.window.windowID != window_id_) return true;
        if (event.window.event == SDL_WINDOWEVENT_CLOSE) return false;
        if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST || event.window.event == SDL_WINDOWEVENT_MINIMIZED) {
            if (focused_) input_.reset();
            focused_ = false;
        } else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
            if (!focused_) sync_neutral();
            focused_ = true;
        }
        break;
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        if (!focused_ || event.key.windowID != window_id_) return true;
        break;
    case SDL_CONTROLLERDEVICEADDED:
        if (!controller_) open_controller();
        return true;
    case SDL_CONTROLLERDEVICEREMOVED:
        if (event.cdevice.which == instance_) {
            input_.reset();
            close_controller();
            open_controller();
        }
        return true;
    case SDL_CONTROLLERDEVICEREMAPPED:
        if (event.cdevice.which == instance_) {
            input_.reset();
            sync_neutral();
        }
        return true;
    case SDL_CONTROLLERAXISMOTION:
        if (focused_ && controller_ && event.caxis.which == instance_) axis(event.caxis);
        return true;
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
        if (focused_ && controller_ && event.cbutton.which == instance_) button(event.cbutton);
        return true;
    case SDL_MOUSEMOTION:
        if (focused_ && event.motion.windowID == window_id_ && event.motion.which != SDL_TOUCH_MOUSEID)
            input_.pointer_motion(project_(context_, event.motion.x, event.motion.y));
        return true;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (focused_ && event.button.windowID == window_id_ && event.button.which != SDL_TOUCH_MOUSEID) {
            if (const auto mapping = mouse_button(event.button.button)) {
                input_.pointer_button(*mapping, event.type == SDL_MOUSEBUTTONDOWN,
                                      project_(context_, event.button.x, event.button.y));
                return true;
            }
        }
        break;
    }
    if (other) other(context_, event);
    return true;
}

bool SdlInput::pump(int wait_ms, OtherEvent other) {
    SDL_Event event{};
    if (wait_ms > 0 && SDL_WaitEventTimeout(&event, wait_ms) && !dispatch(event, other))
        return false;
    while (SDL_PollEvent(&event))
        if (!dispatch(event, other)) return false;
    suppress_start_for_batch_ = false;
    return true;
}

} // namespace dk::portmaster
