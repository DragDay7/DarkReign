#include "net/net_round.h"
#include "core/dk_data.h"
#include "net/net.h"
#include "net/loading_poll.h"
#include "net/net_session.h"
#include "net/round_wire.h"

#include "audio/syncstr.h"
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
#include "sim/world_sync.h"

#include <algorithm>
#include <array>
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
namespace round_wire {
namespace {

constexpr auto widths = [] {
    std::array<int, 72> result{};
    result.fill(-1);
    result[0] = 0;
#define WIDTH_0(va, name, type) result[type] = 0;
#define WIDTH_1(va, name, type) result[type] = 1;
#define WIDTH_4(va, name, type) result[type] = 4;
#define WIDTH_8(va, name, type) result[type] = 8;
    DK_ORDERS_QUEUE_SIMPLE(WIDTH_0)
    DK_ORDERS_QUEUE_SELECTION(WIDTH_0)
    DK_ORDERS_QUEUE_SELECTION_BYTE(WIDTH_1)
    DK_ORDERS_QUEUE_SELECTION_ID(WIDTH_4)
    DK_ORDERS_QUEUE_ID(WIDTH_4)
    DK_ORDERS_QUEUE_LOCATION(WIDTH_8)
#undef WIDTH_8
#undef WIDTH_4
#undef WIDTH_1
#undef WIDTH_0
    result[3] = result[4] = result[5] = 6;
    result[6] = result[7] = result[8] = result[0x0B] = 8;
    result[0x0A] = result[0x0C] = 1;
    result[0x0D] = result[0x18] = result[0x1D] = 2;
    result[0x0E] = result[0x33] = result[0x41] = 12;
    result[0x0F] = result[0x10] = result[0x11] = result[0x16] = result[0x3B] = result[0x43] = 8;
    result[0x12] = result[0x13] = result[0x17] = result[0x2B] = result[0x3D] = 4;
    result[0x42] = 0;
    return result;
}();

} // namespace

const char* OrdersError(std::span<const std::uint8_t> bytes, int sender_team, bool host) {
    while (!bytes.empty()) {
        if (bytes.size() < order_header) return "truncated order header";
        const auto type = bytes[0], length = bytes[1], team = bytes[2];
        if (type >= widths.size() || team >= 9) return "invalid order type or team";
        if (type != selection && (length > 12 || length != widths[type])) return "invalid order width";
        if (type == takeover && sender_team >= 0 && team != sender_team && !host)
            return "cross-team takeover did not come from host";
        const auto size = order_header + length * (type == selection ? sizeof(std::int32_t) : 1);
        if (size > bytes.size()) return "truncated order payload";
        bytes = bytes.subspan(size);
    }
    return nullptr;
}

const char* Error(std::span<const std::uint8_t> packet, int sender_team, bool host) {
    if (packet.size() < header || packet.size() > max_packet) return "invalid packet size";
    if (Read<std::uint16_t>(packet.data() + tag_offset) != tag) return "invalid packet tag";
    const auto length = Read<std::uint32_t>(packet.data() + payload_offset + count);
    if (length > capacity || packet.size() != header + length) return "invalid order byte count";
    return OrdersError(packet.subspan(header), sender_team, host);
}

bool Validate(std::span<const std::uint8_t> packet) { return !Error(packet); }

} // namespace round_wire

namespace {

constexpr int slot_count = 8;
constexpr const char* source_file = original_data::str_006113D8;
constexpr std::uint32_t stats_warmup_rounds = 10;
constexpr auto list_order = round_wire::selection;
static_assert(sizeof(NET_ROUND_PAYLOAD) == round_wire::orders + round_wire::capacity);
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
world_sync::Summary sent_summary{};
inline auto& outgoing() noexcept { return outgoing_storage; }
std::uint32_t completion_min_storage{};
inline auto& completion_min() noexcept { return completion_min_storage; }
std::uint32_t lap_started_storage{};
inline auto& lap_started() noexcept { return lap_started_storage; }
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

struct Recovery {
    std::array<int, slot_count> departed_at{}; // start → slot + 1
    std::array<std::uint16_t, slot_count> departed_id{};
    std::array<bool, slot_count> departed_seen{};
    std::array<bool, slot_count> takeover_queued{};
    std::array<std::uint16_t, slot_count> expected{};
    std::array<bool, slot_count> confirmed{};
    unsigned awaiting = 0;
    void* context = nullptr;
    bool running = false, leaving = false, accepting = false;
};

Recovery recovery;
std::uint32_t recovery_generation = 0;
const net_round_testing::RecoveryIO* recovery_io = nullptr;

void reset_recovery() {
    recovery = {};
    ++recovery_generation;
}

bool remote_human(int start) {
    const int console = NET_SLOT_console_get_slot();
    return start >= 0 && start < slot_count &&
        (console < 0 || NET_SLOT_get_start(console) != start) &&
        teams()[start].type == 1 && !teams()[start].surrendered;
}

bool has_takeover(const ORDER_QUEUE& queue, int start) {
    for (auto* order = queue.head; order; order = order->next)
        if (order->type == round_wire::takeover && order->flags == start) return true;
    return false;
}

void queue_takeover(int start, bool solo) {
    if (!remote_human(start) || (!solo && recovery.takeover_queued[start])) return;
    if (solo) SyncStr_ForgetTeam(start);
    if (!has_takeover(pending_orders(), start) && !has_takeover(order_queue(), start))
        Orders_QueueAITakeOver(start);
    recovery.takeover_queued[start] = has_takeover(pending_orders(), start) || has_takeover(order_queue(), start);
}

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

void net_round_testing::SetRecoveryIO(const RecoveryIO* io) noexcept { recovery_io = io; }
void net_round_testing::MarkTroubled(int slot) noexcept { troubled_slots()[slot] = 1; }

// 005941F0: the disconnect path falls back to running the game locally.
void NET_ROUND_continue_solo() {
    if (recovery.leaving) return;
    recovery.leaving = true;
    recovery.accepting = false;
    auto* const context = net_anet_context();
    const auto generation = recovery_generation;
    for (int slot = 0; slot < slot_count; ++slot) {
        for (int start = 0; start < slot_count; ++start)
            if (recovery.departed_at[start] == slot + 1) queue_takeover(start, true);
        if (NET_SLOT_valid(slot) && NET_SLOT_console_get_slot() != slot)
            queue_takeover(NET_SLOT_get_start(slot), true);
    }
    if (recovery_io) recovery_io->leave();
    else {
        ::dk::NET_SESSION_leave();
        if (net_anet_context() == context && recovery_generation == generation) ::dk::NET_done();
    }
}

void NET_ROUND_init() {
    log(0x65, 0x8000, original_data::str_006113C8);
    net_round_number() = 1;
    round_stats_active() = 1;
    quit_pending() = 0;
    quit_runcode() = 0;
    waiting_for_round() = 0;
    sent_summary = {};
    reset_recovery();
    std::fill(std::begin(troubled_slots()), std::end(troubled_slots()), 0);
    std::fill(std::begin(future_ready()), std::end(future_ready()), 0);
    std::fill(std::begin(incoming_ready()), std::end(incoming_ready()), 0);
    lap_total() = 0;
    lap_min() = UINT32_MAX;
    lap_max() = 0;
    completion_total() = 0;
    completion_min() = UINT32_MAX;
    completion_max() = 0;
    if (::dk::NET_multiplay() && net_anet_context()) ::dk::NET_poll_thread();
}

void NET_ROUND_ingame() {
    ::dk::NET_poll_dethread();
}

void NET_ROUND_done() {
    loading_poll::EndScope(false);
    world_sync::End();
    reset_recovery();
    waiting_for_round() = 0;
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
    const auto abort_capture = [](const char* reason) {
        log(0xDC, 1, "Multiplayer round failed: %s", reason);
        waiting_for_round() = 0;
        game_runcode() = 0;
        ::dk::NET_done();
        return 0;
    };
    if (*send_pending) {
        NET_ROUND_laptime();
        NET_ROUND_progress();
        if (!world_sync::Active()) return abort_capture("observer was not initialized");
        if (!NET_ROUND_pack_orders()) return abort_capture(world_sync::LastError().c_str());
        ::dk::NET_send_round();
        *send_pending = 0;
        waiting_for_round() = 1;
    }
    if (NET_ROUND_complete() && waiting_for_round()) {
        NET_ROUND_get_number();
        completion_time() = now() - lap_started();
        if (!world_sync::Healthy()) return abort_capture(world_sync::LastError().c_str());
        for (int slot = 0; slot < slot_count; ++slot) {
            if (!NET_SLOT_valid(slot)) continue;
            const auto* data = net_round_incoming()[slot].bytes;
            const world_sync::Summary remote{net_round_number(),
                round_wire::Read<std::uint32_t>(data + round_wire::cycle),
                round_wire::Read<std::uint64_t>(data + round_wire::hash)};
            world_sync::Compare(sent_summary, remote, slot, NET_SLOT_get_start(slot));
        }
        if (quit_pending()) {
            log(0xDC, 4, original_data::str_006114B0, quit_runcode());
            game_runcode() = quit_runcode();
        }
        if (!NET_ROUND_unpack_orders()) return abort_capture("round preflight failed");
        waiting_for_round() = 0;
    }
    const bool changed = ::dk::NET_SESSION_current_change() != 0;
    bool ended = false;
    if (changed) {
        int players = 0;
        for (int slot = 0; slot < slot_count; ++slot) players += NET_SLOT_valid(slot);
        if (players < 2) {
            ended = true;
            NET_ROUND_continue_solo();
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
    if (recovery.running || recovery.leaving || !::dk::NET_multiplay()) return;
    log(0x1AC, 0x1000, original_data::str_006116A4);
    Display_AddMessage(original_data::str_00611690);
    if (!::dk::NET_SESSION_console_ishost()) {
        NET_ROUND_continue_solo();
        return;
    }

    recovery.running = true;
    recovery.confirmed.fill(false);
    recovery.awaiting = 0;
    recovery.context = net_anet_context();
    const auto* context = recovery.context;
    const auto generation = recovery_generation;
    const auto round = net_round_number();
    const auto same_match = [&] {
        return recovery_generation == generation && net_anet_context() == context &&
               ::dk::NET_multiplay() && round_stats_active();
    };
    const auto release = [&] {
        if (same_match()) {
            recovery.running = recovery.accepting = false;
            recovery.awaiting = 0;
        }
    };
    const auto notify = [&] {
        if (!same_match()) return;
        const IGI_NETWORK_EVENT event{2, {}};
        IGI_TriggerNetworkEvent(&event);
    };
    const auto solo = [&] {
        notify();
        if (same_match()) NET_ROUND_continue_solo();
    };
    const auto clock = recovery_io ? recovery_io->clock : now;
    const auto pump = recovery_io ? recovery_io->poll : ::dk::NET_poll;
    const auto request = recovery_io ? recovery_io->request : ::dk::NET_request_initial_round_from;
    const auto kick = recovery_io ? recovery_io->kick : ::dk::NET_SESSION_kick;
    const auto surviving = [](int slot) {
        return NET_SLOT_valid(slot) && NET_SLOT_console_get_slot() != slot && !troubled_slots()[slot];
    };
    unsigned survivors = 0;
    for (int slot = 0; slot < slot_count; ++slot) {
        if (surviving(slot)) {
            survivors |= 1U << slot;
            recovery.expected[slot] = NET_SLOT_get_ID(slot);
        }
    }
    if (!survivors) {
        log(0x1CE, 0x1000, original_data::str_00611658);
        solo();
        return;
    }
    log(0x1DA, 0x1000, original_data::str_00611634);
    log(0x1DB, 0x1000, original_data::str_00611624, std::bit_cast<int>(round));
    const auto started = clock();
    recovery.accepting = true;
    for (int slot = 0; slot < slot_count; ++slot) {
        if (!(survivors & (1U << slot)) || !surviving(slot) ||
            NET_SLOT_get_ID(slot) != recovery.expected[slot]) continue;
        recovery.awaiting |= 1U << slot;
        request(recovery.expected[slot]);
        if (!same_match()) return;
    }
    for (;;) {
        pump();
        if (!same_match()) return;
        if (net_round_number() != round) {
            release();
            return;
        }
        bool any = false, missing = false, mismatch = false;
        for (int slot = 0; slot < slot_count; ++slot) {
            if (!(recovery.awaiting & (1U << slot)) || !surviving(slot) ||
                NET_SLOT_get_ID(slot) != recovery.expected[slot]) continue;
            any = true;
            if (!recovery.confirmed[slot]) missing = true;
            else if (reported_round()[slot] != round) {
                log(0x210, 0x1000, original_data::str_006115C8, slot,
                    std::bit_cast<int>(reported_round()[slot]));
                mismatch = true;
            }
        }
        if (!any || mismatch) {
            if (mismatch) log(0x21A, 0x1000, original_data::str_006115B8);
            solo();
            return;
        }
        if (!missing) break;
        if (clock() - started >= 5000U) {
            log(0x1FB, 0x1000, original_data::str_006115FC);
            solo();
            return;
        }
    }
    recovery.accepting = false;

    struct Kick { int slot, start; std::uint16_t id; };
    std::array<Kick, slot_count> kicks{};
    std::size_t count = 0;
    for (int slot = 0; slot < slot_count; ++slot) {
        if (NET_SLOT_valid(slot) && slot != NET_SLOT_console_get_slot() && troubled_slots()[slot]) {
            const int start = NET_SLOT_get_start(slot);
            kicks[count++] = {slot, start, NET_SLOT_get_ID(slot)};
            if (remote_human(start)) recovery.departed_at[start] = slot + 1;
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto& entry = kicks[i];
        if (NET_SLOT_valid(entry.slot) && NET_SLOT_get_ID(entry.slot) == entry.id) kick(entry.id);
        if (!same_match()) return;
    }
    for (int slot = 0; slot < slot_count; ++slot) {
        for (int start = 0; start < slot_count; ++start)
            if (recovery.departed_at[start] == slot + 1) queue_takeover(start, false);
    }
    log(0x23D, 0x1000, original_data::str_006115A4);
    notify();
    release();
}

void NET_ROUND_player_departed(int slot, std::uint16_t id, int start) {
    if (slot < 0 || slot >= slot_count || slot == NET_SLOT_console_get_slot() ||
        id == NET_SESSION_console_get_ID() || id == 0xFA01 || NET_SLOT_valid(slot) ||
        (recovery.departed_seen[slot] && recovery.departed_id[slot] == id)) return;
    recovery.departed_seen[slot] = true;
    recovery.departed_id[slot] = id;
    incoming_ready()[slot] = future_ready()[slot] = troubled_slots()[slot] = 0;
    net_round_incoming()[slot] = net_round_future()[slot] = previous()[slot] = {};
    recovery.awaiting &= ~(1U << slot);
    recovery.confirmed[slot] = false;
    if (remote_human(start)) {
        SyncStr_ForgetTeam(start);
        if (::dk::NET_SESSION_console_ishost()) recovery.departed_at[start] = slot + 1;
    }
    if (::dk::NET_SESSION_console_ishost() && !recovery.running && !recovery.leaving)
        NET_ROUND_handle_disconnect();
}

void NET_ROUND_note_initial_round(int slot, std::uint32_t round) {
    if (!recovery.accepting || recovery.context != net_anet_context() || !::dk::NET_multiplay() ||
        slot < 0 || slot >= slot_count || !(recovery.awaiting & (1U << slot)) ||
        !NET_SLOT_valid(slot) || NET_SLOT_get_ID(slot) != recovery.expected[slot] ||
        recovery.confirmed[slot]) return;
    recovery.confirmed[slot] = true;
    reported_round()[slot] = round;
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
    const auto delta = round - net_round_number();
    if (slot == -1) {
        // Native omits the %d argument, so its value is indeterminate. Print the
        // received round without reading an unwritten argument.
        log(0x29C, 2, original_data::str_00611744, std::bit_cast<int>(round));
    } else if (delta == 0) {
        if (incoming_ready()[slot]) {
            log(0x2AF, 0x8000, original_data::str_00611708);
        } else {
            incoming_ready()[slot] = 1;
            copy_payload(net_round_incoming()[slot], *payload);
        }
    } else if (delta == 1) {
        if (future_ready()[slot]) {
            log(0x2C1, 0x8000, original_data::str_006116EC);
        } else {
            future_ready()[slot] = 1;
            copy_payload(net_round_future()[slot], *payload);
        }
    } else if (delta > INT32_MAX) {
        log(0x2A3, 0x8000, original_data::str_00611728, slot);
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
    if (world_sync::Active() && !world_sync::SealRound(net_round_number(), sent_summary)) return 0;
    outgoing() = {};
    auto* data = outgoing().bytes;
    const int length = NET_ROUND_push_order(data + round_wire::orders, round_wire::packing_budget);
    write_wire(data + round_wire::count, static_cast<std::uint32_t>(length));
    if (world_sync::Active()) {
        write_wire(data + round_wire::cycle, sent_summary.cycle);
        write_wire(data + round_wire::hash, sent_summary.hash);
    }
    return 1;
}

int NET_ROUND_unpack_orders() {
    for (int slot = 0; slot < slot_count; ++slot) {
        if (!NET_SLOT_valid(slot)) continue;
        const auto* data = net_round_incoming()[slot].bytes;
        const auto length = read_wire<std::uint32_t>(data + round_wire::count);
        const char* reason = !incoming_ready()[slot] ? "missing round" :
            length > round_wire::capacity ? "invalid order byte count" :
            round_wire::OrdersError({data + round_wire::orders, length}, NET_SLOT_get_start(slot),
                                    NET_SLOT_get_ID(slot) == NET_SESSION_current_get_host_ID());
        if (reason) {
            log(0x345, 1, "Invalid multiplayer round packet: sender=%u length=%u (%s)",
                unsigned{NET_SLOT_get_ID(slot)}, length, reason);
            return 0;
        }
    }
    for (int slot = 0; slot < slot_count; ++slot) {
        if (!NET_SLOT_valid(slot)) continue;
        const auto* data = net_round_incoming()[slot].bytes;
        const auto length = read_wire<std::uint32_t>(data + round_wire::count);
        const auto* first = data + round_wire::orders;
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
    auto* data = packet + round_wire::order_header;
    if (team != expected_team) {
        log_site(0x345);
        const auto* actual_name = Team_GetPlayerNameString(team);
        const auto* expected_name = Team_GetPlayerNameString(expected_team);
        tlog(1, original_data::str_0061176C, expected_name, expected_team, actual_name, team);
    }
    auto* order = Orders_AllocOrder(type, type == list_order ? 12 : length, team);
    if (!order) return data + length * (type == list_order ? sizeof(std::int32_t) : 1);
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
