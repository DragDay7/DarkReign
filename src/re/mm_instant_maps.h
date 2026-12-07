#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dk {

struct InstantMapEntry {
    std::string name;
    std::filesystem::path scenario;
    std::filesystem::path preview;
};

struct InstantMapMetadata {
    std::int32_t width;
    std::int32_t height;
    std::int16_t players;
    std::uint16_t water_wells;
    std::uint16_t taelon_mines;
    std::int32_t starting_credits;
};

struct InstantMapPoint {
    std::int32_t x;
    std::int32_t y;
};

struct InstantMapPreview {
    InstantMapMetadata metadata;
    bool available;
    std::int32_t width;
    std::int32_t height;
    std::vector<std::uint8_t> pixels;
    std::array<std::vector<InstantMapPoint>, 5> markers;
};

// The stock browse callback reads only metadata. The chat screen's load
// reads the bitmap and marker lists as well.
std::optional<InstantMapMetadata> read_instant_map_metadata(const std::filesystem::path& path);
std::optional<InstantMapPreview> read_instant_map_preview(const std::filesystem::path& path);

class InstantMapPicker {
public:
    // Pass the resolved scenario/MULTI directory, not the game's working
    // directory. Instant Action disables the Mission directory selector.
    bool initialize(std::filesystem::path multi_directory);
    // Open starts with unpopulated metadata labels. A valid highlight reads
    // the row's metadata without replacing the committed preview.
    bool open();
    bool highlight(std::size_t row);
    // Close the popup and commit the row reported by the list control.
    // A missing preview does not veto an otherwise valid selection.
    bool accept(std::optional<std::size_t> row);
    void cancel() noexcept;

    bool is_open() const noexcept { return open_; }
    const std::vector<InstantMapEntry>& entries() const noexcept { return entries_; }
    std::optional<std::size_t> highlighted_row() const noexcept { return highlighted_row_; }
    const std::optional<InstantMapMetadata>& highlighted_metadata() const noexcept { return highlighted_metadata_; }
    const std::optional<InstantMapEntry>& selected_map() const noexcept { return selected_map_; }
    const std::optional<InstantMapPreview>& selected_preview() const noexcept { return selected_preview_; }

private:
    std::filesystem::path multi_directory_;
    std::vector<InstantMapEntry> entries_;
    std::optional<std::size_t> highlighted_row_;
    std::optional<InstantMapMetadata> highlighted_metadata_;
    std::optional<InstantMapEntry> selected_map_;
    std::optional<InstantMapPreview> selected_preview_;
    bool open_ = false;
};

namespace mm_instant_ui {
struct Object;
struct Mouse;
}

namespace mm_instant {

// Pinned v1.4: callback for ChatCurrentMap (0052E849), list notification
// (00541330), and the TIPopup accept result (005419A0).
inline constexpr int select_map_release = 0x12;
inline constexpr int select_map_highlight = 0x0C;
inline constexpr int select_map_confirm = 0x17;
inline constexpr int select_map_cancel = 0x18;

// TIPopup's listener (005ADFB0), installed at virtual slot 0x1C. The map
// popup registers Confirm in button slot 0 and Cancel in button slot 1.
void InstantMapPopupListen(mm_instant_ui::Object* popup, void*,
                                    mm_instant_ui::Object* button, int event,
                                    mm_instant_ui::Mouse*);

// Call on the local Instant Action startup path, after the button has
// been created and published at 0070F5B8 (00533CE6–00533CEE).
void EnableInstantMapSelector();
void CollectInstantMapRows(); // 00542150, into the active picker list
int HighlightInstantMapRow(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);

// These are the pre-modal and post-modal state portions of 00540130.
// The caller owns the stock TIPopup, list, labels, and desktop lifecycle.
bool BeginInstantMapSelection(int event);
using RefreshInstantScenario = void (*)(const char* scenario);
void ApplyInstantMapSelection(int result, const char* selected_name,
                              RefreshInstantScenario refresh);

} // namespace mm_instant

} // namespace dk
