#include "ui/shell.h"

#include "audio/sound.h"
#include "core/dk_globals.h"
#include "core/tactics.h"
#include "io/tftact.h"
#include "net/net_zlib.h"
#include "platform/mouse.h"
#include "platform/mouse_wheel_capture.h"
#include "render/backbuf.h"
#include "render/graph.h"
#include "render/video.h"
#include "render/video_display.h"
#include "ui/shell_redwin.h"
#include "ui/shell_settings_layout.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace dk {
namespace {

#include "shell_settings_art.inc"

using sdl_video::DisplayMode;
using sdl_video::DisplaySettings;
using sdl_video::Resolution;
using sdl_video::ScalingFilter;

constexpr unsigned button = 0x4254544EU;
constexpr RedwinWord gameplay_tab = 1, display_tab = 2, back = 3, defaults = 4, apply = 5, audio_tab = 6;
constexpr RedwinWord first_stepper = 10;
constexpr int gameplay_tab_x = 119, audio_tab_x = 262, display_tab_x = 402, tab_width = 129, tab_y = 67, tab_height = 29;
constexpr int panel_top = 100, panel_bottom = 379;
constexpr int row_gap = 12, hint_gap = 1, status_gap = 10;
constexpr int row_font = 10, hint_font = 0, status_font = 13;
constexpr int row_label_x = 119;
constexpr int control_x = 320, control_width = 207, control_height = 23, control_y_offset = 2;
constexpr int stepper_width = 26;
constexpr int slider_x = control_x + stepper_width + 7;
constexpr int slider_width = control_width - 2 * stepper_width - 14;
constexpr int dropdown_item_height = 22;
constexpr int dropdown_max_visible = 7;
constexpr int dropdown_scrollbar_width = 16;
constexpr int dropdown_arrow_height = 16;
constexpr int max_volume = 127;
constexpr int min_brightness = 1, default_brightness = 8, max_brightness = 9;

enum class Tab { Gameplay, Audio, Display };
enum GameplayRow { speed_row, scroll_row, edge_scroll_row, mouse_capture_row, background_row, gameplay_rows };
enum DisplayRow { resolution_row, mode_row, screen_row, scale_row, filter_row, brightness_row, display_rows };
static_assert(static_cast<int>(gameplay_rows) <= static_cast<int>(display_rows));

struct Bounds {
    int x, y, width, height;

    bool contains(int px, int py) const {
        return px >= x && px < x + width && py >= y && py < y + height;
    }
};
constexpr Bounds footer[]{{67, 413, 123, 35}, {262, 413, 120, 35}, {452, 413, 123, 35}};

struct PanelLayout {
    std::array<int, display_rows> row_top{};
    int header_height{};
    int status_center{};
};

constexpr const char* gameplay_hints[gameplay_rows]{
    nullptr, nullptr, nullptr,
    "Middle-click to release the mouse in windowed mode.",
    "Multiplayer always continues in the background.",
};

} // namespace

shell_settings::ZoomPreview shell_settings::zoom_preview(const sdl_video::DisplaySettings& display) {
    ZoomPreview preview;
    const int zoom = sdl_video::FitScale(display.scale, display.resolution);
    const auto frame = sdl_video::GameplayFrameSize(display.resolution, display.scale);
    const char* explanation = "Higher zoom enlarges units and HUD.";
    if (display.scale == sdl_video::auto_scale) {
        std::snprintf(preview.value, sizeof preview.value, "Auto (%dx)", zoom);
        explanation = "Auto uses the largest zoom that fits.";
    } else if (display.scale != zoom) {
        std::snprintf(preview.value, sizeof preview.value, "%dx (%dx set)", zoom, display.scale);
        explanation = "Saved zoom returns when it fits.";
    } else {
        std::snprintf(preview.value, sizeof preview.value, "%dx", zoom);
        if (sdl_video::FitScale(2, display.resolution) == 1)
            explanation = "2x needs at least 1280 x 960.";
    }
    std::snprintf(preview.hint, sizeof preview.hint, "%d x %d view. %s", frame.width, frame.height, explanation);
    return preview;
}

namespace {

constexpr PanelLayout layout_panel(const std::array<int, display_rows>& hint_heights,
                                   int count, int header_height, int status_height) {
    // Always reserve the status line so Apply does not move the controls.
    int content_height = count * header_height + status_gap + status_height;
    for (int row = 0; row < count; ++row)
        if (hint_heights[row] > 0) content_height += hint_gap + hint_heights[row];

    constexpr int panel_height = panel_bottom - panel_top;
    const int gaps = count - 1;
    const int spare = std::max(0, panel_height - content_height);
    const int gap = gaps > 0 ? std::min(row_gap, spare / gaps) : 0;
    int y = panel_top + (spare - gap * gaps) / 2;
    PanelLayout layout{{}, header_height, 0};
    for (int row = 0; row < count; ++row) {
        layout.row_top[row] = y;
        y += header_height;
        if (hint_heights[row] > 0) y += hint_gap + hint_heights[row];
        if (row + 1 < count) y += gap;
    }
    layout.status_center = y + status_gap + status_height / 2;
    return layout;
}

struct Settings {
    int speed = default_game_speed;
    int scroll = 20;
    bool edge_scroll = true;
    bool mouse_capture = true;
    bool run_in_background = false;
    int effects = default_digital_volume;
    int music = default_music_volume;
    int brightness = default_brightness;
    Tab tab = Tab::Gameplay;
    bool display_dirty = false;
    bool geometry_dirty = false;
    bool keyboard_focus = false;
    int focus_row = 0;
    int drag_row = -1;
    DisplaySettings display;
    bool resolution_open = false;
    std::vector<Resolution> resolution_choices;
    int resolution_scroll = 0;
    int resolution_hover = -1;
    bool resolution_scroll_drag = false;
    int resolution_drag_offset = 0;
    const char* status = nullptr;
    PanelLayout layout;
    REDWIN_WINDOW* steps[display_rows][2]{};
    REDWIN_WINDOW* footer_buttons[3]{};

    int row_count() const {
        switch (tab) {
        case Tab::Gameplay: return gameplay_rows;
        case Tab::Audio: return 2;
        case Tab::Display: return display_rows;
        }
        return 0;
    }

    void refresh_display() {
        if (geometry_dirty) return;
        auto current = sdl_video::GetDisplaySettings();
        // A resize, monitor move or Alt+Enter can happen between editing zoom and Apply.
        if (display_dirty) {
            current.scale = display.scale;
            current.filter = display.filter;
        }
        display = current;
    }

    int& volume(int row) { return row == 0 ? effects : music; }
};

Settings settings;
MouseWheelCapture resolution_wheel;

struct SliderSetting { int& value; int minimum, maximum; };

std::optional<SliderSetting> slider_for_row(int row) {
    if (settings.tab == Tab::Audio && row >= 0 && row < settings.row_count())
        return SliderSetting{settings.volume(row), 0, max_volume};
    if (settings.tab == Tab::Gameplay) {
        if (row == speed_row) return SliderSetting{settings.speed, 1, 60};
        if (row == scroll_row) return SliderSetting{settings.scroll, 0, 50};
    }
    if (settings.tab == Tab::Display && row == brightness_row)
        return SliderSetting{settings.brightness, min_brightness, max_brightness};
    return std::nullopt;
}

const char* row_hint(int row) {
#ifndef DARKREIGN_PORTMASTER
    if (settings.tab == Tab::Display && row == resolution_row) return shell_settings::resolution_resize_hint;
#endif
    if (settings.tab == Tab::Display && row == scale_row) return "Game view";
    return settings.tab == Tab::Gameplay ? gameplay_hints[row] : nullptr;
}

int font_height(int font, const char* text) {
    int height{};
    redwinFontSize(font, text, nullptr, &height);
    return height;
}

int control_top(int row) {
    return settings.layout.row_top[row] + (settings.layout.header_height - control_height) / 2;
}

constexpr int stepper_x(int side) {
    return side == 0 ? control_x : control_x + control_width - stepper_width;
}

Bounds resolution_trigger() {
    return {control_x, control_top(resolution_row), control_width, control_height};
}

int resolution_choice_count() {
    return static_cast<int>(settings.resolution_choices.size());
}

struct ResolutionPopup {
    Bounds box, list, scrollbar, track, thumb;
    int visible_count, max_scroll;

    int item_at(int x, int y) const {
        return list.contains(x, y) ? settings.resolution_scroll + (y - list.y) / dropdown_item_height : -1;
    }
};

ResolutionPopup resolution_popup() {
    const int count = resolution_choice_count();
    const int visible = std::min(count, dropdown_max_visible);
    const int max_scroll = count - visible;
    const int scrollbar_width = max_scroll > 0 ? dropdown_scrollbar_width : 0;
    const auto trigger = resolution_trigger();
    const Bounds box{trigger.x, trigger.y + trigger.height + 1, trigger.width, visible * dropdown_item_height + 2};
    const Bounds list{box.x + 1, box.y + 1, box.width - 2 - scrollbar_width, box.height - 2};
    ResolutionPopup popup{box, list, {}, {}, {}, visible, max_scroll};
    if (max_scroll > 0) {
        popup.scrollbar = {list.x + list.width, list.y, scrollbar_width, list.height};
        const auto& bar = popup.scrollbar;
        popup.track = {bar.x, bar.y + dropdown_arrow_height, bar.width, bar.height - 2 * dropdown_arrow_height};
        const auto& track = popup.track;
        const int thumb_height = std::max(16, track.height * visible / count);
        const int thumb_y = track.y + settings.resolution_scroll * (track.height - thumb_height) / max_scroll;
        popup.thumb = {track.x, thumb_y, track.width, thumb_height};
    }
    return popup;
}

void sync_step_visibility() {
    const int count = settings.row_count();
    for (int row = 0; row < display_rows; ++row) {
        const bool hidden = settings.resolution_open || row >= count ||
                            (settings.tab == Tab::Display && row == resolution_row);
        for (auto* step : settings.steps[row]) {
            if (!step) continue;
            // Redwin broadcasts some releases even to hidden buttons.
            if (hidden) step->flags = (step->flags | 1U) & ~8U;
            else step->flags &= ~1U;
        }
    }
}

void close_resolution_dropdown() {
    resolution_wheel.stop();
    settings.resolution_open = false;
    settings.resolution_hover = -1;
    settings.resolution_scroll_drag = false;
    sync_step_visibility();
}

void open_resolution_dropdown() {
    auto& choices = settings.resolution_choices;
    choices = sdl_video::GetResolutions(settings.display.screen, settings.display.mode);
    if (choices.empty()) return;

    const auto current = std::find(choices.begin(), choices.end(), settings.display.resolution);
    settings.resolution_hover = current == choices.end() ? 0 : static_cast<int>(current - choices.begin());
    settings.resolution_scroll = 0;
    const auto popup = resolution_popup();
    settings.resolution_scroll = std::clamp(settings.resolution_hover - popup.visible_count / 2, 0, popup.max_scroll);
    settings.resolution_open = true;
    settings.focus_row = resolution_row;
    settings.drag_row = -1;
    sync_step_visibility();
    resolution_wheel.start();
}

void select_resolution(Resolution chosen) {
    const auto saved = settings.display;
    settings.display.resolution = chosen;
    settings.geometry_dirty |= settings.display != saved;
    settings.display_dirty |= settings.display != saved;
    settings.status = nullptr;
    close_resolution_dropdown();
}

void move_resolution_pointer(int x, int y, bool held) {
    const auto popup = resolution_popup();
    if (settings.resolution_scroll_drag) {
        if (!held) {
            settings.resolution_scroll_drag = false;
            return;
        }
        const int travel = popup.track.height - popup.thumb.height;
        const int offset = std::clamp(y - settings.resolution_drag_offset - popup.track.y, 0, travel);
        settings.resolution_scroll = (offset * popup.max_scroll + travel / 2) / travel;
    } else if (const int index = popup.item_at(x, y); index >= 0) {
        settings.resolution_hover = index;
    }
}

void scroll_resolution_wheel(int x, int y) {
    const auto delta = resolution_wheel.take_steps();
    if (!delta || settings.resolution_scroll_drag) return;
    const auto popup = resolution_popup();
    if (!popup.max_scroll || !popup.box.contains(x, y)) return;

    constexpr int rows_per_notch = 3;
    const auto notches = std::clamp<std::int64_t>(delta, -popup.max_scroll, popup.max_scroll);
    auto& scroll = settings.resolution_scroll;
    scroll = static_cast<int>(std::clamp<std::int64_t>(scroll - notches * rows_per_notch, 0, popup.max_scroll));
    settings.keyboard_focus = false;
    if (const int index = popup.item_at(x, y); index >= 0) settings.resolution_hover = index;
}

void click_resolution_popup(int x, int y) {
    const auto popup = resolution_popup();
    if (popup.scrollbar.contains(x, y)) {
        if (popup.thumb.contains(x, y)) {
            settings.resolution_scroll_drag = true;
            settings.resolution_drag_offset = y - popup.thumb.y;
        } else {
            const int page = popup.visible_count - 1;
            const int delta = y < popup.track.y ? -1
                : y >= popup.track.y + popup.track.height ? 1
                : y < popup.thumb.y ? -page : page;
            settings.resolution_scroll = std::clamp(settings.resolution_scroll + delta, 0, popup.max_scroll);
        }
    } else if (const int index = popup.item_at(x, y); index >= 0) {
        select_resolution(settings.resolution_choices[index]);
    } else {
        close_resolution_dropdown();
    }
}

void handle_resolution_key(RedwinWord key, RedwinWord scan) {
    if (key == 27) {
        close_resolution_dropdown();
        return;
    }
    if (key == 13 || key == ' ') {
        const int index = settings.resolution_hover;
        if (index >= 0 && index < resolution_choice_count()) select_resolution(settings.resolution_choices[index]);
        else close_resolution_dropdown();
        return;
    }
    const auto popup = resolution_popup();
    int delta;
    switch (scan) {
    case 0xC8: delta = -1; break; // Up
    case 0xD0: delta = 1; break; // Down
    case 0xC9: delta = 1 - popup.visible_count; break; // Page Up
    case 0xD1: delta = popup.visible_count - 1; break; // Page Down
    default: return;
    }
    settings.keyboard_focus = true;
    auto& index = settings.resolution_hover;
    index = std::clamp(index + delta, 0, resolution_choice_count() - 1);
    settings.resolution_scroll = std::clamp(settings.resolution_scroll, index - popup.visible_count + 1, index);
}

void set_tab(Tab tab) {
    settings.tab = tab;
    settings.focus_row = 0;
    settings.drag_row = -1;
    settings.status = nullptr;
    const int count = settings.row_count();
    std::array<int, display_rows> hint_heights{};
    for (int row = 0; row < count; ++row)
        if (const char* hint = row_hint(row)) hint_heights[row] = font_height(hint_font, hint);
    const int header_height = std::max(control_height, font_height(row_font, "Game speed")) + 2 * control_y_offset;
    settings.layout = layout_panel(hint_heights, count, header_height, font_height(status_font, "Settings saved"));
    for (int row = 0; row < count; ++row)
        for (auto* step : settings.steps[row])
            if (step) step->y = control_top(row);
    close_resolution_dropdown();
}

void normalize_resolution(bool prefer_desktop) {
    auto& display = settings.display;
    const auto choices = sdl_video::GetResolutions(display.screen, display.mode);
    if (choices.empty()) return;
    if (prefer_desktop) {
        const auto screens = sdl_video::GetScreens();
        if (display.screen >= 0 && display.screen < static_cast<int>(screens.size())) {
            const auto native = screens[display.screen].desktop;
            if (std::find(choices.begin(), choices.end(), native) != choices.end()) {
                display.resolution = native;
                return;
            }
        }
    }
    auto closest = choices.front();
    for (const auto option : choices) {
        if (option.width <= display.resolution.width && option.height <= display.resolution.height)
            closest = option;
    }
    display.resolution = closest;
}

void step_row(int row, int direction) {
    settings.focus_row = row;
    settings.status = nullptr;
    if (settings.tab == Tab::Audio) {
        auto& volume = settings.volume(row);
        volume = std::clamp(volume + direction * 5, 0, max_volume);
        return;
    }
    if (settings.tab == Tab::Gameplay) {
        if (row == speed_row) settings.speed = std::clamp(settings.speed + direction, 1, 60);
        if (row == scroll_row) settings.scroll = std::clamp(settings.scroll + direction, 0, 50);
        if (row == edge_scroll_row) settings.edge_scroll = !settings.edge_scroll;
        if (row == mouse_capture_row) settings.mouse_capture = !settings.mouse_capture;
        if (row == background_row) settings.run_in_background = !settings.run_in_background;
        return;
    }
    if (row == brightness_row) {
        settings.brightness = std::clamp(settings.brightness + direction, min_brightness, max_brightness);
        return;
    }
    auto& display = settings.display;
    const auto saved = display;
    switch (row) {
    case resolution_row: {
        const auto choices = sdl_video::GetResolutions(display.screen, display.mode);
        const auto before = [](Resolution a, Resolution b) {
            return std::pair{a.width, a.height} < std::pair{b.width, b.height};
        };
        if (direction > 0) {
            const auto next = std::upper_bound(choices.begin(), choices.end(), display.resolution, before);
            if (next != choices.end()) display.resolution = *next;
        } else {
            const auto next = std::lower_bound(choices.begin(), choices.end(), display.resolution, before);
            if (next != choices.begin()) display.resolution = *std::prev(next);
        }
        break;
    }
    case mode_row:
        display.mode = static_cast<DisplayMode>((static_cast<int>(display.mode) + direction + 3) % 3);
        normalize_resolution(display.mode == DisplayMode::Fullscreen);
        break;
    case screen_row: {
        const int count = static_cast<int>(sdl_video::GetScreens().size());
        if (count > 1) {
            display.screen = (display.screen + direction + count) % count;
            normalize_resolution(display.mode == DisplayMode::Fullscreen);
        }
        break;
    }
    case scale_row:
        display.scale = sdl_video::CycleGameScale(display.scale, display.resolution, direction > 0);
        break;
    case filter_row:
        display.filter = sdl_video::CycleScalingFilter(display.filter, direction > 0);
        break;
    }
    settings.geometry_dirty |= display.resolution != saved.resolution || display.screen != saved.screen ||
                               display.mode != saved.mode;
    settings.display_dirty |= display != saved;
}

void set_slider(int x) {
    if (const auto slider = slider_for_row(settings.drag_row)) {
        const int offset = std::clamp(x - slider_x, 0, slider_width - 1);
        slider->value = slider->minimum +
            (offset * (slider->maximum - slider->minimum) + slider_width / 2) / (slider_width - 1);
        settings.status = nullptr;
    }
}

void apply_settings() {
    close_resolution_dropdown();
    settings.refresh_display();
    if (settings.display_dirty && !sdl_video::ApplyDisplaySettings(settings.display)) {
        settings.status = "Could not apply display settings";
        return;
    }
    const bool adjusted = settings.display_dirty && settings.display != sdl_video::GetDisplaySettings();
    settings.display = sdl_video::GetDisplaySettings();
    settings.geometry_dirty = false;
    Tactics_SetGameSpeed(settings.speed);
    tactics_settings.scroll_speed = static_cast<std::uint16_t>(settings.scroll);
    mouse_edge_scroll = settings.edge_scroll;
    continue_in_background = settings.run_in_background;
    Video_SetMouseCapture(settings.mouse_capture);
    Sound_SetDigitalVolume(settings.effects);
    Sound_SetCdVolume(settings.music);
    Video_Set_Brightness_Level(settings.brightness);
    const bool user_settings_saved = Textfile_SaveUserSettings();
    if (settings.display_dirty)
        settings.display_dirty = !Textfile_SaveDisplaySettings(settings.display);
    if (!user_settings_saved || settings.display_dirty) {
        settings.status = "Applied, but could not save";
        return;
    }
    settings.status = adjusted ? "Fitted to current screen and saved" : "Settings saved";
}

int closest_color(int red, int green, int blue) {
    int best = 0, best_distance = 3 * 256 * 256;
    for (int i = 0; i < 256; ++i) {
        const auto color = saved_video_palette[i];
        const int r = red - color.red, g = green - color.green, b = blue - color.blue;
        const int distance = r * r + g * g + b * b;
        if (distance < best_distance) {
            best_distance = distance;
            best = i;
        }
    }
    return best;
}

void fill(int x, int y, int width, int height, int color) {
    Graph_BmpFilledBox(Backbuf_GetBackbuffer(), nullptr, nullptr, x, y, width, height, color);
}

void outline(int x, int y, int width, int height, int color) {
    Graph_BmpHollowBox(Backbuf_GetBackbuffer(), nullptr, nullptr, x, y, width, height, color);
}

void centered(int font, int x, int y, const char* text) {
    int width{}, height{};
    redwinFontSize(font, text, &width, &height);
    redwinFontDraw(font, x - width / 2, y - height / 2, text);
}

constexpr int art_width = 640, backdrop_height = 480, tab_strip_height = 31;
constexpr int control_skin_height = 27; // Height of the baked art strip, independent of the controls.

TILE_BITMAP settings_art() {
    constexpr int height = backdrop_height + 2 * tab_strip_height + control_skin_height;
    using Pixels = std::array<std::uint8_t, art_width * height>;
    static const auto decoded = [] {
        Pixels result{};
        auto size = static_cast<std::uint32_t>(result.size());
        const auto status = zlib_uncompress(result.data(), &size, settings_art_pixels, sizeof settings_art_pixels);
        if (status != 0 || size != result.size()) result.fill(0);
        return result;
    }();
    static Pixels indexed{};
    static std::array<std::uint8_t, 64> previous{};
    static bool mapped = false;
    std::array<std::uint8_t, 64> remap{};
    for (std::size_t i = 0; i < remap.size(); ++i)
        remap[i] = static_cast<std::uint8_t>(closest_color(settings_art_palette[i * 3],
                  settings_art_palette[i * 3 + 1], settings_art_palette[i * 3 + 2]));
    if (!mapped || remap != previous) {
        std::transform(decoded.begin(), decoded.end(), indexed.begin(), [&](auto pixel) { return remap[pixel]; });
        previous = remap;
        mapped = true;
    }
    return {indexed.data(), 0, art_width, height};
}

void draw_backdrop(const TILE_BITMAP& art) {
    auto* target = Backbuf_GetBackbuffer();
    Graph_BmpCopy(target, nullptr, nullptr, 0, 0, &art, 0, 0, art_width, backdrop_height);
    if (settings.tab != Tab::Gameplay) {
        const int strip_y = backdrop_height + (settings.tab == Tab::Display ? tab_strip_height : 0);
        Graph_BmpCopy(target, nullptr, nullptr, 0, 66, &art, 0, strip_y, art_width, tab_strip_height);
    }
}

enum class ArrowDirection { Left, Right, Up, Down };

void draw_arrow(int x, int y, ArrowDirection direction, int color) {
    const bool vertical = direction == ArrowDirection::Up || direction == ArrowDirection::Down;
    const bool forward = direction == ArrowDirection::Right || direction == ArrowDirection::Down;
    for (int offset = -3; offset <= 3; ++offset) {
        const int length = 4 - std::abs(offset);
        const int start = forward ? -2 : 2 - length;
        if (vertical) fill(x + offset, y + start, 1, length, color);
        else fill(x + start, y + offset, length, 1, color);
    }
}

struct ControlColors { int well, unfilled, amber, highlight, shadow, metal, lip; };

void draw_control_well(int x, int top, int width, const ControlColors& colors) {
    fill(x, top + 5, width, control_height - 10, colors.well);
    fill(x, top + 4, width, 1, colors.shadow);
    fill(x, top + control_height - 5, width, 1, colors.unfilled);
}

void draw_control_mount(int x, int top, int width, const ControlColors& colors) {
    fill(x, top + 4, width, control_height - 8, colors.shadow);
    fill(x + 1, top + 3, width - 2, control_height - 7, colors.metal);
    fill(x + 2, top + 3, width - 4, 1, colors.lip);
    fill(x + 2, top + control_height - 6, width - 4, 1, colors.unfilled);
    fill(x + 2, top + control_height - 5, width - 4, 1, colors.shadow);
}

constexpr int mount_width = stepper_width - 3;

constexpr int stepper_mount_x(int side) {
    return stepper_x(side) + (stepper_width - mount_width) / 2;
}

void draw_control_face(int top, const ControlColors& colors) {
    // A recessed readout between two short metal mounts. Only the mounts
    // have a visible rim, so the value isn't boxed in by a bright outline.
    constexpr int well_x = control_x + stepper_width;
    constexpr int well_width = control_width - 2 * stepper_width;
    draw_control_well(well_x, top, well_width, colors);

    for (int side = 0; side < 2; ++side)
        draw_control_mount(stepper_mount_x(side), top, mount_width, colors);
}

void draw_resolution_control(int top, const char* value, const ControlColors& colors) {
    constexpr int end_cap_width = 7;
    constexpr int left = stepper_mount_x(0);
    constexpr int right = stepper_mount_x(1);
    constexpr int well_x = left + end_cap_width;
    constexpr int well_width = right - well_x;
    const int center_y = top + control_height / 2;
    draw_control_mount(left, top, end_cap_width, colors);
    draw_control_well(well_x, top, well_width, colors);
    draw_control_mount(right, top, mount_width, colors);
    centered(row_font, well_x + well_width / 2, center_y, value);

    int x{}, y{};
    unsigned buttons{};
    Mouse_Current(&x, &y, &buttons);
    const Bounds button_bounds{stepper_x(1), top, stepper_width, control_height};
    const bool highlight = settings.resolution_open || button_bounds.contains(x, y);
    draw_arrow(button_bounds.x + stepper_width / 2, center_y,
               settings.resolution_open ? ArrowDirection::Up : ArrowDirection::Down,
               highlight ? colors.highlight : colors.amber);
}

void draw_resolution_popup(const ControlColors& colors) {
    const auto popup = resolution_popup();
    const auto& box = popup.box;
    fill(box.x, box.y, box.width, box.height, colors.well);
    outline(box.x, box.y, box.width, box.height, colors.lip);

    const auto& list = popup.list;
    for (int slot = 0; slot < popup.visible_count; ++slot) {
        const int index = settings.resolution_scroll + slot;
        const int y = list.y + slot * dropdown_item_height;
        if (index == settings.resolution_hover) {
            fill(list.x, y, list.width, dropdown_item_height, colors.metal);
            outline(list.x, y, list.width, dropdown_item_height, colors.amber);
        }
        const auto choice = settings.resolution_choices[index];
        if (choice == settings.display.resolution)
            fill(list.x + 2, y + 4, 3, dropdown_item_height - 8, colors.highlight);
        char value[64]{};
        std::snprintf(value, sizeof value, "%d x %d", choice.width, choice.height);
        centered(row_font, list.x + list.width / 2, y + dropdown_item_height / 2, value);
    }

    if (popup.max_scroll == 0) return;
    const auto& bar = popup.scrollbar;
    fill(bar.x, bar.y, bar.width, bar.height, colors.shadow);
    const int bottom = bar.y + bar.height - dropdown_arrow_height;
    for (const int y : {bar.y, bottom}) {
        fill(bar.x, y, bar.width, dropdown_arrow_height, colors.metal);
        outline(bar.x, y, bar.width, dropdown_arrow_height, colors.lip);
        draw_arrow(bar.x + bar.width / 2, y + dropdown_arrow_height / 2,
                   y == bar.y ? ArrowDirection::Up : ArrowDirection::Down, colors.amber);
    }
    const auto& thumb = popup.thumb;
    fill(thumb.x + 1, thumb.y, thumb.width - 2, thumb.height,
         settings.resolution_scroll_drag ? colors.amber : colors.lip);
}

void draw_slider(int y, SliderSetting range, const ControlColors& colors) {
    constexpr int segments = 10;
    const int span = range.maximum - range.minimum;
    const int filled = ((range.value - range.minimum) * segments + span / 2) / span;
    fill(slider_x - 2, y - 1, slider_width + 3, 5, colors.well);
    for (int i = 0; i < segments; ++i) {
        const int start = i * slider_width / segments;
        const int end = (i + 1) * slider_width / segments;
        fill(slider_x + start, y, end - start - 1, 3, i < filled ? colors.amber : colors.unfilled);
    }
}

void draw_row(int row, const char* label, const char* value, const ControlColors& colors,
              const char* hint = nullptr) {
    constexpr int left = 103, right = 537;
    const int y = settings.layout.row_top[row];
    const int top = control_top(row);
    if (settings.keyboard_focus && row == settings.focus_row)
        outline(left, y, right - left, settings.layout.header_height, colors.highlight);

    const int height = font_height(row_font, label);
    redwinFontDraw(row_font, row_label_x, y + (settings.layout.header_height - height) / 2, label);
    if (!hint) hint = row_hint(row);
    if (hint)
        redwinFontDraw(hint_font, row_label_x, y + settings.layout.header_height + hint_gap, hint);

    if (settings.tab == Tab::Display && row == resolution_row) {
        draw_resolution_control(top, value, colors);
        return;
    }
    draw_control_face(top, colors);
    for (int side = 0; side < 2; ++side) {
        const int x = stepper_x(side);
        const auto* control = settings.steps[row][side];
        const bool hovered = control && (control->flags & 4);
        draw_arrow(x + stepper_width / 2, top + control_height / 2,
                   side == 1 ? ArrowDirection::Right : ArrowDirection::Left,
                   hovered ? colors.highlight : colors.amber);
    }
    centered(row_font, control_x + control_width / 2, top + control_height / 2, value);
    if (const auto slider = slider_for_row(row)) draw_slider(top + control_height - 6, *slider, colors);
}

void draw_settings() {
    const ControlColors colors{
        closest_color(6, 4, 3), closest_color(44, 27, 18),
        closest_color(179, 100, 19), closest_color(249, 172, 20),
        closest_color(21, 12, 8), closest_color(35, 22, 16), closest_color(79, 51, 35),
    };
    const auto art = settings_art();
    draw_backdrop(art);
    centered(13, 320, 10, "GAME SETTINGS");
    centered(settings.tab == Tab::Gameplay ? 11 : 10, 185, 80, "GAMEPLAY");
    centered(settings.tab == Tab::Audio ? 11 : 10, 326, 80, "AUDIO");
    centered(settings.tab == Tab::Display ? 11 : 10, 466, 80, "DISPLAY");
    constexpr const char* gameplay[] = {"GAME SPEED", "SCROLL SPEED", "EDGE SCROLL", "MOUSE CAPTURE", "RUN IN BACKGROUND"};
    constexpr const char* audio[] = {"SOUND EFFECTS", "MUSIC"};
    constexpr const char* display[] = {"RESOLUTION", "DISPLAY MODE", "SCREEN", "GAME ZOOM", "SCALING FILTER", "BRIGHTNESS"};
    for (int row = 0; row < settings.row_count(); ++row) {
        char value[64]{};
        if (settings.tab == Tab::Audio) {
            const int volume = settings.volume(row);
            std::snprintf(value, sizeof value, "%d%%", (volume * 100 + max_volume / 2) / max_volume);
            draw_row(row, audio[row], value, colors);
            continue;
        }
        if (settings.tab == Tab::Gameplay) {
            if (row == speed_row) {
                if (settings.speed == default_game_speed) std::snprintf(value, sizeof value, "NORMAL");
                else std::snprintf(value, sizeof value, "%d", settings.speed);
                draw_row(row, gameplay[row], value, colors);
            } else if (row == scroll_row) {
                std::snprintf(value, sizeof value, "%d%%", settings.scroll * 2);
                draw_row(row, gameplay[row], value, colors);
            } else {
                const bool enabled = row == edge_scroll_row ? settings.edge_scroll
                    : row == mouse_capture_row ? settings.mouse_capture : settings.run_in_background;
                draw_row(row, gameplay[row], enabled ? "ON" : "OFF", colors);
            }
            continue;
        }
        const auto& choice = settings.display;
        if (row == resolution_row) {
            std::snprintf(value, sizeof value, "%d x %d", choice.resolution.width, choice.resolution.height);
        } else if (row == mode_row) {
            constexpr const char* modes[] = {"Windowed", "Borderless", "Fullscreen"};
            draw_row(row, display[row], modes[static_cast<int>(choice.mode)], colors);
            continue;
        } else if (row == screen_row) {
            const auto screens = sdl_video::GetScreens();
            if (choice.screen >= 0 && choice.screen < static_cast<int>(screens.size())) {
                const auto& screen = screens[choice.screen];
                std::snprintf(value, sizeof value, "%d: %.18s", choice.screen + 1, screen.name.c_str());
            } else {
                std::snprintf(value, sizeof value, "Screen unavailable");
            }
        } else if (row == scale_row) {
            const auto preview = shell_settings::zoom_preview(choice);
            draw_row(row, display[row], preview.value, colors, preview.hint);
            continue;
        } else if (row == brightness_row) {
            std::snprintf(value, sizeof value, "%d / %d", settings.brightness, max_brightness);
        } else {
            draw_row(row, display[row], sdl_video::ScalingFilterName(choice.filter), colors);
            continue;
        }
        draw_row(row, display[row], value, colors);
    }
    if (settings.status)
        centered(status_font, 320, settings.layout.status_center, settings.status);
    constexpr const char* footer_labels[]{"BACK", "DEFAULTS", "APPLY"};
    for (int i = 0; i < 3; ++i) {
        const auto& box = footer[i];
        const auto* control = settings.footer_buttons[i];
        const int font = control && (control->flags & 8) ? 12 : i == 2 || (control && (control->flags & 4)) ? 11 : 10;
        centered(font, box.x + box.width / 2, box.y + box.height / 2, footer_labels[i]);
    }
    if (settings.resolution_open) draw_resolution_popup(colors);
}

REDWIN_WINDOW* hit_button(REDWIN_WINDOW* parent, int x, int y, int width, int height, RedwinWord action) {
    auto* control = redwinInit(button, parent, 0, x, y, width, height, action, 0, 0, 0);
    if (control) {
        control->proc = +[](REDWIN_WINDOW* window, unsigned message, RedwinWord a, RedwinWord b,
                           RedwinWord c, RedwinWord d) -> std::intptr_t {
            if ((message & 0xFFFFU) == 0x10) return redwinProcDefault(window, message, a, b, c, d);
            if ((message & 0xFFFFU) == 0x2A) settings.keyboard_focus = false;
            return redwinProcBTTN(window, message, a, b, c, d);
        };
    }
    return control;
}

} // namespace

std::intptr_t shellProcSettings(REDWIN_WINDOW* window, unsigned message, RedwinWord a, RedwinWord b,
                                RedwinWord c, RedwinWord d) {
    switch (message & 0xFFFFU) {
    case 1:
        settings = {};
        settings.speed = std::clamp(tactics_settings.speed, 1, 60);
        settings.scroll = std::clamp<int>(tactics_settings.scroll_speed, 0, 50);
        settings.edge_scroll = mouse_edge_scroll;
        settings.mouse_capture = Video_MouseCaptureEnabled();
        settings.run_in_background = continue_in_background;
        settings.effects = static_cast<int>(tactics_settings.digital_volume);
        settings.music = music_volume;
        settings.brightness = std::clamp(Video_Get_Brightness_Level(), min_brightness, max_brightness);
        settings.display = sdl_video::GetDisplaySettings();
        hit_button(window, gameplay_tab_x, tab_y, tab_width, tab_height, gameplay_tab);
        hit_button(window, audio_tab_x, tab_y, tab_width, tab_height, audio_tab);
        hit_button(window, display_tab_x, tab_y, tab_width, tab_height, display_tab);
        for (int row = 0; row < display_rows; ++row)
            for (int side = 0; side < 2; ++side)
                settings.steps[row][side] = hit_button(window, stepper_x(side), 0,
                    stepper_width, control_height, first_stepper + row * 2 + side);
        set_tab(Tab::Gameplay);
        for (int i = 0; i < 3; ++i)
            settings.footer_buttons[i] = hit_button(window, footer[i].x, footer[i].y,
                footer[i].width, footer[i].height, back + i);
        return 0;
    case 2:
        close_resolution_dropdown();
        break;
    case 0x10:
        settings.refresh_display();
        draw_settings();
        return redwinProcDefault(window, message, a, b, c, d);
    case 0x20:
        settings.keyboard_focus = false;
        if (settings.resolution_open)
            move_resolution_pointer(static_cast<int>(a), static_cast<int>(b), (c & 1U) != 0);
        else if (settings.drag_row >= 0 && (c & 1U)) set_slider(static_cast<int>(a));
        break;
    case 3:
        if (!(c & 1U)) {
            settings.drag_row = -1;
            settings.resolution_scroll_drag = false;
        }
        if (settings.resolution_open) scroll_resolution_wheel(static_cast<int>(a), static_cast<int>(b));
        break;
    case 0x29:
        settings.resolution_scroll_drag = false;
        break;
    case 0x28:
        settings.keyboard_focus = false;
        if (settings.resolution_open) {
            click_resolution_popup(static_cast<int>(a), static_cast<int>(b));
            return 0;
        }
        if (settings.tab == Tab::Display && resolution_trigger().contains(static_cast<int>(a), static_cast<int>(b))) {
            open_resolution_dropdown();
            return 0;
        }
        if (a >= slider_x && a < slider_x + slider_width) {
            for (int row = 0; row < settings.row_count(); ++row) {
                if (!slider_for_row(row)) continue;
                const int y = control_top(row);
                if (b >= static_cast<RedwinWord>(y) && b < static_cast<RedwinWord>(y + control_height)) {
                    settings.focus_row = settings.drag_row = row;
                    set_slider(static_cast<int>(a));
                    break;
                }
            }
        }
        return 0;
    case 0x2C:
        if (settings.resolution_open) {
            handle_resolution_key(a, b);
            return 0;
        }
        switch (b) {
        case 0x0F: // Tab
            settings.keyboard_focus = true;
            set_tab(settings.tab == Tab::Gameplay ? Tab::Audio : settings.tab == Tab::Audio ? Tab::Display : Tab::Gameplay);
            return 0;
        case 0xC8: settings.keyboard_focus = true; settings.focus_row = std::max(0, settings.focus_row - 1); return 0;
        case 0xD0: settings.keyboard_focus = true; settings.focus_row = std::min(settings.row_count() - 1, settings.focus_row + 1); return 0;
        case 0xCB: settings.keyboard_focus = true; step_row(settings.focus_row, -1); return 0;
        case 0xCD: settings.keyboard_focus = true; step_row(settings.focus_row, 1); return 0;
        }
        if (settings.tab == Tab::Display && settings.focus_row == resolution_row &&
            (a == ' ' || (a == 13 && settings.keyboard_focus))) {
            open_resolution_dropdown();
        } else if (a == 13) apply_settings();
        else if (a == 27) window->data = 3;
        return 0;
    case 0x2A:
    case 0x31:
        settings.keyboard_focus = false;
        // Tabs and footer buttons receive the press instead of the dialog.
        if ((message & 0xFFFFU) == 0x31 && settings.resolution_open && a < first_stepper)
            close_resolution_dropdown();
        return 0;
    case 0x30:
        switch (a) {
        case back:
            close_resolution_dropdown();
            window->data = 3;
            break;
        case gameplay_tab: set_tab(Tab::Gameplay); break;
        case audio_tab: set_tab(Tab::Audio); break;
        case display_tab: set_tab(Tab::Display); break;
        case defaults:
            close_resolution_dropdown();
            settings.speed = default_game_speed;
            settings.scroll = 20;
            settings.edge_scroll = true;
            settings.mouse_capture = true;
            settings.run_in_background = false;
            settings.effects = default_digital_volume;
            settings.music = default_music_volume;
            settings.brightness = default_brightness;
            settings.display = {};
            settings.display.screen = sdl_video::GetDisplaySettings().screen;
            settings.display_dirty = true;
            settings.geometry_dirty = true;
            settings.status = "Defaults staged - select Apply";
            break;
        case apply: apply_settings(); break;
        default:
            if (a >= first_stepper && a < first_stepper + 2U * settings.row_count())
                step_row(static_cast<int>((a - first_stepper) / 2), (a - first_stepper) % 2 ? 1 : -1);
            break;
        }
        return 0;
    }
    return shellProcDIAL(window, message, a, b, c, d);
}

} // namespace dk
