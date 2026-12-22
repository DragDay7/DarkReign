#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <vector>

namespace dk::loading_poll {

enum class Kind { empty, packet, session_lost, transient, terminal, invalid, callback };
struct Event {
    Kind kind = Kind::empty;
    std::int32_t result = 0;
    std::uint16_t from = 0, to = 0;
    std::uint32_t length = 0;
    std::array<std::uint8_t, 255> packet{};
    std::vector<std::byte> player_data;
    void (*callback)(const Event&) = nullptr;
    std::uintptr_t token = 0;
    long argument = 0;
    const char* reason = nullptr;
};

using ReadBuffer = int (*)(void*, std::uint16_t*, std::uint16_t*, int, void*, std::uint32_t*);
using QueueEvent = void (*)(void*, Event&&);

struct Reliable {
    std::uint16_t to = 0;
    std::uint32_t length = 0;
    std::array<std::uint8_t, 255> bytes{};
};

struct Frozen {
    std::uint16_t id = 0;
    std::uint32_t round = 0;
    Reliable media_reply;
};

struct Counters {
    std::uint64_t acquisitions, service_ticks, max_idle_gap_ms, queued, delivered, failures, joins;
};

struct Transport {
    int (*activate)(void*);
    ReadBuffer read;
    int (*send)(void*, std::uint16_t, std::uint16_t, int, const void*, std::uint32_t);
};

class MainAccess {
public:
    MainAccess();
    ~MainAccess();
    MainAccess(const MainAccess&) = delete;
    MainAccess& operator=(const MainAccess&) = delete;
    bool Valid() const noexcept { return valid_; }
private:
    void* context_ = nullptr;
    std::uint64_t generation_ = 0;
    bool valid_ = false, counted_ = false;
};

class OwnerCallbacks {
public:
    OwnerCallbacks(QueueEvent queue, void* state) noexcept;
    ~OwnerCallbacks();
    OwnerCallbacks(const OwnerCallbacks&) = delete;
    OwnerCallbacks& operator=(const OwnerCallbacks&) = delete;
private:
    QueueEvent previous_queue_;
    void* previous_state_;
};

class SynchronousOperation {
public:
    SynchronousOperation() noexcept;
    ~SynchronousOperation();
    SynchronousOperation(const SynchronousOperation&) = delete;
    SynchronousOperation& operator=(const SynchronousOperation&) = delete;
};

bool SynchronousPending() noexcept;
bool OwnerThread() noexcept;
bool Defer(void (*callback)(const Event&), std::uintptr_t token, long argument, std::span<const std::byte> bytes);
bool FailOwnerCallback();
bool Receive(void* context, Event& out);
bool Receive(void* context, Event& out, ReadBuffer read);
void Dispatch(Event& event);
std::size_t Drain(std::span<Event> events, void* context, std::uint64_t generation);
std::uint64_t Generation() noexcept;
void AdvanceGeneration() noexcept;
bool Start(void* context);
void Stop(bool deliver);
bool Running() noexcept;
bool BeginScope();
void EndScope(bool deliver);
bool InScope() noexcept;
bool Failed() noexcept;
Counters Statistics() noexcept;
void SetTestTransport(const Transport* transport) noexcept;
bool WaitForServiceTicks(std::uint64_t ticks, unsigned timeout_ms);
bool WaitForStopRequest(unsigned timeout_ms);
Frozen TakeReliable(std::deque<Reliable>& packets, bool real_transport);
void ReturnReliable(std::deque<Reliable>& packets);
void ReportFailure(const char* reason);

} // namespace dk::loading_poll
