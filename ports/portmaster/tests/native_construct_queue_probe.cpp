#include "sim/building_actor_record.h"
#include "sim/unitmisc.h"

#include <array>
#include <bit>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
constexpr portmaster::LegacyWord limits = 0x006441B8U;
constexpr portmaster::LegacyWord total = 0x006441C0U;
constexpr portmaster::LegacyWord counters = 0x006441C4U;
constexpr portmaster::LegacyWord entries = 0x006444E4U;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool rejects(const auto& action) {
    try { action(); }
    catch (const std::logic_error&) { return true; }
    return false;
}

void check(portmaster::EnginePlatform& platform) {
    auto& memory = platform.memory();
    const auto word = [&](portmaster::LegacyWord address) {
        return std::bit_cast<int>(portmaster::load_word(memory.resolve(address, 4)));
    };
    install_unit_construct_queue_bindings(platform);
    const auto init = orig_fn<decltype(&Units_InitConstructQueues)>(0x0046CB40U);
    const auto append = orig_fn<decltype(&Units_AddToConstructQueue)>(0x0046DDD0U);
    const auto remove = orig_fn<void (*)(const BUILDING*)>(0x0046DFB0U);
    const auto clear = orig_fn<decltype(&Units_ClearConstructQueue)>(0x0046DF90U);
    const auto by_type = orig_fn<decltype(&Units_NumberOnConstructQueue)>(0x0046E220U);
    const auto by_type_and_actor = orig_fn<decltype(&Units_NumberOnConstructQueueForBuilding)>(0x0046E230U);
    const auto by_actor = orig_fn<decltype(&Units_QueuedOrdersForBuilding)>(0x0046E260U);
    BUILDING a{}, b{}, c{};
    a.id = 105;
    b.id = 106;
    c.id = 107;
    require(rejects([&] { remove(&a); }) && rejects([&] { append(7, a.id); }) && !word(total),
            "Uninitialized queue accepted or mutated an order");
    init();
    require(word(limits) == 80 && word(limits + 4) == 10 && !word(total) && !by_type(199),
            "Stock initialization did not set caps and clear counters");
    remove(nullptr);
    remove(&a);
    require(!by_actor(a.id) && !word(total), "Initialized-empty deletion was not a no-op");

    require(append(7, a.id) && append(7, a.id) && append(8, b.id) && append(7, -1) &&
            append(12, a.id) && append(8, b.id) && append(199, a.id) && append(7, c.id) &&
            word(total) == 8 && by_type(7) == 4 && by_type_and_actor(7, a.id) == 2 &&
            by_actor(a.id) == 4, "Populated queue did not use stock slots and counters");
    require(rejects([&] { remove(nullptr); }) && rejects([&] { append(200, a.id); }) &&
            word(total) == 8, "Invalid input changed the populated queue");
    // Corrupt one late tied order, then verify preflight did not partially
    // remove the earlier matching orders.
    portmaster::store_word(memory.resolve(counters + 199 * 4, 4), 0);
    require(rejects([&] { remove(&a); }) && word(total) == 8 && word(entries + 4) == a.id,
            "Invalid per-type count allowed partial deletion");
    portmaster::store_word(memory.resolve(counters + 199 * 4, 4), 1);
    remove(&a);
    require(word(total) == 4 && !by_actor(a.id) && !by_type(12) && !by_type(199) &&
            by_type(7) == 2 && by_type(8) == 2 && by_actor(b.id) == 2 && by_actor(-1) == 1 &&
            by_type_and_actor(7, c.id) == 1, "Deletion did not update every matching counter");
    const std::array expected{8, b.id, 7, -1, 8, b.id, 7, c.id};
    for (unsigned i = 0; i < expected.size(); ++i)
        require(word(entries + i * 4) == expected[i], "Survivors lost stock order or representation");
    remove(&a);
    require(word(total) == 4, "Absent building deletion altered survivors");
    clear();
    require(!word(total) && !by_type(7) && !by_type(8) && !by_actor(-1) &&
            word(limits) == 80 && word(limits + 4) == 10, "Clear did not retain limits or reset counts");

    for (int type = 0; type < 8; ++type) {
        for (int i = 0; i < 10; ++i) require(append(type, a.id), "Stock per-type capacity was too small");
        require(!append(type, b.id) && by_type(type) == 10, "Per-type limit allowed a surplus order");
    }
    require(word(total) == 80 && !append(8, b.id), "Global limit allowed a surplus order");
    remove(&a);
    require(!word(total) && !by_type(7), "Full queue deletion skipped consecutive matches");
    init();
    require(!word(total) && !by_actor(a.id), "Reinitialization did not leave an empty queue");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    check(platform);
    std::puts("PASS native construction queue initialized-empty, populated removal, counters, and limits");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
