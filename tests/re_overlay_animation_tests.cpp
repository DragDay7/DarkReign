#include "render/ovl_animation_clock.h"

#include <cstdio>
#include <initializer_list>
#include <limits>

#define CHECK(expression) do { \
    if (!(expression)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression); return 1; } \
} while (false)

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
}
