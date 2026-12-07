#pragma once

#include "shell_input.h"

namespace dk::portmaster {
// Open after EnginePlatform; close before it. This owns the native services
// used by the stock shell but does not dispatch a game mode.
class ShellSession {
public:
    ShellSession() = default;
    ~ShellSession();
    ShellSession(const ShellSession&) = delete;
    ShellSession& operator=(const ShellSession&) = delete;

    using PresentObserver = void (*)(const RedwinPortSurface&);
    using GameplayTickObserver = void (*)(void*);
    void open(PresentObserver observer = nullptr);
    bool pump(int wait_ms);
    void set_input_route(ShellInputSink::Route route);
    int run_stock_shell();
    int run_frontend(GameplayTickObserver tick_observer = nullptr, void* context = nullptr);

private:
    PresentObserver observer_{};
    std::optional<ShellInputSink> input_;
    bool video_{}, packs_{}, sound_{}, cursor_{}, backbuffer_{}, fonts_{}, strings_{}, fsm_{};
};
} // namespace dk::portmaster
