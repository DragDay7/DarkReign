#pragma once

#include "core/dk_structs.h"
#include "render/ovl_animation_clock.h"

namespace dk {

class MapTileAnimationStepper {
public:
    void advance(std::uint32_t now, MAP_ANIMATION* animations, int count, int delay, auto recycle) {
        if (!clock_.advance(now, false)) return;
        for (int i = 0; i < count; ++i) {
            auto& animation = animations[i];
            if (--animation.countdown != 0) continue;
            ++animation.frame;
            animation.countdown = static_cast<std::uint8_t>(delay);
            if (animation.frame == 8) recycle(i, animation);
        }
    }

    void reset() { clock_.reset(); }

private:
    OverlayAnimationClock clock_;
};

} // namespace dk
