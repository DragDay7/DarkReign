#include "core/line.h"
#include "world/map.h"
#include "world/path.h"
#include "world/pathsrch.h"
#include "world/pathsrch_records.h"
#include "sim/unit_actor_record.h"

#include <array>
#include <csignal>
#include <cstdio>
#include <stdexcept>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

auto& memory() { return EnginePlatform::current().memory(); }
template<class T> T& at(LegacyWord word) { return *memory().get(LegacyRef<T>{word}); }

void released(LegacyWord word) {
    bool gone = false;
    try { (void)memory().resolve(word, 1); } catch (const std::out_of_range&) { gone = true; }
    require(gone, "path block was not retired");
}

void check_pop_assertion(PATH& path, std::int32_t x, std::int32_t y) {
    const auto child = fork();
    require(child >= 0, "fork for the fatal Path_Pop assertion");
    if (!child) {
        const rlimit no_core{0, 0};
        if (setrlimit(RLIMIT_CORE, &no_core)) _exit(2);
        path.last_x = x;
        path.last_y = y;
        std::int32_t actual_x{}, actual_y{};
        if (Path_Peek(&path, &actual_x, &actual_y, 0) != 1 || actual_x != x || actual_y != y) _exit(3);
        Path_Pop(&path, &actual_x, &actual_y);
        _exit(4);
    }
    int status{};
    require(waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT,
            "out-of-bounds point must abort on pop, but not on peek");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x00405820U, &Path_Clear);
    engine.bind(0x00405D40U, &Path_Pop);
    engine.bind(0x00405E70U, &Path_Peek);
    const auto pop = engine.find_function<decltype(&Path_Pop)>(0x00405D40U);
    const auto peek = engine.find_function<decltype(&Path_Peek)>(0x00405E70U);
    require(pop && peek, "typed path traversal bindings");
    (void)Map_LoadTerrainLayer("$GAME\\scenario\\FIXED\\M01F\\M01F.map");
    Path_Init();
    Pathsrch_Init(50, 50, 200);
    Pathsrch_Reset();
    auto& allocated = at<LegacyWord>(0x006131D8U);
    auto& pooled = at<LegacyWord>(0x006131DCU);
    auto& high_water = at<LegacyWord>(0x006131D4U);
    auto& free_head = at<LegacyRef<PathBlock>>(0x006131E0U);
    require(!allocated && !pooled && !free_head && !high_water, "Path_Init allocates no blocks");

    const auto actor_ref = memory().allocate(sizeof(UNIT));
    auto& unit = at<UNIT>(actor_ref.value);
    unit.team = 2;
    unit.id = 555;
    unit.path_target_x = 18;
    unit.path_target_y = 27;
    auto& path = at<PATH>(actor_ref.value + 0x1A8);
    path.last_x = 4;
    path.last_y = 9;
    require(!Path_New(&path) && path.last_x == 4 && path.last_y == 9, "Path_New preserves last coordinates");
    const auto step_x = [](int i) { return 3 + (i < 40 ? i : 78 - i); };
    const auto step_y = [](int i) { return 7 + (i >= 40 ? 1 : 0); };
    const auto push_path = [&] {
        for (int i = 0; i < 67; ++i)
            require(Path_Push(&path, step_x(i), step_y(i)) == 1, "append real packed stock step");
    };
    push_path();
    const auto first = path.head, second = memory().get(first)->next, third = path.tail;
    const std::array blocks{first, second, third};
    require(path.count == 67 && allocated == 3 && !pooled && high_water == 3 &&
            memory().get(second)->next == third && memory().get(third)->previous == second &&
            memory().get(first)->steps[0] == 0 && memory().get(second)->steps[0] == 1 &&
            memory().get(second)->steps[8] == 7 && memory().get(third)->steps[2] == 3,
            "three stock blocks, forward/backward links and signed packed steps");
    bool refused = false;
    try { Path_Shutdown(); } catch (const std::logic_error&) { refused = true; }
    require(refused && allocated == 3 && path.tail == third, "shutdown must not orphan live blocks");

    const auto other_ref = memory().allocate(sizeof(PATH));
    auto& other = at<PATH>(other_ref.value);
    Path_New(&other);
    other = path;
    refused = false;
    try { Path_Clear(&other); } catch (const std::logic_error&) { refused = true; }
    require(refused && path.tail == third && !pooled, "copied path cannot recycle another owner's blocks");
    Path_New(&other);
    const int last_x = path.last_x, last_y = path.last_y;
    require(!Pathsrch_PrepareLine(&unit) && !path.count && !path.head && !path.tail &&
            path.last_x == last_x && path.last_y == last_y && allocated == 3 && pooled == 3 &&
            Pathsrch_IsQueued(&unit), "native PrepareLine clears a real nonempty path and queues the unit");
    require(free_head == first && memory().get(first)->next == second && memory().get(second)->next == third &&
            !memory().get(third)->next, "tail-to-head clear preserves stock reuse order");
    Pathsrch_DeleteUnitFromQueue(&unit);

    push_path();
    check_pop_assertion(path, 0, 8);
    check_pop_assertion(path, 8, 0);
    check_pop_assertion(path, map_width(), 8);
    check_pop_assertion(path, 8, map_height());
    for (unsigned depth = 0; depth < 67; ++depth) {
        std::int32_t x{}, y{};
        const auto i = static_cast<int>(66 - depth);
        require(peek(&path, &x, &y, depth) && x == step_x(i) && y == step_y(i),
                "peek traverses every packed point across both block boundaries");
    }
    std::int32_t x = -9, y = -8;
    require(!peek(&path, &x, &y, 67) && x == -9 && y == -8 && path.count == 67 && path.tail == third && !pooled,
            "out-of-range peek preserves outputs, path and pool");
    for (int i = 66; i >= 0; --i) {
        require(pop(&path, &x, &y) && x == step_x(i) && y == step_y(i) &&
                path.count == static_cast<unsigned>(i), "pop returns points in stock reverse order");
        if (i == 64)
            require(pooled == 1 && free_head == third && path.tail == second && !memory().get(second)->next,
                    "pop recycles the third block on slot zero");
        if (i == 32)
            require(pooled == 2 && free_head == second && path.tail == first && !memory().get(first)->next,
                    "pop recycles the second block on slot zero");
    }
    require(!path.head && !path.tail && pooled == 3 && free_head == first &&
            path.last_x == step_x(0) && path.last_y == step_y(0) &&
            !pop(&path, &x, &y) && !peek(&path, &x, &y, 0) && x == step_x(0) && y == step_y(0),
            "empty pop and peek preserve outputs after the final block is recycled");

    for (int i = 0; i < 33; ++i) Path_Push(&other, i + 1, 10);
    require(other.head == first && other.tail == second && memory().get(second)->steps[1] == 0 &&
            free_head == third && allocated == 3 && pooled == 1, "pool popped in stock order and zeroed reused blocks");
    Path_CleanUp();
    require(allocated == 2 && !pooled && !free_head && other.count == 33, "cleanup releases only pooled blocks");
    released(third.value);
    Path_Clear(&other);
    require(pooled == 2 && free_head == blocks[0], "recycle remaining blocks");
    Pathsrch_Shutdown();
    Path_Shutdown();
    released(first.value);
    released(second.value);
    require(!allocated && !pooled && !free_head && !at<LegacyWord>(0x005C3090U), "pool shutdown cleared owned storage");
    memory().release(other_ref);
    memory().release(actor_ref);
    Line_Closedown();
    std::puts("PASS M01F native paths: PrepareLine clear, multi-block peek/pop, bounds, ordered reuse and shutdown");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native path pool: %s\n", error.what());
    return 1;
}
