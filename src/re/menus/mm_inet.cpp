#include "menus/mm_inet.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>
#include "menus/mm_instant_entry.h"

#include "core/dk_imports.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_shared_pages.h"
#include "menus/mm_mouse.h"
#include "net/net.h"
#include "net/net_session.h"
#include "core/tactics.h"
#include "io/tftact.h"
#include "core/tlog.h"

#include <array>
#include <cstring>

namespace dk::mm_instant {
namespace {
using namespace transport;

auto& page = ::dk::mm_instant::transport_pages.internet_contact_page;
auto& roster = ::dk::mm_instant::transport_pages.internet_contacts;
constexpr std::uint16_t manual_session_type = 0x029D;

// 00552D66-00552D8C clears the 0x5F-byte dpOpen request, copies the
// resolved address at +1 and writes the type at +0x0D. Zero ID and flags
// select ANet's join-any-session-on-this-host path, not session creation.
auto& editing() noexcept { return internet_editing_contact; }
auto& address_book() noexcept { return internet_address_book; }

void internet_poll(Mouse*) {} // 00552C20: RET.

String& name(ScrollItem* row) { return reinterpret_cast<InternetRow*>(row)->name; }
String& address(ScrollItem* row) { return reinterpret_cast<InternetRow*>(row)->ip; }

void set_edits(const char* username, const char* ip, bool enabled) {
    set_edit(::dk::mm_instant::transport_pages.internet_contact_name, username, enabled);
    set_edit(::dk::mm_instant::transport_pages.internet_contact_address, ip, enabled);
}

void erase(ScrollItem* row) {
    Tactics_DeleteAddressBookEntry(&address_book(), name(row).data, address(row).data);
}

} // namespace

void MM_internet_update_player_list() { PopulateInternetRoster(); }

int MM_internet_start() {
    if (!::dk::NET_init(4)) return 0;
    set_poll(internet_poll);
    editing() = nullptr;
    return 1;
}

int MM_internet_finish() {
    ::dk::NET_done();
    set_poll(nullptr);
    return 1;
}

int MM_internet_create(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12 || !enforce_cd()) return 0;
    std::array<char, 64> room;
    const auto* player = ::dk::NET_SESSION_console_get_name();
    std::sprintf(room.data(), original_data::str_00608AD4, player);
    if (!::dk::NET_SESSION_create(room.data(), 1, 0, original_data::str_00608AE0)) {
        ::dk::g_trace_file = original_data::str_00608AE4;
        ::dk::g_trace_line = 0x1F4;
        tlog(1, original_data::str_00608B14);
    }
    go_to_chat(page);
    return 0;
}

int MM_internet_join(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12 || !enforce_cd()) return 0;
    auto* row = selected_row(roster);
    if (!row) return 0;
    std::array<std::byte, 16> resolved{};
    ::dk::NET_SESSION_resolve_name(address(row).data, resolved.data());
    NET_SESSION_DESC request{};
    std::memcpy(request.prefix + 1, resolved.data(), 10);
    request.type = manual_session_type;
    MenuMouseStart();
    const bool joined = ::dk::NET_SESSION_join(
        &request, original_data::str_00608B2C) != 0;
    MenuMouseEnd();
    if (joined) go_to_chat(page);
    else ShowChatPlayMessage(original_data::str_00608B50, original_data::str_00608B30);
    return 0;
}

int MM_internet_add(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12) return 0;
    String value{};
    FormatChatPlayString(original_data::str_00608B6C, &value, original_data::str_00608B64);
    set_edit(::dk::mm_instant::transport_pages.internet_contact_name, value.data, true);
    FormatChatPlayString(original_data::str_00608B90, &value, original_data::str_00608B7C);
    set_edit(::dk::mm_instant::transport_pages.internet_contact_address, value.data, true);
    editing() = nullptr;
    auto* box = roster;
    ScrollBoxSetSelectedIndex(box, nullptr, -1);
    ScrollBoxRefresh(box, nullptr);
    DestroyString(&value);
    return 0;
}

int MM_internet_edit(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12) {
        if (auto* row = selected_row(roster)) {
            editing() = row;
            set_edits(name(row).data, address(row).data, true);
        }
    }
    return 0;
}

int MM_internet_delete(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12) return 0;
    if (auto* row = selected_row(roster)) {
        if (::dk::mm_instant::MenuPopupConfirm(&::dk::mm_instant::active_menu,
                original_data::str_00608BA8, original_data::str_00608BA4, name(row).data) == 0x1B) {
            erase(row);
            PopulateInternetRoster();
            Textfile_WriteAddressBook();
        }
    }
    return 0;
}

int MM_internet_accept(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12) {
        if (editing()) erase(editing());
        Tactics_AddAddressBookEntry(&address_book(), ::dk::mm_instant::internet_contact_name->data,
                                    ::dk::mm_instant::internet_contact_address->data);
        PopulateInternetRoster();
        set_edits(original_data::str_00608BBC, original_data::str_00608BC0, false);
        Textfile_WriteAddressBook();
    }
    return 0;
}

int MM_internet_cancel(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12) {
        editing() = nullptr;
        set_edits(original_data::str_00608BC4, original_data::str_00608BC8, false);
    }
    return 0;
}

int MM_internet_back(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12) {
        MM_internet_finish();
        go_to(page, lobby_main_page);
    }
    return 0;
}

int MM_internet_main(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12) {
        MM_internet_finish();
        go_to_main(page);
    }
    return 0;
}

} // namespace dk::mm_instant
