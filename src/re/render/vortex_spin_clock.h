#pragma once

#include <algorithm>
#include <chrono>
#include <optional>

namespace dk {

class VortexSpinClock {
public:
    using Clock = std::chrono::steady_clock;

    double advance(Clock::time_point now) {
        const double seconds = previous_ ? std::chrono::duration<double>(now - *previous_).count() : 0.0;
        previous_ = now;
        return (std::min)(seconds, 0.1) * 25.0;
    }

    void reset() { previous_.reset(); }

private:
    std::optional<Clock::time_point> previous_;
};

} // namespace dk
