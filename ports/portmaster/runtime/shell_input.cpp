#include "shell_input.h"

#include "ui/igidisp.h"
#include "ui/igievnt.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_ui.h"
#include "ui/shell_redsmk.h"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace dk::portmaster {
namespace {

ShellInputSink* active;

RedwinPortServices validate_rendering(RedwinPortServices rendering) {
    if (active) throw std::logic_error("Only one shell input sink may be installed");
    if (!rendering.surface || !rendering.present || !rendering.clear || !rendering.blit || !rendering.box ||
        !rendering.font_width || !rendering.font_height || !rendering.font_print)
        throw std::invalid_argument("Incomplete shell rendering services");
    return rendering;
}

} // namespace

bool pump_active_shell_input(int wait_ms) {
    if (!active) throw std::logic_error("No active shell input sink");
    return active->pump(wait_ms);
}

ShellInputSink::ShellInputSink(SDL_Window& window, const RedwinPortServices& rendering)
    : ShellInputSink(SDL_GetWindowID(&window), rendering) {}

ShellInputSink::ShellInputSink(std::uint32_t window_id, const RedwinPortServices& rendering)
    : rendering_(validate_rendering(rendering)), redwin_{
        .context = this,
        .pump = [](void* context) { return static_cast<ShellInputSink*>(context)->pump(1); },
        .surface = [](void* context) {
            const auto& r = static_cast<ShellInputSink*>(context)->rendering_;
            return r.surface(r.context);
        },
        .present = [](void* context) {
            const auto& r = static_cast<ShellInputSink*>(context)->rendering_;
            r.present(r.context);
        },
        .clear = [](void* context) {
            const auto& r = static_cast<ShellInputSink*>(context)->rendering_;
            r.clear(r.context);
        },
        .blit = [](void* context, const RedwinPortClip* clip, int x, int y, RedwinPortBitmap source,
                   int sx, int sy, int width, int height, bool overlay) {
            const auto& r = static_cast<ShellInputSink*>(context)->rendering_;
            r.blit(r.context, clip, x, y, source, sx, sy, width, height, overlay);
        },
        .box = [](void* context, const RedwinPortClip* clip, int x, int y, int width, int height,
                  int colour, bool filled) {
            const auto& r = static_cast<ShellInputSink*>(context)->rendering_;
            r.box(r.context, clip, x, y, width, height, colour, filled);
        },
        .font_width = [](void* context, const char* text, int index) {
            const auto& r = static_cast<ShellInputSink*>(context)->rendering_;
            return r.font_width(r.context, text, index);
        },
        .font_height = [](void* context, int index) {
            const auto& r = static_cast<ShellInputSink*>(context)->rendering_;
            return r.font_height(r.context, index);
        },
        .font_print = [](void* context, int x, int y, const char* text, int index, const RedwinPortClip* clip) {
            const auto& r = static_cast<ShellInputSink*>(context)->rendering_;
            r.font_print(r.context, x, y, text, index, clip);
        },
    }, input_(window_id, *this) {
    redwinSetPortServices(&redwin_);
    if (!redsmkSetPortMasterServices({
            this,
            [](void* context, int wait) { return static_cast<ShellInputSink*>(context)->pump(wait); },
            [](void* context, bool after) {
                static_cast<ShellInputSink*>(context)->input_.flush_scene_input(after);
            },
        })) {
        redwinSetPortServices(nullptr);
        throw std::logic_error("Cannot bind active REDSMK playback to a new input sink");
    }
    active = this;
}

ShellInputSink::~ShellInputSink() {
    if (!redsmkSetPortMasterServices({})) {
        std::fputs("Close REDSMK playback and widgets before destroying the shell input sink\n", stderr);
        std::abort();
    }
    redwinSetPortServices(nullptr);
    active = nullptr;
}

bool ShellInputSink::pump(int wait_ms) {
    if (input_.pump(wait_ms)) return true;
    redwinPortRequestClose();
    return false;
}

void ShellInputSink::set_route(Route route) {
    if (route_ == route) return;
    if (route_ == Route::gameplay) IGI_DoHandheldScroll(0.0, 0.0, 0.0);
    input_.flush_scene_input(true);
    route_ = route;
}

void ShellInputSink::navigate(RedwinControllerAction action) {
    if (redsmkPlaybackActive()) {
        if (action == RedwinControllerAction::activate || action == RedwinControllerAction::back) redsmkRequestSkip();
        return;
    }
    using Source = RedwinControllerAction;
    using Desktop = mm_instant::DesktopControllerAction;
    using Hud = IGI_HandheldFocusAction;
    if (route_ == Route::shell) return static_cast<void>(redwinControllerInput(action));
    const auto dispatch = [&]<class Target>(Target target) {
        if constexpr (std::is_same_v<Target, Desktop>) {
            if (auto* desktop = mm_instant::DesktopControllerActive())
                mm_instant::DesktopControllerInput(desktop, target);
        } else IGI_HandheldFocusInput(target);
    };
    const auto forward = [&]<class Target>() {
        switch (action) {
        case Source::activate: dispatch(Target::activate); break;
        case Source::back: dispatch(Target::back); break;
        case Source::up: dispatch(Target::up); break;
        case Source::down: dispatch(Target::down); break;
        case Source::left: dispatch(Target::left); break;
        case Source::right: dispatch(Target::right); break;
        }
    };
    if (route_ == Route::instant_action) forward.template operator()<Desktop>();
    else forward.template operator()<Hud>();
}

void ShellInputSink::activate_focus() { navigate(RedwinControllerAction::activate); }
void ShellInputSink::back() { navigate(RedwinControllerAction::back); }

void ShellInputSink::move_focus(FocusDirection direction) {
    switch (direction) {
    case FocusDirection::up: navigate(RedwinControllerAction::up); break;
    case FocusDirection::down: navigate(RedwinControllerAction::down); break;
    case FocusDirection::left: navigate(RedwinControllerAction::left); break;
    case FocusDirection::right: navigate(RedwinControllerAction::right); break;
    }
}

void ShellInputSink::native_event_ready() {
    if (route_ == Route::shell && !redsmkPlaybackActive()) redwinPortInputCheckpoint();
}

bool ShellInputSink::direction_repeat_enabled() const {
    if (redsmkPlaybackActive()) return false;
    if (route_ == Route::shell) return redwinControllerEditing();
    if (route_ == Route::gameplay) return IGI_HandheldSliderEditing();
    return route_ == Route::instant_action && mm_instant::DesktopControllerActive() &&
        mm_instant_ui::controller_widget_edit_active();
}

void ShellInputSink::cancel_pointer(MouseButton button) {
    if (route_ == Route::shell) redwinPortCancelPointer(button == MouseButton::left ? 1U : 2U);
    else cancel_input();
}

void ShellInputSink::cancel_input() {
    if (route_ == Route::shell) redwinPortCancelPointer(3U);
    else if (route_ == Route::gameplay) IGI_CancelHandheldFocusInput();
    else if (auto* desktop = mm_instant::DesktopControllerActive())
        mm_instant::DesktopControllerCancelInput(desktop);
}

void ShellInputSink::cycle_panel(PanelDirection direction) {
    if (route_ == Route::gameplay && !redsmkPlaybackActive())
        IGI_CycleHandheldPanel(direction == PanelDirection::next ? 1 : -1);
}

void ShellInputSink::toggle_pause() {
    if (route_ == Route::gameplay && !redsmkPlaybackActive()) IGI_ToggleHandheldPause();
}

void ShellInputSink::focus_changed(bool) {}
bool ShellInputSink::accepts_camera() const {
    return route_ == Route::gameplay && !redsmkPlaybackActive() && !IGI_IsPopupWindowActive() &&
        !IGI_HandheldSliderEditing();
}

void ShellInputSink::pan_camera(CameraIntent intent, std::chrono::duration<double> elapsed) {
    if (route_ == Route::gameplay) IGI_DoHandheldScroll(intent.x, intent.y, elapsed.count());
}

} // namespace dk::portmaster
