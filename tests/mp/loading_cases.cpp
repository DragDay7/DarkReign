#include "core/dk_data.h"
#include "core/dk_globals.h"
#include "net/loading_poll.h"
#include "net/net.h"
#include "net/net_round.h"
#include "net/net_session.h"
#include "net/net_trans.h"
#include "net/round_wire.h"

#include "aneterr.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <utility>

namespace {

namespace poll = dk::loading_poll;

struct Fake {
    unsigned reads = 0;
    std::array<std::byte, 3> borrowed{std::byte{1}, std::byte{2}, std::byte{3}};
};

int Read(void* context, std::uint16_t* from, std::uint16_t* to, int, void* packet, std::uint32_t* length) {
    auto& fake = *static_cast<Fake*>(context);
    auto* out = static_cast<std::uint8_t*>(packet);
    *from = 201;
    *to = 101;
    switch (++fake.reads) {
    case 1: {
        constexpr unsigned tag = 0x3864;
        out[0] = tag & 255;
        out[1] = tag >> 8;
        const dk::AnetPlayerData record{3, 201, 47, fake.borrowed.data()};
        std::memcpy(out + 2, &record, sizeof(record));
        *length = 2 + sizeof(record);
        return dp_RES_OK;
    }
    case 2:
        fake.borrowed.fill(std::byte{99});
        out[0] = 0x43;
        out[1] = 0x51;
        *length = 2;
        return dp_RES_OK;
    case 3: {
        out[0] = 0x64;
        out[1] = 0x38;
        const dk::AnetPlayerData record{3, 201, 47, nullptr};
        std::memcpy(out + 2, &record, sizeof(record));
        *length = 2 + sizeof(record);
        return dp_RES_OK;
    }
    case 4:
        *length = 1;
        return dp_RES_OK;
    case 5:
        return dp_RES_BAD;
    case 6:
        return dp_RES_HOST_NOT_RESPONDING;
    default:
        return dp_RES_EMPTY;
    }
}

int current_context, replacement_context, lost_count;
std::thread::id dispatcher;
std::vector<int> deliveries;

void Deliver(const poll::Event& event) {
    if (std::this_thread::get_id() != dispatcher) {
        deliveries.push_back(-1);
        return;
    }
    deliveries.push_back(event.packet[0]);
}

void Lost() {
    if (std::this_thread::get_id() == dispatcher) ++lost_count;
    dk::net_anet_context() = &replacement_context;
    poll::AdvanceGeneration();
}

enum class Mode { idle, delivery, blocked, receive_error, event_cap, byte_cap, activate_error };
struct WorkerFake {
    std::mutex mutex;
    std::condition_variable changed;
    Mode mode = Mode::idle;
    unsigned reads = 0, acquisitions = 0, restores = 0, send_calls = 0;
    bool release = false, correct_thread = true;
    std::vector<std::uint8_t> bytes;
    std::vector<poll::Reliable> transmitted;
};

int Activate(void* context) {
    auto& test = *static_cast<WorkerFake*>(context);
    std::lock_guard lock(test.mutex);
    if (std::this_thread::get_id() == dispatcher) ++test.restores;
    else ++test.acquisitions;
    return test.mode == Mode::activate_error ? dp_RES_BAD : dp_RES_OK;
}

int WorkerRead(void* context, std::uint16_t* from, std::uint16_t* to, int, void* buffer, std::uint32_t* length) {
    auto& test = *static_cast<WorkerFake*>(context);
    std::unique_lock lock(test.mutex);
    test.correct_thread &= std::this_thread::get_id() != dispatcher;
    const unsigned n = ++test.reads;
    test.changed.notify_all();
    auto* out = static_cast<std::uint8_t*>(buffer);
    *from = 201;
    *to = 101;
    *length = 0;
    if (test.mode == Mode::blocked) {
        test.changed.wait_for(lock, std::chrono::seconds(3), [&] { return test.release; });
        return dp_RES_EMPTY;
    }
    if (test.mode == Mode::receive_error) return dp_RES_BAD;
    if (test.mode == Mode::byte_cap) {
        dk::round_wire::Write(out, std::uint16_t{0x3864});
        const dk::AnetPlayerData data{static_cast<std::uint32_t>(test.bytes.size()), 201, 0, test.bytes.data()};
        std::memcpy(out + 2, &data, sizeof(data));
        *length = 2 + sizeof(data);
        return dp_RES_OK;
    }
    if (test.mode == Mode::event_cap || (test.mode == Mode::delivery && n <= 3)) {
        if (test.mode == Mode::delivery && n == 3) {
            std::array bytes{std::byte{19}};
            poll::Defer(Deliver, 1, 0, bytes);
        }
        dk::round_wire::Write(out, std::uint16_t(n == 1 ? 0x5149 : n == 2 ? 0x5144 : 0x5143));
        *length = 2;
        return dp_RES_OK;
    }
    return dp_RES_EMPTY;
}

int WorkerSend(void* context, std::uint16_t from, std::uint16_t to, int flags,
               const void* buffer, std::uint32_t length) {
    auto& test = *static_cast<WorkerFake*>(context);
    std::lock_guard lock(test.mutex);
    test.correct_thread &= std::this_thread::get_id() != dispatcher && from == 101 && flags == 1;
    if (++test.send_calls == 1) return dp_RES_FULL;
    poll::Reliable packet{};
    packet.to = to;
    packet.length = length;
    std::memcpy(packet.bytes.data(), buffer, length);
    test.transmitted.push_back(packet);
    test.changed.notify_all();
    return dp_RES_OK;
}

const poll::Transport transport{Activate, WorkerRead, WorkerSend};

bool WaitReads(WorkerFake& fake, unsigned count) {
    std::unique_lock lock(fake.mutex);
    return fake.changed.wait_for(lock, std::chrono::seconds(3), [&] { return fake.reads >= count; });
}

} // namespace

bool LoadingEventsCases(const char* packed) {
    using namespace dk;
#ifdef DARKREIGN_RUNTIME_DATA
    std::string error;
    if (!packed || !original_data::LoadFromExecutable(packed, error)) return false;
#else
    (void)packed;
#endif
    std::vector<poll::Event> inbox;
    Fake fake;
    bool empty = false;
    dispatcher = std::this_thread::get_id();
    const auto queue = +[](void* storage, poll::Event&& event) {
        static_cast<std::vector<poll::Event>*>(storage)->push_back(std::move(event));
    };
    std::thread producer([&] {
        poll::OwnerCallbacks callbacks(queue, &inbox);
        poll::Event event;
        std::array bytes{std::byte{7}};
        poll::Defer(Deliver, 1, 0, bytes);
        bytes[0] = std::byte{8};
        poll::Receive(&fake, event, Read);
        queue(&inbox, std::move(event));
        poll::Defer(Deliver, 2, 0, bytes);
        for (int i = 0; i < 5; ++i) {
            poll::Receive(&fake, event, Read);
            queue(&inbox, std::move(event));
        }
        poll::Dispatch(inbox.front());
        empty = !poll::Receive(&fake, event, Read);
        bytes[0] = std::byte{9};
        poll::Defer(Deliver, 3, 0, bytes);
    });
    producer.join();
    const auto check = [](bool condition, const char* text) {
        if (!condition) std::fprintf(stderr, "events: %s\n", text);
        return condition;
    };
    bool ok = check(inbox.size() == 9 && empty && fake.reads == 13 && deliveries.empty(),
                    "FIFO, empty retry and no producer dispatch");
    if (inbox.size() != 9) return false;
    AnetPlayerData owned{};
    std::memcpy(&owned, inbox[1].packet.data() + 2, sizeof(owned));
    ok &= check(owned.data == nullptr && owned.length == 3 && owned.key == 47 &&
                inbox[1].from == 201 && inbox[1].to == 101 &&
                inbox[1].player_data == std::vector{std::byte{1}, std::byte{2}, std::byte{3}} &&
                fake.borrowed[0] == std::byte{99} && inbox[4].kind == poll::Kind::invalid &&
                inbox[5].kind == poll::Kind::invalid && inbox[6].kind == poll::Kind::terminal &&
                inbox[7].kind == poll::Kind::session_lost, "deep owned bytes, malformed packets and receive classes");
    net_console_is_host() = 1; // The transfer receive path does not unpack data on a host.
    g_server_topology = 0;
    net_multiplayer_active() = 1;
    net_anet_context() = &current_context;
    const auto generation = poll::Generation();
    NET_SESSION_current_check_crc();
    NET_register_session_lost(Lost);
    ok &= check(poll::Drain(inbox, &current_context, generation) == 8 &&
                deliveries == std::vector{7, 8} && lost_count == 1 &&
                NET_SESSION_current_check_crc() == 1 && net_anet_context() == &replacement_context,
                "main dispatch, local topology-0 failure, and retired-context stop");
    NET_register_session_lost(nullptr);
    net_anet_context() = nullptr;
    net_multiplayer_active() = 0;
    return ok;
}

bool LoadingWorkerCases(const char* packed) {
    using namespace dk;
#ifdef DARKREIGN_RUNTIME_DATA
    std::string error;
    if (!packed || !original_data::LoadFromExecutable(packed, error)) return false;
#else
    (void)packed;
#endif
    const auto check = [](bool condition, const char* text) {
        if (!condition) std::fprintf(stderr, "loading: %s\n", text);
        return condition;
    };
    dispatcher = std::this_thread::get_id();
    poll::SetTestTransport(&transport);
    bool ok = check(poll::Start(nullptr) && !poll::Running(), "inactive/null start");
    const auto use = [](WorkerFake& fake, Mode mode) {
        poll::SetTestTransport(&transport);
        fake.mode = mode;
        net_multiplayer_active() = 1;
        net_anet_context() = &fake;
        net_console_player_id() = 101;
        net_round_number() = 1234;
    };
    const auto finish = [] {
        poll::EndScope(false);
        net_anet_context() = nullptr;
        net_multiplayer_active() = 0;
        poll::AdvanceGeneration();
    };
    {
        WorkerFake fake;
        use(fake, Mode::idle);
        const auto before = poll::Statistics();
        for (unsigned i = 0; i < 100; ++i) {
            ok &= poll::Start(&fake) && poll::Start(&fake);
            poll::Stop(true);
            poll::Stop(true);
        }
        const auto after = poll::Statistics();
        ok &= check(before.acquisitions + 100 == after.acquisitions && before.joins + 100 == after.joins &&
                    fake.acquisitions == 100 && fake.restores == 100 && !poll::Running(),
                    "100 joined ownership transitions and duplicate calls");
        finish();
    }
    {
        WorkerFake fake;
        use(fake, Mode::delivery);
        NET_SESSION_current_check_crc();
        const auto before = poll::Statistics();
        ok &= check(poll::BeginScope() && WaitReads(fake, 4), "loading started and staged packets");
        NET_poll(); // Explicit main ownership, then resume the unfinished scope.
        ok &= check(poll::Running() && deliveries.empty() && !NET_SESSION_current_check_crc(),
                    "unready loading does not deliver game callbacks");
        ok &= check(poll::WaitForServiceTicks(before.service_ticks + 3, 3000), "delayed load services transport");
        poll::EndScope(true);
        const auto after = poll::Statistics();
        ok &= check(fake.correct_thread && fake.acquisitions == 2 && fake.restores == 2 &&
                    fake.send_calls == 3 && fake.transmitted.size() == 2 && after.queued - before.queued == 2 &&
                    after.delivered - before.delivered == 2 && deliveries == std::vector{19} &&
                    NET_SESSION_current_check_crc() == 1 && !poll::Running(), "safe replies and main-only delivery");
        if (fake.transmitted.size() == 2) {
            const auto& round = fake.transmitted[0];
            const auto& media = fake.transmitted[1];
            ok &= check(round.to == 201 && round.length == 6 &&
                        round_wire::Read<std::uint16_t>(round.bytes.data()) == 0x4149 &&
                        round_wire::Read<std::uint32_t>(round.bytes.data() + 2) == 1234 &&
                        media.to == 201 && media.length == 14 &&
                        round_wire::Read<std::uint16_t>(media.bytes.data()) == 0x4144,
                        "frozen round/media response and reliable retry order");
        }
        finish();
    }
    {
        WorkerFake fake;
        use(fake, Mode::blocked);
        ok &= check(poll::BeginScope() && WaitReads(fake, 1), "worker blocked in bounded receive");
        bool stopped = false;
        std::thread release([&] {
            stopped = poll::WaitForStopRequest(2000);
            std::lock_guard lock(fake.mutex);
            fake.release = true;
            fake.changed.notify_all();
        });
        poll::EndScope(false);
        release.join();
        ok &= check(stopped && fake.restores == 1 && !poll::Running(), "shutdown joins an in-flight receive");
        finish();
    }
    for (const Mode mode : {Mode::receive_error, Mode::event_cap, Mode::byte_cap, Mode::activate_error}) {
        WorkerFake fake;
        use(fake, mode);
        if (mode == Mode::byte_cap) fake.bytes.resize(1'000'000);
        const auto before = poll::Statistics();
        if (poll::BeginScope()) ok &= check(poll::WaitForStopRequest(3000), "worker signals terminal failure");
        poll::EndScope(false);
        const auto after = poll::Statistics();
        ok &= check(poll::Failed() && !poll::Running() && after.joins == before.joins + 1 &&
                    after.failures == before.failures + 1 && after.delivered == before.delivered,
                    "reported receive, capacity or startup failure without delivery");
        finish();
    }
    {
        WorkerFake fake;
        use(fake, Mode::delivery);
        const auto count = deliveries.size();
        ok &= check(poll::BeginScope() && WaitReads(fake, 4), "retired callback staged");
        net_anet_context() = &replacement_context;
        poll::AdvanceGeneration();
        poll::EndScope(true);
        ok &= check(deliveries.size() == count && fake.restores == 0 &&
                    net_anet_context() == &replacement_context, "no delivery or ownership restore to retired generation");
        finish();
    }
    poll::SetTestTransport(nullptr);
#ifdef _WIN32
    const bool ephemeral = SetEnvironmentVariableA("DARKREIGN_ANET_EPHEMERAL_PORT", "1") != 0;
#else
    const bool ephemeral = ::setenv("DARKREIGN_ANET_EPHEMERAL_PORT", "1", 1) == 0;
#endif
    if (!check(ephemeral && NET_init(1), "real private LAN transport")) return false;
    const auto before = poll::Statistics();
    NET_poll_thread();
    ok &= check(!poll::Failed() && poll::WaitForServiceTicks(before.service_ticks + 2, 3000),
                "live transport serviced an idle load");
    NET_poll_dethread();
    NET_poll();
    const auto joined = poll::Statistics();
    const bool closed = NET_done() != 0;
    const auto destroyed = poll::Statistics();
    ok &= check(closed && !poll::Running() && !net_anet_context() &&
                joined.acquisitions == before.acquisitions + 1 && joined.joins == before.joins + 1 &&
                destroyed.service_ticks == joined.service_ticks && joined.failures == before.failures,
                "real thread restored to main and stopped before destroy");
    std::printf("loading live: acquisitions=%llu ticks=%llu max_gap_ms=%llu joins=%llu failures=%llu\n",
                static_cast<unsigned long long>(joined.acquisitions - before.acquisitions),
                static_cast<unsigned long long>(joined.service_ticks - before.service_ticks),
                static_cast<unsigned long long>(joined.max_idle_gap_ms),
                static_cast<unsigned long long>(joined.joins - before.joins),
                static_cast<unsigned long long>(joined.failures - before.failures));
    return ok;
}
