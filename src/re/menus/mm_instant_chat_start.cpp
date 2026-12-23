#include "menus/mm_instant_chat_start.h"
#include "menus/mm_instant_chat_state.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#ifdef _WIN32
#include <io.h>
#endif

#include "ui/briefing.h"
#include "core/crc32.h"
#include "core/debug.h"
#include "platform/dk_platform.h"
#include "core/dk_structs.h"
#include "menus/mm_chat.h"
#include "menus/mm_instant_config.h"
#include "menus/mm_instant_desktop_live.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_map_popup.h"
#include "menus/mm_instant_maps.h"
#include "menus/mm_instant_match.h"
#include "menus/mm_instant_minimap.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_rules.h"
#include "menus/mm_instant_scenario.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_scrolltext.h"
#include "net/net.h"
#include "net/net_session.h"
#include "net/net_slot.h"
#include "io/packman.h"
#include "ui/shell.h"
#include "core/tactics.h"
#include "core/tlog.h"
#include "core/utils.h"

#include <array>
#include <cstring>
#include <span>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk::mm_instant {
namespace {

inline auto& chat_slots() noexcept { return ::dk::mm_instant::lobby_chat_controls; }
inline auto& fonts() noexcept { return ::dk::mm_instant::active_menu.fonts; }
inline auto& desktop() noexcept { return ::dk::mm_instant::active_menu.desktop; }
InstantScenarioHeader& map_header() noexcept { return selected_scenario; }
inline auto& map_bitmap() noexcept { return ::dk::mm_instant::active_menu.map_bitmap; }


template<class... Args>
void call_slot(void* object, std::size_t offset, Args... args) {
    using Method = void (*)(void*, void*, Args...);
    reinterpret_cast<Method>((*static_cast<const std::uintptr_t* const*>(object))[offset / 4])(object, nullptr, args...);
}


void set_control_visible(Layer* control, bool visible) {
    auto& flags = control->flags;
    flags = visible ? flags | 0x2000U : flags & ~0x2000U;
}

void refresh(Layer* control) {
    call_slot(desktop(), 0x78, control ? &control->rect : nullptr);
}

void clear_dropdown(Layer* control) {
    while (auto* selected = reinterpret_cast<DropDown*>(control)->selected)
        call_slot(control, 0x54, selected);
}

void localized_row(Layer* control, String& scratch, int* result, int value,
                   const char* key, const char* fallback, bool regular_font) {
    FormatChatPlayString(key, &scratch, fallback);
    auto* row = static_cast<ScrollDropText*>(AllocateObject(scroll_drop_text_size));
    ConstructScrollDropText(row, nullptr, fonts()[regular_font ? 4 : 6], fonts()[regular_font ? 4 : 7],
                            fonts()[regular_font ? 4 : 8], &scratch, result, value, regular_font ? 0 : 1);
    call_slot(control, 0x4C, reinterpret_cast<ScrollItem*>(row));
}

void reset_team_rows(ChatSlot* slot) {
    auto* team = slot->team_menu;
    clear_dropdown(team);
    String scratch{};
    localized_row(team, scratch, &slot->team, 0,
                  original_data::str_00606FD4, original_data::str_00606FCC, true);
    for (unsigned i = 1; i <= 8; ++i) {
        const auto* fallback = original_data::lobby_team_names[i - 1].data();
        localized_row(team, scratch, &slot->team, static_cast<int>(i), fallback + 8, fallback, true);
    }
    DestroyString(&scratch);
}

// 005A2310 and the 005A2400 selection notifications used by the chat menus.
void update_menu_position(Layer* menu) {
    auto& state = *reinterpret_cast<ChatPositionMenu*>(menu);
    auto* result = state.position;
    if (!result) return;
    const auto* active = state.active;
    int position = 0;
    for (auto* child = menu->child; child; child = child->next, ++position) {
        if (child == active) {
            *result = position;
            return;
        }
    }
    *result = -1;
}

void select_menu_item(Layer* menu, Layer* item) {
    DesktopMouseState mouse{};
    const auto& construction = LiveDesktopConstructionServices();
    mouse.table = construction.list_table;
    mouse.press_point_table = construction.list_base_table;
    auto& active = reinterpret_cast<ChatPositionMenu*>(menu)->active;
    if (active) call_slot(active, 0x18, 1, reinterpret_cast<mm_instant_ui::Mouse*>(&mouse), nullptr);
    active = item;
    if (active) call_slot(active, 0x18, 2, reinterpret_cast<mm_instant_ui::Mouse*>(&mouse), nullptr);
    update_menu_position(menu);
}

void reset_slot_controls(ChatSlot* slot, int index) {
    auto* drop = slot->type_menu;
    slot->player = nullptr;
    String scratch{};
    struct Choice { const char* fallback; const char* key; int value; };
    constexpr Choice choices[]{
        {original_data::str_006037A4, original_data::str_006037B0, 0},
        {original_data::str_006037C8, original_data::str_006037D4, 2},
        {original_data::str_006037EC, original_data::str_006037F8, 3},
        {original_data::str_00603810, original_data::str_0060381C, 4},
    };
    for (const auto& choice : choices)
        localized_row(drop, scratch, &slot->requested_type, choice.value, choice.key, choice.fallback, true);
    call_slot(drop, 0x44, 0);
    call_slot(drop, NET_SESSION_console_ishost() && LocalSlot() != index ? 0x0C : 0x08);
    for (auto* menu : {slot->side_menu, slot->team_menu, slot->handicap_menu})
        call_slot(menu, 0x08);
    set_control_visible(slot->team_menu, true);
    auto* colors = slot->alliance_menu;
    select_menu_item(colors, slot->alliance_buttons[1]);
    set_control_visible(colors, false);
    reset_team_rows(slot);
    slot->requested_type = slot->side = slot->team = slot->cached_latency = slot->handicap = slot->attempted = 0;
    slot->alliance = 1;
    slot->handicap_limit = 100;
    for (auto* menu : {slot->type_menu, slot->side_menu, slot->team_menu, slot->handicap_menu})
        call_slot(menu, 0x44, 0);
    ::dk::g_trace_file = original_data::str_00603834;
    ::dk::g_trace_line = 0x6CE;
    tlog(0x1000, original_data::str_00603864);
    if (::dk::g_instant_action) {
        slot->team = index + 1;
        call_slot(slot->team_menu, 0x0C);
        set_control_visible(slot->handicap_menu, false);
    }
    call_slot(slot->team_menu, 0x44, slot->team);
    slot->flags = (slot->flags & 0xF8U) | 0x40U;
    slot->side_and_start = 0xFFU;
    slot->team_bits &= 0xE0U;
    slot->colour = (slot->colour & 0xF8U) | 8U;
    slot->handicap_bits &= 0xC0U;
    for (auto& relation : slot->relations) relation = 2;
    DestroyString(&scratch);
}

bool update_bits(std::uint8_t& value, unsigned mask, unsigned bits) {
    const auto updated = static_cast<std::uint8_t>((value & ~mask) | (bits & mask));
    if (updated == value) return false;
    value = updated;
    return true;
}

struct TerrainNode {
    const std::uintptr_t* vtable;
    TerrainNode* next;
    TerrainNode* previous;
    std::uint32_t id;
};
struct TerrainList {
    TerrainNode* head;
    TerrainNode* tail;
    int count;
};
TerrainList chat_terrain_list{};

TerrainNode* delete_terrain(TerrainNode* entry, void*, unsigned flags) {
    if (flags & 1U) DeleteObject(entry);
    return entry;
}

void set_player_font(ScrollItem* row, unsigned colour) {
    call_slot(row, 0x20, fonts()[colour == 8 ? 4 : 5]);
    reinterpret_cast<ScrollText*>(row)->remap = {::dk::palette_remaps, colour << 8};
}

void rebuild_slot_type(ChatSlot* slot, int index, int type) {
    auto* drop = slot->type_menu;
    clear_dropdown(drop);
    slot->attempted = 0;
    slot->player = nullptr;
    slot->requested_type = type;
    String scratch{};
    if (type == 1) {
        set_control_visible(slot->right, true);
        if (IsLocalHost())
            call_slot(slot->handicap_menu, ::dk::mm_instant::chat_lobby.handicaps ? 0x0C : 0x08);
        FormatChatPlayString(original_data::str_006047E8, &scratch, original_data::str_006047E0);
        auto* row = ConstructChatPlayerRow(AllocateObject(chat_player_row_size), &scratch, &slot->requested_type,
                                           &slot->cached_latency, 1, index);
        slot->player = row;
        call_slot(drop, 0x4C, row);
        String assigned{};
        AssignString(&reinterpret_cast<ScrollText*>(row)->text, nullptr, &assigned, SlotName(index));
        DestroyString(&assigned);
        set_player_font(row, slot->colour & 0x0FU);
        call_slot(drop, IsLocalHost() && index != LocalSlot() ? 0x0C : 0x08);
        call_slot(drop, 0x44, 0);
        if (!::dk::g_instant_action) {
            const bool can_edit = index == LocalSlot() || IsLocalHost();
            const bool mission = ::dk::g_lobby_map_type != 0;
            call_slot(slot->team_menu, can_edit && !chat_lobby.individual_play ? 0x0C : 0x08);
            call_slot(slot->side_menu, can_edit && (!mission || chat_lobby.three_rigs) ? 0x0C : 0x08);
            const auto team = net_slots[index].team_bits & 0x1FU;
            update_bits(slot->team_bits, 0x1FU, team);
            slot->team = (static_cast<int>(team) ^ 16) - 16;
            call_slot(slot->team_menu, 0x44, slot->team);
        }
    } else {
        constexpr std::array values{0, 2, 3, 4};
        for (unsigned i = 0; i < values.size(); ++i) {
            const auto* fallback = type == 0 ? original_data::lobby_open_slot_choices[i].data()
                : original_data::lobby_occupied_slot_choices[4 * (type - 2) + i].data();
            localized_row(drop, scratch, &slot->requested_type, values[i], fallback + 12U, fallback, true);
        }
        const int selection = type ? type - 1 : 0;
        call_slot(drop, 0x44, selection);
        if (!type) {
            for (auto* control : {slot->right, slot->ready_icon, slot->missing_map_icon}) set_control_visible(control, false);
            call_slot(drop, IsLocalHost() ? 0x0C : 0x08);
            for (auto* menu : {slot->side_menu, slot->team_menu, slot->handicap_menu}) call_slot(menu, 0x08);
        } else {
            auto* current = reinterpret_cast<DropDown*>(drop)->selected;
            slot->player = current;
            if (current) call_slot(current, 0x20, fonts()[4]);
            set_control_visible(slot->right, true);
            call_slot(drop, IsLocalHost() ? 0x0C : 0x08);
            call_slot(slot->team_menu, IsLocalHost() && !::dk::mm_instant::chat_lobby.individual_play ? 0x0C : 0x08);
            call_slot(slot->side_menu, IsLocalHost() && ::dk::mm_instant::chat_lobby.three_rigs ? 0x0C : 0x08);
        }
    }
    const bool individual = ::dk::mm_instant::chat_lobby.individual_play != 0;
    set_control_visible(slot->alliance_menu, individual && type != 0 && index != LocalSlot());
    set_control_visible(slot->team_menu, !individual);
    if (individual) call_slot(slot->team_menu, 0x08);
    DestroyString(&scratch);
}

} // namespace

void PopulateNetworkChatStartup(ChatStartupStrings& strings) {
    for (auto* slot : chat_slots()) {
        slot->requested_type = 0;
        for (auto* control : {slot->right, slot->ready_icon, slot->missing_map_icon})
            set_control_visible(control, false);
        refresh(slot->right);
        clear_dropdown(slot->type_menu);
    }
    PopulateChatStartupControls(strings);
    if (::dk::g_instant_action) {
        int slot = 1;
        for (; slot < 8 && slot < map_header().players; ++slot)
            chat_slots()[slot]->requested_type = 3;
        for (; slot < 8; ++slot)
            chat_slots()[slot]->requested_type = 0;
        ApplyInitialChatSlotTypes();
    }
}

void SelectChatManagedSlot(int slot) {
    auto* menu = static_cast<Layer*>(chat_lobby.map_menu);
    auto* button = chat_slots()[slot < 0 ? 0 : slot]->start_button;
    select_menu_item(menu, reinterpret_cast<Layer*>(button));
}

void PopulateChatStartupControls(ChatStartupStrings& strings) {
    const bool solo = ::dk::g_instant_action != 0;
    const bool host = IsLocalHost() != 0;
    for (int i = 0; i < 8; ++i) reset_slot_controls(chat_slots()[i], i);
    auto* details = ::dk::mm_instant::chat_lobby.description;
    call_slot(details, 0x60);
    ::dk::mm_instant::chat_lobby.refresh_description = 1;
    brf_clearcustomrules();
    for (auto* option : {&chat_lobby.recipient, &chat_lobby.resource_visibility, &chat_lobby.togran,
                          &chat_lobby.handicaps, &chat_lobby.individual_play, &chat_lobby.fog})
        *option = 0;
    g_manual_starts = 0;
    g_lobby_map_type = g_lobby_browse_type = g_lobby_random_map = 0;
    ::dk::mm_instant::chat_lobby.giving = ::dk::mm_instant::chat_lobby.three_rigs = 1;
    ::dk::mm_instant::chat_lobby.tech_level = 100;
    ::dk::mm_instant::chat_lobby.capacity = 8;
    FormatInterfaceString(*::dk::mm_instant::lobby_session_name, 50, original_data::str_0060387C,
                          solo ? ::dk::net_current_session.descriptor.name : NET_SESSION_current_get_name());
    const int console = LocalSlot();
    SelectChatManagedSlot(console);
    for (auto* control : {chat_lobby.fog_menu, chat_lobby.resource_visibility_menu, chat_lobby.manual_starts_menu})
        call_slot(control, 0x44, 0);
    call_slot(static_cast<Layer*>(::dk::mm_instant::chat_lobby.three_rigs_menu), 0x44, 1);
    call_slot(static_cast<Layer*>(::dk::mm_instant::chat_lobby.tech_menu), 0x74, 100);
    for (unsigned i = 0; i < 8; ++i) {
        lobby_player_colors[10 + i] = 1;
        set_control_visible(static_cast<Layer*>(chat_lobby.color_buttons[i]), true);
    }
    chat_lobby.displayed_local_slot = !solo && !host ? -1 : console;
    String assigned{};
    if (console >= 0) {
        auto* human = chat_slots()[console];
        set_control_visible(human->right, true);
        human->requested_type = 1;
        call_slot(human->team_menu, 0x0C);
        call_slot(human->side_menu, 0x0C);
        auto* type = human->type_menu;
        clear_dropdown(type);
        FormatChatPlayString(original_data::str_006038A4, &strings.text, original_data::str_0060389C);
        auto* player = ConstructChatPlayerRow(AllocateObject(chat_player_row_size), &strings.text,
            &human->requested_type, nullptr, 1, console);
        human->player = player;
        call_slot(type, 0x4C, player);
        AssignString(&reinterpret_cast<ScrollText*>(player)->text, nullptr, &assigned, NET_SESSION_console_get_name());
        DestroyString(&assigned);
    }
    AssignString(::dk::mm_instant::lobby_chat_input, nullptr, &assigned, original_data::str_006039E8);
    DestroyString(&assigned);
    Tactics_SetScenarioDir(2);
    Tactics_SetScenarioName(original_data::str_006039EC);
    LoadInstantScenario(::dk::scenario_paths.preview);
    if (solo && !map_header().available) Debug_Assert(0x774, original_data::str_00603A08, original_data::str_006039F4);
    auto* preview = static_cast<ChatMinimap*>(chat_lobby.preview);
    preview->markers = 0;
    preview->show_bitmap = false;
    const Bitmap art{{BitmapVtable(), {0, 0, map_bitmap().width, map_bitmap().height}}, {},
                     &map_bitmap(), 0, ::dk::palette_remaps, 0};
    call_slot(&preview->base, 0x3C, &art);
    preview->center_x = (preview->base.rect.coordinates.width - art.rect.coordinates.width) / 2;
    preview->center_y = (preview->base.rect.coordinates.height - art.rect.coordinates.height) / 2;
    FormatInterfaceString(*::dk::mm_instant::lobby_credit_text, 12, original_data::str_00603A38, map_header().starting_credits);
    UpdateMapPickerBriefing();
    call_slot(details, 0x64, 0);
    FormatChatPlayString(original_data::str_00603A4C, &strings.description, original_data::str_00603A3C, ::dk::scenario_paths.name,
                         map_header().width, map_header().height, static_cast<int>(map_header().players));
    call_slot(static_cast<Layer*>(::dk::mm_instant::chat_lobby.map_details), 0x40, static_cast<const char*>(strings.description.data));
    refresh(&preview->base);
    FormatChatPlayString(original_data::str_00603A60, &strings.description, original_data::str_00603A58);
    auto* mode = static_cast<Layer*>(::dk::mm_instant::chat_lobby.map_type);
    call_slot(mode, 0x40, static_cast<const char*>(strings.description.data));
    refresh(mode);
    for (auto* control : {chat_lobby.starting_credits, chat_lobby.fog_menu, chat_lobby.select_map_button,
                          chat_lobby.random_map_button, chat_lobby.three_rigs_menu, chat_lobby.manual_starts_menu,
                          chat_lobby.resource_visibility_menu, chat_lobby.show_map_button, chat_lobby.tech_menu}) {
        if (control) call_slot(control, host ? 0x0C : 0x08);
    }
    if (!solo) {
        for (auto* control : {chat_lobby.session_name, chat_lobby.giving_menu, chat_lobby.togran_menu,
                              chat_lobby.handicap_menu, chat_lobby.alliance_menu, chat_lobby.capacity_menu})
            call_slot(control, host ? 0x0C : 0x08);
        set_control_visible(static_cast<Layer*>(::dk::mm_instant::chat_lobby.kick_button), host);
        auto* transcript = ::dk::mm_instant::lobby_transcript;
        set_control_visible(transcript, true);
        ScrollBoxClear(transcript, nullptr);
        auto* destination = static_cast<Layer*>(::dk::mm_instant::chat_lobby.recipient_menu);
        clear_dropdown(destination);
        constexpr std::array<std::array<const char*, 2>, 6> destinations{{
            {original_data::str_00603924, original_data::str_0060392C},
            {original_data::str_0060394C, original_data::str_00603954},
            {original_data::str_00603974, original_data::str_0060397C},
            {original_data::str_0060399C, original_data::str_006039A4},
            {original_data::str_006039C4, original_data::str_006039CC},
            {original_data::str_00603A74, original_data::str_00603A80},
        }};
        for (int index = 0; index < (host ? 6 : 5); ++index) {
            const auto& row = destinations[index];
            localized_row(destination, strings.text, &::dk::mm_instant::chat_lobby.recipient, index, row[1], row[0], false);
        }
        DropDownSetSelectedIndex(destination, nullptr, 0);
        call_slot(static_cast<Layer*>(::dk::mm_instant::chat_lobby.togran_menu), 0x44, 0);
        DropDownSetSelectionValue(static_cast<Layer*>(::dk::mm_instant::chat_lobby.giving_menu), nullptr, 1);
        call_slot(static_cast<Layer*>(::dk::mm_instant::chat_lobby.handicap_menu), 0x44, 0);
        DropDownSetSelectionValue(static_cast<Layer*>(::dk::mm_instant::chat_lobby.capacity_menu), nullptr, 8);
    }
    if (!solo && host) {
        NET_SESSION_current_set_giving(1);
        NET_SESSION_current_set_togran(0);
        NET_SESSION_current_set_handicaps(0);
        NET_SESSION_current_set_teams(1);
        NET_SESSION_current_set_fog(1);
        NET_SESSION_current_set_black(1);
        NET_SESSION_current_set_threerigs(1);
        NET_SESSION_current_set_random(1);
        NET_SESSION_current_set_visible(0);
        NET_SESSION_current_set_minimap(0);
        NET_SESSION_current_set_campaign(0);
        NET_SESSION_current_set_random_map(0);
        NET_SESSION_current_set_scenario(original_data::str_006039EC);
        NET_SESSION_current_set_credits(map_header().starting_credits);
        NET_SESSION_current_set_techlevel(100);
        NET_SLOT_console_set_havemap(map_header().available != 0);
        NET_SLOT_send_update();
        NET_SESSION_send_update();
    }
}

bool ChatHasTileset(std::uint32_t id) {
    for (auto* entry = chat_terrain_list.head; entry; entry = entry->next) {
        if (entry->id == id)
            return true;
    }
    return false;
}

void RefreshGuestChatControls() {
    const bool alliances = ::dk::mm_instant::chat_lobby.individual_play != 0;
    const bool mission = reinterpret_cast<int&>(::dk::g_lobby_map_type) != 0;
    const int local = LocalSlot();
    String title{};
    FormatChatPlayString(alliances ? original_data::str_00607400 : original_data::str_006073E0, &title,
                         alliances ? original_data::str_006073F4 : original_data::str_006073D8);
    call_slot(static_cast<Layer*>(::dk::mm_instant::chat_lobby.team_label), 0x40, static_cast<const char*>(title.data));
    DestroyString(&title);
    for (int index = 0; index < 8; ++index) {
        auto* slot = chat_slots()[index];
        auto* team = slot->team_menu;
        auto* side = slot->side_menu;
        auto* relation = slot->alliance_menu;
        set_control_visible(team, !alliances);
        set_control_visible(relation, alliances && local >= 0 && index != local && !EmptySlot(index));
        const bool can_edit = index == local || (IsLocalHost() && !EmptySlot(index));
        call_slot(team, can_edit && !alliances ? 0x0C : 0x08);
        call_slot(side, can_edit && (!mission || ::dk::mm_instant::chat_lobby.three_rigs) ? 0x0C : 0x08);
    }
}

void RefreshLocalChatSlots() {
    const auto console = LocalSlot();
    const bool initial_guest = !IsLocalHost() && console >= 0 && chat_lobby.displayed_local_slot != console;
    ::dk::mm_instant::chat_lobby.displayed_local_slot = console;
    for (int index = 0; index < 8; ++index) {
        auto* slot = chat_slots()[index];
        const int type = SlotType(index);
        bool dirty = update_bits(slot->flags, 7, static_cast<unsigned>(type));
        const bool rebuilt = dirty || initial_guest;
        if (rebuilt) {
            if (type == 1 && !::dk::g_instant_action && IsLocalHost())
                SendChatRules(index);
            rebuild_slot_type(slot, index, type);
        }
        const auto flags = net_slots[index].flags;
        if (type == 1) {
            if (!::dk::g_instant_action && IsLocalHost()) {
                // Map and three-rig changes can update the dropdown without rebuilding the row.
                const bool can_edit_side = ::dk::g_lobby_map_type == 0 || chat_lobby.three_rigs;
                call_slot(slot->side_menu, can_edit_side ? 0x0C : 0x08);
            }
            if (auto* player = slot->player) {
                auto& label = reinterpret_cast<ScrollText*>(player)->text;
                const char* name = SlotName(index);
                if (!label.data || std::strcmp(label.data, name) != 0) {
                    String assigned{};
                    AssignString(&label, nullptr, &assigned, name);
                    DestroyString(&assigned);
                    dirty = true;
                }
            }
            dirty |= update_bits(slot->flags, 0x08U, flags);
            auto* ready = slot->ready_icon;
            auto* missing_map = slot->missing_map_icon;
            const bool is_ready = (flags & 0x08U) != 0;
            const bool lacks_map = (flags & 0x40U) == 0;
            if (!::dk::g_instant_action) {
                const int latency = NET_SLOT_get_ping(index);
                auto& cached_latency = slot->cached_latency;
                if (cached_latency != latency) {
                    cached_latency = latency;
                    dirty = true;
                }
            }
            dirty |= ((ready->flags & 0x2000U) != 0) != is_ready;
            dirty |= ((missing_map->flags & 0x2000U) != 0) != lacks_map;
            set_control_visible(ready, is_ready);
            set_control_visible(missing_map, lacks_map);
        } else {
            set_control_visible(slot->ready_icon, false);
            set_control_visible(slot->missing_map_icon, false);
        }
        const auto colour = net_slots[index].color_bits & 0x0FU;
        if (update_bits(slot->colour, 0x0FU, colour) || rebuilt) {
            if (type && slot->player) set_player_font(slot->player, colour);
            refresh(static_cast<Layer*>(::dk::mm_instant::chat_lobby.preview));
            dirty = true;
        }
        const auto side_and_start = net_slots[index].side_start_bits;
        if (update_bits(slot->side_and_start, 0xF0U, side_and_start)) refresh(static_cast<Layer*>(::dk::mm_instant::chat_lobby.preview));
        if (update_bits(slot->side_and_start, 0x0FU, side_and_start) || rebuilt) {
            constexpr std::array sides{1, 2, 0, 3, 4, 5};
            const auto side = side_and_start & 0x0FU;
            slot->side = side < sides.size() ? sides[side] : 0;
            call_slot(slot->side_menu, 0x74, slot->side);
            dirty = true;
        }
        const auto team = net_slots[index].team_bits & 0x1FU;
        if (update_bits(slot->team_bits, 0x1FU, team) || rebuilt) {
            slot->team = (static_cast<int>(team) ^ 16) - 16;
            call_slot(slot->team_menu, 0x44, slot->team);
            dirty = true;
        }
        if (console >= 0) {
            const auto relation = net_slots[console].relations[index];
            auto& current = chat_slots()[console]->relations[index];
            if (current != relation || initial_guest) {
                current = relation;
                select_menu_item(slot->alliance_menu, slot->alliance_buttons[relation == 4 ? 2 : relation == 1 ? 0 : 1]);
                dirty = true;
            }
        }
        const auto handicap = net_slots[index].handicap_bits & 0x3FU;
        if (update_bits(slot->handicap_bits, 0x3FU, handicap) || rebuilt) {
            slot->handicap = static_cast<int>(handicap);
            call_slot(slot->handicap_menu, 0x44, slot->handicap);
            dirty = true;
        }
        if (dirty) {
            refresh(slot->left);
            refresh(slot->right);
        }
    }
    for (unsigned colour = 0; colour < 8; ++colour) {
        bool taken = false;
        for (int index = 0; index < 8; ++index)
            if (!EmptySlot(index) && (net_slots[index].color_bits & 0x0FU) == colour) taken = true;
        auto& visible = lobby_player_colors[10 + colour];
        if (visible != !taken) {
            visible = !taken;
            auto* control = static_cast<Layer*>(chat_lobby.color_buttons[colour]);
            set_control_visible(control, !taken);
            refresh(control);
        }
    }
}

int CancelInstantAction(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12) return 0;
    auto* active = desktop();
    const bool instant_action = ::dk::g_instant_action != 0;
    if (!instant_action) {
        ::dk::g_chat_ended = 1;
        ChatStop();
    } else {
        active->poll = nullptr;
        call_slot(active, 0x90, static_cast<void*>(nullptr));
        ::dk::NET_SESSION_instant_action_done();
    }
    shellNextMainMenu();
    ExitMenuFrom(::dk::mm_instant::chat_lobby.page);
    return 0;
}

int UpdateChatSlotAlliance(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x0C || LocalSlot() < 0) return 0;
    constexpr std::array relations{1, 2, 4};
    bool changed = false;
    for (int index = 0; index < 8; ++index) {
        const auto relation = static_cast<unsigned>(chat_slots()[index]->alliance);
        if (relation < relations.size() &&
            (net_local_slot.relations[index] != relations[relation] ||
             net_slots[LocalSlot()].relations[index] != relations[relation])) {
            mm_instant_rules::SetLocalRelation(index, relations[relation]);
            changed = true;
        }
    }
    if (changed) mm_instant_rules::PublishLocalSlot();
    return 0;
}

void ChatResetTeamRows(int slot) {
    reset_team_rows(chat_slots()[slot]);
}

namespace {

struct SideRow {
    const char* fallback;
    const char* key;
    int value;
};

void populate_side_rows(ChatSlot* slot, std::span<const SideRow> rows) {
    auto* drop = slot->side_menu;
    clear_dropdown(drop);
    String scratch{};
    for (const auto& row : rows)
        localized_row(drop, scratch, &slot->side, row.value, row.key, row.fallback, true);
    DestroyString(&scratch);
}

} // namespace

bool RefreshGuestChatTogranAndHandicap(bool initial) {
    // MM_chat_poll 00535AF2–005361F6 applies these rules before the slot pass.
    constexpr SideRow ordinary[] {
        {original_data::str_0060433C, original_data::str_00604344, 0}, {original_data::str_0060435C, original_data::str_0060436C, 1},
        {original_data::str_00604388, original_data::str_00604394, 2}, {original_data::str_006043AC, original_data::str_006043B4, 4},
        {original_data::str_006043CC, original_data::str_006043D8, 5}
    };
    constexpr SideRow expanded[] {
        {original_data::str_00604264, original_data::str_0060426C, 0}, {original_data::str_00604284, original_data::str_00604294, 1},
        {original_data::str_006042B0, original_data::str_006042BC, 2}, {original_data::str_006042D4, original_data::str_006042DC, 3},
        {original_data::str_006042F4, original_data::str_006042FC, 4}, {original_data::str_00604314, original_data::str_00604320, 5}
    };
    const auto sync_rule = [initial](int value, int& current, void* control) {
        if (!initial && current == value)
            return false;
        current = value;
        auto* drop = static_cast<Layer*>(control);
        call_slot(drop, 0x44, value);
        refresh(drop);
        return true;
    };

    const int togran = NET_SESSION_current_get_togran();
    const bool togran_changed = sync_rule(togran, chat_lobby.togran, chat_lobby.togran_menu);
    if (togran_changed) {
        const auto rows = togran ? std::span<const SideRow>{expanded} : std::span<const SideRow>{ordinary};
        for (auto* slot : chat_slots()) {
            populate_side_rows(slot, rows);
            DropDownSetSelectionValue(slot->side_menu, nullptr, slot->side);
        }
    }
    // The guest only selects the session rule. The slot pass applies received handicap values.
    const bool handicap_changed = sync_rule(NET_SESSION_current_get_handicaps(), chat_lobby.handicaps,
                                            chat_lobby.handicap_menu);
    return togran_changed || handicap_changed;
}

int ChatTogranChanged(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x16)
        return 0;
    constexpr SideRow ordinary[] {
        {original_data::str_00607320, original_data::str_00607328, 0}, {original_data::str_00607340, original_data::str_00607350, 1},
        {original_data::str_0060736C, original_data::str_00607378, 2}, {original_data::str_00607390, original_data::str_00607398, 4},
        {original_data::str_006073B0, original_data::str_006073BC, 5}
    };
    constexpr SideRow expanded[] {
        {original_data::str_00607248, original_data::str_00607250, 0}, {original_data::str_00607268, original_data::str_00607278, 1},
        {original_data::str_00607294, original_data::str_006072A0, 2}, {original_data::str_006072B8, original_data::str_006072C0, 3},
        {original_data::str_006072D8, original_data::str_006072E0, 4}, {original_data::str_006072F8, original_data::str_00607304, 5}
    };
    const int chosen = ::dk::mm_instant::chat_lobby.togran;
    if (chosen != NET_SESSION_current_get_togran()) {
        NET_SESSION_current_set_togran(chosen);
        for (int i = 0; i < 8; ++i)
            mm_instant_rules::SetSlotSide(i, -1);
        const auto rows = chosen ? std::span<const SideRow>{expanded} : std::span<const SideRow>{ordinary};
        for (auto* slot : chat_slots()) {
            populate_side_rows(slot, rows);
            auto* drop = slot->side_menu;
            call_slot(drop, 0x44, 0);
            refresh(drop);
        }
    }
    mm_instant_rules::AnnounceRules();
    return 0;
}

namespace {

void chat_placement_interface(int manual, bool creator_event) {
    const int selection = manual != 0;
    ::dk::g_manual_starts = selection;
    auto* placement = static_cast<Layer*>(::dk::mm_instant::chat_lobby.manual_starts_menu);
    if (!creator_event)
        call_slot(placement, 0x44, selection);
    auto* preview = static_cast<Layer*>(::dk::mm_instant::chat_lobby.preview);
    auto* locations = static_cast<Layer*>(::dk::mm_instant::chat_lobby.resource_visibility_menu);
    if (creator_event)
        ::dk::mm_instant::chat_lobby.resource_visibility = selection;
    reinterpret_cast<ChatMinimap*>(preview)->markers = creator_event ? selection : 0;
    clear_dropdown(locations);
    String scratch{};
    constexpr SideRow random_rows[] {
        {original_data::str_00607200, original_data::str_0060720C, 0}, {original_data::str_00607224, original_data::str_00607230, 3}
    };
    constexpr SideRow manual_rows[] {
        {original_data::str_00607184, original_data::str_00607194, 1}, {original_data::str_006071B4, original_data::str_006071C0, 2},
        {original_data::str_006071DC, original_data::str_006071E8, 3}
    };
    constexpr SideRow creator_random_rows[] {
        {original_data::str_00607410, original_data::str_0060741C, 0}, {original_data::str_00607434, original_data::str_00607440, 3}
    };
    constexpr SideRow creator_manual_rows[] {
        {original_data::str_00607458, original_data::str_00607468, 1}, {original_data::str_00607488, original_data::str_00607494, 2},
        {original_data::str_006074B0, original_data::str_006074BC, 3}
    };
    const auto* rows = selection ? (creator_event ? creator_manual_rows : manual_rows)
        : (creator_event ? creator_random_rows : random_rows);
    for (int index = 0; index < 2 + selection; ++index) {
        const auto& row = rows[index];
        localized_row(locations, scratch, &::dk::mm_instant::chat_lobby.resource_visibility, row.value, row.key, row.fallback, false);
    }
    if (creator_event || !selection)
        call_slot(locations, 0x44, 0);
    DestroyString(&scratch);
    refresh(placement);
    refresh(locations);
    refresh(preview);
}

} // namespace

void ChatPlacementInterface(int manual) {
    chat_placement_interface(manual, false);
}

int ChatPlacementChanged(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x16 && NET_SESSION_console_ishost()) {
        const int manual = ::dk::g_manual_starts;
        chat_placement_interface(manual, true);
        NET_SESSION_current_set_random(!manual);
        NET_SESSION_current_set_visible(::dk::mm_instant::chat_lobby.resource_visibility);
        mm_instant_rules::AnnounceRules();
    }
    return 0;
}

int ChatAlliancesChanged(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    const int individual = ::dk::mm_instant::chat_lobby.individual_play;
    if (event != 0x16 || NET_SESSION_current_get_teams() != individual)
        return 0;
    NET_SESSION_current_set_teams(!individual);
    String title{};
    FormatChatPlayString(individual ? original_data::str_00607400 : original_data::str_006073E0, &title,
                         individual ? original_data::str_006073F4 : original_data::str_006073D8);
    auto* label = static_cast<Layer*>(::dk::mm_instant::chat_lobby.team_label);
    call_slot(label, 0x40, static_cast<const char*>(title.data));
    refresh(label);
    for (int i = 0; i < 8; ++i) {
        auto* slot = chat_slots()[i];
        auto* team = slot->team_menu;
        auto* alliance = slot->alliance_menu;
        set_control_visible(team, !individual);
        if (individual) {
            call_slot(team, 0x08);
            if (i != LocalSlot() && !EmptySlot(i))
                set_control_visible(alliance, true);
        } else {
            set_control_visible(alliance, false);
            if (ChatSlotCreator(i) || (!::dk::g_instant_action && IsLocalHost() && HumanSlot(i)))
                call_slot(team, 0x0C);
            call_slot(team, 0x44, 0);
        }
        mm_instant_rules::SetSlotTeam(i, 0);
        refresh(team);
    }
    mm_instant_rules::AnnounceRules();
    DestroyString(&title);
    return 0;
}

int UpdateChatSlotHandicap(mm_instant_ui::Object* control, int event, mm_instant_ui::Mouse*) {
    if (event != 0x16 || !IsLocalHost() || LocalSlot() < 0) return 0;
    using namespace mm_instant_rules;
    bool changed = false;
    for (int index = 0; index < 8; ++index) {
        const auto* row = chat_slots()[index];
        if (EmptySlot(index) || (control && control != reinterpret_cast<mm_instant_ui::Object*>(row->handicap_menu)))
            continue;
        if (row->handicap == (net_slots[index].handicap_bits & 0x3F) &&
            (index != LocalSlot() || row->handicap == (net_local_slot.handicap_bits & 0x3F))) continue;
        SetSlotHandicap(index, row->handicap);
        changed = true;
    }
    if (changed) AnnounceRules();
    return 0;
}

int UpdateChatSlotTeam(mm_instant_ui::Object* control, int event, mm_instant_ui::Mouse*) {
    if (event != 0x16 || LocalSlot() < 0) return 0;
    using namespace mm_instant_rules;
    const auto decode_team = [](unsigned packed) { return (static_cast<int>(packed & 0x1FU) ^ 16) - 16; };
    const auto campaign = (::dk::net_current_session.rules.options & 0x1000U) != 0;
    const auto chosen = chat_slots()[LocalSlot()]->team;
    const bool local_changed = (!control || control == reinterpret_cast<mm_instant_ui::Object*>(chat_slots()[LocalSlot()]->team_menu)) &&
        (chosen != decode_team(net_local_slot.team_bits) || chosen != decode_team(net_slots[LocalSlot()].team_bits));
    if (local_changed) {
        SetLocalTeam(chosen);
        if (campaign) SetLocalStart(-1);
    }
    if (local_changed || ::dk::g_instant_action) PublishLocalSlot();
    if (!IsLocalHost()) return 0;
    bool changed = false;
    for (int index = 0; index < 8; ++index) {
        const auto* slot = chat_slots()[index];
        if (control && control != reinterpret_cast<mm_instant_ui::Object*>(slot->team_menu)) continue;
        const auto type = slot->flags & 7U;
        const bool remote_human = !::dk::g_instant_action && type == 1 && index != LocalSlot();
        if (!remote_human && (type < 2 || type > 4)) continue;
        const auto team = slot->team;
        if (team != decode_team(net_slots[index].team_bits)) {
            SetSlotTeam(index, team);
            if (campaign) SetSlotStart(index, -1);
            changed = true;
        }
    }
    if (changed || ::dk::g_instant_action) AnnounceRules();
    return 0;
}

int UpdateChatSlotSide(mm_instant_ui::Object* control, int event, mm_instant_ui::Mouse*) {
    if (event != 0x16 || LocalSlot() < 0) return 0;
    using namespace mm_instant_rules;
    constexpr std::array sides{-1, 0, 1, 3, 4, 5};
    const auto expansion_sides = [](bool console) {
        // Other network rows use the match's rules, not the host's local eligibility.
        if (console || ::dk::g_instant_action) return Tactics_ExpansionEditionSelected();
        return Tactics_NetworkExpansionRules();
    };
    const auto apply = [&](int index, bool console) {
        auto* slot = chat_slots()[index];
        if (control && control != reinterpret_cast<mm_instant_ui::Object*>(slot->side_menu)) return false;
        auto& choice = slot->side;
        if (static_cast<unsigned>(choice) >= sides.size()) return false;
        auto side = sides[choice];
        const auto previous = net_slots[index].side_start_bits & 0x0FU;
        if (!console && previous == (static_cast<unsigned>(side) & 0x0FU)) return false;
        if (side >= 4 && !expansion_sides(console)) {
            const auto* fallback = original_data::unavailable_side_messages[(console ? 0 : 2) + (side - 4)].data();
            ShowChatPlayMessage(fallback + 0x1C, fallback);
            side = -1;
            choice = 0;
            auto* drop = slot->side_menu;
            call_slot(drop, 0x44, 0);
            refresh(drop);
        }
        const auto chosen = static_cast<unsigned>(side) & 0x0FU;
        if (previous == chosen && (!console || (net_local_slot.side_start_bits & 0x0FU) == chosen))
            return false;
        if (console) SetLocalSide(side);
        else SetSlotSide(index, side);
        return true;
    };
    const bool local_changed = apply(LocalSlot(), true);
    if (local_changed || ::dk::g_instant_action) PublishLocalSlot();
    if (IsLocalHost()) {
        bool changed = false;
        for (int index = 0; index < 8; ++index) {
            const auto type = chat_slots()[index]->flags & 7U;
            const bool remote_human = !::dk::g_instant_action && type == 1 && index != LocalSlot();
            if (remote_human || (type >= 2 && type <= 4)) changed |= apply(index, false);
        }
        if (changed && !::dk::g_instant_action) AnnounceRules();
    }
    return 0;
}

void InitializeChatTerrains() {
    auto& list = chat_terrain_list;
    while (auto* entry = list.head) {
        list.head = entry->next;
        if (list.head) list.head->previous = nullptr;
        else list.tail = nullptr;
        --list.count;
        call_slot(entry, 0, 1U);
    }

    // 0053166B / 00531901 independently enumerate the original and expansion tables.
    struct Source {
        const char* config;
        const char* section;
        const char* config_key;
        const char* check_config;
        const char* found_file;
        const char* found_format;
        const char* missing_file;
        const char* missing_format;
        const char* unmapped_file;
        const char* unmapped_format;
        int found_line, missing_line, unmapped_line;
    };
    constexpr Source sources[]{
        {original_data::str_00603560, original_data::str_00603578, original_data::str_00603584, original_data::str_00603594,
         original_data::str_006035A8, original_data::str_006035D8, original_data::str_006035EC, original_data::str_0060361C, original_data::str_00603634, original_data::str_00603664,
         0x62A, 0x62E, 0x632},
        {original_data::str_00603680, original_data::str_0060369C, original_data::str_006036A8, original_data::str_006036BC,
         original_data::str_006036D0, original_data::str_00603700, original_data::str_00603714, original_data::str_00603744, original_data::str_0060375C, original_data::str_0060378C,
         0x657, 0x65B, 0x65F},
    };
    const auto profile = &::GetPrivateProfileStringA;
    const auto access = &::_access;
    const auto upper = &::_strupr;
    const auto* root = ::dk::tactics_save_state.data_directory;
    for (const auto& source : sources) {
        std::array<char, 0x104> config{}, terrain{}, path{};
        std::array<char, 0x1000> names{};
        Utils_MakeFN(config.data(), root, "", "", source.config, "");
        if (!profile(source.section, nullptr, "", names.data(), static_cast<DWORD>(names.size()), config.data())) continue;
        for (auto* name = names.data(); *name; name += std::strlen(name) + 1) {
            auto& log_file = ::dk::g_trace_file;
            auto& log_line = ::dk::g_trace_line;
            if (!PackMan_GetTerrainDir(root, source.config_key, name, terrain.data(),
                                      static_cast<std::uint32_t>(terrain.size()))) {
                log_file = source.unmapped_file;
                log_line = source.unmapped_line;
                tlog(4, source.unmapped_format, name);
                continue;
            }
            Utils_MakeFN(path.data(), terrain.data(), "", "", source.check_config, "");
            if (access(path.data(), 4) == -1) {
                log_file = source.missing_file;
                log_line = source.missing_line;
                tlog(4, source.missing_format, name);
                continue;
            }
            upper(name);
            auto* entry = static_cast<TerrainNode*>(AllocateObject(sizeof(TerrainNode)));
            const auto id = CRC32_buff(name, static_cast<std::uint32_t>(std::strlen(name) + 1));
            static const std::uintptr_t table[]{reinterpret_cast<std::uintptr_t>(&delete_terrain)};
            *entry = {table, nullptr, list.tail, id};
            if (list.tail) list.tail->next = entry;
            else list.head = entry;
            list.tail = entry;
            ++list.count;
            log_file = source.found_file;
            log_line = source.found_line;
            tlog(4, source.found_format, id, name);
        }
    }
}

} // namespace dk::mm_instant
