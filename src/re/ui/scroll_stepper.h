#pragma once

#include <algorithm>
#include <chrono>
#include <optional>

namespace dk {

class EdgeScrollStepper {
public:
    using Clock = std::chrono::steady_clock;

    struct Step {
        int x;
        int y;
        int speed;
    };

    Step advance(Clock::time_point now, int x, int y, int speed) {
        const double seconds = previous_ ? std::chrono::duration<double>(now - *previous_).count() : 0.0;
        previous_ = now;
        if (!x && !y) {
            reset_motion();
            return {0, 0, speed};
        }

        double steps = (std::min)(seconds, 0.1) * 30.0;
        double distance{};
        // Integrate the legacy +1 ramp at 30 Hz boundaries, even when a render
        // frame covers only part of a reference step or crosses a boundary.
        while (steps > 0.0 && speed > 5 && speed < 50) {
            const double segment = (std::min)(steps, 1.0 - ramp_);
            distance += speed * segment;
            ramp_ += segment;
            steps -= segment;
            if (ramp_ >= 1.0 - 1e-9) {
                ramp_ = 0.0;
                ++speed;
            }
        }
        distance += speed * steps;
        return {axis(x, distance, x_remainder_), axis(y, distance, y_remainder_), speed};
    }

    void reset_motion() {
        ramp_ = 0.0;
        x_remainder_ = y_remainder_ = 0.0;
    }

private:
    static int axis(int direction, double distance, double& remainder) {
        if (!direction) {
            remainder = 0.0;
            return 0;
        }
        const double displacement = direction * distance + remainder;
        const int pixels = static_cast<int>(displacement);
        remainder = displacement - pixels;
        return pixels;
    }

    std::optional<Clock::time_point> previous_;
    double ramp_{};
    double x_remainder_{};
    double y_remainder_{};
};

} // namespace dk
