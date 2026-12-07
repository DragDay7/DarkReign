#pragma once

#include "handheld_input.h"

#include <SDL.h>

namespace dk::portmaster {

// The caller initializes SDL video and game controllers and calls this from
// the sole event loop. Projection must reject presses in the letterbox bars.
class SdlInput {
public:
    using Project = std::optional<LogicalPoint> (*)(void*, int, int);
    using OtherEvent = void (*)(void*, const SDL_Event&);

    SdlInput(std::uint32_t window_id, HandheldInput& input, Project project, void* context);
    ~SdlInput();
    SdlInput(const SdlInput&) = delete;
    SdlInput& operator=(const SdlInput&) = delete;

    // Returns false only for SDL quit or the owned window's close event.
    bool pump(int wait_ms, OtherEvent other = nullptr);
    bool focused() const noexcept { return focused_; }
    std::uint32_t event_timestamp() const noexcept { return event_timestamp_; }

private:
    bool dispatch(const SDL_Event& event, OtherEvent other);
    void open_controller();
    void close_controller();
    void sync_neutral();
    void axis(const SDL_ControllerAxisEvent&);
    void button(const SDL_ControllerButtonEvent&);

    std::uint32_t window_id_;
    HandheldInput& input_;
    Project project_;
    void* context_;
    SDL_GameController* controller_ = nullptr;
    SDL_JoystickID instance_ = -1;
    bool focused_ = true;
    bool suppress_start_for_batch_ = false;
    std::uint32_t event_timestamp_ = 0;
    std::array<std::int16_t, SDL_CONTROLLER_AXIS_MAX> axes_{};
    std::array<bool, SDL_CONTROLLER_AXIS_MAX> ignore_axis_{};
    std::array<bool, SDL_CONTROLLER_BUTTON_MAX> ignore_button_{};
};

} // namespace dk::portmaster
