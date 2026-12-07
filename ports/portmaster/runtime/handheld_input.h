#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

namespace dk::portmaster {

enum class PadButton : std::uint8_t {
    a, b, up, down, left, right, l1, r1, select, start, count
};
enum class MouseButton : std::uint8_t { left, right };
enum class PadAction : std::uint8_t {
    activate, back, up, down, left, right, previous_panel, next_panel, toggle_pause
};

struct LogicalPoint {
    int x, y;
    bool operator==(const LogicalPoint&) const = default;
};

struct CameraIntent { double x, y; };

class InputSink {
public:
    virtual ~InputSink() = default;
    virtual void motion(LogicalPoint point) = 0;
    virtual void button(MouseButton button, bool down, LogicalPoint point) = 0;
    virtual void action(PadAction action) = 0;
    virtual bool direction_repeat_enabled() const { return false; }
    virtual void cancel_pointer_button(MouseButton button) = 0; // Clears one drag; not a click/release.
    virtual void cancel_held_input() = 0;
};

class HandheldInput {
public:
    explicit HandheldInput(InputSink& sink) : sink_(sink) {}
    void reset();
    void reset_direction_repeat() noexcept;
    void pad_button(PadButton button, bool down);
    void axis(bool camera, std::int16_t x, std::int16_t y);
    void trigger(MouseButton button, std::int16_t value);
    void pointer_motion(std::optional<LogicalPoint> point);
    void pointer_button(MouseButton button, bool down, std::optional<LogicalPoint> point);
    CameraIntent advance(std::chrono::duration<double> elapsed, bool accepts_camera);
    LogicalPoint position() const;
    // Reflect a game-driven warp/bounds clamp without emitting a second motion.
    void synchronize_position(LogicalPoint point);

private:
    struct Vector { double x{}, y{}; };
    struct Held { bool trigger{}, mouse{}; };
    void set_button(MouseButton button, bool down, bool physical);
    static Vector stick(std::int16_t x, std::int16_t y);

    InputSink& sink_;
    std::array<bool, static_cast<unsigned>(PadButton::count)> buttons_{};
    std::array<Held, 2> held_{};
    bool start_overlapped_ = false;
    Vector left_, right_;
    std::optional<PadButton> repeat_direction_;
    std::chrono::steady_clock::time_point repeat_due_{};
    double x_ = 320;
    double y_ = 240;
};

} // namespace dk::portmaster
