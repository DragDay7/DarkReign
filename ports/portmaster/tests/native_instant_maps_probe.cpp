#include "menus/mm_instant_maps.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <stdexcept>

namespace {
void require(bool condition, const char* failure) {
    if (!condition) throw std::runtime_error(failure);
}

void check(const std::filesystem::path& root) {
    using dk::InstantMapEntry;
    dk::InstantMapPicker picker;
    require(!picker.initialize(root, "dark/scenario/not-present") && !picker.open(),
            "missing directory must not report a catalog");
    require(picker.initialize(root, "$GAME\\scenario\\MULTI") &&
            picker.selected_map()->name == "default" &&
            picker.selected_preview()->metadata.tileset_crc == 0x6c26f93c,
            "stock solo default is selected directly");
    require(picker.open() && !picker.highlighted_metadata(), "open catalog without selecting a row");
    const auto& entries = picker.entries();
    require(entries.size() == 3 && std::ranges::is_sorted(entries, {}, &InstantMapEntry::name),
            "byte-sorted catalog includes only real MAP/SCN pairs");
    const auto row = [&](const char* name) {
        const auto entry = std::ranges::find(entries, name, &InstantMapEntry::name);
        require(entry != entries.end(), "expected catalog row missing");
        return static_cast<std::size_t>(entry - entries.begin());
    };
    const auto stock = row("2bah");
    require(entries[stock].scenario.filename() == "2bah.scn" && entries[stock].map.filename() == "2bah.map" &&
            entries[stock].preview.filename() == "tactics.mm", "canonical stock identity and asset names");
    require(picker.highlight(stock) && picker.highlighted_metadata()->width == 100 &&
            picker.highlighted_metadata()->height == 100 && picker.highlighted_metadata()->players == 2 &&
            picker.highlighted_metadata()->starting_credits == 15000 &&
            picker.highlighted_metadata()->tileset_crc == 0x15cb066d &&
            picker.selected_map()->name == "default", "stock MM metadata without changing selection");
    require(!picker.accept(std::nullopt) && picker.selected_map()->name == "default", "no row does not commit");
    require(picker.open() && picker.accept(row("2bah")), "commit verified stock scenario");
    const auto& preview = picker.selected_preview();
    require(picker.selected_map()->name == "2bah" && preview && preview->available &&
            preview->width == 128 && preview->height == 128 && preview->pixels.size() == 16384 &&
            preview->pixels.front() == 3 && preview->pixels.back() == 2 &&
            preview->markers[0].size() == 6 && preview->markers[1].size() == 2 &&
            preview->markers[0][0].x == 7 && preview->markers[0][0].y == 117,
            "real 2bah preview bitmap and markers");
    require(picker.open() && !picker.highlight(row("Paironly")) && picker.accept(row("Paironly")) &&
            picker.selected_map()->name == "Paironly" && !picker.selected_preview(),
            "missing MM does not veto otherwise valid MAP/SCN row");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    check(argv[1]);
    std::puts("PASS native solo catalog, stock default and 2bah identity/preview");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
