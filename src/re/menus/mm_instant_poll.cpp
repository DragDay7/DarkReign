#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_chat_state.h"
#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_scenario.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "menus/mm_instant_io.h"
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include <cstdio>
#ifdef _WIN32
#include <mmsystem.h>
#endif

#include "platform/dk_platform.h"
#include "menus/mm_chat.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_scrolltext.h"
#include "core/mlstring.h"
#include "menus/mm_instant_match.h"
#include "menus/mm_instant_rules.h"
#include "net/net.h"
#include "net/net_round.h"
#include "net/net_session.h"
#include "net/net_slot.h"
#include "core/random.h"
#include "core/tactics.h"
#include "core/tlog.h"

#include <array>
#include <cstddef>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace dk::mm_instant {
namespace {

inline auto& chat_desktop() noexcept { return ::dk::mm_instant::active_menu.desktop; }
inline auto& menu_backdrop() noexcept { return ::dk::mm_instant::active_menu.backdrop; }
inline auto& chat_messages() noexcept { return ::dk::mm_instant::lobby_transcript; }
inline auto& menu_fonts() noexcept { return ::dk::mm_instant::active_menu.fonts; }
inline auto& chat_ended() noexcept { return ::dk::g_chat_ended; }
inline auto& credits_edit() noexcept { return ::dk::mm_instant::lobby_credit_text; }
inline auto& credits() noexcept { return ::dk::net_current_session.rules.credits; }
inline auto& launch_attempt() noexcept { return ::dk::g_slot_update_lockout; }
inline auto& launch_pending() noexcept { return ::dk::g_session_launch_pending; }
auto& player_name() noexcept { return network_identity.player_name; }
std::int16_t& map_slots() noexcept { return selected_scenario.players; }
inline int& expansion_art() noexcept { return ::dk::g_active_expansion_rules; }
inline auto& individual_play() noexcept { return ::dk::mm_instant::chat_lobby.individual_play; }
inline auto& manual_starts() noexcept { return ::dk::g_manual_starts; }
inline auto& local_rules() noexcept { return ::dk::net_current_session.rules.options; }
inline const char*& log_source() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }


template<class Fn, class Object>
Fn method(Object* object, unsigned offset) {
    return reinterpret_cast<Fn>((*reinterpret_cast<const std::uintptr_t* const*>(object))[offset / 4]);
}

constexpr int seat_count = 8;
constexpr int popup_no = 0x1C;

auto& media_receipts() noexcept { return player_media_receipts; }
auto& media_state() noexcept { return player_media_status; }
inline int& original_media() noexcept { return ::dk::g_original_authorized; }
[[maybe_unused]] inline int& expansion_media() noexcept { return ::dk::g_expansion_authorized; }
inline std::uint16_t& local_id() noexcept { return ::dk::g_local_player_id; }
inline int& multiplayer_active() noexcept { return ::dk::g_multiplayer_active; }
inline int& instant_action() noexcept { return ::dk::g_instant_action; }


template<class... Args>
void append_localized_notice(const char* key, const char* fallback, unsigned remap, Args... args) {
    String message{};
    FormatChatPlayString(key, &message, fallback, args...);
    AppendChatNotice(message.data, remap);
    DestroyString(&message);
}

// 0053D71F: notify the host locally, then prompt the other players in chat.
void reject_chat_play_not_ready() {
    append_localized_notice(original_data::str_0060532C, original_data::str_00605318, 0x600);
    append_localized_notice(original_data::str_00605368, original_data::str_00605344, 0x100);

    String creator_notice{};
    FormatChatPlayString(original_data::str_006053A0, &creator_notice, original_data::str_00605380);
    ::dk::NET_send_message2all(0, creator_notice.data);
    ClearChatLaunchAttempt();
    DestroyString(&creator_notice);
}

struct PopupArtwork {
    Bitmap bitmap{};

    PopupArtwork(const char* filename, LayerRect bounds) {
        String name{};
        ConstructString(&name, nullptr, filename);
        const auto rect = MakeNativeRect(bounds);
        ConstructBitmap(&bitmap, nullptr, &name, &rect, 0);
        DestroyString(&name);
    }
    ~PopupArtwork() { DestroyBitmap(&bitmap, nullptr); }
};

void attach_popup_control(Layer* parent, void* child) {
    mm_instant_ui::object_add(reinterpret_cast<mm_instant_ui::Object*>(parent), nullptr,
                              static_cast<mm_instant_ui::Object*>(child));
}

StaticLabel* add_confirmation_label(Layer* popup, const char* name, const char* caption, LayerRect bounds) {
    const auto rect = MakeNativeRect(bounds);
    auto* label = ConstructStaticLabel(static_cast<StaticLabel*>(AllocateObject(static_label_size)),
                                      nullptr, name, nullptr, &rect, caption, menu_fonts()[4], 1);
    attach_popup_control(popup, label);
    return label;
}

void add_confirmation_button(Layer* popup, int slot, const std::array<const char*, 4>& art, const char* name,
                             const char* caption, LayerRect source) {
    const auto& origin = popup->rect.coordinates;
    const auto bounds = MakeNativeRect({origin.x + source.x, origin.y + source.y, source.width, source.height});
    PopupArtwork active_focus(art[0], source), active(art[1], source);
    PopupArtwork focus(art[2], source), normal(art[3], source);
    auto* button = ConstructTIButton(static_cast<TIButton*>(AllocateObject(ti_button_size)),
        nullptr, name, nullptr, &bounds, &normal.bitmap, &focus.bitmap, &active.bitmap, &active_focus.bitmap,
        caption, menu_fonts()[6], menu_fonts()[7], menu_fonts()[8]);
    AddPopupButton(popup, nullptr, reinterpret_cast<Layer*>(button), slot);
}

bool confirm_high_latency_override() {
    String warning{};
    FormatChatPlayString(original_data::str_006052AC, &warning, original_data::str_0060528C);
    const InterfaceRemap remap{::dk::palette_remaps, 0x400};
    auto* row = ConstructChatMessage(AllocateObject(chat_message_size), nullptr, menu_fonts()[5], &remap, &warning, 0);
    // This warning appends the row without scrolling to the end.
    using Append = void (*)(Layer*, void*, ScrollItem*);
    method<Append>(chat_messages(), 0x4C)(chat_messages(), nullptr, row);
    ::dk::NET_send_message2all(0, warning.data);

    const int result = MenuPopupLocalizedYesNo(&::dk::mm_instant::active_menu,
        &::dk::mm_instant::ChatPopupPoll, original_data::str_00605304, original_data::str_006052C4);
    if (result == popup_no) ClearChatLaunchAttempt();
    DestroyString(&warning);
    return result != popup_no;
}

int slot_team(int slot) {
    const int bits = net_slots[slot].team_bits & 31;
    return (bits ^ 16) - 16;
}

bool campaign_rules() {
    return (local_rules() & 0x1000U) != 0;
}


void clear_desktop_poll_object() {
    DesktopSetTacticsKeyHandler(chat_desktop(), nullptr, nullptr);
}

// The local projection of 005366FA–00536731. The update at 00591CC0
// clears ready bits and logs the packet size. The broadcast loop at
// 0058F310 has no recipient other than the host, which it skips.
void update_local_credits() {
    if (std::atoi(credits_edit()->data) == credits()) return;

    credits() = std::atoi(credits_edit()->data);
    mm_instant_rules::AnnounceRules();
}

bool check_remote_checksums() {
    ::dk::NET_CRC_request();
    if (!::dk::NET_CRC_generate() || !::dk::NET_CRC_wait()) {
        AppendChatNotice("Compatibility check failed or timed out.", 0x100);
        ClearChatLaunchAttempt();
        return false;
    }
    if (!::dk::NET_CRC_diff())
        return true;
    if (!::dk::NET_CRC_diff_default()) {
        if (::dk::mm_instant::RunChatTransferHost())
            return true;
        ClearChatLaunchAttempt();
        return false;
    }

    append_localized_notice(original_data::str_00605A84, original_data::str_00605A70, 0x600);
    append_localized_notice(original_data::str_00605AC0, original_data::str_00605A9C, 0x100);
    for (int slot = 0; slot < seat_count; ++slot) {
        if (!HumanSlot(slot) || slot == LocalSlot() || !::dk::NET_CRC_diff_slot(slot))
            continue;
        append_localized_notice(original_data::str_00605AE0, original_data::str_00605AD4, 0x100,
                                ::dk::NET_SLOT_get_name(slot));
        if (const auto* message = ::dk::NET_CRC_message(slot)) {
            AppendChatNotice(message, 0x100);
            ::dk::NET_send_message2slot(slot, 1, message);
        }
    }
    ClearChatLaunchAttempt();
    return false;
}

} // namespace

int MenuPopupLocalizedYesNo(Mm* menu, MenuPoll poll, const char* title, const char* fallback, ...) {
    std::array<char, 0x100> description_key{};
    std::array<char, 0x100> translation{};
    std::array<char, 0x100> description{};
    const auto length = std::strlen(title);
    std::memcpy(description_key.data(), title, length);
    std::memcpy(description_key.data() + length, original_data::str_00601ED0, 5);
    const char* format = translation.data();
    if (!::dk::MLString_KeyLookup(description_key.data(), translation.data(), 0xFF, 1)) {
        log_source() = original_data::str_00601ED8;
        log_line() = 0x238;
        tlog(2, original_data::str_00601F04, description_key.data(), fallback);
        format = fallback;
    }
    std::va_list arguments;
    va_start(arguments, fallback);
    std::vsprintf(description.data(), format, arguments);
    va_end(arguments);

    auto* popup = [&] {
        const auto size = MakeNativePoint(390, 202);
        PopupArtwork background(original_data::str_00601F14, {0, 0, 390, 202});
        return ConstructPopup(static_cast<Layer*>(AllocateObject(popup_size)), nullptr, original_data::str_00601F24,
                              nullptr, &size, &background.bitmap);
    }();
    attach_popup_control(menu_backdrop(), popup);
    const auto& origin = popup->rect.coordinates;
    add_confirmation_label(popup, title, title, {origin.x + 37, origin.y + 4, 316, 16});
    auto* body = add_confirmation_label(popup, description_key.data(), description.data(),
                                        {origin.x + 37, origin.y + 39, 316, 46});
    reinterpret_cast<Layer*>(body)->flags &= ~0x20000U;
    add_confirmation_button(popup, 2,
        {original_data::str_00601F34, original_data::str_00601F44, original_data::str_00601F54, original_data::str_00601F64},
        original_data::str_00601F74, original_data::str_00601F30, {69, 131, 117, 37});
    add_confirmation_button(popup, 3,
        {original_data::str_00601F80, original_data::str_00601F90, original_data::str_00601FA0, original_data::str_00601FB0},
        original_data::str_00601FC0, original_data::str_00601F7C, {194, 131, 108, 37});

    auto& active_poll = chat_desktop()->poll;
    const auto previous_poll = active_poll;
    active_poll = poll;
    auto* desktop = menu->desktop;
    using Open = void (*)(Desktop*, void*, Layer*);
    using Process = int (*)(Desktop*, void*, Layer*, int);
    using Close = void (*)(Desktop*, void*, Layer*, int);
    method<Open>(desktop, 0x48)(desktop, nullptr, popup);
    const int result = method<Process>(desktop, 0x3C)(desktop, nullptr, popup, 0);
    method<Close>(desktop, 0x44)(desktop, nullptr, popup, 1);
    chat_desktop()->poll = previous_poll;
    return result;
}

void ChatPoll(Mouse* mouse) {
    if (!instant_action()) {
        ::dk::mm_instant::ChatLifecyclePoll(mouse);
        return;
    }
    clear_desktop_poll_object();
    if (chat_ended()) return;

    if (launch_pending()) {
        Mm_InstantCommitMatch();
        return;
    }

    update_local_credits();
    RefreshLocalChatSlots();
}

void ClearChatLaunchAttempt() {
    launch_attempt() = 0; // 005931F0; this is not the pending flag read by ChatPoll.
}

void RequestLocalChatMedia() {
    if (!instant_action()) {
        ::dk::NET_CD_request();
        return;
    }
    for (auto& receipt : media_receipts()) receipt = 0;
    media_receipts()[LocalSlot()] = 1;
    auto& state = media_state()[LocalSlot()];
    state.changed = Tactics_CDOk() == 0;
    state.original = original_media();
    state.expansion = Tactics_ExpansionEditionSelected();
    // The opcode 0x5144 broadcast skips invalid slots and the console ID.
    for (int slot = 0; slot < seat_count; ++slot) {
        if (!HumanSlot(slot)) continue;
        const auto id = net_slots[slot].id;
        if (id != 0xFA01U && id != local_id()) std::abort(); // Requires a remote session.
    }
}

int WaitForLocalChatMedia() {
    if (!instant_action())
        return ::dk::NET_CD_wait();
    const auto start = ChatMediaTicks();
    while (ChatMediaTicks() - start < 0x7530U) {
        if (multiplayer_active()) std::abort(); // NET_poll transport path is not part of Instant Action.
        log_source() = original_data::str_0060FC48;
        log_line() = 0x212;
        tlog(2, original_data::str_0060FF08);
        bool received = true;
        for (int slot = 0; slot < seat_count; ++slot) {
            if (HumanSlot(slot) && !media_receipts()[slot]) received = false;
        }
        if (received) return 1;
    }
    return 0;
}

bool ValidateChatPlayRoster() {
    if (!expansion_art()) {
        for (int slot = 0; slot < seat_count; ++slot) {
            const auto side = net_slots[slot].side_start_bits & 0x0FU;
            if (side == 4 || side == 5) {
                RejectChatPlay(ChatPlayFailure::ExpansionArt);
                return false;
            }
        }
    }

    int occupied = 0;
    for (int slot = 0; slot < seat_count; ++slot) {
        if (!EmptySlot(slot)) ++occupied;
    }
    if (map_slots() < occupied) {
        RejectChatPlayTooManyPlayers(map_slots(), occupied);
        return false;
    }

    if (!individual_play()) {
        unsigned teams = 0;
        const auto record_team = [&](unsigned team) {
            // The pinned loop counts only indices 1 through 8.
            if (team >= 1 && team <= seat_count) teams |= 1U << (team - 1);
        };
        if (campaign_rules()) {
            for (int start = 0; start < seat_count; ++start) {
                const auto& location = selected_scenario.places[start];
                if (location.occupied) {
                    record_team(static_cast<unsigned>(location.group) + 1U);
                }
            }
        }
        bool missing_team = false;
        for (int slot = 0; slot < seat_count; ++slot) {
            if (EmptySlot(slot)) continue;
            const int team = slot_team(slot);
            if (!team) {
                missing_team = true;
                ReportChatPlayMissingTeam(slot);
                continue;
            }
            log_source() = original_data::str_00605834;
            log_line() = 0xFCB;
            tlog(0x1000, original_data::str_00605864, team);
            record_team(static_cast<unsigned>(team));
        }
        if (missing_team) {
            ClearChatLaunchAttempt();
            return false;
        }
        if (teams && !(teams & (teams - 1))) {
            RejectChatPlay(ChatPlayFailure::OneTeam);
            return false;
        }
    }

    if (manual_starts()) {
        for (int slot = 0; slot < seat_count; ++slot) {
            if (!EmptySlot(slot) && (net_slots[slot].side_start_bits & 0xF0U) == 0xF0U) {
                RejectChatPlay(ChatPlayFailure::UnassignedStart);
                return false;
            }
        }
    }
    return true;
}

void AssignRandomChatStarts() {
    const bool campaign = campaign_rules();
    std::array<bool, seat_count> used{}, available{};
    for (unsigned start = 0; start < used.size(); ++start) {
        const auto& location = selected_scenario.places[start];
        used[start] = campaign && location.occupied != 0;
        available[start] = location.x != 0 || location.y != 0;
    }
    for (int slot = 0; slot < seat_count; ++slot) {
        if (EmptySlot(slot)) continue;
        const int group = slot_team(slot);
        unsigned start;
        std::uint16_t map_group;
        do {
            start = Random_NonSync(seat_count);
            map_group = selected_scenario.places[start].group;
        } while (used[start] || !available[start] || (campaign && static_cast<int>(map_group) - group != -1));

        mm_instant_rules::SetSlotStart(slot, static_cast<int>(start));
        log_source() = original_data::str_006059CC;
        log_line() = 0x1048;
        tlog(0x1000, original_data::str_006059FC, slot, static_cast<int>(start));
        if (LocalSlot() == slot) mm_instant_rules::SetLocalStart(static_cast<int>(start));
        used[start] = true;
        if (campaign) {
            mm_instant_rules::SetSlotTeam(slot, map_group + 1);
            if (LocalSlot() == slot) mm_instant_rules::SetLocalTeam(map_group + 1);
        }
    }
}

int PlayInstantAction(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12) return 0;
    if (!IsLocalHost()) {
        if (::dk::mm_instant::chat_lobby.initial_refresh) {
            ::dk::NET_SLOT_console_set_launch(1);
            ::dk::NET_SLOT_send_update();
        } else {
            append_localized_notice(original_data::str_00605DB4, original_data::str_00605D8C, 0x600);
        }
        return 0;
    }
    launch_attempt() = 1;
    if (!instant_action()) {
        ::dk::NET_ROUND_calc();
        if (::dk::NET_ROUND_interval() > 2000U && !confirm_high_latency_override())
            return 0;
        for (int slot = 0; slot < seat_count; ++slot) {
            if (slot != LocalSlot() && HumanSlot(slot) &&
                !::dk::NET_SLOT_get_launch(slot)) {
                reject_chat_play_not_ready();
                return 0;
            }
        }
    }
    CheckChatPlayMedia();

    const auto display_name = [&](int slot) {
        return instant_action() ? player_name() : ::dk::NET_SLOT_get_name(slot);
    };
    int uncovered_players = 0;
    for (int slot = 0; slot < seat_count; ++slot) {
        if (!HumanSlot(slot)) continue;
        const auto& media = media_state()[slot];
        log_source() = original_data::str_00605408;
        log_line() = 0xEE7;
        tlog(0x1000, original_data::str_00605464, display_name(slot),
             media.changed ? original_data::str_00605454 : original_data::str_0060545C,
             media.original ? original_data::str_00605444 : original_data::str_0060544C,
             media.expansion ? original_data::str_00605438 : original_data::str_0060543C);
        uncovered_players += 1 - (media.original ? 4 : 0) - (media.expansion ? 1 : 0);
    }
    if (uncovered_players > 0) {
        append_localized_notice(original_data::str_0060548C, original_data::str_00605478, 0x600);
        append_localized_notice(original_data::str_006054C0, original_data::str_006054A4, 0x100);
        append_localized_notice(original_data::str_006054F8, original_data::str_006054D4, 0x100);
        append_localized_notice(original_data::str_0060552C, original_data::str_0060550C, 0x100);
        ClearChatLaunchAttempt();
        return 0;
    }
    for (int slot = 0; slot < seat_count; ++slot) {
        if (!HumanSlot(slot)) continue;
        const auto& media = media_state()[slot];
        if (media.changed && (media.original || media.expansion)) {
            append_localized_notice(original_data::str_00605554, original_data::str_00605540, 0x600);
            append_localized_notice(original_data::str_00605584, original_data::str_0060556C, 0x100,
                                    display_name(slot));
            ClearChatLaunchAttempt();
            return 0;
        }
    }
    for (int slot = 0; slot < seat_count; ++slot) {
        if (!HumanSlot(slot) || media_state()[slot].expansion) continue;
        const auto side = net_slots[slot].side_start_bits & 0x0FU;
        if (side != 4 && side != 5) continue;
        if (side == 4) {
            append_localized_notice(original_data::str_006055AC, original_data::str_00605598, 0x600);
            append_localized_notice(original_data::str_006055E0, original_data::str_006055C4, 0x100,
                                    display_name(slot));
        } else {
            append_localized_notice(original_data::str_00605608, original_data::str_006055F4, 0x600);
            append_localized_notice(original_data::str_00605640, original_data::str_00605620, 0x100,
                                    display_name(slot));
        }
        ClearChatLaunchAttempt();
        return 0;
    }
    Tactics_SetGameType();
    if (!ValidateChatPlayRoster()) return 0;
    if (!manual_starts()) AssignRandomChatStarts();
    if (instant_action()) {
        RequestLocalLaunch(); // 0053F372; the next poll owns the handoff.
    } else if (check_remote_checksums() && !::dk::NET_SESSION_launch()) {
        ClearChatLaunchAttempt();
        ShowChatPlayMessageText(original_data::str_00605D3C, original_data::str_00605D3C);
    }
    return 0;
}

void RejectChatPlay(ChatPlayFailure failure) {
    switch (failure) {
        case ChatPlayFailure::ExpansionArt: // 0053E174
            ShowChatPlayMessage("ChatLaunchExpansionFail", "Addon Sides not avaible due to art requirements");
            break;
        case ChatPlayFailure::OneTeam: // 0053E687
            ShowChatPlayMessage("ChatLaunchOneTeam", "There is only one team");
            break;
        case ChatPlayFailure::UnassignedStart: // 0053EA01
            ShowChatPlayMessage("ChatLaunchInstantNoStartLocation", "Some start locations have not been selected");
            break;
    }
    ClearChatLaunchAttempt();
}

void RejectChatPlayTooManyPlayers(int map_slots, int occupied_slots) {
    // 0053DD5B: localization receives capacity before occupied count.
    ShowChatPlayMessage("ChatLaunchTooManyPlayers", "This is a %dplr map and there are %dplrs",
                        map_slots, occupied_slots);
    ClearChatLaunchAttempt();
}

void ReportChatPlayMissingTeam(int slot) {
    // 0053E35F: enumerate all missing teams before clearing the attempt.
    String title{};
    String description{};
    const char* name;
    if (HumanSlot(slot)) {
        name = instant_action() ? player_name() : ::dk::NET_SLOT_get_name(slot);
        if (slot == LocalSlot() && !*name) name = player_name();
    } else {
        name = MLString_KeyLookupPtrDef("MLS_DISP_COMPUTER", 1, "");
    }
    FormatChatPlayString("ChatLaunchNoTeamStaticTitle", &title, "No Team");
    FormatChatPlayString("ChatLaunchNoTeamDesc", &description, "%s has not selected a team",
                         name);
    ShowChatPlayMessageText(title.data, description.data);
    DestroyString(&description);
    DestroyString(&title);
}

} // namespace dk::mm_instant
