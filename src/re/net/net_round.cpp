#include "net/net_round.h"
#include "core/dk_data.h"
#include "net/net.h"
#include "net/net_session.h"

#include "core/debug.h"
#include "render/display.h"
#include "core/dk_globals.h"
#include "core/dk_imports.h"
#include "core/dk_numeric.h"
#include "ui/igievnt.h"
#include "net/net_slot.h"
#include "sim/orders.h"
#include "sim/team.h"
#include "core/tlog.h"
#include "sim/unitlist.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <iterator>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {
namespace {

constexpr int slot_count = 8;
constexpr const char* source_file = original_data::str_006113D8;
constexpr std::uint32_t stats_warmup_rounds = 10;
constexpr std::uint8_t list_order = 1;
constexpr int wire_order_header_size = 3;

struct RoundWireLayout {
    std::int32_t order_bytes;
    std::uint8_t orders[0xE8];
};
static_assert(sizeof(NET_ROUND_PAYLOAD) == sizeof(RoundWireLayout));
static_assert(offsetof(NET_ROUND_PAYLOAD, bytes) == 0);

int round_stats_active_storage{};
inline auto& round_stats_active() noexcept { return round_stats_active_storage; }
int raw_interval_storage{};
inline auto& raw_interval() noexcept { return raw_interval_storage; }
int waiting_for_round_storage{};
inline auto& waiting_for_round() noexcept { return waiting_for_round_storage; }
int future_ready_storage[slot_count]{};
inline auto& future_ready() noexcept { return future_ready_storage; }
std::uint32_t reported_round_storage[slot_count]{};
inline auto& reported_round() noexcept { return reported_round_storage; }
std::uint32_t lap_total_storage{};
inline auto& lap_total() noexcept { return lap_total_storage; }
int troubled_slots_storage[slot_count]{};
inline auto& troubled_slots() noexcept { return troubled_slots_storage; }
std::uint32_t completion_time_storage{};
inline auto& completion_time() noexcept { return completion_time_storage; }
std::uint32_t completion_total_storage{};
inline auto& completion_total() noexcept { return completion_total_storage; }
std::uint32_t lap_max_storage{};
inline auto& lap_max() noexcept { return lap_max_storage; }
NET_ROUND_PAYLOAD outgoing_storage{};
inline auto& outgoing() noexcept { return outgoing_storage; }
std::uint32_t completion_min_storage{};
inline auto& completion_min() noexcept { return completion_min_storage; }
std::uint32_t lap_started_storage{};
inline auto& lap_started() noexcept { return lap_started_storage; }
int initial_round_received_storage[slot_count]{};
inline auto& initial_round_received() noexcept { return initial_round_received_storage; }
std::uint32_t completion_max_storage{};
inline auto& completion_max() noexcept { return completion_max_storage; }
std::uint32_t lap_min_storage{};
inline auto& lap_min() noexcept { return lap_min_storage; }
int incoming_ready_storage[slot_count]{};
inline auto& incoming_ready() noexcept { return incoming_ready_storage; }
int quit_pending_storage{};
inline auto& quit_pending() noexcept { return quit_pending_storage; }
NET_ROUND_PAYLOAD previous_storage[slot_count]{};
inline auto& previous() noexcept { return previous_storage; }
int quit_runcode_storage{};
inline auto& quit_runcode() noexcept { return quit_runcode_storage; }
std::uint32_t previous_lap_started_storage{};
inline auto& previous_lap_started() noexcept { return previous_lap_started_storage; }
inline int& game_runcode() noexcept { return ::dk::g_video_state; }
inline auto& pending_orders() noexcept { return ::dk::g_primary_orders; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }


void log_site(int line) {
    log_file() = source_file;
    log_line() = line;
}

template<class... Args>
void log(int line, int mask, const char* format, Args... args) {
    log_site(line);
    tlog(mask, format, args...);
}

void check(bool condition, int line, const char* expression) {
    if (!condition) Debug_Assert(line, source_file, expression);
}

template<class T>
T& slot_field(T* fields, int slot) {
    const auto address = reinterpret_cast<std::uintptr_t>(fields)
        + static_cast<std::uint32_t>(slot) * sizeof(T);
    return *reinterpret_cast<T*>(address);
}

std::uint32_t now() {
    return ::timeGetTime();
}

template<class T>
T read_wire(const std::uint8_t* data) {
    T value;
    std::memcpy(&value, data, sizeof(value));
    return value;
}

template<class T>
void write_wire(std::uint8_t* data, T value) {
    std::memcpy(data, &value, sizeof(value));
}

void copy_payload(NET_ROUND_PAYLOAD& dest, const NET_ROUND_PAYLOAD& source) {
    for (std::size_t offset = 0; offset < sizeof(dest); offset += sizeof(std::uint32_t)) {
        write_wire(dest.bytes + offset, read_wire<std::uint32_t>(source.bytes + offset));
    }
}

UNIT_LIST* order_units(ORDER* order) {
    return &order->selected_units;
}

std::uint8_t* order_data(ORDER* order) {
    return order->payload;
}

} // namespace

// 005941F0: the disconnect path falls back to running the game locally.
void NET_ROUND_continue_solo() {
    for (int slot = 0; slot < slot_count; ++slot) {
        if (NET_SLOT_valid(slot) && NET_SLOT_console_get_slot() != slot) {
            Orders_QueueAITakeOver(NET_SLOT_get_start(slot));
        }
    }
    ::dk::NET_SESSION_leave();
    ::dk::NET_done();
}

void NET_ROUND_init() {
    log(0x65, 0x8000, original_data::str_006113C8);
    net_round_number() = 1;
    round_stats_active() = 1;
    quit_pending() = 0;
    quit_runcode() = 0;
    std::fill(std::begin(troubled_slots()), std::end(troubled_slots()), 0);
    std::fill(std::begin(future_ready()), std::end(future_ready()), 0);
    std::fill(std::begin(incoming_ready()), std::end(incoming_ready()), 0);
    lap_total() = 0;
    lap_min() = UINT32_MAX;
    lap_max() = 0;
    completion_total() = 0;
    completion_min() = UINT32_MAX;
    completion_max() = 0;
    ::dk::NET_poll_thread();
}

void NET_ROUND_ingame() {
    ::dk::NET_poll_dethread();
}

void NET_ROUND_done() {
    if (!round_stats_active()) return;
    log(0x94, 4, original_data::str_0061149C);
    log(0x95, 4, original_data::str_00611490, std::bit_cast<int>(net_round_number()));
    if (net_round_number() > stats_warmup_rounds) {
        log(0x99, 4, original_data::str_00611484, std::bit_cast<int>(net_round_number() - stats_warmup_rounds));
        log(0x9A, 4, original_data::str_00611474);
        log(0x9B, 4, original_data::str_00611464, std::bit_cast<int>(lap_min()));
        log(0x9C, 4, original_data::str_00611454, std::bit_cast<int>(lap_max()));
        log(0x9D, 4, original_data::str_00611444, std::bit_cast<int>(lap_total() / (net_round_number() - stats_warmup_rounds)));
        log(0x9E, 4, original_data::str_00611434);
        log(0x9F, 4, original_data::str_00611464, std::bit_cast<int>(completion_min()));
        log(0xA0, 4, original_data::str_00611454, std::bit_cast<int>(completion_max()));
        log(0xA1, 4, original_data::str_00611444, std::bit_cast<int>(completion_total() / (net_round_number() - stats_warmup_rounds)));
    } else {
        log(0xA5, 4, original_data::str_00611408);
    }
    round_stats_active() = 0;
}

int NET_ROUND_process(int* send_pending) {
    if (*send_pending) {
        NET_ROUND_laptime();
        NET_ROUND_progress();
        NET_ROUND_pack_orders();
        ::dk::NET_send_round();
        *send_pending = 0;
        waiting_for_round() = 1;
    }
    if (NET_ROUND_complete() && waiting_for_round()) {
        NET_ROUND_get_number();
        completion_time() = now() - lap_started();
        if (quit_pending()) {
            log(0xDC, 4, original_data::str_006114B0, quit_runcode());
            game_runcode() = quit_runcode();
        }
        NET_ROUND_unpack_orders();
        waiting_for_round() = 0;
    }
    const bool changed = ::dk::NET_SESSION_current_change() != 0;
    bool ended = false;
    if (changed) {
        int players = 0;
        for (int slot = 0; slot < slot_count; ++slot) players += NET_SLOT_valid(slot);
        if (players < 2) {
            ended = true;
            ::dk::NET_done();
        }
    }
    return (changed ? 4 : 0) | (waiting_for_round() ? 2 : 0) | (ended ? 0 : 1);
}

int NET_ROUND_active() {
    return round_stats_active();
}

void NET_ROUND_calc() {
    double worst = 0;
    for (int slot = 0; slot < slot_count; ++slot) {
        if (NET_SLOT_valid(slot) && NET_SLOT_get_ping(slot) >= worst) {
            worst = NET_SLOT_get_ping(slot);
        }
    }
    log(0x123, 0x8000, original_data::str_00611504, worst);
    const int players = ::dk::NET_SESSION_current_get_players();
    const int interval = ftol_low_word((players / 4 + 2) * worst);
    raw_interval() = interval;
    const int clamped = std::clamp(interval, 100, 3000);
    net_round_interval() = clamped;
    log(0x12C, 0x1000, original_data::str_006114D4, clamped, interval, 1000.0 / clamped);
}

std::uint32_t NET_ROUND_interval() {
    return net_round_interval();
}

void NET_ROUND_set_interval(std::uint32_t interval) {
    net_round_interval() = interval;
}

NET_ROUND_PAYLOAD* NET_ROUND_get_outgoing() {
    return &outgoing();
}

std::uint32_t NET_ROUND_get_number() {
    return net_round_number();
}

int NET_ROUND_get_recv(int slot) {
    check(slot < slot_count, 0x159, original_data::str_00610A28);
    return slot_field(incoming_ready(), slot);
}

int NET_ROUND_get_future(int slot) {
    check(slot < slot_count, 0x164, original_data::str_00610A28);
    return slot_field(future_ready(), slot);
}

void NET_ROUND_trouble() {
    if (!::dk::NET_multiplay()) {
        log(0x175, 0x1000, original_data::str_00611570);
        return;
    }
    const auto is_host = &::dk::NET_SESSION_console_ishost;
    for (int slot = 0; slot < slot_count; ++slot) {
        if (!NET_SLOT_valid(slot)) continue;
        const int console = NET_SLOT_console_get_slot();
        const auto started = lap_started();
        if (console == slot || troubled_slots()[slot] || incoming_ready()[slot]) continue;
        if (now() - started <= 10000) continue;
        troubled_slots()[slot] = 1;
        Display_AddMessage(original_data::str_0061154C, NET_SLOT_get_name(slot));
        IGI_NETWORK_EVENT event;
        if (is_host()) {
            event.type = 0;
            std::memcpy(event.active_slots, troubled_slots(), sizeof(event.active_slots));
            log(0x190, 0x1000, original_data::str_00611530);
        } else {
            event.type = 1;
            log(0x199, 0x1000, original_data::str_00611518);
            IGI_TriggerNetworkEvent(&event);
        }
        IGI_TriggerNetworkEvent(&event);
    }
}

void NET_ROUND_handle_disconnect() {
    log(0x1AC, 0x1000, original_data::str_006116A4);
    Display_AddMessage(original_data::str_00611690);
    if (!::dk::NET_SESSION_console_ishost()) {
        NET_ROUND_continue_solo();
        return;
    }

    bool responsive_peer = false;
    for (int slot = 0; slot < slot_count; ++slot) {
        if (NET_SLOT_valid(slot) && NET_SLOT_console_get_slot() != slot && !troubled_slots()[slot]) {
            responsive_peer = true;
        }
    }
    if (!responsive_peer) {
        log(0x1CE, 0x1000, original_data::str_00611658);
        NET_ROUND_continue_solo();
        return;
    }

    log(0x1DA, 0x1000, original_data::str_00611634);
    log(0x1DB, 0x1000, original_data::str_00611624, std::bit_cast<int>(net_round_number()));
    std::fill(std::begin(initial_round_received()), std::end(initial_round_received()), 0);
    ::dk::NET_request_initial_round();
    const auto started = now();
    bool all_received = false;
    while (now() - started < 5000) {
        all_received = true;
        for (int slot = 0; slot < slot_count; ++slot) {
            if (NET_SLOT_valid(slot) && !troubled_slots()[slot] &&
                NET_SLOT_console_get_slot() != slot && !initial_round_received()[slot]) {
                all_received = false;
            }
        }
        // Native polls once even when the preceding scan found all replies.
        ::dk::NET_poll();
        if (all_received) break;
    }
    if (!all_received) {
        log(0x1FB, 0x1000, original_data::str_006115FC);
        NET_ROUND_continue_solo();
        return;
    }

    log(0x200, 0x1000, original_data::str_006115E4);
    bool desynced = false;
    for (int slot = 0; slot < slot_count; ++slot) {
        if (!NET_SLOT_valid(slot) || troubled_slots()[slot] || NET_SLOT_console_get_slot() == slot) continue;
        const auto round = reported_round()[slot];
        if (net_round_number() != round) {
            desynced = true;
            log(0x210, 0x1000, original_data::str_006115C8, slot, std::bit_cast<int>(round));
        }
    }
    if (desynced) {
        log(0x21A, 0x1000, original_data::str_006115B8);
        NET_ROUND_continue_solo();
        return;
    }

    const auto kick = &::dk::NET_SESSION_kick;
    for (int slot = 0; slot < slot_count; ++slot) {
        if (NET_SLOT_valid(slot) && troubled_slots()[slot]) kick(NET_SLOT_get_ID(slot));
    }
    for (int slot = 0; slot < slot_count; ++slot) {
        if (NET_SLOT_valid(slot) && NET_SLOT_console_get_slot() != slot && troubled_slots()[slot]) {
            Orders_QueueAITakeOver(NET_SLOT_get_start(slot));
        }
    }
    log(0x23D, 0x1000, original_data::str_006115A4);
}

void NET_ROUND_note_initial_round(int slot, std::uint32_t round) {
    slot_field(initial_round_received(), slot) = 1;
    slot_field(reported_round(), slot) = round;
}

void NET_ROUND_laptime() {
    previous_lap_started() = lap_started();
    lap_started() = now();
    const auto lap = lap_started() - previous_lap_started();
    std::fill(std::begin(troubled_slots()), std::end(troubled_slots()), 0);
    IGI_NETWORK_EVENT event;
    event.type = 2;
    IGI_TriggerNetworkEvent(&event);
    if (net_round_number() > stats_warmup_rounds) {
        lap_total() += lap;
        lap_min() = (std::min)(lap, lap_min());
        lap_max() = (std::max)(lap, lap_max());
        const auto elapsed = completion_time();
        completion_total() += elapsed;
        completion_min() = (std::min)(elapsed, lap_min());
        completion_max() = (std::max)(elapsed, lap_max());
    }
}

void NET_ROUND_recv(std::uint16_t id, std::uint32_t round, const NET_ROUND_PAYLOAD* payload) {
    const int slot = NET_SLOT_id2slot(id);
    if (slot == -1) {
        // Native omits the %d argument, so its value is indeterminate. Print the
        // received round without reading an unwritten argument.
        log(0x29C, 2, original_data::str_00611744, std::bit_cast<int>(round));
    } else if (round < net_round_number()) {
        log(0x2A3, 0x8000, original_data::str_00611728, slot);
    } else if (round == net_round_number()) {
        if (incoming_ready()[slot]) {
            log(0x2AF, 0x8000, original_data::str_00611708);
        } else {
            incoming_ready()[slot] = 1;
            copy_payload(net_round_incoming()[slot], *payload);
        }
    } else if (net_round_number() - round == UINT32_MAX) {
        if (future_ready()[slot]) {
            log(0x2C1, 0x8000, original_data::str_006116EC);
        } else {
            future_ready()[slot] = 1;
            copy_payload(net_round_future()[slot], *payload);
        }
    } else {
        log(0x2CD, 1, original_data::str_006116C4, std::bit_cast<int>(round), slot, std::bit_cast<int>(net_round_number()));
    }
}

int NET_ROUND_complete() {
    for (int slot = 0; slot < slot_count; ++slot) {
        if (NET_SLOT_valid(slot) && !incoming_ready()[slot]) return 0;
    }
    return 1;
}

void NET_ROUND_progress() {
    ++net_round_number();
    for (int slot = 0; slot < slot_count; ++slot) {
        copy_payload(previous()[slot], net_round_incoming()[slot]);
        copy_payload(net_round_incoming()[slot], net_round_future()[slot]);
        incoming_ready()[slot] = future_ready()[slot];
        future_ready()[slot] = 0;
    }
}

int NET_ROUND_pack_orders() {
    auto* data = outgoing().bytes;
    const int length = NET_ROUND_push_order(data + offsetof(RoundWireLayout, orders), 0xE7);
    write_wire(data, length);
    return 1;
}

int NET_ROUND_unpack_orders() {
    for (int slot = 0; slot < slot_count; ++slot) {
        if (!NET_SLOT_valid(slot)) continue;
        const auto* data = net_round_incoming()[slot].bytes;
        const auto length = read_wire<std::int32_t>(data);
        const auto* first = data + offsetof(RoundWireLayout, orders);
        for (auto* next = first; next - first < length;) {
            next = NET_ROUND_pop_order(NET_SLOT_get_start(slot), next);
        }
    }
    return 1;
}

const std::uint8_t* NET_ROUND_pop_order(int expected_team, const std::uint8_t* packet) {
    const auto type = packet[0];
    const auto length = packet[1];
    const int team = packet[2];
    auto* data = packet + wire_order_header_size;
    if (team != expected_team) {
        log_site(0x345);
        const auto* actual_name = Team_GetPlayerNameString(team);
        const auto* expected_name = Team_GetPlayerNameString(expected_team);
        tlog(1, original_data::str_0061176C, expected_name, expected_team, actual_name, team);
    }
    auto* order = Orders_AllocOrder(type, type == list_order ? static_cast<int>(sizeof(UNIT_LIST)) : length, team);
    if (!order) return data;
    if (type == list_order) {
        auto* units = order_units(order);
        Units_ListInit(units);
        for (int i = 0; i < length; ++i) {
            const int id = read_wire<int>(data);
            data += sizeof(id);
            Units_ListAppend(units, nullptr, id);
        }
    } else {
        std::memcpy(order_data(order), data, length);
        data += length;
    }
    Orders_Add(&order_queue(), order);
    return data;
}

int NET_ROUND_push_order(std::uint8_t* packet, int remaining) {
    auto* data = packet;
    while (auto* order = Orders_Peek(&pending_orders())) {
        if (order->type == list_order) {
            const int after_header = remaining - 4;
            int count = after_header / 4;
            if (count <= 0) break;
            auto* units = order_units(order);
            if (Units_ListSize(units) <= count) count = Units_ListSize(units);
            check(count < 256, 0x394, original_data::str_00611794);
            *data++ = list_order;
            *data++ = static_cast<std::uint8_t>(count);
            *data++ = order->flags;
            remaining = after_header;
            for (int left = count; left != 0; --left) {
                UNIT* unit;
                int id;
                Units_ListRemoveFirst(units, &unit, &id);
                write_wire(data, id);
                data += sizeof(id);
                remaining -= static_cast<int>(sizeof(id));
            }
            if (!Units_ListEmpty(units)) break;
            Units_ListClose(units);
            order = Orders_Get(&pending_orders());
        } else {
            const int budget = order->command + 4;
            if (remaining <= budget) break;
            order = Orders_Get(&pending_orders());
            *data++ = order->type;
            *data++ = order->command;
            *data++ = order->flags;
            std::memcpy(data, order_data(order), order->command);
            remaining -= budget;
            data += order->command;
        }
        Orders_FreeOrder(order);
    }
    return static_cast<int>(data - packet);
}

} // namespace dk
