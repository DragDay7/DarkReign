#include "menus/mm_instant_map_popup.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::mm_instant;
using Result = SoloMapPopupResult;

void require(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

// This records the adapter's UI calls; it does not render a desktop or
// stand in for a production view.
struct RecordingView : SoloMapPopupView {
    bool allow_open{};
    bool visible{};
    std::vector<std::string> rows;
    std::optional<InstantMapMetadata> metadata;
    std::string selected;
    std::optional<InstantMapPreview> preview;
    int closed{};

    bool open(std::span<const InstantMapEntry> entries) override {
        if (!allow_open) return false;
        require(!visible, "reopened modal");
        rows.clear();
        for (const auto& entry : entries) rows.push_back(entry.name);
        visible = true;
        return true;
    }

    void highlight(const std::optional<InstantMapMetadata>& value) override {
        require(visible, "highlight sent to closed modal");
        metadata = value;
    }

    void selection(const InstantMapEntry& map, const std::optional<InstantMapPreview>& value) override {
        require(!visible, "selection not handed back to the lobby");
        selected = map.name;
        preview = value;
    }

    void close() noexcept override {
        visible = false;
        ++closed;
    }

    std::size_t row(const char* name) const {
        const auto match = std::ranges::find(rows, name);
        require(match != rows.end(), "missing stock popup row");
        return static_cast<std::size_t>(match - rows.begin());
    }
};

void check(const std::filesystem::path& root) {
    InstantMapPicker picker;
    require(picker.initialize(root, "dark\\scenario\\MULTI"), "missing stock default");
    RecordingView view;
    {
        SoloMapPopup popup(picker, view);
        require(popup.dispatch(select_map_confirm, 0) == Result::ignored &&
                popup.dispatch(select_map_release) == Result::unavailable &&
                !picker.is_open() && !view.visible && view.selected.empty(),
                "no selection or open result without an active view");
        view.allow_open = true;
        require(popup.dispatch(select_map_release) == Result::opened && view.visible &&
                popup.dispatch(select_map_release) == Result::ignored &&
                popup.dispatch(select_map_highlight, view.rows.size()) == Result::ignored,
                "release opens one modal; invalid rows are ignored");
        require(popup.dispatch(select_map_highlight, view.row("2bah")) == Result::highlighted &&
                view.metadata && view.metadata->players == 2 && view.metadata->width == 100 &&
                view.metadata->tileset_crc == 0x15cb066d && picker.selected_map()->name == "default",
                "highlight presents real MM metadata without committing");
        require(popup.dispatch(select_map_confirm) == Result::closed && view.selected.empty() &&
                picker.selected_map()->name == "default", "confirm without a row cannot commit");
        require(popup.dispatch(select_map_release) == Result::opened &&
                popup.dispatch(select_map_highlight, view.row("Default")) == Result::highlighted &&
                popup.dispatch(select_map_confirm, view.row("2bah")) == Result::selected &&
                view.selected == "2bah" && view.preview && view.preview->available &&
                view.preview->width == 128 && view.preview->pixels.size() == 16384 &&
                view.preview->markers[0].size() == 6 && view.preview->metadata.tileset_crc == 0x15cb066d,
                "confirm dispatch uses actual reported row and hands off decoded preview");
        require(popup.dispatch(select_map_release) == Result::opened &&
                popup.dispatch(select_map_cancel) == Result::closed && view.selected == "2bah" &&
                !view.visible && popup.dispatch(select_map_release) == Result::opened,
                "cancel leaves committed selection intact");
    }
    require(!picker.is_open() && !view.visible && view.closed == 4, "modal teardown on scope exit");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    check(argv[1]);
    std::puts("PASS native solo popup event adapter with stock 2bah and default (recording view)");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
