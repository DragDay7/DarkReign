#include "net/net_slot.h"
#include "net/net.h"
#include "net/loading_poll.h"
#include "net/net_session.h"

#include "core/debug.h"
#include "core/dk_globals.h"
#include "core/dk_imports.h"
#include "core/tlog.h"

#include <cstring>

namespace dk {
namespace {

constexpr int slot_count = 8;
constexpr std::uint16_t invalid_id = 0xFA01;
constexpr const char* source_file = original_data::str_006109F8;

int& console_slot() noexcept { return net_local_slot_number; }
inline auto& session_changed() noexcept { return ::dk::g_session_changed; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }



bool is_host() {
    return ::dk::NET_SESSION_console_ishost() != 0;
}

void check(bool condition, int line, const char* expression) {
    if (!condition) Debug_Assert(line, source_file, expression);
}

void check_host(int line) {
    check(is_host(), line, original_data::str_00610A9C);
}

void log(int line, int mask, const char* format) {
    log_file() = source_file;
    log_line() = line;
    tlog(mask, format);
}

NET_SLOT_INFO& slot_at(int slot) {
    return net_slots[slot];
}

bool valid_relation_slot(int slot) {
    return static_cast<unsigned>(slot) < std::size(NET_SLOT_INFO{}.relations);
}

void set_field(std::uint8_t& field, unsigned mask, unsigned value, unsigned shift = 0) {
    field = static_cast<std::uint8_t>((field & ~mask) | ((value << shift) & mask));
}

std::int8_t sign_extend(unsigned value, int sign) {
    return static_cast<std::int8_t>(static_cast<int>(value ^ sign) - sign);
}

} // namespace

int NET_SLOT_init() {
    for (int slot = 0; slot < slot_count; ++slot) NET_SLOT_set_empty(slot);
    return NET_SLOT_reset_console();
}

int NET_SLOT_empty(int slot) {
    check(slot < slot_count, 0x4F, original_data::str_00610A28);
    return (slot_at(slot).flags & 7) == 0;
}

int NET_SLOT_valid(int slot) {
    check(slot < slot_count, 0x5B, original_data::str_00610A28);
    return slot != -1 && (slot_at(slot).flags & 7) == 1;
}

int NET_SLOT_reset_console() {
    auto& info = net_console_slot_info();
    info = net_slot_empty_info();
    set_field(info.flags, 7, 1);
    return 1;
}

int NET_SLOT_set_empty(int slot) {
    check(slot < slot_count, 0x70, original_data::str_00610A28);
    slot_at(slot) = net_slot_empty_info();
    return 1;
}

int NET_SLOT_set_human(int slot) {
    check(slot < slot_count, 0x7B, original_data::str_00610A28);
    if (NET_SLOT_valid(slot)) {
        log(0x7E, 2, original_data::str_00610A40);
        return 0;
    }
    auto& info = slot_at(slot);
    info = net_slot_empty_info();
    set_field(info.flags, 7, 1);
    return 1;
}

int NET_SLOT_set_computer(int slot, int difficulty) {
    check(slot < slot_count, 0x8F, original_data::str_00610A28);
    check(difficulty < 3, 0x90, original_data::str_00610A88);
    if (NET_SLOT_valid(slot)) {
        log(0x94, 2, original_data::str_00610A40);
        return 0;
    }
    auto& info = slot_at(slot);
    info = net_slot_empty_info();
    switch (difficulty) {
    case 0:
        set_field(info.flags, 7, 2);
        break;
    case 1:
        set_field(info.flags, 7, 3);
        break;
    case 2:
        set_field(info.flags, 7, 4);
        break;
    default:
        log(0xA9, 1, original_data::str_00610A64);
        break;
    }
    return 1;
}

void NET_SLOT_quit(int slot) {
    NET_SLOT_set_empty(slot);
    // 005927D0 is the session-change setter, used here by native tail jump.
    session_changed() = 1;
}

int NET_SLOT_id2slot(std::uint16_t id) {
    for (int slot = 0; slot < slot_count; ++slot) {
        if (slot_at(slot).id == id) return slot;
    }
    return -1;
}

int NET_SLOT_team2slot(int team) {
    for (int slot = 0; slot < slot_count; ++slot) {
        // The native lookup uses the signed start nibble, despite its name.
        if (sign_extend(slot_at(slot).side_start_bits >> 4, 8) == team) return slot;
    }
    return -1;
}

std::uint16_t NET_SLOT_slot2id(int slot) {
    check(slot < slot_count, 0xF2, original_data::str_00610A28);
    return NET_SLOT_valid(slot) ? slot_at(slot).id : invalid_id;
}

NET_SLOT_INFO* NET_SLOT_player_get_info(int slot) {
    check(slot < slot_count, 0xFD, original_data::str_00610A28);
    return &slot_at(slot);
}

void NET_SLOT_player_set_info(int slot, const NET_SLOT_INFO* info) {
    check(slot < slot_count, 0x108, original_data::str_00610A28);
    check(info != nullptr, 0x109, original_data::str_00610A94);
    slot_at(slot) = *info;
}

void NET_SLOT_console_set_slot(int slot) {
    console_slot() = slot;
}

int NET_SLOT_console_get_slot() {
    return console_slot();
}

NET_SLOT_INFO* NET_SLOT_console_get_info() {
    return &net_console_slot_info();
}

void NET_SLOT_console_set_info(const NET_SLOT_INFO* info) {
    net_console_slot_info() = *info;
}

int NET_SLOT_send_update() {
    if (is_host()) {
        return ::dk::NET_SESSION_current_player_set(
            NET_SLOT_console_get_ID(), &net_console_slot_info());
    }
    return ::dk::NET_send_playerinfo();
}

void NET_SLOT_set_ID(int slot, std::uint16_t id) {
    check_host(0x14B);
    slot_at(slot).id = id;
}

void NET_SLOT_set_type(int slot, int type) {
    check_host(0x156);
    set_field(slot_at(slot).flags, 7, type);
}

void NET_SLOT_set_launch(int slot, std::uint8_t launch) {
    check_host(0x161);
    set_field(slot_at(slot).flags, 0x08, launch, 3);
}

void NET_SLOT_set_clearance(int slot, std::uint8_t clearance) {
    check_host(0x16C);
    set_field(slot_at(slot).flags, 0x30, clearance, 4);
}

void NET_SLOT_set_havemap(int slot, std::uint8_t havemap) {
    check_host(0x177);
    set_field(slot_at(slot).flags, 0x40, havemap, 6);
}

void NET_SLOT_set_side(int slot, std::int8_t side) {
    check_host(0x182);
    set_field(slot_at(slot).side_start_bits, 0x0F, side);
}

void NET_SLOT_set_start(int slot, std::int8_t start) {
    check_host(0x18D);
    set_field(slot_at(slot).side_start_bits, 0xF0, start, 4);
}

void NET_SLOT_set_team(int slot, std::int8_t team) {
    check_host(0x198);
    set_field(slot_at(slot).team_bits, 0x1F, team);
}

void NET_SLOT_set_color(int slot, std::uint8_t color) {
    check_host(0x1A3);
    set_field(slot_at(slot).color_bits, 0x0F, color);
}

void NET_SLOT_set_handicap(int slot, std::uint8_t handicap) {
    check_host(0x1AE);
    set_field(slot_at(slot).handicap_bits, 0x3F, handicap);
}

void NET_SLOT_set_relation(int slot, int other, std::uint8_t relation) {
    check_host(0x1B9);
    if (valid_relation_slot(other)) slot_at(slot).relations[other] = relation;
}

const char* NET_SLOT_get_name(int slot) {
    const auto find_player = &::dk::NET_SESSION_player_find_byID;
    const auto* player = find_player(slot_at(slot).id);
    return player ? player->name : original_data::str_00610ABC;
}

int NET_SLOT_get_ping(int slot) {
    const loading_poll::MainAccess access;
    if (!access.Valid()) return 0;
    if (NET_SLOT_get_ID(slot) == invalid_id) return 0;
    const auto check_result = &::dk::NET_check_result;
    anet::PlayerCaps caps;
    const int result = anet::dpGetPlayerCaps(net_anet_context(), NET_SLOT_get_ID(slot), &caps, 1);
    return check_result(result, original_data::str_00610AC0, source_file, 0x1DE) ? caps.latency : 0;
}

std::uint16_t NET_SLOT_get_ID(int slot) {
    return slot_at(slot).id;
}

int NET_SLOT_get_type(int slot) {
    return slot_at(slot).flags & 7;
}

int NET_SLOT_get_launch(int slot) {
    return (slot_at(slot).flags >> 3) & 1;
}

std::uint8_t NET_SLOT_get_clearance(int slot) {
    return (slot_at(slot).flags >> 4) & 3;
}

int NET_SLOT_get_havemap(int slot) {
    return (slot_at(slot).flags >> 6) & 1;
}

std::int8_t NET_SLOT_get_side(int slot) {
    return sign_extend(slot_at(slot).side_start_bits & 0x0F, 8);
}

std::int8_t NET_SLOT_get_start(int slot) {
    return sign_extend(slot_at(slot).side_start_bits >> 4, 8);
}

std::int8_t NET_SLOT_get_team(int slot) {
    return sign_extend(slot_at(slot).team_bits & 0x1F, 16);
}

std::uint8_t NET_SLOT_get_color(int slot) {
    return slot_at(slot).color_bits & 0x0F;
}

std::uint8_t NET_SLOT_get_handicap(int slot) {
    return slot_at(slot).handicap_bits & 0x3F;
}

std::uint8_t NET_SLOT_get_relation(int slot, int other) {
    return valid_relation_slot(other) ? slot_at(slot).relations[other] : 0;
}

void NET_SLOT_console_set_ID(std::uint16_t id) {
    net_console_slot_info().id = id;
}

void NET_SLOT_console_set_launch(std::uint8_t launch) {
    set_field(net_console_slot_info().flags, 0x08, launch, 3);
}

void NET_SLOT_console_set_clearance(std::uint8_t clearance) {
    set_field(net_console_slot_info().flags, 0x30, clearance, 4);
}

void NET_SLOT_console_set_havemap(std::uint8_t havemap) {
    set_field(net_console_slot_info().flags, 0x40, havemap, 6);
}

void NET_SLOT_console_set_side(std::int8_t side) {
    set_field(net_console_slot_info().side_start_bits, 0x0F, side);
}

void NET_SLOT_console_set_start(std::int8_t start) {
    set_field(net_console_slot_info().side_start_bits, 0xF0, start, 4);
}

void NET_SLOT_console_set_team(std::int8_t team) {
    set_field(net_console_slot_info().team_bits, 0x1F, team);
}

void NET_SLOT_console_set_color(std::uint8_t color) {
    set_field(net_console_slot_info().color_bits, 0x0F, color);
}

void NET_SLOT_console_set_handicap(std::uint8_t handicap) {
    set_field(net_console_slot_info().handicap_bits, 0x3F, handicap);
}

void NET_SLOT_console_set_relation(int other, std::uint8_t relation) {
    if (valid_relation_slot(other)) net_console_slot_info().relations[other] = relation;
}

std::int8_t NET_SLOT_console_get_start() {
    return sign_extend(net_console_slot_info().side_start_bits >> 4, 8);
}

std::int8_t NET_SLOT_console_get_team() {
    return sign_extend(net_console_slot_info().team_bits & 0x1F, 16);
}

std::uint16_t NET_SLOT_console_get_ID() {
    return net_console_slot_info().id;
}

} // namespace dk
