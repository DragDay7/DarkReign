#include "render/ovl_animation_clock.h"
#include "render/vortex_spin_clock.h"
#include "ui/scroll_stepper.h"
#include "world/map_tile_animation.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <numbers>

#define CHECK(expression) do { \
    if (!(expression)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression); return 1; } \
} while (false)

namespace {

constexpr int refresh_rates[]{30, 60, 120, 144};

std::chrono::steady_clock::time_point frame_time(int frame, int refresh) {
    using namespace std::chrono;
    return steady_clock::time_point(duration_cast<steady_clock::duration>(
        nanoseconds(frame * 1'000'000'000LL / refresh)));
}

int test_map_tile_animation(int refresh) {
    dk::MapTileAnimationStepper stepper;
    constexpr int delay = 2;
    dk::MAP_ANIMATION tile{};
    tile.countdown = delay;
    int completed = 0;
    const auto render = [&](std::uint32_t now) {
        stepper.advance(now, &tile, 1, delay, [&](int, dk::MAP_ANIMATION& animation) {
            ++completed;
            animation.frame = 0;
        });
    };

    for (int frame = 0; frame <= refresh; ++frame) {
        const auto now = static_cast<std::uint32_t>(frame * 1000 / refresh);
        render(now);
        const auto ticks = static_cast<int>(now / 40);
        CHECK(completed * 8 + tile.frame == ticks / delay);
        CHECK(tile.countdown == delay - ticks % delay);
    }

    render(9000);
    CHECK(completed == 1 && tile.frame == 5 && tile.countdown == delay);
    render(9001);
    CHECK(tile.countdown == delay);
    stepper.reset();
    render(10000);
    render(10039);
    CHECK(tile.countdown == delay);
    render(10040);
    CHECK(tile.countdown == delay - 1);
    return 0;
}

int test_vortex_spin(int refresh) {
    dk::VortexSpinClock clock;
    constexpr double pi = std::numbers::pi_v<double>;
    constexpr double rotation = -0.05;
    constexpr auto wrapped = static_cast<float>(2.0 * pi + rotation);
    CHECK(clock.advance(frame_time(0, refresh), false) == 0.0);
    double angle{};
    for (int frame = 1; frame <= refresh; ++frame) {
        const double steps = clock.advance(frame_time(frame, refresh), false);
        const double delta = dk::VortexSpinDelta(wrapped, steps, pi);
        CHECK(std::abs(delta - rotation * 25.0 / refresh) < 1e-6);
        angle += delta;
        CHECK(std::abs(angle - rotation * 25.0 * frame / refresh) < 1e-5);
    }
    CHECK(clock.advance(frame_time(10 * refresh, refresh), false) == 2.5);
    CHECK(clock.advance(frame_time(10 * refresh, refresh), false) == 0.0);
    CHECK(clock.advance(frame_time(11 * refresh, refresh), true) == 0.0);
    CHECK(clock.advance(frame_time(20 * refresh, refresh), true) == 0.0);
    CHECK(clock.advance(frame_time(20 * refresh + 1, refresh), false) == 0.0);
    const double resumed = clock.advance(frame_time(20 * refresh + 2, refresh), false);
    CHECK(std::abs(resumed - 25.0 / refresh) < 1e-6);
    clock.reset();
    CHECK(clock.advance(frame_time(21 * refresh, refresh), false) == 0.0);
    return 0;
}

int test_edge_scroll(int refresh) {
    dk::EdgeScrollStepper stepper;
    int x = 0, y = 0, speed = 10;
    for (int frame = 0; frame <= 2 * refresh; ++frame) {
        const auto step = stepper.advance(frame_time(frame, refresh), 1, -1, speed);
        x += step.x;
        y += step.y;
        speed = step.speed;
        if (frame == refresh) CHECK(speed == 40);
    }
    // At 30 Hz, forty reference steps ramp from 10 to 49; twenty more use 50.
    CHECK(std::abs(x - 2180) <= 1);
    CHECK(y == -x && speed == 50);

    using namespace std::chrono_literals;
    const auto start = dk::EdgeScrollStepper::Clock::time_point{};
    dk::EdgeScrollStepper stalled;
    stalled.advance(start, 0, 0, 10);
    const auto clamped = stalled.advance(start + 1s, 1, -1, 10);
    CHECK(clamped.x == 33 && clamped.y == -33 && clamped.speed == 13);

    dk::EdgeScrollStepper slow;
    slow.advance(start, 0, 0, 3);
    const auto first = slow.advance(start + 10ms, 1, 1, 3);
    CHECK(first.x == 0 && first.y == 0);
    const auto idle_x = slow.advance(start + 20ms, 0, 1, 3);
    CHECK(idle_x.x == 0 && idle_x.y == 1);
    const auto resumed = slow.advance(start + 30ms, 1, 1, 3);
    CHECK(resumed.x == 0 && resumed.y == 1 && resumed.speed == 3);
    return 0;
}

} // namespace

int main() {
    dk::OverlayAnimationClock clock;
    for (std::uint32_t now = 0; now < 40; ++now) CHECK(!clock.advance(now, false));
    CHECK(clock.advance(40, false));
    CHECK(!clock.advance(40, false));
    CHECK(!clock.advance(70, false));

    CHECK(!clock.advance(80, true));
    CHECK(!clock.advance(8000, true));
    CHECK(!clock.advance(8001, false));
    CHECK(!clock.advance(8040, false));
    CHECK(clock.advance(8041, false));
    CHECK(clock.advance(9000, false));
    CHECK(!clock.advance(9001, false));
    CHECK(!clock.advance(9039, false));
    CHECK(clock.advance(9040, false));

    clock.reset();
    CHECK(!clock.advance(std::numeric_limits<std::uint32_t>::max() - 19, false));
    CHECK(!clock.advance(19, false));
    CHECK(clock.advance(20, false));

    for (const int refresh : {60, 120, 165}) {
        clock.reset();
        int steps = 0;
        for (int frame = 0; frame <= refresh; ++frame)
            if (clock.advance(static_cast<std::uint32_t>(frame * 1000 / refresh), false)) ++steps;
        CHECK(steps == 25);
    }
    for (const int refresh : refresh_rates) {
        if (test_map_tile_animation(refresh) || test_vortex_spin(refresh) || test_edge_scroll(refresh)) {
            std::fprintf(stderr, "Display-rate regression at %d Hz\n", refresh);
            return 1;
        }
    }
    return 0;
}
