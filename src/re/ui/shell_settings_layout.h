#pragma once

#include <array>

namespace dk::sdl_video { struct DisplaySettings; }

namespace dk::shell_settings {

#ifndef DARKREIGN_PORTMASTER
inline constexpr char resolution_resize_hint[] = "Hold Ctrl while resizing the window to zoom in whole steps.";
#endif

constexpr int panel_top = 100, panel_bottom = 379;
constexpr int row_font = 10, hint_font = 0, status_font = 13;
constexpr int control_height = 23, hint_gap = 1;
constexpr int slider_track_height = 5, slider_value_gap = 1;

enum class Tab { Gameplay, Audio, Display };
enum GameplayRow { speed_row, scroll_row, edge_scroll_row, mouse_capture_row, background_row, gameplay_rows };
enum DisplayRow { resolution_row, mode_row, screen_row, scale_row, filter_row, brightness_row,
                  enhanced_visuals_row, display_rows };
static_assert(static_cast<int>(gameplay_rows) <= static_cast<int>(display_rows));

constexpr int row_count(Tab tab) {
    switch (tab) {
    case Tab::Gameplay: return gameplay_rows;
    case Tab::Audio: return 2;
    case Tab::Display: return display_rows;
    }
    return 0;
}

constexpr bool has_slider(Tab tab, int row) {
    switch (tab) {
    case Tab::Gameplay: return row == speed_row || row == scroll_row;
    case Tab::Audio: return true;
    case Tab::Display: return row == brightness_row;
    }
    return false;
}

struct RowLayout {
    int top{}, height{}, hint_height{};

    int control_top() const { return top + (height - control_height) / 2; }
    int total_height() const { return height + (hint_height ? hint_gap + hint_height : 0); }
    int bottom() const { return top + total_height(); }
    int slider_value_top(int text_height) const {
        return top + (height - text_height - slider_value_gap - slider_track_height) / 2;
    }
    int slider_track_top(int text_height) const {
        return slider_value_top(text_height) + text_height + slider_value_gap;
    }
};

struct PanelLayout {
    std::array<RowLayout, display_rows> rows{};
    int status_center{};
};

// Fonts must be loaded before measuring the panel.
PanelLayout layout_panel(Tab tab);

struct ZoomPreview {
    char value[32]{};
    char hint[96]{};
};
ZoomPreview zoom_preview(const sdl_video::DisplaySettings& display);

} // namespace dk::shell_settings
