#include "sim/unitid.h"

#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
using Word = portmaster::LegacyWord;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void check(portmaster::LegacyAddressSpace& arena) {
    const auto clear = orig_fn<decltype(&UnitId_Clear)>(0x00425FE0U);
    const auto setup = orig_fn<decltype(&UnitId_Setup)>(0x00426010U);
    const auto valid = orig_fn<decltype(&UnitId_Valid)>(0x004260A0U);
    const auto ptr = orig_fn<decltype(&UnitId_Ptr)>(0x00426100U);
    const auto id = orig_fn<decltype(&UnitId_Id)>(0x00426160U);

    // Only the actual two-word actor prefix is needed by UnitId. No unit
    // type, actor pool, placement, or simulation objects are fabricated.
    const auto first = arena.allocate(8);
    auto* bytes = arena.resolve(first.value, 8);
    auto* actor = reinterpret_cast<UNIT*>(bytes);
    portmaster::store_word(bytes + 4, 37);
    UNIT_ID a{};
    clear(&a);
    require(!a.pointer && a.id == -1, "Clear did not write the original sentinel");
    setup(&a, actor);
    require(portmaster::load_word(&a) == first.value && portmaster::load_word(&a.id) == 37 &&
            valid(&a) && ptr(&a) == actor && id(&a) == 37, "Live actor capture and resolve");

    UNIT_ID retired = a;
    portmaster::store_word(bytes + 4, UINT32_MAX);
    require(!valid(&retired) && !retired.pointer && retired.id == -1, "Recycled actor sentinel did not clear the handle");
    setup(&retired, actor);
    require(!retired.pointer && retired.id == -1, "Setup accepted a retired actor");
    portmaster::store_word(bytes + 4, 38);
    require(id(&a) == -1 && !a.pointer, "Actor reused in place accepted the previous ID");
    setup(&a, actor);
    require(id(&a) == 38 && ptr(&a) == actor, "Replacement actor did not resolve");
    setup(&a, nullptr);
    require(!a.pointer && a.id == -1, "Null setup did not clear");

    setup(&a, actor);
    arena.release(first);
    const auto second = arena.allocate(8);
    auto* replacement = arena.resolve(second.value, 8);
    portmaster::store_word(replacement + 4, 38);
    require(ptr(&a) == nullptr && a.id == -1 && !a.pointer, "Retired allocation resolved to a replacement");
    setup(&a, reinterpret_cast<UNIT*>(replacement));
    require(valid(&a) && a.pointer.value == second.value, "Same ID on a distinct live actor did not resolve");
    UNIT_ID short_ref{{second.value + 4}, 38};
    require(!valid(&short_ref) && !short_ref.pointer && short_ref.id == -1,
            "Out-of-range actor prefix did not invalidate its reference");
    arena.release(second);
}
}

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_unit_id_bindings(platform);
    check(platform.memory());
    std::puts("PASS native UnitId capture, validation, slot reuse, and arena retirement");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
