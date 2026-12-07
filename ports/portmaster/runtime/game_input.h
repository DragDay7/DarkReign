#pragma once

#include "sdl_input.h"

#include <array>

namespace dk::portmaster {

enum class FocusDirection { up, down, left, right };
enum class PanelDirection { previous, next };

// Implement these in the active game/front-end owner. Cancellation must end
// an already dispatched drag/edit without committing it or activating a widget.
class GameInputActions {
public:
    virtual ~GameInputActions() = default;
    virtual void activate_focus() = 0;
    virtual void back() = 0;
    virtual void move_focus(FocusDirection direction) = 0;
    virtual void cycle_panel(PanelDirection direction) = 0;
    virtual void toggle_pause() = 0;
    virtual void cancel_pointer(MouseButton button) = 0;
    virtual void cancel_input() = 0;
    virtual void focus_changed(bool focused) = 0;
    // Called after forwarding one native motion, button edge or keyboard
    // event. An active synchronous frontend may drain its native queue here.
    virtual void native_event_ready() {}
    virtual bool direction_repeat_enabled() const { return false; }
    virtual bool accepts_camera() const = 0;
    // One zero intent ends an active pan, even if the scene is no longer eligible.
    virtual void pan_camera(CameraIntent intent, std::chrono::duration<double> elapsed) = 0;
};

// The SDL/window thread owns one GameInput, after EnginePlatform and video
// initialization and before either is torn down. This is the sole SDL pump.
class GameInput final : private InputSink {
public:
    GameInput(SDL_Window& window, GameInputActions& actions);
    GameInput(std::uint32_t window_id, GameInputActions& actions);
    ~GameInput() override;
    GameInput(const GameInput&) = delete;
    GameInput& operator=(const GameInput&) = delete;

    // False on SDL quit or the owned window closing. Select+Start is owned
    // by PortMaster, not by this pump.
    bool pump(int wait_ms);
    // Clear legacy queues and cancel native gestures without creating releases.
    // Preserve SDL-side held tracking so a held trigger needs a real release
    // before another press. On scene exit suppress the rest of the active batch.
    void flush_scene_input(bool suppress_current_batch);

private:
    struct PumpFrame {
        PumpFrame* previous;
        bool suppress{};
    };
    void motion(LogicalPoint point) override;
    void button(MouseButton button, bool down, LogicalPoint point) override;
    void action(PadAction action) override;
    bool direction_repeat_enabled() const override;
    void cancel_pointer_button(MouseButton button) override;
    void cancel_held_input() override;

    void synchronize_position();
    bool muted() const noexcept;
    void clear_native_input();
    void event(const SDL_Event& event);
    static std::optional<LogicalPoint> project(void*, int x, int y);
    static void other_event(void* context, const SDL_Event& event);

    GameInputActions& actions_;
    bool camera_active_ = false;
    bool quit_ = false;
    PumpFrame* pump_frame_{};
    std::array<bool, 256> blocked_keys_{};
    HandheldInput handheld_{*this};
    std::optional<SdlInput> sdl_;
    bool last_focus_ = false;
    std::chrono::steady_clock::time_point previous_tick_;
};

} // namespace dk::portmaster
