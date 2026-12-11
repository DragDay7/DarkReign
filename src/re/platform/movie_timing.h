#pragma once

#include <chrono>
#include <string_view>

namespace dk::movie {

enum class Playback { standard, intro, menu_transition };

struct PlaybackTiming {
    int speed = 1;
    std::chrono::nanoseconds interval;
    bool paced = false;

    constexpr auto next_deadline(std::chrono::steady_clock::time_point deadline,
                                 std::chrono::steady_clock::time_point presenting) const {
        // Rebase after a long stall instead of rushing the remaining frames.
        return (paced && presenting - deadline >= interval / 4 ? presenting : deadline) + interval;
    }
};

inline PlaybackTiming playback_timing(std::string_view path, std::chrono::microseconds authored,
                                      Playback playback) {
    const auto separator = path.find_last_of("/\\");
    const auto basename = separator == std::string_view::npos ? path : path.substr(separator + 1);
    const auto matches = [](std::string_view text, std::string_view lower) {
        if (text.size() != lower.size()) return false;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char ch = text[i];
            if ((ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch) != lower[i]) return false;
        }
        return true;
    };
    const bool menu_transition = playback == Playback::menu_transition;
    const bool cube = menu_transition && basename.size() >= 8 &&
        matches(basename.substr(0, 4), "cube") && matches(basename.substr(basename.size() - 4), ".smk");
    const bool briefing = playback == Playback::standard &&
        (matches(basename, "brief_f.smk") || matches(basename, "brief_i.smk"));
    const int speed = cube ? 3 : menu_transition ? 2 : 1;
    const auto interval = briefing ? std::chrono::microseconds(62'500) :
        std::chrono::duration_cast<std::chrono::nanoseconds>(authored) / speed;
    return {speed, interval, briefing || cube};
}

} // namespace dk::movie
