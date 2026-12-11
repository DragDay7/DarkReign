#include "menus/mm_instant_scenario.h"
#include "menus/mm_instant_chat_state.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "menus/mm_instant_io.h"
#include <cstdio>

#include "core/debug.h"
#include "platform/dk_platform.h"
#include "core/dk_structs.h"
#include "core/error.h"
#include "render/graph.h"
#include "menus/mm_chat.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_layers.h"
#include "menus/mm_instant_match.h"
#include "menus/mm_instant_minimap.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_rules.h"
#include "net/net_session.h"
#include "net/net_slot.h"
#include "core/tactics.h"
#include "core/tlog.h"

#include <algorithm>
#include <bit>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace dk::mm_instant {
namespace {

using Marker = MapResourceMarker;
static_assert(sizeof(Marker) == 8);

InstantScenarioHeader& map_header() noexcept { return selected_scenario; }
inline auto& map_bitmap() noexcept { return ::dk::mm_instant::active_menu.map_bitmap; }
inline auto& map_pixels() noexcept { return ::dk::mm_instant::preview_pixels; }
inline auto& map_markers() noexcept { return ::dk::mm_instant::active_menu.map_markers; }
inline auto& chat_desktop() noexcept { return ::dk::mm_instant::active_menu.desktop; }
inline auto& chat_slots() noexcept { return ::dk::mm_instant::lobby_chat_controls; }
inline auto& map_preview() noexcept { return ::dk::mm_instant::chat_lobby.preview; }
inline auto& map_details_label() noexcept { return ::dk::mm_instant::chat_lobby.map_details; }
inline auto& map_type_label() noexcept { return ::dk::mm_instant::chat_lobby.map_type; }
inline auto& map_type() noexcept { return ::dk::g_lobby_map_type; }
inline auto& random_map() noexcept { return reinterpret_cast<int&>(::dk::g_lobby_random_map); }
inline auto& map_credit_text() noexcept { return ::dk::mm_instant::lobby_credit_text; }
inline const char*& log_source() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }
inline auto& session_rules() noexcept { return ::dk::net_current_session.rules.options; }
inline auto& session_scenario() noexcept { return ::dk::net_current_session.rules.scenario; }
inline auto& session_mission() noexcept { return reinterpret_cast<std::uint8_t&>(::dk::net_current_session.descriptor.flags); }
inline unsigned& string_quantum() noexcept { return ::dk::g_string_allocation_quantum; }


template<class... Args>
void invoke(void* object, std::size_t slot, Args... args) {
    using Method = void (*)(void*, void*, Args...);
    const auto* table = *static_cast<const std::uintptr_t* const*>(object);
    reinterpret_cast<Method>(table[slot / 4])(object, nullptr, args...);
}

std::size_t read_block(TlogFile* file, void* out, std::uint32_t size) {
    return std::fread(out, size, 1, file);
}

void close_file(TlogFile* file) {
    std::fclose(file);
}

int center(int control_extent, int bitmap_extent) {
    return std::bit_cast<int>(static_cast<unsigned>(control_extent) -
                              static_cast<unsigned>(bitmap_extent)) / 2;
}

void refresh_control(void* control) {
    const auto* rect = control ? &static_cast<const Layer*>(control)->rect : nullptr;
    invoke(chat_desktop(), 0x78, rect);
}

// 005A0620: unlike localized mlprintf, retain the destination allocation if
// its current capacity meets the newly computed rounded capacity.
void format_string(String* string, unsigned width, const char* format, ...) {
    auto* scratch = static_cast<char*>(AllocateObject(width + 1U));
    std::va_list args;
    va_start(args, format);
    string->length = static_cast<unsigned>(std::vsprintf(scratch, format, args));
    va_end(args);
    const auto quantum = string_quantum();
    const auto capacity = ((string->length + quantum + 1U) / quantum) * quantum;
    if (string->capacity < capacity) {
        string->capacity = capacity;
        if (string->data) DeleteObject(string->data);
        string->data = static_cast<char*>(AllocateObject(capacity));
    }
    std::memcpy(string->data, scratch, string->length + 1U);
    DeleteObject(scratch);
}

void require_host(int line) {
    if (!IsLocalHost()) Debug_Assert(line, original_data::str_00610B6C, original_data::str_00610A9C);
}

void set_session_map() {
    // 00592DB0, 00592DF0 (including the local 00592A80 path), 00592E80.
    require_host(0x832);
    session_rules() &= ~0x800U;
    require_host(0x83D);
    const auto type = map_type();
    session_rules() = (session_rules() & ~0x1000U) | ((type & 1U) << 12);
    session_mission() = static_cast<std::uint8_t>((session_mission() & ~2U) | (type ? 2U : 0U));
    session_rules() = (session_rules() & ~0x2000U) | (random_map() ? 0x2000U : 0U);
    require_host(0x854);
    CopyScenarioName(session_scenario(), ::dk::scenario_paths.name, sizeof(session_scenario()));
}

} // namespace

void BrowseInstantScenario(InstantScenarioHeader* header, const char* path) {
    auto* file = FOPEN(path, "rb");
    if (!file) Error_ReportAt(original_data::str_00602220, 0x311, 0, "Cannot open file %s", path);
    read_block(file, header, 0x240);
    close_file(file);
}

void LoadInstantScenario(const char* path) {
    auto* file = FOPEN(path, "rb");
    auto& header = map_header();
    if (!file) {
        // An absent preview clears just the availability WORD, not map
        // metadata, the old descriptor, pixels or marker allocations.
        header.available = 0;
        return;
    }
    read_block(file, &header, 0x240);
    int width{}, height{};
    const auto width_read = read_block(file, &width, sizeof(width));
    const auto height_read = read_block(file, &height, sizeof(height));
    // Stock consumes indeterminate dimensions after these short reads.
    // Do not fabricate a bitmap extent for an out-of-domain file.
    if (width_read != 1 || height_read != 1) {
        close_file(file);
        std::abort();
    }
    const auto size = static_cast<std::uint32_t>(width) * static_cast<std::uint32_t>(height);
    auto& pixels = map_pixels();
    if (pixels) {
        DeleteObject(pixels);
        pixels = nullptr;
    }
    pixels = static_cast<std::uint8_t*>(AllocateObject(size));
    auto& bitmap = map_bitmap();
    Graph_BmpCreate(&bitmap, width, height, pixels);
    read_block(file, bitmap.pixels, size);

    auto& markers = map_markers();
    for (auto*& group : markers) {
        if (!group) continue;
        DeleteObject(group);
        group = nullptr;
    }
    if (header.has_markers) {
        for (std::size_t group = 0; group < std::size(markers); ++group) {
            const auto count = header.marker_counts[group];
            if (!count) continue;
            markers[group] = static_cast<Marker*>(AllocateObject(count * sizeof(Marker)));
            for (unsigned i = 0; i < count; ++i) {
                auto& marker = markers[group][i];
                read_block(file, &marker.x, sizeof(marker.x));
                read_block(file, &marker.y, sizeof(marker.y));
            }
        }
    }
    close_file(file);
}

void RefreshNetworkScenarioPreview(const char* name) {
    Tactics_SetScenarioDir(map_type() == 0 ? 2 : 3);
    Tactics_SetScenarioName(name);
    LoadInstantScenario(::dk::scenario_paths.preview);
    DisplayNetworkScenarioPreview();
}

void DisplayNetworkScenarioPreview() {
    auto& bitmap = map_bitmap();
    Bitmap preview{{BitmapVtable(), {0, 0, bitmap.width, bitmap.height}}, {},
                   &bitmap, 0, ::dk::palette_remaps, 0};
    auto* control = map_preview();
    auto& minimap = *static_cast<ChatMinimap*>(control);
    minimap.show_bitmap = false;
    if (map_header().available) {
        invoke(control, 0x3C, static_cast<const Bitmap*>(&preview));
        minimap.center_x = center(minimap.base.rect.coordinates.width, preview.rect.coordinates.width);
        minimap.center_y = center(minimap.base.rect.coordinates.height, preview.rect.coordinates.height);
    }
    DestroyBitmap(&preview, nullptr);

    String type_text{};
    if (map_type() == 0) FormatChatPlayString("ChatGameTypeNormal", &type_text, "Normal");
    else FormatChatPlayString("ChatGameTypeMission", &type_text, "Mission");
    invoke(map_type_label(), 0x40, static_cast<const char*>(type_text.data));
    refresh_control(map_type_label());
    minimap.show_bitmap = false;
    refresh_control(map_preview());

    const auto& header = map_header();
    String details{};
    if (!random_map()) {
        FormatChatPlayString("ChatMapText", &details, "%s %dx%d %dplr", ::dk::scenario_paths.name,
                             header.width, header.height, static_cast<int>(header.players));
    } else if (header.available) {
        FormatChatPlayString("ChatRandomMapText", &details, "RANDOM %dx%d %dplr",
                             header.width, header.height, static_cast<int>(header.players));
    } else {
        FormatChatPlayString("ChatRandomMapTextNoMap", &details, "RANDOM [Unknown]");
    }
    invoke(map_details_label(), 0x40, static_cast<const char*>(details.data));
    refresh_control(map_details_label());
    DestroyString(&details);
    DestroyString(&type_text);
}

namespace {

void reset_network_map_rules() {
    const bool mission = map_type() != 0;
    ::dk::NET_SESSION_current_set_random(1);
    ::dk::NET_SESSION_current_set_visible(0);
    ::dk::NET_SESSION_current_set_techlevel(100);
    if (mission) {
        ::dk::NET_SESSION_current_set_teams(1);
        ::dk::NET_SESSION_current_set_togran(0);
        ::dk::NET_SESSION_current_set_threerigs(0);
    }
    ::dk::NET_SLOT_console_set_team(0);
    ::dk::NET_SLOT_console_set_side(-1);
    ::dk::NET_SLOT_console_set_handicap(0);
    for (int slot = 0; slot < 8; ++slot) {
        ::dk::NET_SLOT_set_team(slot, 0);
        ::dk::NET_SLOT_set_side(slot, -1);
        ::dk::NET_SLOT_set_handicap(slot, 0);
    }
    ::dk::mm_instant::chat_lobby.resource_visibility = 0;
    ::dk::mm_instant::chat_lobby.tech_level = 100;
    ::dk::mm_instant::ChatPlacementInterface(0);
    auto* tech = static_cast<Layer*>(::dk::mm_instant::chat_lobby.tech_menu);
    invoke(tech, mission ? 0x08 : 0x0C);
    DropDownSetSelectionValue(tech, nullptr, 100);
    if (mission) {
        chat_lobby.individual_play = chat_lobby.togran = chat_lobby.three_rigs = 0;
        String label{};
        FormatChatPlayString(original_data::str_00605E58, &label, original_data::str_00605E50);
        auto* team_label = static_cast<Layer*>(::dk::mm_instant::chat_lobby.team_label);
        invoke(team_label, 0x40, static_cast<const char*>(label.data));
        DestroyString(&label);
    }
    for (auto* control : {chat_lobby.alliance_menu, chat_lobby.togran_menu, chat_lobby.three_rigs_menu}) {
        invoke(control, mission ? 0x08 : 0x0C);
        if (mission)
            DropDownSetSelectedIndex(static_cast<Layer*>(control), nullptr, 0);
    }
}

} // namespace

void RefreshInstantScenarioSelection(const char* name) {
    RefreshNetworkScenarioPreview(name);
    const auto& header = map_header();
    format_string(map_credit_text(), 12, "%d", header.starting_credits);
    for (auto* slot : chat_slots()) slot->attempted = 0;
    for (int slot = 0; slot < 8; ++slot) mm_instant_rules::SetSlotStart(slot, -1);
    mm_instant_rules::SetLocalStart(-1);
    if (::dk::g_instant_action == 0) {
        ::dk::NET_SESSION_current_set_minimap(0);
        ::dk::NET_SESSION_current_set_campaign(map_type() != 0);
        ::dk::NET_SESSION_current_set_random_map(random_map());
        ::dk::NET_SESSION_current_set_scenario(name);
        ::dk::NET_SESSION_current_set_credits(header.starting_credits);
        reset_network_map_rules();
        ::dk::NET_SLOT_console_set_havemap(header.available != 0);
        ::dk::NET_SLOT_send_update();
        ::dk::NET_SESSION_send_update();
        return;
    }
    set_session_map();

    // Instant Action takes the Normal path and skips the network-only
    // game type, placement, side and team rewrites.
    log_source() = original_data::str_00605E6C;
    log_line() = 0x12AE;
    tlog(0x1000, "NORMAL");
    for (int slot = 0; slot < 8; ++slot) {
        if (!EmptySlot(slot)) invoke(chat_slots()[slot]->team_menu, 0x0C);
    }
    int slot = 1;
    for (; slot < std::min<int>(header.players, 8); ++slot) chat_slots()[slot]->requested_type = 3;
    for (; slot < 8; ++slot) chat_slots()[slot]->requested_type = 0;
    ApplyInitialChatSlotTypes();
}

} // namespace dk::mm_instant
