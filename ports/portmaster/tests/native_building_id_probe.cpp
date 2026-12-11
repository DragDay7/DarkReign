#include "sim/buildid.h"
#include "core/id.h"

#include <cstdio>
#include <stdexcept>

namespace {

using namespace dk;
using namespace dk::portmaster;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool cleared(const BUILD_ID& identity) {
    return !identity.pointer && identity.id == -1;
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-building-id-probe <gamedata>\n", stderr);
        return 2;
    }
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    Id_Reset();
    // Only the stock ID word is populated. These bytes do not construct an actor.
    const auto pool = memory.allocate(2 * 0x290);
    auto* first = memory.resolve(pool.value, 2 * 0x290);
    auto* slot = first + 0x290;
    auto* address = reinterpret_cast<BUILDING*>(slot);
    const auto write_id = [&](std::int32_t id) { store_word(slot + 0x4C, static_cast<LegacyWord>(id)); };
    store_word(first + 0x4C, 999);
    write_id(Id_New());

    BUILD_ID identity;
    require(cleared(identity) && !BuildId_Ptr(&identity), "empty identity");
    BuildId_Setup(&identity, address);
    require(load_word(&identity) == pool.value + 0x290 &&
            load_word(reinterpret_cast<const std::byte*>(&identity) + 4) == 0 &&
            BuildId_Valid(&identity) && BuildId_Ptr(&identity) == address && BuildId_Id(&identity) == 0,
            "capture ID zero using the four-byte arena reference");
    auto retired = identity;
    auto reused = identity;
    write_id(-1);
    require(!BuildId_Valid(&retired) && cleared(retired), "retired slot invalidates its handle");
    BuildId_Setup(&identity, address);
    require(cleared(identity), "retired slot cannot be captured");

    write_id(Id_Claim(300));
    require(BuildId_Id(&reused) == -1 && cleared(reused), "slot recycled with a different ID");
    BuildId_Setup(&identity, address);
    require(BuildId_Id(&identity) == 300, "capture an explicitly claimed stock ID");
    auto released = identity;
    BuildId_Setup(&identity, nullptr);
    require(cleared(identity), "null actor clears a handle");
    BuildId_Setup(&identity, address);
    BuildId_Clear(&identity);
    require(cleared(identity), "explicit clear");
    memory.release(pool);
    require(!BuildId_Ptr(&released) && cleared(released), "released pool reference does not resolve");

    const auto short_block = memory.allocate(0x50);
    auto* short_slot = memory.resolve(short_block.value, 0x50);
    store_word(short_slot + 0x4C, 300);
    BUILD_ID truncated{{short_block.value}, 300};
    require(!BuildId_Valid(&truncated) && cleared(truncated), "truncated actor span cannot resolve");
    try {
        BuildId_Setup(&identity, reinterpret_cast<BUILDING*>(short_slot));
        throw std::runtime_error("truncated actor span was accepted by Setup");
    } catch (const std::out_of_range&) {
        require(cleared(identity), "rejected Setup leaves the handle clear");
    }
    memory.release(short_block);
    std::puts("PASS building IDs: stock layout, capture, slot reuse, pool release and checked spans");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building IDs: %s\n", error.what());
    return 1;
}
