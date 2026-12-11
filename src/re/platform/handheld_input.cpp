#include "platform/handheld_input.h"

#include <algorithm>
#include <cmath>

namespace dk {
namespace {

constexpr std::array actions{PadAction::activate, PadAction::back, PadAction::up, PadAction::down,
    PadAction::left, PadAction::right, PadAction::previous_panel, PadAction::next_panel};

constexpr auto Index(PadButton button) { return static_cast<unsigned>(button); }
constexpr double chord_tap_limit = 0.30;
constexpr std::array squad_by_direction{0, 2, 3, 1}; // Up, Down, Left, Right
constexpr std::array cycle_by_direction{PadAction::cycle_unit_prev, PadAction::cycle_unit_next,
    PadAction::cycle_visible_prev, PadAction::cycle_visible_next};

bool TriggerHeld(bool held, std::int16_t value) {
    return held ? value > 8192 : value >= 16384;
}

CameraIntent Filter(std::int16_t x, std::int16_t y) {
    const double dx = x / (x < 0 ? 32768.0 : 32767.0);
    const double dy = y / (y < 0 ? 32768.0 : 32767.0);
    const double radius = std::hypot(dx, dy);
    constexpr double deadzone = 0.20;
    if (radius <= deadzone) return {};
    const double scaled = (std::min(radius, 1.0) - deadzone) / (1.0 - deadzone);
    const double speed = scaled * scaled / radius;
    return {dx * speed, dy * speed};
}

} // namespace

void HandheldInput::reset() {
    held_.fill(false);
    trigger_held_.fill(false);
    a_pointer_held_ = r2_pointer_held_ = false;
    b_pointer_held_ = l2_pointer_held_ = false;
    osk_trigger_ = false;
    left_ = right_ = {};
    overlapped_ = false;
    x_chorded_ = y_chorded_ = select_chorded_ = false;
    x_held_seconds_ = y_held_seconds_ = select_held_seconds_ = 0.0;
    repeat_ = PadButton::count;
    sink_.cancel();
}

void HandheldInput::set_bounds(int w, int h) {
    w_ = std::max(1, w);
    h_ = std::max(1, h);
    x_ = std::clamp(x_, 0.0, static_cast<double>(w_ - 1));
    y_ = std::clamp(y_, 0.0, static_cast<double>(h_ - 1));
}

PadPoint HandheldInput::position() const { return {static_cast<int>(x_), static_cast<int>(y_)}; }

void HandheldInput::synchronize_position(PadPoint point) {
    if (point == position()) return;
    x_ = std::clamp(point.x, 0, w_ - 1);
    y_ = std::clamp(point.y, 0, h_ - 1);
}

void HandheldInput::pad_button(PadButton button, bool down) {
    const auto index = Index(button);
    if (index >= held_.size() || held_[index] == down) return;
    held_[index] = down;
    const bool select = held_[Index(PadButton::select)];
    const bool x = held_[Index(PadButton::x)], y = held_[Index(PadButton::y)];
    const auto text_focused = [&] { return sink_.text_focused && sink_.text_focused(); };
    const auto direction_held = [&] {
        return std::any_of(held_.begin() + Index(PadButton::up),
                           held_.begin() + Index(PadButton::right) + 1, [](bool held) { return held; });
    };
    if (button == PadButton::select) {
        select_held_seconds_ = 0.0;
        if (down) {
            const bool start = held_[Index(PadButton::start)];
            if (start) overlapped_ = true;
            repeat_ = PadButton::count;
            select_chorded_ = start || x || y || direction_held() || text_focused();
        } else {
            const bool tap = !select_chorded_ && !text_focused();
            select_chorded_ = false;
            if (tap) sink_.action(PadAction::select_nearest_unit);
        }
        return;
    }
    if (button == PadButton::start) {
        if (down) {
            overlapped_ = select;
            if (select) select_chorded_ = true;
        } else if (!overlapped_) sink_.action(PadAction::toggle_pause);
        return;
    }
    if (repeat_ == button) repeat_ = PadButton::count;
    if (button == PadButton::a) {
        if (down) repeat_ = PadButton::count;
        primary(down, a_pointer_held_);
        return;
    }
    if (button == PadButton::b) {
        if (down) repeat_ = PadButton::count;
        secondary(down, b_pointer_held_);
        return;
    }
    if (button == PadButton::x || button == PadButton::y) {
        const bool is_x = button == PadButton::x;
        auto& chorded = is_x ? x_chorded_ : y_chorded_;
        auto& held_seconds = is_x ? x_held_seconds_ : y_held_seconds_;
        held_seconds = 0.0;
        if (down) {
            repeat_ = PadButton::count;
            if (select) select_chorded_ = true;
            chorded = select || text_focused() || direction_held();
        } else {
            const bool tap = !chorded && !select && !text_focused();
            chorded = false;
            if (tap) sink_.action(is_x ? PadAction::select_visible : PadAction::jump_alert);
        }
        return;
    }
    if (!down) return;
    const bool direction = button >= PadButton::up && button <= PadButton::right;
    if (direction && (x || y || select)) {
        if (x) x_chorded_ = true;
        if (y) y_chorded_ = true;
        if (select) select_chorded_ = true;
        if (!text_focused()) {
            repeat_ = PadButton::count;
            const auto offset = index - Index(PadButton::up);
            if (x || y) {
                const auto first = x ? PadAction::assign_squad_1 : PadAction::recall_squad_1;
                sink_.action(static_cast<PadAction>(static_cast<int>(first) + squad_by_direction[offset]));
            } else {
                sink_.action(cycle_by_direction[offset]);
            }
            return;
        }
    }
    repeat_ = direction && sink_.direction_repeat_enabled() ? button : PadButton::count;
    until_repeat_ = 0.30;
    sink_.action(actions[index]);
}

void HandheldInput::axis(bool camera, std::int16_t x, std::int16_t y) {
    (camera ? right_ : left_) = Filter(x, y);
}

void HandheldInput::primary(bool down, bool& pointer_held) {
    if (down && ((sink_.text_focused && sink_.text_focused()) ||
                 (sink_.focus_active && sink_.focus_active()))) {
        sink_.action(PadAction::activate);
        return;
    }
    if (pointer_held == down) return;
    const bool was_held = a_pointer_held_ || r2_pointer_held_;
    pointer_held = down;
    if (was_held != (a_pointer_held_ || r2_pointer_held_))
        sink_.button(true, down, position());
}

void HandheldInput::secondary(bool down, bool& pointer_held) {
    if (down && ((sink_.text_focused && sink_.text_focused()) ||
                 (sink_.focus_active && sink_.focus_active()) ||
                 (sink_.secondary_uses_back && sink_.secondary_uses_back()))) {
        sink_.action(PadAction::back);
        return;
    }
    if (pointer_held == down) return;
    const bool was_held = b_pointer_held_ || l2_pointer_held_;
    pointer_held = down;
    if (was_held != (b_pointer_held_ || l2_pointer_held_))
        sink_.button(false, down, position());
}

void HandheldInput::trigger(bool left_trigger, std::int16_t value) {
    auto& held = trigger_held_[left_trigger ? 0 : 1];
    if (TriggerHeld(held, value) != held) {
        held = !held;
        if (!left_trigger) {
            primary(held, r2_pointer_held_);
        } else if (held && ((sink_.text_focused && sink_.text_focused()) ||
            (sink_.focus_highlighted_text && sink_.focus_highlighted_text()))) {
            osk_trigger_ = true;
            sink_.toggle_osk();
        } else if (!held && osk_trigger_) {
            osk_trigger_ = false;
        } else {
            secondary(held, l2_pointer_held_);
        }
    }
}

CameraIntent HandheldInput::advance(double seconds, bool accepts_camera) {
    const double dt = std::max(0.0, seconds);
    const auto update_hold = [&](PadButton button, bool& chorded, double& held_seconds) {
        if (!held_[Index(button)] || chorded) return;
        held_seconds += dt;
        if (held_seconds >= chord_tap_limit) chorded = true;
    };
    update_hold(PadButton::x, x_chorded_, x_held_seconds_);
    update_hold(PadButton::y, y_chorded_, y_held_seconds_);
    update_hold(PadButton::select, select_chorded_, select_held_seconds_);

    const auto prior = position();
    const auto step = std::clamp(seconds, 0.0, 0.05) * 430.0;
    x_ = std::clamp(x_ + left_.x * step, 0.0, static_cast<double>(w_ - 1));
    y_ = std::clamp(y_ + left_.y * step, 0.0, static_cast<double>(h_ - 1));
    if (prior != position()) sink_.motion(position());
    if (repeat_ != PadButton::count) {
        if (!sink_.direction_repeat_enabled()) repeat_ = PadButton::count;
        else if ((until_repeat_ -= dt) <= 0.0) {
            until_repeat_ = 0.075;
            sink_.action(actions[Index(repeat_)]);
        }
    }
    return accepts_camera ? right_ : CameraIntent{};
}

void HandheldController::reset() {
    held_.fill(false);
    triggers_.fill(false);
    input_.reset();
}

bool HandheldController::shoulders_idle() const {
    return !held_[Index(PadButton::l1)] && !held_[Index(PadButton::r1)] && !triggers_[0] && !triggers_[1];
}

void HandheldController::button(PadButton button, bool down, bool swap_shoulders, bool swap_faces) {
    const auto index = Index(button);
    if (index >= held_.size() || held_[index] == down) return;
    // Keep press and release on the same mapping when a menu activation changes it.
    if (!held_[Index(PadButton::a)] && !held_[Index(PadButton::b)] &&
        !held_[Index(PadButton::x)] && !held_[Index(PadButton::y)]) swap_faces_ = swap_faces;
    if (shoulders_idle()) swap_shoulders_ = swap_shoulders;
    held_[index] = down;
    if (swap_shoulders_ && (button == PadButton::l1 || button == PadButton::r1)) {
        input_.trigger(button == PadButton::l1, down ? 32767 : 0);
        return;
    }
    if (swap_faces_) {
        switch (button) {
        case PadButton::a: button = PadButton::b; break;
        case PadButton::b: button = PadButton::a; break;
        case PadButton::x: button = PadButton::y; break;
        case PadButton::y: button = PadButton::x; break;
        default: break;
        }
    }
    input_.pad_button(button, down);
}

void HandheldController::trigger(bool left, std::int16_t value, bool swap_shoulders) {
    if (shoulders_idle()) swap_shoulders_ = swap_shoulders;
    auto& held = triggers_[left ? 0 : 1];
    const bool down = TriggerHeld(held, value);
    if (held == down) return;
    held = down;
    if (swap_shoulders_) input_.pad_button(left ? PadButton::l1 : PadButton::r1, down);
    else input_.trigger(left, value);
}

} // namespace dk
