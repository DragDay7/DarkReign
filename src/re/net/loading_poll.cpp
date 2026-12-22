#include "net/loading_poll.h"

#include "core/dk_imports.h"
#include "core/dk_globals.h"
#include "net/net.h"
#include "net/net_trans.h"
#include "net/round_wire.h"

#include "aneterr.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <utility>

namespace dk::loading_poll {
namespace {

thread_local QueueEvent callback_queue = nullptr;
thread_local void* callback_state = nullptr;
unsigned synchronous_depth = 0;
std::uint64_t generation = 0;
constexpr std::uint16_t player_data_tag = 0x3864;

using Clock = std::chrono::steady_clock;
constexpr std::size_t event_count_limit = 1024;
constexpr std::size_t byte_limit = 4U * 1024U * 1024U;
constexpr auto idle_interval = std::chrono::milliseconds(100);
constexpr int reliable_flag = 1;
enum class State { idle, starting, running, stopping };

struct Worker {
    std::mutex mutex;
    std::condition_variable changed;
    std::thread thread;
    State state = State::idle;
    bool stop = false, started = false, acquired = false;
    bool session_lost = false;
    const char* error = nullptr;
    std::deque<Event> inbox;
    std::deque<Reliable> retry;
    std::size_t inbox_bytes = 0;
    Counters counters{};
    void* context = nullptr;
    std::uint64_t generation = 0;
    Transport transport{};
    Frozen frozen{};
    ~Worker() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        changed.notify_all();
        if (thread.joinable()) thread.join();
    }
};

Worker worker;
const Transport* test_transport = nullptr;
bool scope = false, scope_failed = false, delivering = false;
unsigned main_accesses = 0;

bool Current(void* context, std::uint64_t epoch) {
    return net_anet_context() == context && Generation() == epoch && NET_multiplay();
}

void FailLocked(const char* error) {
    if (!worker.error) {
        worker.error = error;
        ++worker.counters.failures;
    }
    worker.stop = true;
    worker.changed.notify_all();
}

void Queue(void*, Event&& event) {
    std::lock_guard lock(worker.mutex);
    if (worker.error) return;
    if (event.kind == Kind::terminal) {
        FailLocked(event.reason ? event.reason : "ANet receive failed during loading");
        return;
    }
    const auto bytes = sizeof(Event) + event.player_data.size();
    if (worker.inbox.size() + worker.retry.size() >= event_count_limit ||
        bytes + worker.inbox_bytes + worker.retry.size() * sizeof(Reliable) > byte_limit) {
        FailLocked("loading event queue capacity exceeded");
        return;
    }
    worker.inbox.push_back(std::move(event));
    if (worker.inbox.back().kind == Kind::session_lost) worker.session_lost = true;
    worker.inbox_bytes += bytes;
    ++worker.counters.queued;
}

bool Stopped() {
    std::lock_guard lock(worker.mutex);
    return worker.stop;
}

bool FlushRetries(void* context, const Transport& transport, std::uint16_t id) {
    for (unsigned burst = 0; burst < 64 && !worker.retry.empty() && !Stopped(); ++burst) {
        const auto& packet = worker.retry.front();
        const auto result = transport.send(context, id, packet.to, reliable_flag, packet.bytes.data(), packet.length);
        if (result == dp_RES_FULL) return true;
        if (result != dp_RES_OK) {
            std::lock_guard lock(worker.mutex);
            FailLocked("ANet reliable send failed during loading");
            return false;
        }
        worker.retry.pop_front();
    }
    return true;
}

bool Answer(const Event& event, const Frozen& frozen) {
    if (event.kind != Kind::packet || event.length != 2) return false;
    const auto tag = round_wire::Read<std::uint16_t>(event.packet.data());
    if (tag != 0x5149 && tag != 0x5144) return false;
    Reliable reply{};
    if (tag == 0x5144) reply = frozen.media_reply;
    else {
        round_wire::Write(reply.bytes.data(), std::uint16_t{0x4149});
        round_wire::Write(reply.bytes.data() + 2, frozen.round);
        reply.length = 6;
    }
    reply.to = event.from;
    std::lock_guard lock(worker.mutex);
    if (worker.inbox.size() + worker.retry.size() >= event_count_limit ||
        worker.inbox_bytes + (worker.retry.size() + 1) * sizeof(Reliable) > byte_limit) {
        FailLocked("loading reliable queue capacity exceeded");
        return true;
    }
    worker.retry.push_back(reply);
    return true;
}

void Work(void* context, Transport transport, Frozen frozen) noexcept {
    try {
        const auto result = transport.activate(context);
        {
            std::lock_guard lock(worker.mutex);
            worker.started = true;
            worker.acquired = result == dp_RES_OK;
            if (worker.acquired) {
                worker.state = State::running;
                ++worker.counters.acquisitions;
            } else FailLocked("ANet loading ownership acquisition failed");
            worker.changed.notify_all();
        }
        OwnerCallbacks callbacks(Queue, nullptr);
        auto last_tick = Clock::now();
        while (!Stopped()) {
            const auto time = Clock::now();
            {
                std::lock_guard lock(worker.mutex);
                ++worker.counters.service_ticks;
                worker.changed.notify_all();
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(time - last_tick).count();
                worker.counters.max_idle_gap_ms =
                    std::max(worker.counters.max_idle_gap_ms, static_cast<std::uint64_t>(elapsed));
            }
            last_tick = time;
            if (!FlushRetries(context, transport, frozen.id)) break;
            bool idle = false;
            for (unsigned burst = 0; burst < 64 && !Stopped(); ++burst) {
                Event event;
                if (!Receive(context, event, transport.read) || event.kind == Kind::transient) {
                    idle = true;
                    break;
                }
                const auto kind = event.kind;
                if (!Answer(event, frozen)) Queue(nullptr, std::move(event));
                if (kind == Kind::session_lost) {
                    std::lock_guard lock(worker.mutex);
                    worker.stop = true;
                    break;
                }
            }
            if (!FlushRetries(context, transport, frozen.id)) break;
            if (idle) {
                std::unique_lock lock(worker.mutex);
                worker.changed.wait_for(lock, idle_interval, [] { return worker.stop; });
            }
        }
    } catch (...) {
        std::lock_guard lock(worker.mutex);
        worker.started = true;
        FailLocked("loading worker could not retain received data");
    }
}

} // namespace

OwnerCallbacks::OwnerCallbacks(QueueEvent queue, void* state) noexcept
    : previous_queue_(std::exchange(callback_queue, queue)),
      previous_state_(std::exchange(callback_state, state)) {}

OwnerCallbacks::~OwnerCallbacks() {
    callback_queue = previous_queue_;
    callback_state = previous_state_;
}

SynchronousOperation::SynchronousOperation() noexcept { ++synchronous_depth; }
SynchronousOperation::~SynchronousOperation() { --synchronous_depth; }
bool SynchronousPending() noexcept { return synchronous_depth != 0; }
bool OwnerThread() noexcept { return callback_queue != nullptr; }
std::uint64_t Generation() noexcept { return generation; }
void AdvanceGeneration() noexcept { ++generation; }

bool Defer(void (*callback)(const Event&), std::uintptr_t token, long argument,
           std::span<const std::byte> bytes) {
    if (!OwnerThread()) return false;
    Event event{};
    if (bytes.size() > event.packet.size()) {
        event.kind = Kind::terminal;
        event.result = dp_RES_BADSIZE;
        event.reason = "loading callback record exceeds capacity";
    } else {
        event.kind = Kind::callback;
        event.callback = callback;
        event.token = token;
        event.argument = argument;
        event.length = static_cast<std::uint32_t>(bytes.size());
        if (!bytes.empty()) std::memcpy(event.packet.data(), bytes.data(), bytes.size());
    }
    callback_queue(callback_state, std::move(event));
    return true;
}

bool FailOwnerCallback() {
    if (!OwnerThread()) return false;
    Event event{};
    event.kind = Kind::terminal;
    event.result = dp_RES_BAD;
    event.reason = "synchronous ANet callback ran during loading ownership";
    callback_queue(callback_state, std::move(event));
    return true;
}

bool Receive(void* context, Event& out) {
    return Receive(context, out, anet::dpReceive);
}

bool Receive(void* context, Event& out, ReadBuffer read) {
    out = {};
    for (int attempt = 0; attempt < 7; ++attempt) {
        out.length = static_cast<std::uint32_t>(out.packet.size());
        out.result = read(context, &out.from, &out.to, 0, out.packet.data(), &out.length);
        if (out.result != dp_RES_EMPTY) break;
    }
    if (out.result != dp_RES_OK) {
        out.length = 0;
        if (out.result == dp_RES_EMPTY) return false;
        out.kind = out.result == dp_RES_HOST_NOT_RESPONDING ? Kind::session_lost :
            out.result == dp_RES_AGAIN ? Kind::transient : Kind::terminal;
        return true;
    }
    out.kind = Kind::packet;
    const auto invalid = [&](const char* reason) {
        out.kind = Kind::invalid;
        out.reason = reason;
        return true;
    };
    std::uint16_t tag = 0;
    if (out.length < sizeof(tag) || out.length > out.packet.size()) return invalid("invalid packet length");
    std::memcpy(&tag, out.packet.data(), sizeof(tag));
    if (tag != player_data_tag) return true;
    AnetPlayerData record{};
    if (out.length != sizeof(tag) + sizeof(record)) return invalid("invalid player data header");
    std::memcpy(&record, out.packet.data() + sizeof(tag), sizeof(record));
    if (record.length > 1'000'000U || (record.length && !record.data))
        return invalid("invalid player data length or pointer");
    if (record.length) {
        const auto* begin = static_cast<const std::byte*>(record.data);
        out.player_data.assign(begin, begin + record.length);
    }
    // The queued record never owns or retains the ANet buffer pointer.
    record.data = nullptr;
    std::memcpy(out.packet.data() + sizeof(tag), &record, sizeof(record));
    return true;
}

bool Running() noexcept {
    std::lock_guard lock(worker.mutex);
    return worker.state != State::idle;
}

bool Start(void* context) {
    if (!context || !NET_multiplay()) return true;
    if (context != net_anet_context()) return false;
    {
        std::lock_guard lock(worker.mutex);
        if (worker.state != State::idle) return worker.context == context;
    }
    if (SynchronousPending() || delivering) return false;
    try {
        worker.transport = test_transport ? *test_transport : Transport{anet::_daoot, anet::dpReceive, anet::dpSend};
        std::unique_lock lock(worker.mutex);
        worker.context = context;
        worker.generation = Generation();
        worker.stop = worker.started = worker.acquired = false;
        worker.error = nullptr;
        worker.state = State::starting;
        lock.unlock();
        worker.frozen = TakeReliable(worker.retry, !test_transport);
        lock.lock();
        if (worker.inbox.size() + worker.retry.size() > event_count_limit ||
            worker.inbox_bytes + worker.retry.size() * sizeof(Reliable) > byte_limit) {
            FailLocked("loading handoff queue capacity exceeded");
        } else {
            worker.thread = std::thread(Work, context, worker.transport, worker.frozen);
            worker.changed.wait(lock, [] { return worker.started; });
            if (worker.acquired && !worker.error) return true;
        }
    } catch (...) {
        std::lock_guard lock(worker.mutex);
        FailLocked("loading worker could not start");
    }
    Stop(true);
    return false;
}

void Stop(bool deliver) {
    if (FailOwnerCallback()) return;
    const char* error = nullptr;
    void* context = worker.context;
    const auto epoch = worker.generation;
    if (Running()) {
        {
            std::lock_guard lock(worker.mutex);
            worker.stop = true;
            worker.state = State::stopping;
        }
        worker.changed.notify_all();
        const bool joined = worker.thread.joinable();
        if (joined) worker.thread.join();
        if (worker.acquired && Current(context, epoch) && worker.transport.activate(context) != dp_RES_OK) {
            worker.error = "ANet loading ownership restore failed";
            std::lock_guard lock(worker.mutex);
            ++worker.counters.failures;
        }
        if (Current(context, epoch)) ReturnReliable(worker.retry);
        else worker.retry.clear();
        {
            std::lock_guard lock(worker.mutex);
            if (joined) ++worker.counters.joins;
            error = std::exchange(worker.error, nullptr);
            worker.state = State::idle;
        }
    }
    if (error) {
        scope_failed = true;
        ReportFailure(error);
    }
    if (!deliver || !Current(context, epoch) || scope_failed) {
        worker.inbox.clear();
        worker.inbox_bytes = 0;
        worker.session_lost = false;
        return;
    }
    // Resources/chat callbacks are not ready until the loading scope ends.
    if (scope || delivering) return;
    auto events = std::move(worker.inbox);
    worker.inbox.clear();
    worker.inbox_bytes = 0;
    worker.session_lost = false;
    delivering = true;
    std::size_t count = 0;
    for (auto& event : events) {
        if (!Current(context, epoch)) break;
        Dispatch(event);
        ++count;
    }
    delivering = false;
    std::lock_guard lock(worker.mutex);
    worker.counters.delivered += count;
}

bool InScope() noexcept { return scope; }
bool Failed() noexcept { return scope_failed; }

bool BeginScope() {
    if (scope) return !Failed();
    scope_failed = false;
    if (!net_anet_context() || !NET_multiplay()) return true;
    scope = true;
    if (Start(net_anet_context())) return true;
    if (!scope_failed) ReportFailure("loading ownership could not start");
    scope_failed = true;
    return false;
}

void EndScope(bool deliver) {
    scope = false;
    Stop(deliver);
}

MainAccess::MainAccess() {
    if (FailOwnerCallback()) return;
    context_ = net_anet_context();
    generation_ = Generation();
    ++main_accesses;
    counted_ = true;
    if (Running()) Stop(true);
    valid_ = net_anet_context() == context_ && Generation() == generation_ &&
        !(scope && (Failed() || worker.session_lost));
}

MainAccess::~MainAccess() {
    if (!counted_ || --main_accesses || !scope || Failed() || worker.session_lost ||
        !Current(context_, generation_) || SynchronousPending()) return;
    if (!Start(context_)) {
        if (!scope_failed) ReportFailure("loading ownership could not resume");
        scope_failed = true;
    }
}

Counters Statistics() noexcept {
    std::lock_guard lock(worker.mutex);
    return worker.counters;
}

void SetTestTransport(const Transport* transport) noexcept {
    if (!Running()) {
        test_transport = transport;
        scope_failed = false;
    }
}

bool WaitForServiceTicks(std::uint64_t ticks, unsigned timeout_ms) {
    std::unique_lock lock(worker.mutex);
    return worker.changed.wait_for(lock, std::chrono::milliseconds(timeout_ms),
        [&] { return worker.counters.service_ticks >= ticks || worker.stop; }) &&
        worker.counters.service_ticks >= ticks;
}

bool WaitForStopRequest(unsigned timeout_ms) {
    std::unique_lock lock(worker.mutex);
    return worker.changed.wait_for(lock, std::chrono::milliseconds(timeout_ms), [] { return worker.stop; });
}

} // namespace dk::loading_poll
