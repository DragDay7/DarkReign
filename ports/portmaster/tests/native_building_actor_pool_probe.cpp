#include "sim/build.h"
#include "sim/building_actor_record.h"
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

template<class Action>
void expect_rejected(Action action, const char* message) {
    try { action(); }
    catch (const std::logic_error&) { return; }
    throw std::runtime_error(message);
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-building-actor-pool-probe <gamedata>\n", stderr);
        return 2;
    }
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    const auto word = [&](LegacyWord va) { return load_word(memory.resolve(va, 4)); };
    auto* live_head = memory.resolve(0x0071792CU, 4);
    auto* live_count = memory.resolve(0x00717920U, 4);
    Build_Init();
    require(Build_NewType() != nullptr, "initialize definitions independently of actors");
    Id_Reset();
    auto* oldest = Build_Alloc();
    auto* newest = Build_Alloc();
    const auto oldest_ref = memory.encode(oldest);
    const auto newest_ref = memory.encode(newest);
    require(memory.allocation_size({oldest_ref}) == 0x290 && newest->id == -1 &&
            !word(0x005FA900U) && word(0x005FA904U) == 2 && !word(0x00717920U) &&
            !word(0x0071792CU) && !Build_ID2Pointer(0), "allocation reserves without publishing actors");

    oldest->id = Id_New();
    newest->id = Id_Claim(123);
    require(!Build_ID2Pointer(oldest->id), "an assigned but detached actor is not live");
    // Exercise the stock live-list reader directly, without claiming placement.
    newest->next = oldest;
    store_word(live_head, newest_ref);
    store_word(live_count, 2);
    require(Build_ID2Pointer(123) == newest && Build_ID2Pointer(0) == oldest &&
            !Build_ID2Pointer(-1) && !Build_ID2Pointer(999), "search the stock live chain");
    expect_rejected([&] { Build_Free(oldest); }, "live actor recycled");
    expect_rejected(Build_Close, "actor teardown bypassed live list");
    require(word(0x0071791CU) == 1, "refused teardown keeps definitions intact");

    BUILD_ID old_handle, new_handle;
    BuildId_Setup(&old_handle, oldest);
    BuildId_Setup(&new_handle, newest);
    store_word(live_head, oldest_ref);
    store_word(live_count, 1);
    Build_Free(newest);
    require(!Build_ID2Pointer(123) && !BuildId_Ptr(&new_handle) &&
            word(0x005FA900U) == newest_ref && word(0x005FA904U) == 2, "retire to the stock free list");
    expect_rejected([&] { Build_Free(newest); }, "actor freed twice");
    Build_DeAllocUnused();
    require(word(0x005FA904U) == 1 && !word(0x005FA900U) && Build_ID2Pointer(0) == oldest,
            "release only unused actors");
    expect_rejected([&] { memory.resolve(newest_ref, 1); }, "unused allocation remains live");

    store_word(live_head, 0);
    store_word(live_count, 0);
    oldest->tile_x = 44;
    Build_Free(oldest);
    auto* reused = Build_Alloc();
    require(reused == oldest && reused->id == -1 && !reused->tile_x && !reused->next &&
            !BuildId_Ptr(&old_handle), "reuse resets storage without resurrecting an ID zero handle");
    expect_rejected(Build_DeAlloc, "teardown accepted a detached reservation");
    Build_Free(reused);
    Build_Close();
    require(!word(0x005FA900U) && !word(0x005FA904U) && !word(0x00717920U) &&
            !word(0x0071792CU) && !word(0x0071793CU), "teardown clears pool and definition storage");
    expect_rejected([&] { memory.resolve(oldest_ref, 1); }, "pool allocation remains live");
    std::puts("PASS building actor pool: reserve, find live IDs, retire, recycle and release");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native building actor pool: %s\n", error.what());
    return 1;
}
