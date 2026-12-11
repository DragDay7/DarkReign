#include "core/line.h"
#include "world/map.h"
#include "world/path.h"
#include "world/pathsrch.h"
#include "world/pathsrch_records.h"
#include "sim/unit_actor_record.h"

#include <csignal>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

auto& memory() { return EnginePlatform::current().memory(); }
template<class T> T& at(LegacyWord address) { return *memory().get(LegacyRef<T>{address}); }

void released(LegacyWord word) {
    bool gone = false;
    try { (void)memory().resolve(word, 1); } catch (const std::out_of_range&) { gone = true; }
    require(gone, "path allocation not retired");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x00407220U, &Pathsrch_ProcessQueue);
    const auto process = engine.find_function<decltype(&Pathsrch_ProcessQueue)>(0x00407220U);
    require(process, "typed process binding");
    require(!Pathsrch_Init(std::numeric_limits<int>::max(), 50, 200) &&
            !at<LegacyWord>(0x0074F4E4U), "oversized frontier must not publish state");
    at<int>(0x00760F6CU) = 11;
    require(!Pathsrch_Init(50, 50, 200) && at<int>(0x00760F6CU) == 11 && Pathsrch_IsSearchReady(),
            "stock Path_New result and preserved coordinate");
    const auto frontier = at<LegacyWord>(0x0074F4E4U);
    const auto entries = at<LegacyWord>(frontier + 8);
    require(memory().allocation_size({frontier}) == 12 && !at<LegacyWord>(frontier) &&
            at<LegacyWord>(frontier + 4) == 0x4000 && memory().allocation_size({entries}) == 4 * 0x4001 &&
            at<unsigned>(0x0074F52CU) == 200 && at<unsigned>(0x0074F528U) == 600 &&
            at<unsigned>(0x0074F530U) == 600, "stock one-based frontier and budgets");

    (void)Map_LoadTerrainLayer("$GAME\\scenario\\FIXED\\M01F\\M01F.map");
    Path_Init();
    Pathsrch_Reset();
    auto& queues = *memory().get(LegacyRef<PATH_UNIT_QUEUE[9]>{0x0074F534U});
    const auto first = memory().allocate(sizeof(UNIT)), second = memory().allocate(sizeof(UNIT));
    auto& one = at<UNIT>(first.value);
    auto& two = at<UNIT>(second.value);
    one.id = 1;
    two.id = 2;
    one.team = two.team = 2;
    auto& queue = queues[2];
    queue.read_index = queue.append_index = 999;
    PathsrchUnitQ_Put(&queue, &one);
    PathsrchUnitQ_Put(&queue, &two);
    require(queue.append_index == 1 && queue.count == 2 && PathsrchUnitQ_Get(&queue) == &one &&
            PathsrchUnitQ_Get(&queue) == &two && !PathsrchUnitQ_Get(&queue) && queue.read_index == 1,
            "stock FIFO order across ring wrap");

    queue.read_index = queue.append_index = 999;
    auto& current_team = at<unsigned>(0x00760F04U);
    auto& work = at<unsigned>(0x0074F520U);
    current_team = 0;
    queues[0].work = 605;
    queue.work = 601;
    work = 47;
    PathsrchUnitQ_Put(&queue, &one);
    PathsrchUnitQ_Put(&queue, &two);
    ++one.id; // The ring owns a weak ID, not this recycled identity.
    auto* mode = memory().resolve(second.value + 0x188, 4);
    store_word(mode, 0);
    process();
    require(!queue.count && queue.read_index == 1 && !queue.entries[999].unit && queue.entries[999].generation == -1 &&
            queue.entries[0].generation == 2 && !work && current_team == 0 &&
            queues[0].work == 5 && queue.work == 1,
            "stock stale/cancelled dequeue, selected-team quota bypass, and rotation");

    engine.bind(0x004099A0U, &Pathsrch_PrepareLine);
    const auto prepare = engine.find_function<decltype(&Pathsrch_PrepareLine)>(0x004099A0U);
    require(prepare, "typed PrepareLine binding");
    auto* bytes = memory().resolve(second.value, sizeof(UNIT));
    auto& current = at<LegacyWord>(0x0074F4F0U);
    auto& goal_x = at<int>(second.value + 0x1C8);
    auto& goal_y = at<int>(second.value + 0x1CC);
    two.path_target_x = 22;
    two.path_target_y = 31;
    store_word(two.empty_path + 12, 12);
    store_word(two.empty_path + 16, 13);
    bytes[0x1E8] = std::byte{1};
    current = second.value;
    queue.read_index = queue.append_index = 998;
    PathsrchUnitQ_Put(&queue, &two);
    PathsrchUnitQ_Put(&queue, &one);
    require(!prepare(&two) && goal_x == 22 && goal_y == 31 && load_word(mode) == 3 &&
            bytes[0x1E8] == std::byte{} && !current && queue.count == 2 &&
            load_word(&queue.entries[998].unit) == first.value && load_word(&queue.entries[999].unit) == second.value &&
            load_word(two.empty_path + 12) == 12 && load_word(two.empty_path + 16) == 13 &&
            Pathsrch_IsQueued(&two), "PrepareLine swaps the tail into the cancelled slot, requeues and copies goal");
    auto& path = at<PATH>(second.value + 0x1A8);
    require(Path_Push(&path, 12, 13) && path.count == 1 && path.head, "owned path before replacing request");
    two.path_target_x = 23;
    require(!prepare(&two) && goal_x == 23 && queue.count == 2 &&
            !path.count && !path.head && !path.tail && load_word(mode) == 3,
            "linked Path_Clear releases the old chain and PrepareLine replaces the request");
    const auto child = fork();
    require(child >= 0, "fork for the fatal PrepareLine assertion");
    if (!child) {
        const rlimit no_core{0, 0};
        if (setrlimit(RLIMIT_CORE, &no_core)) _exit(2);
        two.path_target_x = 0;
        (void)prepare(&two);
        _exit(3);
    }
    int status{};
    require(waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT,
            "stock PrepareLine asserts an invalid zero goal");
    Pathsrch_DeleteUnitFromQueue(&two);
    require(queue.count == 1 && !Pathsrch_IsQueued(&two) && !load_word(mode) &&
            PathsrchUnitQ_Get(&queue) == &one, "explicit cancellation clears queued mode and leaves other payload");

    for (int i = 0; i < 1000; ++i) PathsrchUnitQ_Put(&queue, &two);
    two.path_target_x = 24;
    current = second.value;
    store_word(mode, 7);
    bytes[0x1E8] = std::byte{1};
    const auto full_index = queue.read_index;
    require(!prepare(&two) && queue.count == 1000 && queue.read_index == full_index &&
            queue.append_index == full_index && !current && goal_x == 24 && load_word(mode) == 7 &&
            bytes[0x1E8] == std::byte{1} && at<int>(0x0072772CU) == 0x4A8,
            "full ring logs and clears current, but its equal cursors prevent cancellation and requeue");
    Pathsrch_Reset();
    memory().release(first);
    memory().release(second);
    const auto rows = at<LegacyWord>(0x0074F4E8U), cells = at<LegacyWord>(rows), marks = at<LegacyWord>(0x0074F4ECU);
    Pathsrch_Shutdown();
    for (auto word : {frontier, entries, rows, cells, marks}) released(word);
    require(!at<LegacyWord>(0x0074F4E4U) && !at<LegacyWord>(0x0074F4E8U) && !at<LegacyWord>(0x0074F4ECU),
            "published scratch references survive shutdown");
    Line_Closedown();
    require(!Pathsrch_Init(0x4001, 0, 100), "reinitialize after shutdown");
    Pathsrch_Shutdown();
    Path_Shutdown();
    std::puts("PASS stock M01F path queue and PrepareLine: wrap, replacement, ownership, full ring and bounds assertion");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native path queue: %s\n", error.what());
    return 1;
}
