#pragma once

#include <cstddef>
#include <cstdint>

namespace dk::mm_instant {

struct InstantScenarioPlace {
    std::int32_t x, y;
    std::int32_t marker_x, marker_y;
    std::int32_t credits;
    std::uint16_t group;
    std::uint8_t occupied;
    std::int8_t side;
    std::int32_t relations[9];
};
static_assert(sizeof(InstantScenarioPlace) == 0x3C);
static_assert(offsetof(InstantScenarioPlace, credits) == 0x10);
static_assert(offsetof(InstantScenarioPlace, group) == 0x14);
static_assert(offsetof(InstantScenarioPlace, occupied) == 0x16);

// Mm_Browse and Mm_Load read this record in place. Preserve the unconsumed
// bytes too; later Play and launch read the same backing record.
struct InstantScenarioHeader {
    std::uint16_t available, has_markers;
    std::int32_t width, height;
    std::uint16_t marker_counts[5];
    std::byte reserved0[2];
    std::uint32_t tileset_crc;
    std::int32_t starting_credits;
    std::int16_t players;
    std::int16_t tech_level;
    InstantScenarioPlace places[8];
    std::byte reserved2[0x3C];
};
static_assert(sizeof(InstantScenarioHeader) == 0x240);
static_assert(offsetof(InstantScenarioHeader, marker_counts) == 0x0C);
static_assert(offsetof(InstantScenarioHeader, tileset_crc) == 0x18);
static_assert(offsetof(InstantScenarioHeader, starting_credits) == 0x1C);
static_assert(offsetof(InstantScenarioHeader, players) == 0x20);
static_assert(offsetof(InstantScenarioHeader, tech_level) == 0x22);
static_assert(offsetof(InstantScenarioHeader, places) == 0x24);
inline InstantScenarioHeader selected_scenario{};

void BrowseInstantScenario(InstantScenarioHeader* header, const char* path); // 00524FF0
void LoadInstantScenario(const char* path); // 00525050

// 0053F8D0, reached solo branch. Requires the stock chat label, preview and
// desktop objects/vtables, and the source ApplyInitialChatSlotTypes service
// (the 005485F0 event-0x16 operation including its temporary IObj).
// The caller still owns the popup and the later briefing/announcement tail.
void RefreshInstantScenarioSelection(const char* name);
void RefreshNetworkScenarioPreview(const char* name);
void DisplayNetworkScenarioPreview();

} // namespace dk::mm_instant
