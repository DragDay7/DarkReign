#include "engine_platform.h"
#include "shell_session.h"

#include <cstdio>
#include <exception>

int main() try {
    dk::portmaster::EnginePlatform platform("gamedata");
    dk::portmaster::ShellSession shell;
    shell.open();
    const auto mode = shell.run_frontend();
    if (mode == 6) return 0;
    std::fprintf(stderr, "Dark Reign: unsupported frontend mode %d\n", mode);
    return 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Dark Reign: %s\n", error.what());
    return 1;
}
