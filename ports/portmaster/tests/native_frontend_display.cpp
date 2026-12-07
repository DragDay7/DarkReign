#include "engine_platform.h"
#include "shell_session.h"

#include <algorithm>
#include <cstdio>

namespace {
void observe(const dk::RedwinPortSurface& frame) {
    static bool reported;
    if (reported || !frame.pixels || frame.width != 640 || frame.height != 480 || frame.pitch != 640 ||
        *reinterpret_cast<const int*>(dk::va_to_addr(0x0060C220U)) != 3) return;
    const auto [low, high] = std::minmax_element(frame.pixels, frame.pixels + 640 * 480);
    if (*low == *high) return;
    std::puts("Submitted stock Main Menu; check the physical panel for a visible image.");
    std::fflush(stdout);
    reported = true;
}
} // namespace

int main() try {
    std::puts("Dark Reign private native frontend — stock campaign handoff.");
    std::fflush(stdout);
    dk::portmaster::EnginePlatform platform("gamedata");
    dk::portmaster::ShellSession shell;
    shell.open(observe);
    const auto launch = shell.run_frontend();
    if (launch == 6) return 0;
    std::fprintf(stderr, "Dark Reign: unsupported frontend mode %d\n", launch);
    return 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Dark Reign: %s\n", error.what());
    return 1;
}
