#include "platform/handheld_input.h"
#include "sim/buildid.h"
#include "core/dk_structs.h"
#include "core/dk_globals.h"
#include "ui/edit.h"
#include "sim/event.h"
#include "ui/igievnt.h"
#include "sim/gameplay_layout.h"
#include "ui/shell_redwin.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_desktop_live.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_slider.h"
#include "platform/key.h"
#include "world/map.h"
#include "platform/mouse.h"
#include "platform/sdl_input.h"
#include "core/slist.h"
#include "sim/unitlist.h"
#include "platform/video_gl.h"
#include "platform/video_touch.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <string_view>
#include <tuple>
#include <vector>

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

std::vector<dk::PadAction> actions;
std::vector<std::tuple<bool, bool, dk::PadPoint>> buttons;
std::vector<dk::PadPoint> motion;
bool text_focused{};
bool pad_focused{};
int osk_toggles{};

bool Check(bool condition, const char* message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}

bool TestTouchRelease() {
    using namespace dk;
    Mouse_Init();
    Mouse_Acquire();
    Mouse_SetBounds(0, 0, 639, 479);
    Mouse_SetDoubleClick(0);

    VideoTouch touch;
    PadPoint cursor{};
    int projections{}, moves{};
    const auto viewport = video_gl::FitViewport(640, 480, 720, 720);
    const auto send = [&](Uint32 type, float x, float y, Uint32 timestamp, SDL_FingerID finger = 2) {
        SDL_TouchFingerEvent event{};
        event.type = type;
        event.touchId = 1;
        event.fingerId = finger;
        event.x = x;
        event.y = y;
        event.timestamp = timestamp;
        touch.handle(event, [] { return true; },
            [&](float tx, float ty) -> std::optional<PadPoint> {
                ++projections;
                const auto point = video_gl::TouchToLogical(viewport, tx, ty, 640, 480, 720, 720);
                if (!point) return std::nullopt;
                return PadPoint{point->x, point->y};
            },
            [&](PadPoint point, bool) { cursor = point; ++moves; },
            [](bool down, Uint32 time, PadPoint point) {
                Mouse_HandleButton(true, down, time, point.x, point.y);
            });
    };
    const auto edge = [](unsigned flags, PadPoint point, Uint32 time) {
        DK_MOUSE_EVENT event{};
        return Mouse_GetBufferedEvent(&event) && event.flags == flags && event.time == time &&
               PadPoint{event.x, event.y} == point;
    };

    constexpr PadPoint start{160, 120}, finish{320, 240};
    send(SDL_FINGERDOWN, 0.25f, 0.3125f, 100);
    send(SDL_FINGERUP, 0.0f, 0.0f, 200);
    bool ok = Check(!touch.active() && cursor == start && projections == 1 && moves == 1 &&
                    edge(2, start, 100) && edge(4, start, 200),
                    "Finger-up with reset coordinates moved the cursor or lost the tap");

    send(SDL_FINGERDOWN, 0.25f, 0.3125f, 300);
    send(SDL_FINGERMOTION, 0.5f, 0.5f, 400);
    send(SDL_FINGERMOTION, std::numeric_limits<float>::quiet_NaN(), 0.0f, 450);
    send(SDL_FINGERUP, 0.0f, 0.0f, 475, 3);
    ok &= Check(touch.active() && cursor == finish, "Unrelated finger-up ended the active touch");
    send(SDL_FINGERUP, 0.0f, 0.0f, 500);
    DK_MOUSE_EVENT extra{};
    ok &= Check(!touch.active() && cursor == finish && projections == 4 && moves == 3 &&
                edge(2, start, 300) && edge(4, finish, 500) && !Mouse_GetBufferedEvent(&extra),
                "Touch drag did not release at its last valid motion point");
    Mouse_Done();
    return ok;
}

void Primary(dk::HandheldInput& pad, bool use_trigger, bool down) {
    if (use_trigger) pad.trigger(false, down ? 20000 : 0);
    else pad.pad_button(dk::PadButton::a, down);
}

void Secondary(dk::HandheldInput& pad, bool use_trigger, bool down) {
    if (use_trigger) pad.trigger(true, down ? 20000 : 0);
    else pad.pad_button(dk::PadButton::b, down);
}

void TapSecondary(dk::HandheldInput& pad, bool use_trigger) {
    Secondary(pad, use_trigger, true);
    Secondary(pad, use_trigger, false);
}

bool TestPrimaryInput() {
    using namespace dk;
    HandheldInput pad({
        [](PadPoint point) { pad_focused = false; motion.push_back(point); },
        [](bool left, bool down, PadPoint point) { buttons.emplace_back(left, down, point); },
        [](PadAction action) { actions.push_back(action); },
        [] { return false; }, [] {},
        [] { return text_focused; }, [] {}, nullptr,
        [] { return pad_focused; },
    });
    bool ok = true;
    for (bool trigger : {false, true}) {
        pad_focused = true;
        Primary(pad, trigger, true);
        Primary(pad, trigger, true);
        pad_focused = false;
        Primary(pad, trigger, false);
        ok &= Check(actions == decltype(actions){PadAction::activate} && buttons.empty(),
                    "Focused A/R2 must activate once without mouse edges, even if focus is lost");
        actions.clear();

        pad_focused = true;
        pad.axis(false, 32767, 0);
        pad.advance(0.05, false);
        const auto start = pad.position();
        ok &= Check(!pad_focused, "Left stick motion did not take over from focus");
        motion.clear();
        Primary(pad, trigger, true);
        pad.advance(0.05, false);
        const auto end = pad.position();
        pad_focused = true;
        Primary(pad, trigger, false);
        ok &= Check(motion == decltype(motion){end} && end.x > start.x && actions.empty() &&
                    buttons == decltype(buttons){{true, true, start}, {true, false, end}},
                    "Unfocused A/R2 did not drag from press to release through a focus change");
        buttons.clear();
        motion.clear();

        pad_focused = false;
        text_focused = true;
        Primary(pad, trigger, true);
        text_focused = false;
        Primary(pad, trigger, false);
        ok &= Check(actions == decltype(actions){PadAction::activate} && buttons.empty(),
                    "A/R2 did not route text input to activate without a mouse edge");
        actions.clear();
    }

    const auto point = pad.position();
    for (bool first : {false, true}) {
        Primary(pad, first, true);
        Primary(pad, !first, true);
        Primary(pad, first, false);
        ok &= Check(buttons == decltype(buttons){{true, true, point}},
                    "Overlapping A/R2 released before both buttons were up");
        Primary(pad, !first, false);
        ok &= Check(buttons == decltype(buttons){{true, true, point}, {true, false, point}},
                    "Overlapping A/R2 did not produce exactly one click");
        buttons.clear();

        Primary(pad, first, true);
        pad_focused = true;
        Primary(pad, !first, true);
        Primary(pad, first, false);
        Primary(pad, !first, false);
        ok &= Check(actions == decltype(actions){PadAction::activate} &&
                    buttons == decltype(buttons){{true, true, point}, {true, false, point}},
                    "Overlapping pointer and focus routes interfered with each other");
        buttons.clear();
        actions.clear();
        pad_focused = false;
    }
    Primary(pad, false, true);
    Primary(pad, true, true);
    pad.reset();
    buttons.clear();
    Primary(pad, false, false);
    Primary(pad, true, false);
    ok &= Check(buttons.empty(), "Reset left stale A/R2 releases");
    Primary(pad, true, true);
    Primary(pad, true, false);
    ok &= Check(buttons == decltype(buttons){{true, true, point}, {true, false, point}},
                "Reset left an A/R2 hold stuck");
    buttons.clear();
    return ok;
}

bool TestSecondaryInput() {
    using namespace dk;
    static bool right_down, highlighted, cutscene;
    static int toggles, cancellations;
    HandheldInput pad({
        [](PadPoint point) { motion.push_back(point); },
        [](bool left, bool down, PadPoint point) {
            right_down = down;
            buttons.emplace_back(left, down, point);
        },
        [](PadAction action) { actions.push_back(action); },
        [] { return true; }, [] { right_down = false; ++cancellations; },
        [] { return text_focused; }, [] { ++toggles; }, [] { return highlighted; },
        [] { return pad_focused; },
        [] {
            return HandheldFocusCallbacks{.action = cutscene ? nullptr : +[](PadAction) {}}.secondary_is_back();
        },
    });
    const auto back_only = [&] {
        const bool ok = actions == decltype(actions){PadAction::back} && buttons.empty();
        actions.clear();
        return ok;
    };
    bool ok = true;
    for (bool trigger : {false, true}) {
        for (bool movie : {false, true}) {
            pad_focused = !movie;
            cutscene = movie;
            Secondary(pad, trigger, true);
            Secondary(pad, trigger, true);
            pad_focused = cutscene = false;
            Secondary(pad, trigger, false);
            ok &= Check(back_only(), "Focused or cutscene B/L2 did not send one Back without mouse edges");
        }

        const auto start = pad.position();
        Secondary(pad, trigger, true);
        pad.axis(false, 32767, 0);
        pad.advance(0.05, false);
        pad.axis(false, 0, 0);
        const auto end = pad.position();
        pad_focused = true;
        Secondary(pad, trigger, false);
        pad_focused = false;
        ok &= Check(motion == decltype(motion){end} && end.x > start.x && actions.empty() &&
                    buttons == decltype(buttons){{false, true, start}, {false, false, end}},
                    "Unfocused B/L2 did not right-drag through a focus change");
        motion.clear();
        buttons.clear();
    }

    const auto point = pad.position();
    for (bool first : {false, true}) {
        Secondary(pad, first, true);
        Secondary(pad, !first, true);
        Secondary(pad, first, false);
        ok &= Check(right_down && buttons == decltype(buttons){{false, true, point}},
                    "Overlapping B/L2 released before both buttons were up");
        Secondary(pad, !first, false);
        ok &= Check(!right_down && buttons == decltype(buttons){{false, true, point}, {false, false, point}},
                    "Overlapping B/L2 did not produce exactly one right-click");
        buttons.clear();

        Secondary(pad, first, true);
        pad_focused = true;
        TapSecondary(pad, !first);
        ok &= Check(right_down && actions == decltype(actions){PadAction::back} &&
                    buttons == decltype(buttons){{false, true, point}},
                    "Back interfered with the other button's right-click hold");
        Secondary(pad, first, false);
        ok &= Check(!right_down && buttons == decltype(buttons){{false, true, point}, {false, false, point}},
                    "Right-click hold did not release after the other button sent Back");
        buttons.clear();
        actions.clear();
        pad_focused = false;
    }

    Secondary(pad, false, true);
    Secondary(pad, true, true);
    pad.reset();
    buttons.clear();
    Secondary(pad, false, false);
    Secondary(pad, true, false);
    ok &= Check(cancellations == 1 && !right_down && buttons.empty() && actions.empty(),
                "Reset left stale B/L2 holds or releases");
    TapSecondary(pad, true);
    ok &= Check(!right_down && buttons == decltype(buttons){{false, true, point}, {false, false, point}},
                "Right-click did not rearm after reset");
    buttons.clear();

    for (bool osk_open : {false, true}) {
        text_focused = osk_open;
        highlighted = pad_focused = !osk_open;
        Secondary(pad, true, true);
        text_focused = highlighted = pad_focused = false;
        Secondary(pad, true, false);
        ok &= Check(toggles == (osk_open ? 2 : 1) && actions.empty() && buttons.empty(),
                    "L2 did not toggle OmniOSK without Back or mouse edges on a text field");

        text_focused = osk_open;
        highlighted = pad_focused = !osk_open;
        TapSecondary(pad, false);
        ok &= Check(back_only() && toggles == (osk_open ? 2 : 1),
                    "B did not route to OmniOSK backspace or Back from a highlighted text field");
        text_focused = highlighted = pad_focused = false;
    }

    pad.pad_button(PadButton::up, true);
    TapSecondary(pad, false);
    pad.advance(0.4, false);
    pad.pad_button(PadButton::up, false);
    ok &= Check(actions == decltype(actions){PadAction::up}, "B did not cancel pending direction repeat");
    actions.clear();
    buttons.clear();
    return ok;
}

bool TestInput() {
    using dk::PadAction;
    using dk::PadButton;
    dk::HandheldInput pad({
        [](dk::PadPoint point) { motion.push_back(point); },
        [](bool left, bool down, dk::PadPoint point) { buttons.emplace_back(left, down, point); },
        [](PadAction action) { actions.push_back(action); },
        [] { return true; }, [] {},
        [] { return text_focused; }, [] { ++osk_toggles; },
    });
    pad.axis(false, 2000, -1800);
    pad.advance(0.05, false);
    bool ok = Check(motion.empty(), "Left stick deadzone allowed motion");
    for (bool left : {true, false}) {
        pad.trigger(left, 16000);
        pad.trigger(left, 16500);
        pad.trigger(left, 12000);
        pad.trigger(left, 8192);
    }
    ok &= Check(buttons == decltype(buttons){{false, true, {320, 240}}, {false, false, {320, 240}},
                                           {true, true, {320, 240}}, {true, false, {320, 240}}},
                "Unexpected trigger edges");
    buttons.clear();
    text_focused = true;
    pad.trigger(true, 16500);
    pad.trigger(false, 16500);
    pad.trigger(false, 8192);
    text_focused = false;
    pad.trigger(true, 8192);
    ok &= Check(osk_toggles == 1 && buttons.empty() &&
                actions == decltype(actions){PadAction::activate},
                "L2 text toggle leaked a mouse edge or R2 did not confirm text");
    actions.clear();
    text_focused = true;
    for (auto button : {PadButton::l1, PadButton::r1}) {
        pad.pad_button(button, true);
        pad.advance(0.3, false);
        pad.pad_button(button, false);
    }
    ok &= Check(actions == decltype(actions){PadAction::previous_panel, PadAction::next_panel},
                "L1/R1 did not dispatch one panel action each while text was focused");
    actions.clear();
    buttons.clear();
    text_focused = false;
    pad.trigger(true, 16500);
    text_focused = true;
    pad.trigger(true, 8192);
    text_focused = false;
    ok &= Check(osk_toggles == 1 &&
                buttons == decltype(buttons){{false, true, {320, 240}}, {false, false, {320, 240}}},
                "Changing text focus interrupted a held right-click");
    const auto tap = [&](PadButton button) {
        pad.pad_button(button, true);
        pad.pad_button(button, false);
    };
    for (const auto first : {PadButton::select, PadButton::start}) {
        const auto second = first == PadButton::select ? PadButton::start : PadButton::select;
        for (const bool release_first_first : {true, false}) {
            pad.pad_button(first, true);
            pad.pad_button(second, true);
            pad.pad_button(release_first_first ? first : second, false);
            pad.pad_button(release_first_first ? second : first, false);
            ok &= Check(actions.empty(), "Exit chord leaked a pause or Select tap");
        }
    }
    pad.pad_button(PadButton::start, true);
    pad.advance(0.35, false);
    ok &= Check(actions.empty(), "Holding Start toggled pause before release");
    pad.pad_button(PadButton::start, false);
    ok &= Check(actions == decltype(actions){PadAction::toggle_pause}, "Holding Start suppressed pause on release");

    pad.axis(false, 32767, 32767);
    for (int i = 0; i < 50; ++i) pad.advance(0.05, false);
    ok &= Check(pad.position() == dk::PadPoint{639, 479}, "640x480 pointer clamp failed");
    pad.set_bounds(720, 720);
    for (int i = 0; i < 50; ++i) pad.advance(0.05, false);
    ok &= Check(pad.position() == dk::PadPoint{719, 719}, "720x720 pointer clamp failed");
    pad.synchronize_position({100, 200});
    ok &= Check(pad.position() == dk::PadPoint{100, 200}, "Pointer did not follow game warp");

    pad.axis(true, 32767, 0);
    const auto menu = pad.advance(0.0, false);
    const auto game = pad.advance(0.0, true);
    ok &= Check(menu.x == 0.0 && menu.y == 0.0 && game.x == 1.0 && game.y == 0.0,
                "Camera intent was not gated to gameplay");
    actions.clear();
    pad.pad_button(PadButton::down, true);
    pad.advance(0.29, false);
    ok &= Check(actions.size() == 1, "D-pad repeated too early");
    pad.advance(0.02, false);
    pad.advance(0.08, false);
    pad.pad_button(PadButton::down, false);
    pad.advance(0.3, false);
    ok &= Check(actions == decltype(actions)(3, PadAction::down), "D-pad repeat or release failed");

    actions.clear();
    constexpr std::array face_buttons{PadButton::x, PadButton::y};
    constexpr std::array shortcuts{
        std::tuple{PadButton::x, PadAction::select_visible, PadAction::assign_squad_1},
        std::tuple{PadButton::y, PadAction::jump_alert, PadAction::recall_squad_1},
        std::tuple{PadButton::select, PadAction::select_nearest_unit, PadAction::cycle_unit_prev},
    };
    for (const auto& [button, tap_action, up_chord] : shortcuts) {
        pad.pad_button(button, true);
        pad.advance(0.10, false);
        ok &= Check(actions.empty(), "Chord button fired a tap before release");
        pad.pad_button(button, false);
        ok &= Check(actions == decltype(actions){tap_action}, "Quick chord-button tap did not fire on release");
        actions.clear();

        pad.pad_button(button, true);
        pad.advance(0.35, false);
        pad.pad_button(button, false);
        ok &= Check(actions.empty(), "Holding a chord button past its tap timeout fired an action");
        actions.clear();

        pad.pad_button(button, true);
        pad.advance(0.15, false);
        pad.advance(-0.10, false);
        pad.advance(0.15, false);
        pad.pad_button(button, false);
        ok &= Check(actions.empty(), "Tap timeout did not accumulate nonnegative frame time to 300 ms");
        actions.clear();

        pad.pad_button(button, true);
        pad.advance(0.35, false);
        ok &= Check(actions.empty(), "Holding a chord button fired an action before the direction");
        tap(PadButton::up);
        pad.pad_button(button, false);
        ok &= Check(actions == decltype(actions){up_chord}, "Timed-out button lost its chord or leaked a tap");
        actions.clear();
    }

    constexpr std::array directions{PadButton::up, PadButton::right, PadButton::down, PadButton::left};
    for (const auto face : face_buttons) {
        pad.pad_button(face, true);
        for (const auto direction : directions) {
            pad.pad_button(direction, true);
            pad.advance(0.4, false);
            pad.pad_button(direction, false);
        }
        pad.pad_button(face, false);
        const auto expected = face == PadButton::x
            ? decltype(actions){PadAction::assign_squad_1, PadAction::assign_squad_2,
                                PadAction::assign_squad_3, PadAction::assign_squad_4}
            : decltype(actions){PadAction::recall_squad_1, PadAction::recall_squad_2,
                                PadAction::recall_squad_3, PadAction::recall_squad_4};
        ok &= Check(actions == expected, "Squad chord misrouted, repeated, or leaked HUD/face actions");
        actions.clear();
    }

    pad.pad_button(PadButton::y, true);
    tap(PadButton::right);
    tap(PadButton::right);
    pad.pad_button(PadButton::y, false);
    ok &= Check(actions == decltype(actions)(2, PadAction::recall_squad_2),
                "Double-tap while holding Y did not send both recalls for camera centering");
    actions.clear();

    pad.pad_button(PadButton::x, true);
    pad.pad_button(PadButton::y, true);
    tap(PadButton::left);
    pad.pad_button(PadButton::x, false);
    pad.pad_button(PadButton::y, false);
    ok &= Check(actions == decltype(actions){PadAction::assign_squad_4},
                "Holding both face buttons did not prioritize X and suppress both taps");
    actions.clear();

    for (const auto face : face_buttons) {
        pad.pad_button(PadButton::up, true);
        pad.pad_button(face, true);
        pad.advance(0.4, false);
        pad.pad_button(PadButton::up, false);
        pad.pad_button(face, false);
        ok &= Check(actions == decltype(actions){PadAction::up},
                    "Face press with D-pad already held leaked a repeat or tap");
        actions.clear();

        pad.pad_button(face, true);
        text_focused = true;
        pad.pad_button(face, false);
        ok &= Check(actions.empty(), "Face tap leaked after text gained focus");
        pad.pad_button(face, true);
        text_focused = false;
        pad.pad_button(face, false);
        ok &= Check(actions.empty(), "Face tap leaked after text lost focus");

        pad.pad_button(PadButton::select, true);
        pad.pad_button(face, true);
        pad.pad_button(PadButton::select, false);
        pad.pad_button(face, false);
        pad.pad_button(face, true);
        pad.pad_button(PadButton::select, true);
        pad.pad_button(face, false);
        pad.pad_button(PadButton::select, false);
        ok &= Check(actions.empty(), "Face or Select tap leaked when those buttons overlapped");

        pad.pad_button(face, true);
        pad.reset();
        pad.pad_button(face, false);
        ok &= Check(actions.empty(), "Face tap leaked after input reset");
    }

    pad.pad_button(PadButton::select, true);
    for (const auto direction : directions) {
        pad.pad_button(direction, true);
        pad.advance(0.4, false);
        pad.pad_button(direction, false);
    }
    pad.pad_button(PadButton::select, false);
    ok &= Check(actions == decltype(actions){PadAction::cycle_unit_prev, PadAction::cycle_visible_next,
                    PadAction::cycle_unit_next, PadAction::cycle_visible_prev},
                "Select + D-pad misrouted, repeated, or leaked focus movement or a Select tap");
    actions.clear();

    pad.pad_button(PadButton::up, true);
    pad.pad_button(PadButton::select, true);
    pad.advance(0.4, false);
    pad.pad_button(PadButton::up, false);
    pad.pad_button(PadButton::select, false);
    ok &= Check(actions == decltype(actions){PadAction::up}, "Select with D-pad already held leaked a repeat or tap");
    actions.clear();

    pad.pad_button(PadButton::select, true);
    pad.reset();
    pad.pad_button(PadButton::select, false);
    pad.pad_button(PadButton::select, true);
    text_focused = true;
    pad.pad_button(PadButton::select, false);
    ok &= Check(actions.empty(), "Select tap leaked after reset or after text gained focus");

    pad.pad_button(PadButton::select, true);
    pad.pad_button(PadButton::up, true);
    pad.advance(0.4, false);
    pad.pad_button(PadButton::up, false);
    text_focused = false;
    pad.pad_button(PadButton::select, false);
    ok &= Check(actions == decltype(actions)(2, PadAction::up),
                "Select interfered with text navigation or leaked a tap after text lost focus");
    actions.clear();

    text_focused = true;
    for (const auto face : face_buttons) {
        tap(face);
        pad.pad_button(face, true);
        tap(PadButton::up);
        pad.pad_button(face, false);
    }
    ok &= Check(actions == decltype(actions)(2, PadAction::up),
                "Face buttons interfered with D-pad navigation while editing text");
    actions.clear();
    text_focused = false;
    return ok;
}

bool TestControllerMapping() {
    using namespace dk;
    buttons.clear();
    HandheldInput pad({
        nullptr, [](bool left, bool down, PadPoint point) { buttons.emplace_back(left, down, point); },
        [](PadAction action) { actions.push_back(action); }, [] { return false; }, [] {},
        [] { return false; }, nullptr,
    });
    HandheldController controller(pad);
    const auto tap = [&](PadButton button, bool shoulders, bool faces) {
        controller.button(button, true, shoulders, faces);
        controller.button(button, false, shoulders, faces);
    };
    const auto point = pad.position();
    const decltype(buttons) both_clicks{{false, true, point}, {false, false, point},
                                       {true, true, point}, {true, false, point}};
    const decltype(actions) panels{PadAction::previous_panel, PadAction::next_panel};
    tap(PadButton::l1, false, false);
    tap(PadButton::r1, false, false);
    controller.trigger(true, 32767, false);
    controller.trigger(true, 0, false);
    controller.trigger(false, 20000, false);
    controller.trigger(false, 0, false);
    bool ok = Check(actions == panels && buttons == both_clicks, "Default shoulders/triggers changed");
    actions.clear();
    buttons.clear();

    tap(PadButton::l1, true, false);
    ok &= Check(actions.empty() && buttons == decltype(buttons){{false, true, point}, {false, false, point}},
                "L1 did not take L2's binding");
    buttons.clear();
    tap(PadButton::r1, true, false);
    ok &= Check(actions.empty() && buttons == decltype(buttons){{true, true, point}, {true, false, point}},
                "R1 did not take R2's binding");
    buttons.clear();
    controller.trigger(true, 32767, true); // SDL's axis event for a digital trigger binding.
    controller.trigger(true, 0, true);
    ok &= Check(actions == decltype(actions){PadAction::previous_panel} && buttons.empty(),
                "L2 did not take L1's binding");
    actions.clear();
    controller.trigger(false, 16000, true);
    controller.trigger(false, 16500, true);
    controller.trigger(false, 12000, true);
    controller.trigger(false, 8192, true);
    ok &= Check(actions == decltype(actions){PadAction::next_panel} && buttons.empty(),
                "R2 did not take R1's binding");
    actions.clear();
    buttons.clear();

    controller.button(PadButton::a, true, false, false);
    controller.button(PadButton::a, false, false, true);
    tap(PadButton::a, false, true);
    tap(PadButton::b, false, true);
    tap(PadButton::x, false, true);
    tap(PadButton::y, false, true);
    ok &= Check(buttons == decltype(buttons){{true, true, point}, {true, false, point},
                                            {false, true, point}, {false, false, point},
                                            {true, true, point}, {true, false, point}} &&
                actions == decltype(actions){PadAction::jump_alert, PadAction::select_visible},
                "Face-button swap misrouted an action or stranded a press during the change");
    buttons.clear();
    actions.clear();

    controller.trigger(true, 20000, false);
    controller.trigger(true, 0, true);
    controller.trigger(true, 20000, true);
    controller.trigger(true, 0, true);
    ok &= Check(buttons == decltype(buttons){{false, true, point}, {false, false, point}} &&
                actions == decltype(actions){PadAction::previous_panel},
                "Trigger release did not keep its original mapping during a setting change");
    buttons.clear();
    actions.clear();
    return ok;
}

bool TestDirectionalFocus() {
    using namespace dk;
    REDWIN_WINDOW root{};
    const auto button = [&](int x, int y, int width, int height) {
        REDWIN_WINDOW control{};
        control.parent = &root;
        control.type = 0x4254544EU;
        control.x = x;
        control.y = y;
        control.width = width;
        control.height = height;
        return control;
    };
    auto gameplay = button(119, 67, 129, 29);
    auto audio = button(262, 67, 129, 29);
    auto display = button(402, 67, 129, 29);
    // Focus can reach Audio while the Gameplay tab and its steppers are still active.
    auto step = button(320, 115, 26, 23);
    root.children = &step;
    step.next = &display;
    display.next = &audio;
    audio.next = &gameplay;
    bool ok = Check(RedwinPadNext(&root, &gameplay, PadAction::right) == &audio &&
                    RedwinPadNext(&root, &audio, PadAction::right) == &display,
                    "Right did not move across the settings tabs");
    ok &= Check(RedwinPadNext(&root, &display, PadAction::left) == &audio &&
                RedwinPadNext(&root, &audio, PadAction::left) == &gameplay,
                "Left did not move across the settings tabs");
    ok &= Check(RedwinPadNext(&root, &audio, PadAction::down) == &step,
                "Down did not leave the settings tabs for the controls");

    auto settings = button(44, 411, 160, 30);
    auto quit = button(240, 411, 160, 30);
    auto github = button(434, 411, 160, 30);
    auto credits = button(325, 340, 80, 30);
    root.children = &credits;
    credits.next = &github;
    github.next = &quit;
    quit.next = &settings;
    ok &= Check(RedwinPadNext(&root, &settings, PadAction::right) == &quit &&
                RedwinPadNext(&root, &quit, PadAction::right) == &github &&
                RedwinPadNext(&root, &github, PadAction::left) == &quit &&
                RedwinPadNext(&root, &quit, PadAction::left) == &settings,
                "Main menu footer navigation left its row");
    ok &= Check(RedwinPadNext(&root, &quit, PadAction::up) == &credits,
                "Up did not leave the main menu footer");

    auto top = button(100, 40, 100, 30);
    auto bottom = button(100, 210, 100, 30);
    auto diagonal = button(205, 75, 30, 30);
    root.children = &diagonal;
    diagonal.next = &bottom;
    bottom.next = &top;
    ok &= Check(RedwinPadNext(&root, &top, PadAction::down) == &bottom &&
                RedwinPadNext(&root, &bottom, PadAction::up) == &top,
                "Vertical focus left its column for a closer diagonal");
    return ok;
}

bool TestFocus() {
    dk::REDWIN_WINDOW root{}, first{}, second{}, disabled{}, popup{}, modal_button{};
    first.type = second.type = disabled.type = modal_button.type = 0x4254544EU;
    first.width = second.width = disabled.width = modal_button.width = 20;
    first.height = second.height = disabled.height = modal_button.height = 20;
    second.y = 80;
    disabled.y = 40;
    disabled.flags = 1;
    root.children = &first;
    first.next = &disabled;
    disabled.next = &second;
    bool ok = Check(dk::RedwinPadNext(&root, nullptr, dk::PadAction::down) == &first,
                    "REDWIN did not select the first visible button");
    ok &= Check(dk::RedwinPadNext(&root, &first, dk::PadAction::down) == &second,
                "REDWIN did not skip disabled button");
    popup.type = 0x504F5050U;
    popup.width = popup.height = 120;
    popup.children = &modal_button;
    popup.next = root.children;
    root.children = &popup;
    ok &= Check(dk::RedwinPadNext(&root, &first, dk::PadAction::down) == &modal_button,
                "REDWIN focus escaped modal popup");

    dk::mm_instant::DropDown dropdown{};
    dk::mm_instant::ScrollItem previous{}, preview{};
    previous.next = &preview;
    dropdown.scrollbox.items = {&previous, &preview, 2};
    dropdown.closed_rect.coordinates = {10, 20, 50, 25};
    dropdown.scrollbox.selected = 1;
    dropdown.selected = &previous;
    dropdown.state = 1;
    dk::mm_instant::DesktopPadRestoreDropDown(dropdown, 0);
    ok &= Check(dropdown.selected == &previous && dropdown.scrollbox.selected == 0 &&
                dropdown.state == 0 && dropdown.scrollbox.rect.coordinates.height == 25,
                "Dropdown rollback did not preserve the committed row");
    int value = 70;
    dk::mm_instant::Slider slider{};
    slider.position = &value;
    dk::mm_instant::DesktopPadRestoreSlider(slider, 23);
    ok &= Check(value == 23, "Slider rollback did not restore the snapshot");
    return ok;
}

int scene_right_edges{};

dk::HandheldInput ScenePad() {
    const auto callbacks = dk::Handheld_GetFocusCallbacks();
    return dk::HandheldInput({
        [](dk::PadPoint) { dk::Handheld_PointerTakeover(); },
        [](bool left, bool down, dk::PadPoint point) {
            if (!left) ++scene_right_edges;
            if (down) dk::Handheld_PointerTakeover();
            dk::Mouse_HandleButton(left, down, 1000, point.x, point.y);
        },
        callbacks.action, callbacks.repeat, dk::Mouse_ResetButtons,
        dk::Input_TextFocused, nullptr, callbacks.focus_highlighted_text, callbacks.has_focus,
        [] { return dk::Handheld_GetFocusCallbacks().secondary_is_back(); },
    });
}

void TapPrimaries(dk::HandheldInput& pad) {
    for (bool trigger : {false, true}) {
        Primary(pad, trigger, true);
        Primary(pad, trigger, false);
    }
}

bool TestRedwinPrimary() {
    using namespace dk;
    static std::vector<std::tuple<int, unsigned, int, int>> events;
    static int back_events;
    events.clear();
    back_events = scene_right_edges = 0;
    Mouse_Init();
    Mouse_Acquire();
    Mouse_SetBounds(0, 0, 639, 479);
    REDWIN_WINDOW root{}, first{}, second{};
    root.width = 640;
    root.height = 480;
    root.children = &first;
    first.next = &second;
    first.type = second.type = 0x4254544EU;
    first.width = second.width = 60;
    first.height = second.height = 40;
    second.x = 100;
    const auto record = +[](REDWIN_WINDOW* w, unsigned message, RedwinWord x, RedwinWord y, RedwinWord, RedwinWord)
        -> std::intptr_t {
        if (message == 0x28 || message == 0x29)
            events.emplace_back(w->x, message, static_cast<int>(x), static_cast<int>(y));
        return 0;
    };
    first.proc = second.proc = record;
    root.proc = +[](REDWIN_WINDOW* w, unsigned message, RedwinWord key, RedwinWord, RedwinWord, RedwinWord)
        -> std::intptr_t {
        if (message == 0x2C && key == 27) ++back_events;
        if (message == 0x80000010U && !w->data) {
            auto pad = ScenePad();
            pad.synchronize_position({115, 20});
            TapSecondary(pad, false);
            TapSecondary(pad, true);
            TapPrimaries(pad);
            pad.pad_button(PadButton::down, true);
            TapPrimaries(pad);
            pad.axis(false, 32767, 0);
            pad.advance(0.05, false);
            TapPrimaries(pad);
        }
        if (message == 0x80000003U) w->data = 1;
        return 0;
    };
    const int result = redwinDialogRun(&root);
    Mouse_Done();
    const bool secondary = Check(back_events == 2 && !scene_right_edges,
                                 "Unfocused REDWIN B/L2 did not both Back without right-clicks");
    const bool primary = Check(result == 1 && events == decltype(events){
        {0, 0x28, 30, 20}, {0, 0x29, 30, 20}, {0, 0x28, 30, 20}, {0, 0x29, 30, 20},
        {100, 0x28, 115, 20}, {100, 0x29, 115, 20}, {100, 0x28, 115, 20}, {100, 0x29, 115, 20},
        {100, 0x28, 136, 20}, {100, 0x29, 136, 20}, {100, 0x28, 136, 20}, {100, 0x29, 136, 20}},
        "REDWIN A/R2 did not distinguish queued cursor clicks from focused activation");
    return primary && secondary;
}

bool TestDesktopPrimary() {
    using namespace dk;
    using namespace dk::mm_instant;
    static std::vector<std::tuple<int, int, int>> events;
    static int frames;
    static int back_events;
    events.clear();
    frames = back_events = scene_right_edges = 0;
    Key_Init();
    Key_Acquire();
    Mouse_Init();
    Mouse_Acquire();
    Mouse_SetDoubleClick(0); // DesktopTacticsRunPre does this in the full frontend.
    Mouse_SetBounds(0, 0, 639, 479);
    Desktop desktop{};
    TIButton first{}, second{};
    std::array<std::uintptr_t, 0x20 / 4 + 1> button_table{};
    button_table[1] = reinterpret_cast<std::uintptr_t>(+[](void* object, void*, int event, mm_instant_ui::Mouse* mouse) {
        if (event == 0x11 || event == 0x12)
            events.emplace_back(static_cast<TIButton*>(object)->rect.coordinates.x, event,
                                reinterpret_cast<DesktopMouseState*>(mouse)->x);
    });
    button_table[5] = reinterpret_cast<std::uintptr_t>(mm_instant_ui::button_update);
    button_table[8] = reinterpret_cast<std::uintptr_t>(+[](TIButton*, void*, const NativeRect*) {});
    first.vtable = second.vtable = button_table.data();
    first.flags = second.flags = 0x6000U; // Visible and hit-testable.
    first.rect = MakeNativeRect({0, 0, 60, 40});
    second.rect = MakeNativeRect({100, 0, 60, 40});
    first.next = reinterpret_cast<Layer*>(&second);
    desktop.first = reinterpret_cast<Layer*>(&first);
    desktop.flags = 1;
    std::array<std::uintptr_t, 0x9C / 4> desktop_table{};
    std::copy_n(LiveDesktopConstructionServices().tactics_table, desktop_table.size(), desktop_table.begin());
    desktop_table[0x18 / 4] = reinterpret_cast<std::uintptr_t>(
        +[](Desktop*, void*, Layer*, const mm_instant_ui::Rect*) {});
    desktop_table[0x4C / 4] = reinterpret_cast<std::uintptr_t>(+[](Desktop*, void*) {
        if (frames) return;
        auto pad = ScenePad();
        pad.synchronize_position({115, 20});
        TapSecondary(pad, false);
        TapSecondary(pad, true);
        DK_KEY_EVENT event{};
        while (Key_GetBufferedKey(&event)) {
            if (event.scan == 1) ++back_events;
        }
        TapPrimaries(pad);
        pad.pad_button(PadButton::down, true);
        TapPrimaries(pad);
        pad.axis(false, 32767, 0);
        pad.advance(0.05, false);
        TapPrimaries(pad);
    });
    desktop_table[0x50 / 4] = reinterpret_cast<std::uintptr_t>(+[](Desktop*, void*) {});
    desktop_table[0x58 / 4] = reinterpret_cast<std::uintptr_t>(+[](Desktop* d, void*) {
        if (++frames == 8) d->flags &= ~2U;
    });
    desktop.table = desktop_table.data();
    using Run = int (*)(Desktop*, void*, Layer*, int);
    reinterpret_cast<Run>(desktop_table[0x3C / 4])(&desktop, nullptr, nullptr, 0);
    Mouse_Done();
    Key_Done();
    const bool secondary = Check(back_events == 2 && !scene_right_edges,
                                 "Unfocused Instant Action B/L2 did not both Back without right-clicks");
    const bool ok = Check(events == decltype(events){
        {0, 0x11, 30}, {0, 0x12, 30}, {0, 0x11, 30}, {0, 0x12, 30},
        {100, 0x11, 115}, {100, 0x12, 115}, {100, 0x11, 115}, {100, 0x12, 115},
        {100, 0x11, 136}, {100, 0x12, 136}, {100, 0x11, 136}, {100, 0x12, 136}},
        "Instant Action A/R2 did not distinguish cursor clicks from focused activation");
    if (!ok) {
        for (const auto& [widget, event, x] : events)
            std::cerr << "Widget x=" << widget << ", event=" << event << ", pointer x=" << x << '\n';
    }
    return ok && secondary;
}

std::uint16_t applied{};

using HudClick = std::tuple<bool, int, int, int>;
std::vector<HudClick> hud_clicks;
std::vector<HudClick> hud_right_clicks;
bool switch_build_list_on_press{};

void RecordBuildClick(int operation) {
    if (operation != 2) return;
    const auto& input = dk::igi_input;
    int item = -1;
    dk::SList_PeekAtXY(dk::igi_build_panel.lists[dk::igi_build_panel.mode],
                      input.event_x, input.event_y, nullptr, nullptr, &item);
    const auto pending = dk::igi_shared.pending_operation;
    dk::igi_pressed_build_index = -1; // Observe presses without issuing a build order on release.
    dk::IGI_ZHandlerBULIST(operation);
    // The real handler enters scroll capture on 0x20 and leaves it on 0x400.
    const auto after = dk::igi_shared.pending_operation;
    if (pending == 1 || after == 1) {
        hud_right_clicks.emplace_back(after == 1, input.event_x, input.event_y, item);
        return;
    }
    const bool pressed = dk::igi_pressed_build_index == item;
    hud_clicks.emplace_back(pressed, input.event_x, input.event_y, item);
    if (switch_build_list_on_press && pressed) dk::igi_build_panel.mode = 1;
}

bool TestBuildHud(const dk::GameplayLayout& layout) {
    using dk::PadAction;
    constexpr int build = 0x2C, sell = 0x17, menu = 0x22, page = 0x28;
    constexpr int columns = 3, cell_width = 64, row_height = 50;
    const int last_row = layout.build_list_h / row_height;
    const int count = last_row * columns + 2; // The last row has no third cell.
    std::vector<dk::SListEntry> entries(count);
    std::vector<dk::GLL_NODE> nodes(count);
    for (int i = 0; i < count; ++i) {
        entries[i].value = i;
        nodes[i] = {i + 1 < count ? &nodes[i + 1] : nullptr, i ? &nodes[i - 1] : nullptr, &entries[i]};
    }
    dk::GLL items{&nodes.front(), nullptr, &nodes.back(), count, 0};
    std::array<dk::SList, 4> lists{};
    for (std::size_t i = 0; i < lists.size(); ++i) {
        auto& list = lists[i];
        list.items = &items;
        list.columns = columns;
        list.column_width = cell_width;
        list.row_height = row_height;
        dk::igi_build_panel.lists[i] = &list;
    }
    const auto& list = lists[0];
    auto& zone = dk::igi_zones()[build];
    dk::IGI_ZoneCreate(build, 5, 448, 64, 639, 313, 2, RecordBuildClick);
    dk::IGI_ZoneCreate(sell, 0, 6, 0, 54, 31, 2, dk::IGI_ZHandlerAPSELL);
    dk::IGI_ZoneCreate(menu, 0, 576, 0, 639, 31, 2, dk::IGI_ZHandlerAPMENU);
    dk::IGI_ZoneCreate(page, 0, 450, 32, 479, 52, 2, [](int) {});
    dk::igi_zones()[sell].available = dk::igi_zones()[page].available = 1;
    dk::igi_shared.mfd_mode = 1;
    dk::igi_build_panel.mode = 0;
    dk::IGI_ApplyLayout(layout);
    dk::IGI_RelocateZone(sell, 6, 0, 54, 31);
    dk::IGI_RelocateZone(menu, layout.frame_w - 64, 0, layout.frame_w - 1, 31);
    dk::IGI_RelocateZone(page, layout.frame_w - 190, 32, layout.frame_w - 161, 52);
    dk::IGI_UseZoneGroup(2);
    dk::IGI_PadPointer();

    const auto at = [&](int row, int column) {
        const auto target = dk::IGI_PadFocusedTarget();
        return target && target->zone == build && target->list == &list &&
            target->row == row && target->column == column &&
            target->item == &entries[row * columns + column];
    };
    const auto focused_zone = [] {
        const auto focus = dk::IGI_PadFocusedTarget();
        return focus ? focus->zone : 0;
    };
    bool ok = true;
    for (const auto direction : {PadAction::left, PadAction::up}) {
        dk::IGI_PadPointer();
        dk::IGI_PadAction(direction);
        ok &= Check(focused_zone() == sell, "Left/Up did not start on the top toolbar");
    }
    dk::IGI_SetActionMode(9);
    dk::IGI_PadAction(PadAction::back);
    ok &= Check(!dk::g_igi_action_mode && focused_zone() == sell && dk::igi_shared.mfd_mode == 1,
                "B did not cancel placement before dismissing focus, or switched to Menu");
    dk::IGI_PadAction(PadAction::back);
    ok &= Check(!focused_zone() && dk::igi_shared.mfd_mode == 1, "B did not dismiss focus, or switched to Menu");
    dk::IGI_PadAction(PadAction::back);
    ok &= Check(dk::igi_shared.mfd_mode == 1, "B opened Menu with nothing to cancel");
    for (const auto direction : {PadAction::right, PadAction::down}) {
        dk::IGI_PadPointer();
        dk::IGI_PadAction(direction);
        ok &= Check(at(0, 0), "Right/Down did not start on the first Build MFD icon");
    }
    const auto first = dk::IGI_PadFocusedTarget();
    ok &= Check(at(0, 0) && first->left == layout.frame_w - 192 && first->top == 64 &&
                    first->right == layout.frame_w - 128 && first->bottom == 114,
                    "Build focus did not use the first cell's live 1:1 bounds");
    dk::IGI_PadAction(PadAction::right);
    dk::IGI_PadAction(PadAction::right);
    ok &= Check(at(0, 2), "Build focus did not move between columns");
    dk::IGI_PadAction(PadAction::down);
    ok &= Check(at(1, 2) && !list.scroll_y, "Build focus did not stay in the same column");
    dk::IGI_PadAction(PadAction::left);
    for (int row = 2; row <= last_row; ++row) {
        dk::IGI_PadAction(PadAction::down);
        ok &= Check(at(row, 1), "Build focus did not follow the same-column neighbor");
    }
    const auto last = dk::IGI_PadFocusedTarget();
    ok &= Check(list.scroll_y == row_height - 1 && last && last->bottom == zone.bottom + 1 &&
                last->top == last->bottom - row_height + 1,
                "Build focus did not scroll to and clip the last row");
    dk::IGI_PadAction(PadAction::right);
    ok &= Check(at(last_row - 1, 2), "Build focus did not skip the empty cell in the last row");
    dk::IGI_PadAction(PadAction::left);
    dk::IGI_PadAction(PadAction::down);
    ok &= Check(at(last_row, 1), "Build focus did not return to the last row");

    if (last) {
        const int x = layout.frame_w - 97;
        const int y = zone.bottom - 24;
        const int item = last_row * columns + 1;
        hud_clicks.clear();
        dk::IGI_PadAction(PadAction::activate);
        ok &= Check(hud_clicks == std::vector<HudClick>{{true, x, y, item}, {false, x, y, item}},
                    "Build activation did not dispatch both edges at the clipped cell center");

        static int pointer_edges;
        pointer_edges = 0;
        dk::HandheldInput pad({
            nullptr, [](bool, bool, dk::PadPoint) { ++pointer_edges; },
            dk::IGI_PadAction, dk::IGI_PadRepeat, nullptr, [] { return false; },
            nullptr, nullptr, dk::IGI_PadHasFocus,
        });
        const auto queue_enabled = dk::primary_production_queue;
        dk::primary_production_queue = 0; // Exercise the real right-click handler without generating production orders.
        dk::BUILDING selected{};
        for (bool trigger : {false, true}) {
            dk::igi_shared.building = &selected; // Native right-click deselects instead of reopening the MFD.
            hud_right_clicks.clear();
            TapSecondary(pad, trigger);
            ok &= Check(hud_right_clicks == std::vector<HudClick>{{true, x, y, item}, {false, x, y, item}} &&
                        at(last_row, 1) && !pointer_edges && !dk::igi_shared.pending_operation,
                        "Build Back did not right-click the focused cell and retain focus");
        }
        dk::primary_production_queue = queue_enabled;
        dk::igi_shared.building = nullptr;

        hud_clicks.clear();
        switch_build_list_on_press = true;
        dk::IGI_PadAction(PadAction::activate);
        switch_build_list_on_press = false;
        ok &= Check(hud_clicks == std::vector<HudClick>{{true, x, y, item}} && !dk::IGI_PadFocusedTarget(),
                    "Build activation released on a replacement list");
    }
    dk::IGI_PadPointer();
    dk::IGI_SetZoneEnabled(build, 0);
    dk::IGI_PadAction(PadAction::right);
    ok &= Check(focused_zone() == page, "Right did not start on another MFD control when no Build icon was available");
    dk::IGI_PadPointer();
    dk::IGI_SetZoneEnabled(page, 0);
    dk::IGI_PadAction(PadAction::down);
    ok &= Check(focused_zone() == sell, "Down did not fall back to the toolbar when the MFD had no targets");
    dk::IGI_PadAction(PadAction::activate);
    ok &= Check(!dk::IGI_PadHasFocus(), "Activating a top-bar button did not clear HUD focus");
    dk::IGI_SetActionMode(0); // Keep the sell activation from leaking into the modal fixture.
    dk::IGI_PadPointer();
    dk::IGI_ClearActiveZones();
    for (const int index : {build, sell, menu, page}) dk::igi_zones()[index] = {};
    dk::igi_build_panel = {};
    return ok;
}

bool TestHudLists() {
    using dk::PadAction;
    char names[][8] = {"SAVE_01", "SAVE_02"};
    dk::SListEntry entries[2]{};
    entries[0].name = names[0];
    entries[1].name = names[1];
    dk::GLL_NODE nodes[2]{};
    nodes[0] = {&nodes[1], nullptr, &entries[0]};
    nodes[1] = {nullptr, &nodes[0], &entries[1]};
    dk::GLL items{&nodes[0], nullptr, &nodes[1], 2, 0};
    dk::SList list{};
    list.items = &items;
    list.left = 331;
    list.top = 99;
    list.right = 435;
    list.bottom = 227;
    list.columns = 1;
    list.row_height = 12;
    auto& zones = dk::igi_zones();
    dk::IGI_ZoneCreate(9, 5, 330, 98, 436, 228, 0x80, dk::IGI_ZHandlerMELIST);
    dk::IGI_ZoneCreate(0xC, 3, 320, 64, 444, 343, 0x80, [](int) {});
    dk::IGI_SetLinkedZone(9, 0xC);
    dk::IGI_SetZoneEnabled(9, 1);
    dk::igi_shared.mfd_mode = 5;
    dk::igi_shared.saved_games = &list;
    dk::IGI_UseZoneGroup(0x80);
    dk::IGI_PadAction(PadAction::down);
    dk::IGI_PadAction(PadAction::down);
    const auto save = dk::IGI_PadFocusedTarget();
    bool ok = Check(save && save->zone == 9 && save->row == 1 && save->top == 111 && save->bottom == 123,
                    "Saved Games focus did not enter the second row in the modal");
    dk::IGI_PadAction(PadAction::activate);
    ok &= Check(std::strcmp(dk::igi_dialogs.save_name, names[1]) == 0,
                "Saved Games did not receive the second row's mouse release");

    dk::IGI_SetActionMode(11);
    dk::IGI_PadAction(PadAction::back);
    ok &= Check(!zones[0xC].active && !zones[9].active && dk::g_igi_action_mode == 11 &&
                dk::igi_shared.mfd_mode == 5, "B did not close the modal before cancelling action mode");
    dk::IGI_PadAction(PadAction::back);
    ok &= Check(!dk::g_igi_action_mode && dk::igi_shared.mfd_mode == 5, "B did not cancel sell mode after closing the modal");
    dk::IGI_ZoneCreate(0x42, 5, 554, 256, 634, 334, 0x20, dk::IGI_ZHandlerTRLIST);
    list.left = 555;
    list.top = 257;
    list.right = 633;
    list.bottom = 333;
    dk::igi_trail_panel.list = &list;
    dk::igi_shared.mfd_mode = 3;
    dk::IGI_UseZoneGroup(0x20);
    dk::IGI_PadAction(PadAction::down);
    dk::IGI_PadAction(PadAction::down);
    const auto trail = dk::IGI_PadFocusedTarget();
    ok &= Check(trail && trail->zone == 0x42 && trail->row == 1 && trail->top == 269 && trail->bottom == 281,
                "Trails focus did not enter the second row");

    dk::IGI_ZoneCreate(0x44, 5, 465, 95, 559, 220, 0x40, dk::IGI_ZHandlerCOPLAY);
    dk::igi_comms_slots[0] = {1, 0, 0};
    dk::igi_comms_slots[2] = {1, 2, 0};
    dk::igi_shared.mfd_mode = 4;
    dk::IGI_UseZoneGroup(0x40);
    dk::IGI_PadAction(PadAction::down);
    dk::IGI_PadAction(PadAction::down);
    const auto comms = dk::IGI_PadFocusedTarget();
    dk::IGI_PadAction(PadAction::activate);
    ok &= Check(comms && comms->zone == 0x44 && comms->row == 2 && comms->top == 131 && comms->bottom == 149 &&
                dk::igi_shared.first_comms_box == 2, "Comms focus did not skip the inactive slot and select row 3");

    dk::IGI_PadPointer();
    dk::IGI_ClearActiveZones();
    for (const int zone : {9, 0xC, 0x42, 0x44}) zones[zone] = {};
    dk::igi_shared = {};
    dk::igi_trail_panel.list = nullptr;
    dk::igi_comms_slots[0] = dk::igi_comms_slots[2] = {};
    return ok;
}

bool TestHudSliderBack() {
    using dk::PadAction;
    constexpr int volume = 0x50, chat = 4;
    auto& zones = dk::igi_zones();
    dk::IGI_ZoneCreate(volume, 2, 528, 105, 630, 119, 0x80, [](int) {});
    auto& slider = zones[volume].slider;
    slider.maximum = slider.span = 100;
    slider.value = slider.offset = 25;
    slider.callback = [](std::uint16_t value) { applied = value; };
    dk::igi_shared.mfd_mode = 5;
    dk::IGI_UseZoneGroup(0x80);
    dk::IGI_PadPointer();
    dk::IGI_PadAction(PadAction::down);
    dk::IGI_PadAction(PadAction::activate);
    dk::IGI_PadAction(PadAction::right);
    bool ok = Check(slider.value == 26 && slider.offset == 26 && applied == 26, "Slider did not enter controller edit");

    dk::IGI_ZoneCreate(chat, 5, 49, 96, 398, 415, 0x80, dk::IGI_ZHandlerAPJAPC);
    dk::IGI_PadAction(PadAction::back);
    ok &= Check(slider.value == 25 && slider.offset == 25 && applied == 25 && zones[chat].active,
                "B did not restore the slider and its callback before handling a popup");
    dk::IGI_PadAction(PadAction::back);
    ok &= Check(!zones[chat].active && dk::igi_shared.mfd_mode == 5,
                "B did not close the Japanese chat popup without switching panels");
    static int pointer_edges;
    pointer_edges = 0;
    dk::HandheldInput pad({
        nullptr, [](bool, bool, dk::PadPoint) { ++pointer_edges; },
        dk::IGI_PadAction, dk::IGI_PadRepeat, nullptr, [] { return false; },
        nullptr, nullptr, dk::IGI_PadHasFocus,
    });
    for (bool trigger : {false, true}) {
        dk::IGI_PadPointer();
        dk::IGI_PadAction(PadAction::down);
        Primary(pad, !trigger, true);
        Primary(pad, !trigger, false);
        dk::IGI_PadAction(PadAction::right);
        Primary(pad, trigger, true);
        Primary(pad, trigger, false);
        dk::IGI_PadAction(PadAction::right);
        ok &= Check(slider.value == (trigger ? 27 : 26) && !pointer_edges,
                    "A/R2 did not confirm the slider edit without clicking");
    }
    dk::IGI_PadPointer();
    dk::IGI_ClearActiveZones();
    zones[volume] = zones[chat] = {};
    dk::igi_shared = {};
    return ok;
}

bool TestPadPlacement() {
    using dk::PadAction;
    constexpr int map = 0x25, popup = 4;
    std::vector<std::tuple<int, int, int, int>> edges;
    static decltype(edges)* recorded;
    recorded = &edges;
    dk::IGI_ZoneCreate(map, 5, 0, 32, 447, 479, 2, [](int operation) {
        if (operation != 2) return;
        const auto before = dk::igi_shared.current_operation;
        dk::IGI_ZHandlerAPGAME(operation);
        recorded->emplace_back(before, dk::igi_shared.current_operation, dk::igi_input.event_x, dk::igi_input.event_y);
    });

    // Let the real map handler consume both edges without queuing an order in
    // the uninitialized test world. A non-builder makes click_construct stop.
    dk::UNIT_TYPE type{};
    dk::UNIT unit{};
    unit.type = &type;
    dk::igi_shared.first_unit = &unit;
    dk::igi_shared.mfd_mode = 1;
    dk::IGI_UseZoneGroup(2);
    dk::IGI_PadPointer();
    dk::IGI_SetActionMode(9);
    dk::Mouse_Init();
    dk::Mouse_Acquire();
    dk::Mouse_SetBounds(0, 0, 639, 479);
    dk::HandheldInput pad({
        nullptr, [](bool left, bool down, dk::PadPoint point) {
            dk::Mouse_HandleButton(left, down, 1000, point.x, point.y);
        },
        dk::IGI_PadAction, dk::IGI_PadRepeat, dk::Mouse_ResetButtons,
        [] { return false; }, nullptr, nullptr, dk::IGI_PadHasFocus,
    });
    const auto drain = [] {
        dk::INPUT_EVENT* head{}, *tail{};
        dk::INPUT_EVENT event{};
        dk::Event_PushEvent(&tail, &head);
        while (dk::Event_GetEvent(&tail, &head, &event)) dk::IGI_ProcessOneEvent(&event);
    };
    const auto click = [&](bool trigger) {
        dk::Mouse_SetBounds(0, 0, 639, 479);
        Primary(pad, trigger, true);
        drain();
        Primary(pad, trigger, false);
        drain();
    };
    bool ok = true;
    for (bool trigger : {false, true}) {
        edges.clear();
        pad.synchronize_position({120, 140});
        click(trigger);
        ok &= Check(edges == decltype(edges){{0, 1, 120, 140}, {1, 0, 120, 140}} && !dk::IGI_PadHasFocus(),
                    "A/R2 did not start and finish the native map placement click at the cursor");
        edges.clear();
        pad.synchronize_position({500, 140});
        click(trigger);
        ok &= Check(edges.empty(), "A/R2 dispatched placement outside the map");
    }

    static int popup_confirms;
    popup_confirms = 0;
    dk::IGI_ZoneCreate(popup, 5, 49, 96, 398, 415, 2, [](int operation) {
        if (operation == 2 && dk::igi_input.key == 13 && dk::igi_input.scan == 0x1C) ++popup_confirms;
    });
    dk::igi_shared.popup = popup;
    pad.synchronize_position({120, 140});
    click(false);
    click(true);
    ok &= Check(popup_confirms == 2 && edges.empty(), "A/R2 did not confirm the popup without a map click");
    dk::igi_shared.popup = 0;
    dk::IGI_SetZoneEnabled(popup, 0);
    dk::IGI_PadAction(PadAction::back);
    ok &= Check(!dk::g_igi_action_mode && dk::igi_shared.mfd_mode == 1, "B did not cancel placement");
    dk::IGI_PadPointer();
    dk::IGI_ClearActiveZones();
    dk::igi_zones()[map] = dk::igi_zones()[popup] = {};
    dk::igi_shared = {};
    dk::igi_input = {};
    dk::Mouse_Done();
    return ok;
}

bool TestHudTabs() {
    using dk::PadButton;
    constexpr int first_tab = 0x1E;
    constexpr std::array<dk::IGI_ZoneHandler, 6> handlers{
        dk::IGI_ZHandlerAPBUIL, dk::IGI_ZHandlerAPORDE, dk::IGI_ZHandlerAPTRAI,
        dk::IGI_ZHandlerAPCOMM, dk::IGI_ZHandlerAPMENU, dk::IGI_ZHandlerAPSPEC,
    };
    constexpr std::array slots{0, 3, 4, 1, 2, 5};
    dk::GLL items{};
    dk::SList build{};
    build.items = &items;
    build.columns = 1;
    build.row_height = 50;
    dk::igi_build_panel.lists[0] = &build;
    dk::igi_shared.mfd_mode = 1;
    dk::net_multiplayer_active() = 1; // Make Comms available along with the other five tabs.

    dk::HandheldInput pad({nullptr, nullptr, dk::IGI_PadAction, dk::IGI_PadRepeat, nullptr, nullptr, nullptr});
    const auto press = [&](PadButton button) {
        pad.pad_button(button, true);
        pad.pad_button(button, false);
    };
    bool ok = true;
    for (int i = 0; i < static_cast<int>(handlers.size()); ++i) {
        const int index = first_tab + i, left = 448 + (slots[i] % 3) * 64, top = (slots[i] / 3) * 32;
        dk::IGI_ZoneCreate(index, 0, left, top, left + 63, top + 31, 0x1FE, handlers[i]);
        dk::igi_zones()[index].available = 1;
        dk::IGI_ClearActiveZones();
        dk::IGI_ActivateZone(index);
        dk::IGI_PadPointer();
        for (const auto direction : {PadButton::up, PadButton::down, PadButton::left, PadButton::right}) {
            press(direction);
            ok &= Check(!dk::IGI_PadFocusedTarget(), "D-pad focused an MFD tab");
        }
    }

    dk::IGI_UseZoneGroup(2);
    const auto cycle = [&](PadButton button, std::initializer_list<int> panels) {
        for (int panel : panels) {
            press(button);
            ok &= Check(dk::igi_shared.mfd_mode == panel, "Shoulder button did not cycle to the expected MFD panel");
        }
    };
    cycle(PadButton::r1, {2, 3, 4, 5, 6, 1});
    cycle(PadButton::l1, {6, 5, 4, 3, 2, 1});

    for (int panel : {2, 3, 4, 5, 6, 1}) {
        const auto& zone = dk::igi_zones()[first_tab + panel - 1];
        dk::INPUT_EVENT event{};
        event.x = (zone.left + zone.right) / 2;
        event.y = (zone.top + zone.bottom) / 2;
        event.flags = 0x40;
        dk::IGI_ProcessOneEvent(&event);
        event.flags = 0x200;
        dk::IGI_ProcessOneEvent(&event);
        ok &= Check(dk::igi_shared.mfd_mode == panel, "Pointer click did not switch MFD panels");
    }

    dk::net_multiplayer_active() = 0;
    cycle(PadButton::r1, {2, 3, 5, 6, 1});
    cycle(PadButton::l1, {6, 5, 3, 2, 1});
    dk::IGI_PadPointer();
    dk::IGI_ClearActiveZones();
    for (int i = 0; i < static_cast<int>(handlers.size()); ++i) dk::igi_zones()[first_tab + i] = {};
    dk::igi_build_panel = {};
    dk::igi_shared = {};
    return ok;
}

bool TestHud() {
    bool ok = true;
    for (const int width : {640, 720}) {
        ok &= TestBuildHud(dk::ComputeGameplayLayout(width, width == 640 ? 480 : 720));
    }
    ok &= TestHudLists();
    ok &= TestHudSliderBack();
    ok &= TestPadPlacement();
    ok &= TestHudTabs();
    dk::IgiSlider slider{};
    slider.value = 25;
    slider.offset = 21;
    slider.callback = [](std::uint16_t value) { applied = value; };
    dk::IGI_PadRestoreSlider(slider, 53, 46);
    ok &= Check(slider.value == 53 && slider.offset == 46 && applied == 53,
                "HUD slider did not restore both fields and reapply volume");
    return ok;
}

bool TestPadUnitSelection() {
    using namespace dk;
    constexpr int map = 0x25, volume = 0x50, modal = 0xC;
    const int width = Map_ViewPixelXSize(), height = Map_ViewPixelYSize();
    IGI_ZoneCreate(map, 5, 0, 32, width - 1, 31 + height, 2, [](int) {});
    IGI_ZoneCreate(volume, 5, 454, 235, 590, 258, 0x20, [](int) {});
    IGI_ActivateZone(volume);
    map_width() = map_height() = 64;
    Map_ScrollTo(240, 0);
    igi_shared.mfd_mode = 5;
    IGI_PadPointer();

    Mouse_Init();
    Mouse_Acquire();
    Mouse_SetBounds(0, 0, 639, 479);
    UNIT_TYPE type{};
    const auto place = [](UNIT& unit, int x, int y) {
        unit.pixel_x = x;
        unit.pixel_y = y;
        unit.tile_x = x / 24;
        unit.tile_y = y / 24;
    };
    const auto make_unit = [&](int id, int x, int y) {
        UNIT unit{};
        unit.id = id;
        place(unit, x, y);
        unit.type = &type;
        return unit;
    };
    auto left = make_unit(40, 280, 20);
    auto middle = make_unit(30, 250, 0);
    auto right = make_unit(10, 240, 11);
    auto offscreen = make_unit(20, 239, 0);
    auto turret = make_unit(1, 240, 0);
    auto other_turret = make_unit(2, 720, 600);
    auto enemy = make_unit(0, 240, 0);
    enemy.team = 1;
    BUILDING service{};
    BuildId_Setup(&turret.service_building, &service);
    BuildId_Setup(&other_turret.service_building, &service);
    right.next = &offscreen;
    offscreen.next = &turret;
    turret.next = &left;
    left.next = &other_turret;
    other_turret.next = &middle;
    teams()[0].unit_heads_by_category[0] = &right;
    teams()[1].unit_heads_by_category[0] = &enemy;

    UNIT_LIST_NODE nodes[10]{};
    for (std::size_t i = 1; i < std::size(nodes); ++i) nodes[i - 1].next = &nodes[i];
    auto* const saved_free = unit_list_free();
    unit_list_free() = &nodes[0];
    const auto clear = [&] {
        Units_ListClear(&g_selected_units);
        igi_shared.first_unit = nullptr;
    };
    const auto selected = [&](const UNIT& expected, int camera_x, int camera_y) {
        return igi_shared.first_unit == &expected && Units_ListSize(&g_selected_units) == 1 &&
               view_pixel_origin.x == camera_x && view_pixel_origin.y == camera_y;
    };
    const auto verify = [&](PadAction action, const UNIT& expected, int x, int y, const char* message) {
        IGI_PadAction(action);
        return Check(selected(expected, x, y), message);
    };
    Units_ListAdd(&g_selected_units, &left, left.id, left.team);
    Units_ListAdd(&g_selected_units, &middle, middle.id, middle.team);
    igi_shared.first_unit = &middle;
    IGI_SetActionMode(11);
    BuildId_Setup(&g_selected_building, &service);
    igi_shared.building = &service;
    IGI_PadAction(PadAction::down);
    bool ok = Check(IGI_PadHasFocus(), "Unit selection fixture did not acquire HUD focus");
    // The headless cursor is at (0, 0), above the battlefield viewport's top edge.
    int mx{}, my{};
    unsigned buttons{};
    Mouse_Current(&mx, &my, &buttons);
    ok &= Check(mx == 0 && my == 0, "Unit selection fixture cursor was not at the top-left HUD");
    ok &= verify(PadAction::select_nearest_unit, middle, 240, 0,
                 "Nearest unit did not clamp the pointer or exclude off-screen units, turrets, and enemies");
    ok &= Check(!IGI_PadHasFocus() && !g_igi_action_mode && !igi_shared.building &&
                !BuildId_Valid(&g_selected_building), "Selecting a unit left HUD focus, action mode, or building selected");
    place(right, 240, 10);
    right.id = 50;
    ok &= verify(PadAction::select_nearest_unit, middle, 240, 0, "Nearest unit favored iteration order over unit ID");
    right.id = 10;
    ok &= verify(PadAction::select_nearest_unit, right, 240, 0, "Nearest unit did not break the distance tie by unit ID");

    place(middle, 440, 300);
    place(right, 470, 300);
    place(offscreen, 240 + width, 300);
    clear();
    ok &= verify(PadAction::cycle_visible_next, left, 240, 0, "Next visible unit without selection was not leftmost");
    ok &= verify(PadAction::cycle_visible_prev, right, 240, 0, "Previous visible unit did not wrap left to right");
    ok &= verify(PadAction::cycle_visible_next, left, 240, 0, "Next visible unit did not wrap right to left");
    ok &= verify(PadAction::cycle_visible_next, middle, 240, 0, "Visible units did not cycle in spatial order");
    ok &= verify(PadAction::cycle_visible_prev, left, 240, 0, "Previous visible unit did not step left");
    clear();
    ok &= verify(PadAction::cycle_visible_prev, right, 240, 0, "Previous visible unit without selection was not rightmost");

    igi_shared.popup = modal;
    ok &= verify(PadAction::select_nearest_unit, right, 240, 0, "Nearest unit ran in a popup");
    igi_shared.popup = 0;
    IGI_ZoneCreate(modal, 3, 10, 40, 20, 50, 0x80, [](int) {});
    ok &= verify(PadAction::cycle_visible_next, right, 240, 0, "Visible cycle ran in a modal");
    IGI_SetZoneEnabled(modal, 0);
    IGI_PadAction(PadAction::down);
    IGI_PadAction(PadAction::activate);
    ok &= verify(PadAction::cycle_unit_next, right, 240, 0, "Map-wide cycle ran while editing a slider");
    IGI_PadAction(PadAction::back);

    clear();
    ok &= verify(PadAction::cycle_unit_next, right, 240, 72, "Map-wide cycle did not start at the first mobile unit");
    ok &= verify(PadAction::cycle_unit_prev, middle, 216, 72, "Map-wide previous did not wrap and center");
    ok &= verify(PadAction::cycle_unit_next, right, 240, 72, "Map-wide next did not wrap and center");
    ok &= verify(PadAction::cycle_unit_next, offscreen, (offscreen.tile_x - 9) * 24, 72,
                 "Map-wide next did not select and center on an off-screen unit");
    ok &= verify(PadAction::cycle_unit_next, left, 48, 0, "Map-wide next did not skip a turret");
    clear();
    Units_ListAdd(&g_selected_units, &turret, turret.id, turret.team);
    igi_shared.first_unit = &turret;
    ok &= verify(PadAction::cycle_unit_prev, other_turret, 504, 384, "Map-wide previous did not wrap within turrets");
    ok &= verify(PadAction::cycle_unit_next, turret, 24, 0, "Map-wide next did not wrap within turrets");

    Map_ScrollTo(240, 0);
    WEAPON_TYPE direct{}, persistent{}, alternate{}, healing{}, no_target{};
    direct.ground = 1;
    direct.offense.base = 5;
    persistent.air = 1;
    persistent.persistent_offense.base = 5;
    alternate.tile = 1;
    alternate.alternate_damage = 5;
    healing.ground = 1;
    healing.offense.base = -5;
    no_target.offense.base = 5;
    const auto arm = [](PART_TYPE& part, WEAPON_TYPE& weapon) {
        part.weapon_count = 1;
        part.weapons[0].type = &weapon;
    };
    PART_TYPE direct_type{}, persistent_type{}, alternate_type{}, healing_type{}, no_target_type{}, unarmed_type{};
    arm(direct_type, direct);
    arm(persistent_type, persistent);
    alternate_type.weapon_count = 2; // The first weapon slot is null.
    alternate_type.weapons[1].type = &alternate;
    arm(healing_type, healing);
    arm(no_target_type, no_target);
    PART direct_part{}, persistent_part{}, alternate_part{}, no_type_part{}, healing_part{}, no_target_part{}, unarmed_part{};
    direct_part.type = &direct_type;
    persistent_part.type = &persistent_type;
    alternate_part.type = &alternate_type;
    no_type_part.next = &alternate_part;
    healing_part.type = &healing_type;
    no_target_part.type = &no_target_type;
    unarmed_part.type = &unarmed_type;
    left.primary_part = turret.primary_part = offscreen.primary_part = enemy.primary_part = &direct_part;
    middle.primary_part = &persistent_part;
    right.primary_part = &no_type_part;
    auto medic = make_unit(51, 300, 200);
    auto rig = make_unit(52, 310, 200);
    auto effect_only = make_unit(53, 320, 200);
    medic.primary_part = &healing_part;
    rig.primary_part = &unarmed_part;
    effect_only.primary_part = &no_target_part;
    middle.next = &medic;
    medic.next = &rig;
    rig.next = &effect_only;
    IGI_PadAction(PadAction::select_visible);
    ok &= Check(Units_ListSize(&g_selected_units) == 3 && Units_ListFind(&g_selected_units, left.id) &&
                Units_ListFind(&g_selected_units, middle.id) && Units_ListFind(&g_selected_units, right.id),
                "X did not select exactly the visible friendly mobile units with offensive weapons");

    clear();
    unit_list_free() = saved_free;
    teams()[0].unit_heads_by_category[0] = teams()[1].unit_heads_by_category[0] = nullptr;
    Mouse_Done();
    Map_ScrollTo(0, 0);
    map_width() = map_height() = 0;
    IGI_ClearActiveZones();
    for (const int zone : {map, volume, modal}) igi_zones()[zone] = {};
    igi_shared = {};
    IGI_PadPointer();
    return ok;
}

bool TestTextAndSaveNames() {
    dk::keyboard_queue() = {};
    dk::keyboard_queue().capacity = 64;
    SDL_Event event{};
    event.key.type = SDL_KEYDOWN;
    event.key.keysym.sym = SDLK_a;
    dk::Input_QueueSdlEditEvent(event);
    event = {};
    event.text.type = SDL_TEXTINPUT;
    std::strcpy(event.text.text, "A\xc3\xa9" "_9\n");
    dk::Input_QueueSdlEditEvent(event);
    for (const auto key : {SDLK_BACKSPACE, SDLK_RETURN, SDLK_ESCAPE}) {
        event = {};
        event.key.type = SDL_KEYDOWN;
        event.key.keysym.sym = key;
        dk::Input_QueueSdlEditEvent(event);
    }

    bool ok = true;
    for (const auto& expected : {dk::DK_KEY_EVENT{0, 'A', 0}, {0, '_', 0}, {0, '9', 0},
                                 {0xE, 8, 0}, {0x1C, 13, 0}, {1, 27, 0}}) {
        dk::DK_KEY_EVENT actual{};
        ok &= Check(dk::Key_GetBufferedKey(&actual) && actual.key == expected.key &&
                    actual.scan == expected.scan, "Unexpected SDL edit event or event order");
    }
    dk::DK_KEY_EVENT extra{};
    ok &= Check(!dk::Key_GetBufferedKey(&extra), "SDL edit handled a duplicate or non-ASCII character");

    char name[8]{};
    ok &= Check(dk::EDIT_DefaultSaveName(name, [](const char* candidate) {
                    return std::strcmp(candidate, "SAVE_01") == 0;
                }) && std::strcmp(name, "SAVE_02") == 0, "Default save name did not skip occupied slot");
    ok &= Check(dk::EDIT_DefaultSaveName(name, [](const char*) { return true; }) &&
                std::strcmp(name, "SAVE_02") == 0, "Default save replaced a nonempty name");
    name[0] = '\0';
    ok &= Check(dk::EDIT_DefaultSaveName(name, [](const char* candidate) {
                    return std::strcmp(candidate, "SAVE_99") != 0;
                }) && std::strcmp(name, "SAVE_99") == 0, "Default save omitted the last slot");
    name[0] = '\0';
    ok &= Check(!dk::EDIT_DefaultSaveName(name, [](const char*) { return true; }) && !name[0],
                "Default save selected an occupied slot");
    return ok;
}

bool TestMultiplayerText() {
    using namespace dk;
    using namespace dk::mm_instant;
    static Desktop* desktop_for_pad;
    static Layer* highlighted;
    static int toggles, focus_requests, mouse_edges, commits;
    Desktop desktop{};
    desktop_for_pad = &desktop;
    auto* previous = active_native_desktop;
    active_native_desktop = &desktop;
    std::array<std::uintptr_t, 0x64 / 4 + 1> desktop_table{};
    const auto idle = +[](Desktop*, void*) {};
    desktop_table[0x4C / 4] = reinterpret_cast<std::uintptr_t>(idle);
    desktop_table[0x50 / 4] = reinterpret_cast<std::uintptr_t>(+[](Desktop* d, void*) {
        DesktopFrameServices services{};
        services.peek_key = Key_PeekBufferedKey;
        services.get_key = Key_GetBufferedKey;
        DesktopTacticsUpdateKeyboard(d, services);
    });
    desktop_table[0x54 / 4] = reinterpret_cast<std::uintptr_t>(idle);
    desktop_table[0x58 / 4] = reinterpret_cast<std::uintptr_t>(
        +[](Desktop* d, void*) { d->flags &= ~2U; });
    desktop_table[0x64 / 4] = reinterpret_cast<std::uintptr_t>(DesktopSetKeyFocus);
    desktop.table = desktop_table.data();

    HandheldInput pad({
        [](PadPoint) {}, [](bool, bool, PadPoint) { ++mouse_edges; }, [](PadAction) {},
        [] { return false; }, [] {}, Input_TextFocused, [] { ++toggles; },
        [] {
            ++focus_requests;
            if (!highlighted) return false;
            DesktopSetKeyFocus(desktop_for_pad, nullptr, highlighted, 1);
            return Input_TextFocused();
        },
    });
    const auto l2 = [&] { pad.trigger(true, 16500); pad.trigger(true, 8192); };
    const auto submitted = +[](mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
        if (event == 0x13) ++commits;
        return 0;
    };
    const auto rect = MakeNativeRect({30, 40, 200, 30});
    const auto inset = MakeNativePoint(3, 2);
    InterfaceFont font{};
    const auto previous_characters = dk::mm_instant::character_sets;
    const auto previous_quantum = g_string_allocation_quantum;
    // The test has no PE data loader to initialize the desktop string allocator.
    g_string_allocation_quantum = 16;
    dk::mm_instant::character_sets = {"abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
        "0123456789", " ", ".", "_-", "", "", ":", " "};
    Key_Init();

    const auto handle = [&](unsigned scan, unsigned ch) {
        DK_KEY_EVENT event{};
        const bool queued = Check(Key_PeekBufferedKey(&event) && event.scan == scan &&
            event.key == ch && !event.modifiers, "Wrong multiplayer Edit key event");
        desktop.flags = 1;
        DesktopRunProcess(&desktop, nullptr, nullptr, 0);
        return queued;
    };
    const auto text = [&](const char* input) {
        SDL_Event event{};
        event.text.type = SDL_TEXTINPUT;
        std::strcpy(event.text.text, input);
        Input_HandleSdlEvent(event, 0, 0);
        bool ok = true;
        for (const char* ch = input; *ch; ++ch) ok &= handle(0, *ch);
        return ok;
    };
    const auto key = [&](SDL_Keycode sym, unsigned scan, unsigned ch) {
        SDL_Event event{};
        event.key.type = SDL_KEYDOWN;
        event.key.keysym.sym = sym;
        Input_HandleSdlEvent(event, 0, 0);
        return handle(scan, ch);
    };
    const auto use_without_drawing = [&](Edit& edit, auto& table) {
        std::copy_n(edit.table, table.size(), table.begin());
        table[0x20 / 4] = reinterpret_cast<std::uintptr_t>(+[](Edit*, void*, const NativeRect*) {});
        edit.table = table.data();
        desktop.first = reinterpret_cast<Layer*>(&edit);
    };

    String address{};
    ConstructString(&address, nullptr, "Previous address");
    Edit manual_ip{};
    ConstructEditString(&manual_ip, nullptr, "Manual IP", submitted, &rect, &inset, 0,
                        &address, 0x4FFF, 0, 20, 15, &font);
    std::array<std::uintptr_t, 0x30 / 4 + 1> address_table{};
    use_without_drawing(manual_ip, address_table);
    highlighted = desktop.first;
    l2();
    bool ok = Check(focus_requests == 1 && toggles == 1 && !mouse_edges && Input_TextFocused() &&
        desktop.keyboard_leaf == highlighted, "L2 did not focus the highlighted Edit and toggle OmniOSK");
    l2();
    ok &= Check(focus_requests == 1 && toggles == 2, "L2 did not toggle an already focused Edit");
    ok &= text("192.168.1.10");
    ok &= key(SDLK_BACKSPACE, 0x0E, 8);
    ok &= Check(Input_TextFocused() && !std::strcmp(desktop_edit_buffer, "192.168.1.1"),
                "Backspace did not delete one character and retain focus");
    ok &= text("0");
    ok &= key(SDLK_RETURN, 0x1C, 13);
    ok &= Check(!Input_TextFocused() && !desktop.keyboard_leaf && commits == 1 &&
        !std::strcmp(address.data, "192.168.1.10"), "Enter did not commit the Manual IP edit");
    DestroyEdit(&manual_ip, nullptr);
    DestroyString(&address);

    char name[16] = "Previous";
    Edit player{};
    ConstructEditBuffer(&player, nullptr, "Player Name", submitted, &rect, &inset, 0,
                        name, 0x401F, 0, 15, 15, &font);
    std::array<std::uintptr_t, 0x30 / 4 + 1> name_table{};
    use_without_drawing(player, name_table);
    UpdateEdit(&player, nullptr, nullptr, 3, nullptr); // R2's left-mouse press.
    ok &= Check(Input_TextFocused() && desktop.keyboard_leaf == desktop.first,
                "Pointer press did not focus Player Name");
    ok &= text("Player1");
    ok &= key(SDLK_RETURN, 0x1C, 13);
    ok &= Check(!Input_TextFocused() && !desktop.keyboard_leaf && commits == 2 &&
        !std::strcmp(name, "Player1"), "Enter did not commit the Player Name edit");
    DesktopSetKeyFocus(&desktop, nullptr, desktop.first, 1);
    ok &= text("X");
    ok &= key(SDLK_ESCAPE, 1, 27);
    ok &= Check(!Input_TextFocused() && !desktop.keyboard_leaf && commits == 2 &&
        !std::strcmp(name, "Player1"), "Escape did not discard the edit and release focus");
    DestroyEdit(&player, nullptr);

    const auto buffered_submit = [&](const char* initial, unsigned filter,
                                     int capacity, std::string_view value) {
        String backing{};
        ConstructString(&backing, nullptr, initial);
        Edit edit{};
        ConstructEditString(&edit, nullptr, "Buffered", submitted, &rect, &inset, 0,
                            &backing, filter, 0, capacity, 15, &font);
        std::array<std::uintptr_t, 0x30 / 4 + 1> table{};
        use_without_drawing(edit, table);
        DesktopSetKeyFocus(&desktop, nullptr, desktop.first, 1);
        const int before = commits;

        // OmniOSK sends up to 31 bytes per SDL_TEXTINPUT, then Return, in the same pump.
        auto pending = value;
        while (!pending.empty()) {
            SDL_Event event{};
            event.text.type = SDL_TEXTINPUT;
            const auto chunk = pending.substr(0, sizeof(event.text.text) - 1);
            std::memcpy(event.text.text, chunk.data(), chunk.size());
            Input_HandleSdlEvent(event);
            pending.remove_prefix(chunk.size());
        }
        SDL_Event enter{};
        enter.key.type = SDL_KEYDOWN;
        enter.key.keysym.sym = SDLK_RETURN;
        Input_HandleSdlEvent(enter);

        bool result = true;
        for (const char ch : value) result &= handle(0, ch);
        result &= handle(0x1C, 13);
        result &= !Input_TextFocused() && !desktop.keyboard_leaf && commits == before + 1 &&
                  backing.data && value == backing.data;
        DestroyEdit(&edit, nullptr);
        DestroyString(&backing);
        return result;
    };
    ok &= Check(buffered_submit("Previous", 0x4FFF, 25, "New Game"),
                "Buffered Game Name did not replace and commit");
    ok &= Check(buffered_submit("10000", 2, 8, "25000"),
                "Buffered Starting Credits did not replace and commit");
    constexpr std::string_view lobby_chat =
        "abcdefghijklmnopqrstuvwxyz0123abcdefghijklmnopqrstuvwxyz0123"
        "abcdefghijklmnopqrstuvwxyz0123abcdefghijklmnopqrstuvwxyz0123";
    static_assert(lobby_chat.size() == 120);
    ok &= Check(buffered_submit("", 0x4FFF, 120, lobby_chat), "Buffered Lobby Chat lost text or Return");

    DK_KEY_EVENT extra{};
    ok &= Check(!Key_GetBufferedKey(&extra), "Unexpected extra multiplayer Edit event");
    dk::mm_instant::character_sets = previous_characters;
    g_string_allocation_quantum = previous_quantum;
    active_native_desktop = previous;
    highlighted = nullptr;
    desktop_for_pad = nullptr;
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--touch") return TestTouchRelease() ? 0 : 1;
    const bool primary = TestPrimaryInput();
    const bool secondary = TestSecondaryInput();
    const bool input = TestInput();
    const bool mapping = TestControllerMapping();
    const bool directional_focus = TestDirectionalFocus();
    const bool focus = TestFocus();
    const bool redwin_primary = TestRedwinPrimary();
    const bool desktop_primary = TestDesktopPrimary();
    const bool unit_selection = TestPadUnitSelection();
    const bool hud = TestHud();
    const bool text = TestTextAndSaveNames();
    const bool multiplayer_text = TestMultiplayerText();
    return primary && secondary && input && mapping && directional_focus && focus && redwin_primary && desktop_primary && unit_selection &&
           hud && text && multiplayer_text ? 0 : 1;
}
