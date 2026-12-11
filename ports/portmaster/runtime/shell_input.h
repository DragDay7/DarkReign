#pragma once

#include "game_input.h"
#include "ui/shell_redwin.h"

namespace dk::portmaster {

bool pump_active_shell_input(int wait_ms);

// Own on the SDL window thread, after video/EnginePlatform initialization.
// Destroy after shell dialogs and movie widgets are closed, before video teardown.
class ShellInputSink final : private GameInputActions {
public:
    enum class Route { shell, instant_action, gameplay };

    // The render callbacks keep their original context. The supplied pump is
    // unused; both REDWIN and REDSMK receive the same GameInput pump instead.
    ShellInputSink(SDL_Window&, const RedwinPortServices& rendering);
    ShellInputSink(std::uint32_t window_id, const RedwinPortServices& rendering);
    ~ShellInputSink() override;
    ShellInputSink(const ShellInputSink&) = delete;
    ShellInputSink& operator=(const ShellInputSink&) = delete;

    bool pump(int wait_ms);
    // Change between scene loops, leaving the native queues to the active scene.
    // Enter gameplay after HUD initialization and leave it before HUD teardown.
    void set_route(Route);

private:
    void activate_focus() override;
    void back() override;
    void move_focus(FocusDirection) override;
    void cycle_panel(PanelDirection) override;
    void toggle_pause() override;
    void cancel_pointer(MouseButton) override;
    void cancel_input() override;
    void focus_changed(bool) override;
    void native_event_ready() override;
    bool direction_repeat_enabled() const override;
    bool accepts_camera() const override;
    void pan_camera(CameraIntent, std::chrono::duration<double>) override;
    void navigate(RedwinControllerAction);

    Route route_{Route::shell};
    RedwinPortServices rendering_;
    RedwinPortServices redwin_;
    GameInput input_;
};

} // namespace dk::portmaster
