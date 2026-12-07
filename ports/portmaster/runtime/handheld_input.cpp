#include "handheld_input.h"

#include <algorithm>
#include <cmath>

namespace dk::portmaster {
namespace {

constexpr int width = 640;
constexpr int height = 480;
constexpr double deadzone = 0.20;
constexpr double pixels_per_second = 430;
constexpr std::int16_t trigger_press = 16384, trigger_release = 8192;
constexpr PadAction pad_actions[]{
    PadAction::activate, PadAction::back, PadAction::up, PadAction::down,
    PadAction::left, PadAction::right, PadAction::previous_panel, PadAction::next_panel,
};

bool inside(LogicalPoint point) {
    return point.x >= 0 && point.y >= 0 && point.x < width && point.y < height;
}

} // namespace

void HandheldInput::reset() {
    buttons_.fill(false);
    held_.fill({});
    start_overlapped_ = false;
    reset_direction_repeat();
    left_ = right_ = {};
    sink_.cancel_held_input();
}

void HandheldInput::reset_direction_repeat() noexcept { repeat_direction_.reset(); }

void HandheldInput::pad_button(PadButton button, bool down) {
    const auto index = static_cast<unsigned>(button);
    if (index >= buttons_.size() || buttons_[index] == down) return;
    buttons_[index] = down;
    const auto held = [&](PadButton test) { return buttons_[static_cast<unsigned>(test)]; };
    if (button == PadButton::select) {
        if (down && held(PadButton::start)) start_overlapped_ = true;
        return;
    }
    if (button == PadButton::start) {
        if (down) start_overlapped_ = held(PadButton::select);
        else if (!start_overlapped_) sink_.action(PadAction::toggle_pause);
        return;
    }
    if (repeat_direction_ == button) reset_direction_repeat();
    if (!down) return;
    if (button >= PadButton::up && button <= PadButton::right && sink_.direction_repeat_enabled()) {
        repeat_direction_ = button;
        repeat_due_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
    } else reset_direction_repeat();
    sink_.action(pad_actions[index]);
}

HandheldInput::Vector HandheldInput::stick(std::int16_t x, std::int16_t y) {
    const double dx = static_cast<double>(x) / (x < 0 ? 32768.0 : 32767.0);
    const double dy = static_cast<double>(y) / (y < 0 ? 32768.0 : 32767.0);
    const auto radius = std::hypot(dx, dy);
    if (radius <= deadzone) return {};
    const auto speed = (std::min(radius, 1.0) - deadzone) / (1.0 - deadzone);
    return {dx * speed / radius, dy * speed / radius};
}

void HandheldInput::axis(bool camera, std::int16_t x, std::int16_t y) {
    (camera ? right_ : left_) = stick(x, y);
}

void HandheldInput::set_button(MouseButton button, bool down, bool physical) {
    auto& held = held_[static_cast<unsigned>(button)];
    const bool was_down = held.mouse || held.trigger;
    (physical ? held.mouse : held.trigger) = down;
    if (was_down != (held.mouse || held.trigger)) sink_.button(button, down, position());
}

void HandheldInput::trigger(MouseButton button, std::int16_t value) {
    const bool down = held_[static_cast<unsigned>(button)].trigger;
    if ((!down && value >= trigger_press) || (down && value <= trigger_release))
        set_button(button, !down, false);
}

void HandheldInput::pointer_motion(std::optional<LogicalPoint> point) {
    if (!point || !inside(*point)) return;
    const auto old = position();
    x_ = point->x;
    y_ = point->y;
    if (position() != old) sink_.motion(position());
}

void HandheldInput::pointer_button(MouseButton button, bool down, std::optional<LogicalPoint> point) {
    if (!point || !inside(*point)) {
        // A press in the bars never becomes a click. Losing a real drag in a
        // bar cancels the gesture without releasing onto an underlying widget.
        auto& held = held_[static_cast<unsigned>(button)];
        if (!down && held.mouse) {
            held.mouse = false;
            if (!held.trigger) sink_.cancel_pointer_button(button);
        }
        return;
    }
    pointer_motion(point);
    set_button(button, down, true);
}

CameraIntent HandheldInput::advance(std::chrono::duration<double> elapsed, bool accepts_camera) {
    const auto old = position();
    const auto step = std::clamp(elapsed.count(), 0.0, 0.05) * pixels_per_second;
    x_ = std::clamp(x_ + left_.x * step, 0.0, static_cast<double>(width - 1));
    y_ = std::clamp(y_ + left_.y * step, 0.0, static_cast<double>(height - 1));
    if (position() != old) sink_.motion(position());
    if (repeat_direction_) {
        const auto now = std::chrono::steady_clock::now();
        if (!sink_.direction_repeat_enabled()) reset_direction_repeat();
        else if (now >= repeat_due_) {
            const auto action = pad_actions[static_cast<unsigned>(*repeat_direction_)];
            repeat_due_ = now + std::chrono::milliseconds(75);
            sink_.action(action);
        }
    }
    return accepts_camera ? CameraIntent{right_.x, right_.y} : CameraIntent{};
}

LogicalPoint HandheldInput::position() const {
    return {static_cast<int>(x_), static_cast<int>(y_)};
}

void HandheldInput::synchronize_position(LogicalPoint point) {
    if (!inside(point) || point == position()) return;
    x_ = point.x;
    y_ = point.y;
}

} // namespace dk::portmaster
