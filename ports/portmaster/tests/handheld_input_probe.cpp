#include "handheld_input.h"

#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <vector>

namespace {

using namespace dk::portmaster;
using namespace std::chrono_literals;

struct Trace final : InputSink {
    void motion(LogicalPoint point) override { moves.push_back(point); }
    void button(MouseButton button, bool down, LogicalPoint point) override {
        buttons.emplace_back(button, down, point);
    }
    void action(PadAction action) override { actions.push_back(action); }
    bool direction_repeat_enabled() const override { return editing; }
    void cancel_pointer_button(MouseButton button) override { pointer_cancels.push_back(button); }
    void cancel_held_input() override { ++cancels; }
    std::vector<LogicalPoint> moves;
    std::vector<std::tuple<MouseButton, bool, LogicalPoint>> buttons;
    std::vector<PadAction> actions;
    std::vector<MouseButton> pointer_cancels;
    int cancels = 0;
    bool editing = false;
};

#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while (false)

void run() {
    Trace trace;
    HandheldInput input(trace);
    input.axis(false, 2500, 1200);
    input.advance(50ms, true);
    CHECK(trace.moves.empty() && input.position() == LogicalPoint{320, 240});

    input.axis(true, 32767, 32767);
    auto pan = input.advance(50ms, true);
    CHECK(std::abs(std::hypot(pan.x, pan.y) - 1) < 1e-10 && trace.moves.empty());
    pan = input.advance(50ms, false);
    CHECK(pan.x == 0 && pan.y == 0);

    input.trigger(MouseButton::left, 20000);
    input.trigger(MouseButton::left, 12000);
    input.axis(false, -32768, 0);
    pan = input.advance(50ms, true);
    CHECK(pan.x > 0 && trace.moves.size() == 1 && trace.moves.back().x == 298);
    input.trigger(MouseButton::left, 6000);
    CHECK(trace.buttons.size() == 2);
    CHECK(trace.buttons[0] == std::tuple{MouseButton::left, true, LogicalPoint{320, 240}});
    CHECK(trace.buttons[1] == std::tuple{MouseButton::left, false, LogicalPoint{298, 240}});

    input.pointer_button(MouseButton::right, true, std::nullopt);
    input.pointer_button(MouseButton::right, false, LogicalPoint{12, 10});
    CHECK(trace.buttons.size() == 2);
    input.pointer_button(MouseButton::right, true, LogicalPoint{20, 10});
    input.trigger(MouseButton::right, 32767);
    input.pointer_button(MouseButton::right, false, LogicalPoint{18, 10});
    CHECK(trace.buttons.size() == 3);
    input.trigger(MouseButton::right, 0);
    CHECK(trace.buttons.back() == std::tuple{MouseButton::right, false, LogicalPoint{18, 10}});
    input.pointer_button(MouseButton::left, true, LogicalPoint{20, 10});
    input.trigger(MouseButton::right, 20000);
    input.pointer_button(MouseButton::left, false, std::nullopt);
    CHECK(trace.buttons.size() == 6 && trace.cancels == 0);
    CHECK(trace.pointer_cancels == std::vector{MouseButton::left});
    input.trigger(MouseButton::right, 0);
    CHECK(trace.buttons.size() == 7 && trace.buttons.back() ==
          std::tuple{MouseButton::right, false, LogicalPoint{20, 10}});
    input.trigger(MouseButton::left, 20000);
    input.pointer_button(MouseButton::left, true, LogicalPoint{25, 10});
    input.pointer_button(MouseButton::left, false, std::nullopt);
    CHECK(trace.pointer_cancels.size() == 1 && trace.buttons.size() == 8);
    input.trigger(MouseButton::left, 0);
    CHECK(trace.buttons.size() == 9);

    auto press = [&](PadButton button) {
        input.pad_button(button, true);
        input.pad_button(button, true);
        input.pad_button(button, false);
    };
    press(PadButton::a);
    press(PadButton::b);
    press(PadButton::up);
    press(PadButton::l1);
    const std::vector expected{PadAction::activate, PadAction::back, PadAction::up, PadAction::previous_panel};
    CHECK(trace.actions == expected && trace.buttons.size() == 9);

    {
        Trace repeat;
        HandheldInput pad(repeat);
        repeat.editing = true;
        pad.pad_button(PadButton::right, true);
        pad.advance(0ms, false);
        CHECK(repeat.actions.size() == 1);
        std::this_thread::sleep_for(310ms);
        pad.advance(50ms, false);
        pad.advance(50ms, false);
        CHECK(repeat.actions == std::vector{PadAction::right, PadAction::right});
        pad.pad_button(PadButton::right, false);
        pad.pad_button(PadButton::left, true);
        pad.reset_direction_repeat();
        std::this_thread::sleep_for(310ms);
        pad.advance(50ms, false);
        CHECK(repeat.actions == std::vector{PadAction::right, PadAction::right, PadAction::left});
    }

    input.pad_button(PadButton::start, true);
    CHECK(trace.actions == expected);
    input.pad_button(PadButton::start, false);
    CHECK(trace.actions.size() == 5 && trace.actions.back() == PadAction::toggle_pause);
    input.pad_button(PadButton::select, true);
    press(PadButton::start);
    input.pad_button(PadButton::select, false);
    input.pad_button(PadButton::start, true);
    press(PadButton::select);
    input.pad_button(PadButton::start, false);
    CHECK(trace.actions.size() == 5);

    input.reset();
    // A reconnect/focus gain seeds Select without dispatching an action.
    input.pad_button(PadButton::select, true);
    press(PadButton::start);
    CHECK(trace.actions.size() == 5);
    input.pad_button(PadButton::select, false);

    input.pad_button(PadButton::start, true);
    input.trigger(MouseButton::left, 32767);
    input.reset();
    input.pad_button(PadButton::start, false);
    input.trigger(MouseButton::left, 0);
    CHECK(trace.cancels == 2 && trace.buttons.size() == 10 && trace.actions.size() == 5);
    const auto resting = input.position();
    pan = input.advance(50ms, true);
    CHECK(input.position() == resting && pan.x == 0 && pan.y == 0);
    input.pointer_motion(LogicalPoint{639, 479});
    pan = input.advance(50ms, true);
    CHECK(input.position() == LogicalPoint{639, 479} && pan.x == 0 && pan.y == 0);
}

} // namespace

int main() {
    try {
        run();
        std::puts("Independent sticks, idle edges, held trigger transitions, cancel and pause/exit classification: PASS");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
