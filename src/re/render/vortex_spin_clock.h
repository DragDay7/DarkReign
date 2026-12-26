#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>

namespace dk {

inline double VortexSpinDelta(float rotation, double rotation_steps, double pi) {
    // The stored step is circular; reduce it before applying a fractional tick.
    const double step = std::remainder(static_cast<double>(rotation), 2.0 * pi);
    return (step == -pi ? pi : step) * rotation_steps;
}

class VortexSpinClock {
public:
    using Clock = std::chrono::steady_clock;

    double advance(Clock::time_point now, bool paused) {
        if (paused) {
            reset();
            return 0.0;
        }
        const double seconds = previous_ ? std::chrono::duration<double>(now - *previous_).count() : 0.0;
        previous_ = now;
        return (std::min)(seconds, 0.1) * 25.0;
    }

    void reset() { previous_.reset(); }

private:
    std::optional<Clock::time_point> previous_;
};

} // namespace dk
