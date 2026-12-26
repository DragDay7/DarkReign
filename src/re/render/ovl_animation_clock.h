#pragma once

#include <cstdint>
#include <optional>

namespace dk {

class OverlayAnimationClock {
public:
    static constexpr std::uint32_t interval_ms = 40;

    bool advance(std::uint32_t now, bool paused) {
        if (paused) {
            reset();
            return false;
        }
        if (!boundary_) {
            boundary_ = now;
            return false;
        }

        const auto elapsed = now - *boundary_;
        if (elapsed < interval_ms) return false;
        // Keep the cadence between ordinary render frames, but discard missed
        // steps after a stall and wait a full interval before stepping again.
        boundary_ = elapsed < 2 * interval_ms ? now - elapsed % interval_ms : now;
        return true;
    }

    void reset() { boundary_.reset(); }

private:
    std::optional<std::uint32_t> boundary_;
};

} // namespace dk
