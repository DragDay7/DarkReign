#include "sdl_input.h"

#include <cstdio>
#include <stdexcept>

namespace {

using namespace dk::portmaster;

struct Trace final : InputSink {
    void motion(LogicalPoint value) override { last = value; }
    void button(MouseButton button, bool down, LogicalPoint point) override {
        last_button = button;
        last_down = down;
        last = point;
        ++edges;
    }
    void action(PadAction) override { ++actions; }
    void cancel_pointer_button(MouseButton) override { ++cancels; }
    void cancel_held_input() override { ++cancels; }
    LogicalPoint last{};
    MouseButton last_button{};
    bool last_down = false;
    int edges = 0, actions = 0, cancels = 0, other = 0;
};

void check(bool value, const char* description) {
    if (!value) throw std::runtime_error(description);
}

std::optional<LogicalPoint> project(void*, int x, int y) {
    if (y < 90 || y >= 630) return std::nullopt;
    return LogicalPoint{x * 640 / 720, (y - 90) * 480 / 540};
}

void observe_other(void* context, const SDL_Event& event) {
    if (event.type == SDL_USEREVENT) ++static_cast<Trace*>(context)->other;
}

void push(SDL_Event event) {
    if (SDL_PushEvent(&event) != 1) throw std::runtime_error(SDL_GetError());
}

void run() {
    constexpr Uint32 id = 1; // Synthetic source ID; the probe opens no window.
    const auto first_controller = [] {
        for (int i = 0; i < SDL_NumJoysticks(); ++i)
            if (SDL_IsGameController(i)) return SDL_JoystickGetDeviceInstanceID(i);
        return SDL_JoystickID{-1};
    };
    struct VirtualPad {
        int index = -1;
        ~VirtualPad() { if (index >= 0) SDL_JoystickDetachVirtual(index); }
    } virtual_pad;
    auto controller = first_controller();
    if (controller < 0) {
        virtual_pad.index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
                                                      SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
        controller = first_controller();
    }
    check(controller >= 0, "SDL probe found no game controller or virtual game controller");
    Trace trace;
    HandheldInput handheld(trace);
    SdlInput adapter(id, handheld, project, &trace);
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    const auto fire_mouse = [=](bool down, int y) {
        SDL_Event event{};
        event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        event.button.windowID = id;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.x = 360;
        event.button.y = y;
        push(event);
    };
    fire_mouse(true, 89);
    fire_mouse(false, 360);
    check(adapter.pump(0) && trace.edges == 0, "Press above viewport generated an edge");
    fire_mouse(true, 360);
    check(adapter.pump(0) && trace.edges == 1 && trace.last == LogicalPoint{320, 240}, "Incorrect pointer down");

    SDL_Event focus{};
    focus.type = SDL_WINDOWEVENT;
    focus.window.windowID = id;
    focus.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
    push(focus);
    fire_mouse(false, 360);
    check(adapter.pump(0) && trace.edges == 1 && trace.cancels == 1, "Focus loss fired a release");
    focus.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
    push(focus);
    const auto fire_pad = [=](Uint8 button, bool down) {
        SDL_Event event{};
        event.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
        event.cbutton.which = controller;
        event.cbutton.button = button;
        event.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
        push(event);
    };
    fire_pad(SDL_CONTROLLER_BUTTON_START, true);
    fire_pad(SDL_CONTROLLER_BUTTON_START, false);
    fire_pad(SDL_CONTROLLER_BUTTON_BACK, false);
    fire_mouse(true, 360);
    fire_mouse(false, 360);
    SDL_Event other{};
    other.type = SDL_USEREVENT;
    push(other);
    check(adapter.pump(0, observe_other) && trace.edges == 3 && trace.other == 1 && trace.actions == 0,
          "Focus restore or non-input event forwarding failed");
    fire_pad(SDL_CONTROLLER_BUTTON_START, true);
    fire_pad(SDL_CONTROLLER_BUTTON_START, false);
    check(adapter.pump(0) && trace.actions == 1,
          "A fresh Start in the following SDL batch did not toggle once");

    const auto fire_trigger = [=](Uint8 axis, Sint16 value) {
        SDL_Event event{};
        event.type = SDL_CONTROLLERAXISMOTION;
        event.caxis.which = controller;
        event.caxis.axis = axis;
        event.caxis.value = value;
        push(event);
    };
    const auto check_trigger = [&](Uint8 axis, MouseButton expected) {
        const auto edges = trace.edges;
        fire_trigger(axis, 0);
        fire_trigger(axis, 20000);
        check(adapter.pump(0) && trace.edges == edges + 1 && trace.last_button == expected && trace.last_down,
              "Trigger press mapped to the wrong mouse button");
        fire_trigger(axis, 12000);
        check(adapter.pump(0) && trace.edges == edges + 1, "Trigger did not stay held through hysteresis");
        fire_trigger(axis, 6000);
        check(adapter.pump(0) && trace.edges == edges + 2 && trace.last_button == expected && !trace.last_down,
              "Trigger release did not match the press");
    };
    check_trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, MouseButton::right);
    check_trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, MouseButton::left);
    fire_mouse(true, 360);
    check(adapter.pump(0) && trace.last_button == MouseButton::left && trace.last_down,
          "Physical left mouse press changed with the trigger mapping");
    fire_mouse(false, 360);
    check(adapter.pump(0) && trace.last_button == MouseButton::left && !trace.last_down,
          "Physical left mouse release changed with the trigger mapping");

    SDL_Event quit{};
    quit.type = SDL_QUIT;
    push(quit);
    check(!adapter.pump(5), "SDL_QUIT was not propagated");
    std::printf("SDL event routing: PASS (synthetic input; %d joystick devices enumerated)\n", SDL_NumJoysticks());
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 2) {
        std::fputs("usage: sdl-input-probe [PortMaster-controller-database]\n", stderr);
        return 2;
    }
    if (SDL_Init(SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "Probe SDL startup: %s\n", SDL_GetError());
        return 1;
    }
    int status = 0;
    try {
        if (argc == 2 && SDL_GameControllerAddMappingsFromFile(argv[1]) < 0)
            throw std::runtime_error(SDL_GetError());
        run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        status = 1;
    }
    SDL_Quit();
    return status;
}
