#pragma once

#include <SDL_events.h>

#include <atomic>
#include <cstdint>

namespace dk {

// Read on the UI thread; SDL may deliver the event-watch callback on another thread.
// Watching leaves the events available to the regular event pump.
class MouseWheelCapture {
public:
    MouseWheelCapture() = default;
    MouseWheelCapture(const MouseWheelCapture&) = delete;
    MouseWheelCapture& operator=(const MouseWheelCapture&) = delete;
    ~MouseWheelCapture() { stop(); }

    void start() {
        if (active_) return;
        SDL_AddEventWatch(watch, this);
        active_ = true;
    }

    void stop() {
        if (!active_) return;
        SDL_DelEventWatch(watch, this);
        active_ = false;
        steps_.store(0, std::memory_order_relaxed);
    }

    std::int64_t take_steps() { return steps_.exchange(0, std::memory_order_relaxed); }

private:
    static int SDLCALL watch(void* data, SDL_Event* event) {
        if (event->type == SDL_MOUSEWHEEL) {
            auto& capture = *static_cast<MouseWheelCapture*>(data);
            const auto steps = static_cast<std::int64_t>(event->wheel.y);
            capture.steps_.fetch_add(event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -steps : steps,
                                     std::memory_order_relaxed);
        }
        return 0;
    }

    std::atomic<std::int64_t> steps_{0};
    bool active_ = false;
};

} // namespace dk
