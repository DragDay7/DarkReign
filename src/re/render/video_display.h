#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

namespace dk::sdl_video {

enum class DisplayMode { Windowed, Borderless, Fullscreen };
enum class ScalingFilter { Off, Sai2x, Xbrz2x, Hq4x };
inline constexpr ScalingFilter scaling_filters[]{
    ScalingFilter::Off, ScalingFilter::Sai2x,
#ifndef DARKREIGN_PORTMASTER
    ScalingFilter::Xbrz2x,
#endif
    ScalingFilter::Hq4x,
};

inline constexpr bool ScalingFilterAvailable(ScalingFilter filter) {
    return std::find(std::begin(scaling_filters), std::end(scaling_filters), filter) != std::end(scaling_filters);
}

inline constexpr ScalingFilter CycleScalingFilter(ScalingFilter filter, bool forward) {
    const auto* end = std::end(scaling_filters);
    const auto* current = std::find(std::begin(scaling_filters), end, filter);
    if (current == end) return ScalingFilter::Off;
    if (forward) return current + 1 == end ? scaling_filters[0] : current[1];
    return current == std::begin(scaling_filters) ? end[-1] : current[-1];
}

inline constexpr const char* ScalingFilterName(ScalingFilter filter) {
    switch (filter) {
    case ScalingFilter::Sai2x: return "2xSaI";
    case ScalingFilter::Xbrz2x: return "2xBRZ";
    case ScalingFilter::Hq4x: return "HQ4x";
    case ScalingFilter::Off: return "OFF";
    }
    return "OFF";
}

struct Resolution {
    int width{};
    int height{};
    bool operator==(const Resolution&) const = default;
};

struct Position {
    int x;
    int y;
    bool operator==(const Position&) const = default;
};

inline constexpr Position FitPosition(Position position, Position origin, Resolution area, Resolution size) {
    return {std::clamp(position.x, origin.x, origin.x + std::max(0, area.width - size.width)),
            std::clamp(position.y, origin.y, origin.y + std::max(0, area.height - size.height))};
}

inline constexpr Position CenterPosition(Position origin, Resolution area, Resolution size) {
    return {origin.x + std::max(0, area.width - size.width) / 2,
            origin.y + std::max(0, area.height - size.height) / 2};
}

struct DisplaySettings {
    Resolution resolution{640, 480};
    DisplayMode mode = DisplayMode::Windowed;
    int scale = 1;
    int screen = 0;
    ScalingFilter filter = ScalingFilter::Off;
    bool operator==(const DisplaySettings&) const = default;
};

struct Screen {
    std::string name;
    Resolution desktop;
};

inline constexpr Resolution FitResolution(Resolution size, Resolution limit) {
    if (size.width <= 0 || size.height <= 0 || limit.width <= 0 || limit.height <= 0)
        return {};
    const auto product = [](int a, int b) { return static_cast<std::int64_t>(a) * b; };
    if (size.width > limit.width || size.height > limit.height) {
        if (product(limit.width, size.height) < product(limit.height, size.width))
            return {limit.width, std::max(1, static_cast<int>(product(size.height, limit.width) / size.width))};
        return {std::max(1, static_cast<int>(product(size.width, limit.height) / size.height)), limit.height};
    }
    return size;
}

inline constexpr int FitScale(int scale, Resolution limit) {
    return std::clamp(scale, 1, std::clamp(std::min(limit.width / 640, limit.height / 480), 1, 4));
}

// Video-thread APIs. Windowed/borderless resolutions are client sizes;
// fullscreen resolutions are modes reported by the selected display.
std::vector<Screen> GetScreens();
std::vector<Resolution> GetResolutions(int screen, DisplayMode mode);
DisplaySettings GetDisplaySettings();
bool ApplyDisplaySettings(DisplaySettings settings);

} // namespace dk::sdl_video
