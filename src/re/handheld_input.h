#pragma once

#include <array>
#include <cstdint>

namespace dk {

enum class PadButton { a, b, up, down, left, right, l1, r1, select, start, x, y, count };
enum class PadAction {
    activate, back, up, down, left, right, previous_panel, next_panel, toggle_pause,
    select_visible, jump_alert,
    recall_squad_1, recall_squad_2, recall_squad_3, recall_squad_4,
    assign_squad_1, assign_squad_2, assign_squad_3, assign_squad_4,
    select_nearest_unit, cycle_visible_prev, cycle_visible_next, cycle_unit_prev, cycle_unit_next,
};
struct CameraIntent { double x{}, y{}; };
struct PadPoint {
    int x{}, y{};
    bool operator==(const PadPoint&) const = default;
};

class HandheldInput {
public:
    struct Sink {
        void (*motion)(PadPoint);
        void (*button)(bool left, bool down, PadPoint);
        void (*action)(PadAction);
        bool (*direction_repeat_enabled)();
        void (*cancel)();
        bool (*text_focused)();
        void (*toggle_osk)();
        bool (*focus_highlighted_text)(){};
        bool (*focus_active)(){};
        bool (*secondary_uses_back)(){};
    };

    explicit HandheldInput(Sink sink) : sink_(sink) {}
    void reset();
    void set_bounds(int w, int h);
    void synchronize_position(PadPoint point);
    PadPoint position() const;
    void pad_button(PadButton button, bool down);
    void axis(bool camera, std::int16_t x, std::int16_t y);
    void trigger(bool left_trigger, std::int16_t value);
    CameraIntent advance(double seconds, bool accepts_camera);

private:
    void primary(bool down, bool& pointer_held);
    void secondary(bool down, bool& pointer_held);

    Sink sink_;
    std::array<bool, static_cast<unsigned>(PadButton::count)> held_{};
    std::array<bool, 2> trigger_held_{};
    bool a_pointer_held_{}, r2_pointer_held_{};
    bool b_pointer_held_{}, l2_pointer_held_{};
    bool osk_trigger_{};
    CameraIntent left_{}, right_{};
    bool overlapped_{};
    bool x_chorded_{}, y_chorded_{}, select_chorded_{};
    double x_held_seconds_{}, y_held_seconds_{}, select_held_seconds_{};
    PadButton repeat_ = PadButton::count;
    double until_repeat_{};
    double x_ = 320, y_ = 240;
    int w_ = 640, h_ = 480;
};

// Converts SDL's logical controller bindings after SDL applies its system mapping.
class HandheldController {
public:
    explicit HandheldController(HandheldInput& input) : input_(input) {}
    void reset();
    void button(PadButton button, bool down, bool swap_shoulders, bool swap_faces);
    void trigger(bool left, std::int16_t value, bool swap_shoulders);

private:
    bool shoulders_idle() const;

    HandheldInput& input_;
    std::array<bool, static_cast<unsigned>(PadButton::count)> held_{};
    std::array<bool, 2> triggers_{};
    bool swap_shoulders_{}, swap_faces_{};
};

struct HandheldFocusCallbacks {
    void (*action)(PadAction){};
    bool (*repeat)(){};
    void (*pointer)(){};
    bool (*focus_highlighted_text)(){};
    bool (*has_focus)(){};
    bool secondary_uses_back{};

    bool secondary_is_back() const { return !action || secondary_uses_back; }
};

HandheldFocusCallbacks Handheld_GetFocusCallbacks();
void Handheld_SetFocusCallbacks(HandheldFocusCallbacks callbacks);
void Handheld_SetFocusCallbacks(void (*action)(PadAction), bool (*repeat)(), void (*pointer)(),
                                bool (*focus_highlighted_text)() = nullptr,
                                bool (*has_focus)() = nullptr);
void Handheld_PointerTakeover();
bool Handheld_ControllerActive();
bool Handheld_StickOwnsPointer();
CameraIntent Handheld_CameraIntent(bool enabled);

} // namespace dk
