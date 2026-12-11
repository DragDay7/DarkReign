#include "render/trail.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/error.h"
#include "core/tlog.h"

#include "core/dk_globals.h"
#include "core/line.h"

#include <bit>

namespace dk {
namespace {

std::uint32_t allocated_waypoints_storage{};
inline auto& allocated_waypoints() noexcept { return allocated_waypoints_storage; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


void assert_trail(bool condition, int line, const char* file, const char* expression) {
    if (!condition) {
        ::dk::Debug_Assert(line, file, expression);
    }
}

void log(int level, int line, const char* file, const char* format, int value) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(level, format, value);
}

void free_waypoint_pool() {
    for (auto* node = waypoint_free(); node;) {
        auto* next = node->next;
        void* allocation = node;
        dk_free(&allocation);
        --allocated_waypoints();
        node = next;
    }
    waypoint_free() = nullptr;
}

void init_trail(TRAIL* trail) {
    assert_trail(trail != nullptr, 0x7C, original_data::str_005DB5E0, original_data::str_005DB5DC);
    trail->tail = nullptr;
    trail->head = nullptr;
}

WAYPOINT* acquire_waypoint() {
    auto* node = waypoint_free();
    if (node) {
        waypoint_free() = node->next;
    } else {
        node = static_cast<WAYPOINT*>(dk_malloc(sizeof(WAYPOINT)));
        if (!node) {
            error_file() = original_data::str_005DB54C;
            error_line() = 0x28;
            ::dk::_error(3, original_data::str_005DB570);
        }
        ++allocated_waypoints();
    }
    *node = {};
    return node;
}

void recycle_waypoint(WAYPOINT* node) {
    assert_trail(node != nullptr, 0x3D, original_data::str_005DB580, original_data::str_005DB57C);
    node->x = 0xFFFF;
    node->y = 0xFFFF;
    node->delay = 0;
    node->previous = nullptr;
    node->next = waypoint_free();
    waypoint_free() = node;
}

WAYPOINT* peek(WAYPOINT* const& end, int* action, int* x, int* y, int* delay) {
    if (end) {
        if (action) *action = end->action;
        if (x) *x = end->x;
        if (y) *y = end->y;
        if (delay) *delay = end->delay;
    }
    return end;
}

WAYPOINT* peek_first(const TRAIL* trail, int* action, int* x, int* y, int* delay) {
    assert_trail(trail != nullptr, 0xA5, original_data::str_005DB630, original_data::str_005DB62C);
    return peek(trail->head, action, x, y, delay);
}

WAYPOINT* append_waypoint(TRAIL* trail, int action, int x, int y, int delay) {
    assert_trail(trail != nullptr, 0xD3, original_data::str_005DB680, original_data::str_005DB67C);
    auto* node = acquire_waypoint();
    node->action = action;
    node->x = x;
    node->y = y;
    node->delay = delay;
    node->next = nullptr;
    node->previous = trail->tail;
    if (trail->tail) trail->tail->next = node;
    else trail->head = node;
    trail->tail = node;
    return node;
}

void unlink_waypoint(TRAIL* trail, WAYPOINT* node) {
    if (trail->head == node) trail->head = node->next;
    if (trail->tail == node) trail->tail = node->previous;
    if (auto* previous = node->previous) previous->next = node->next;
    if (auto* next = node->next) next->previous = node->previous;
}

WAYPOINT* adjacent_waypoint(WAYPOINT* node) {
    if (auto* next = node->next) return next;
    return node->previous;
}

void assert_remove(const TRAIL* trail, const WAYPOINT* node) {
    assert_trail(node != nullptr, 0x123, original_data::str_005DB6D0, original_data::str_005DB6CC);
    assert_trail(trail != nullptr, 0x124, original_data::str_005DB6F8, original_data::str_005DB6F4);
}

WAYPOINT* remove_waypoint(TRAIL* trail, WAYPOINT* node) {
    assert_remove(trail, node);
    auto* result = adjacent_waypoint(node);
    unlink_waypoint(trail, node);
    recycle_waypoint(node);
    return result;
}

int abs_difference(int a, int b) {
    const auto delta = static_cast<unsigned>(a) - static_cast<unsigned>(b);
    return std::bit_cast<int>(std::bit_cast<int>(delta) < 0 ? 0U - delta : delta);
}

} // namespace

void Trail_Init() {
    free_waypoint_pool();
}

void Trail_Close() {
    free_waypoint_pool();
    if (allocated_waypoints()) {
        log(4, 0x72, original_data::str_005DB5A4, original_data::str_005DB5C8, std::bit_cast<int>(allocated_waypoints()));
    }
}

void Trail_InitTrail(TRAIL* trail) {
    init_trail(trail);
}

void Trail_InitTrailPtr(TRAIL** trail) {
    *trail = static_cast<TRAIL*>(dk_malloc(sizeof(TRAIL)));
    init_trail(*trail);
}

void Trail_ClearTrail(TRAIL* trail) {
    assert_trail(trail != nullptr, 0x8F, original_data::str_005DB608, original_data::str_005DB604);
    for (auto* node = trail->head; node;) {
        auto* next = node->next;
        recycle_waypoint(node);
        node = next;
    }
    init_trail(trail);
}

WAYPOINT* Trail_PeekFirst(const TRAIL* trail, int* action, int* x, int* y, int* delay) {
    return peek_first(trail, action, x, y, delay);
}

WAYPOINT* Trail_PeekLast(const TRAIL* trail, int* action, int* x, int* y, int* delay) {
    assert_trail(trail != nullptr, 0xB9, original_data::str_005DB658, original_data::str_005DB654);
    return peek(trail->tail, action, x, y, delay);
}

WAYPOINT* Trail_AddWaypoint(TRAIL* trail, int action, int x, int y, int delay) {
    return append_waypoint(trail, action, x, y, delay);
}

WAYPOINT* Trail_InsertWaypoint(TRAIL* trail, WAYPOINT* after, int action, int x, int y, int delay) {
    assert_trail(trail != nullptr, 0xFD, original_data::str_005DB6A8, original_data::str_005DB6A4);
    auto* node = acquire_waypoint();
    node->action = action;
    node->x = x;
    node->y = y;
    node->delay = delay;
    node->previous = after;
    if (after) {
        node->next = after->next;
        after->next = node;
    } else {
        node->next = trail->head;
        trail->head = node;
    }
    if (node->next) node->next->previous = node;
    // The native insert initializes a null tail, but does not replace an existing one.
    if (!trail->tail) trail->tail = node;
    return node;
}

WAYPOINT* Trail_RemoveWaypoint(TRAIL* trail, WAYPOINT* waypoint) {
    return remove_waypoint(trail, waypoint);
}

WAYPOINT* Trail_RemoveMoveAndFire(TRAIL* trail, WAYPOINT* waypoint) {
    assert_trail(waypoint != nullptr, 0x145, original_data::str_005DB720, original_data::str_005DB71C);
    assert_trail(trail != nullptr, 0x146, original_data::str_005DB748, original_data::str_005DB744);
    if (waypoint->action == 0) {
        while (auto* fire = waypoint->next) {
            if (fire->action != 1) break;
            assert_remove(trail, fire);
            unlink_waypoint(trail, fire);
            recycle_waypoint(fire);
        }
    }
    auto* result = adjacent_waypoint(waypoint);
    assert_remove(trail, waypoint);
    unlink_waypoint(trail, waypoint);
    recycle_waypoint(waypoint);
    return result;
}

int Trail_RemoveFirst(TRAIL* trail, int* action, int* x, int* y, int* delay) {
    assert_trail(trail != nullptr, 0x161, original_data::str_005DB770, original_data::str_005DB76C);
    auto* node = peek_first(trail, action, x, y, delay);
    if (!node) return 0;
    assert_trail(trail != nullptr, 0x124, original_data::str_005DB6F8, original_data::str_005DB6F4);
    unlink_waypoint(trail, node);
    recycle_waypoint(node);
    return 1;
}

void Trail_Copy(TRAIL* dest, const TRAIL* source) {
    assert_trail(dest != nullptr, 0x177, original_data::str_005DB79C, original_data::str_005DB794);
    assert_trail(source != nullptr, 0x178, original_data::str_005DB7C8, original_data::str_005DB7C0);
    for (auto* node = source->head; node; node = node->next) {
        append_waypoint(dest, node->action, node->x, node->y, node->delay);
    }
}

WAYPOINT* Trail_ClosestWaypoint(const TRAIL* trail, int x, int y) {
    assert_trail(trail != nullptr, 0x18C, original_data::str_005DB7F0, original_data::str_005DB7EC);
    for (auto* node = trail->head; node; node = node->next) {
        const auto dy = abs_difference(y, node->y);
        const auto dx = abs_difference(x, node->x);
        Line_GetHyps(dx, dy, original_data::str_005DB814, 0x191);
    }
    // The native loop computes distances but returns the exhausted traversal pointer.
    return nullptr;
}

WAYPOINT* Trail_NextWaypoint(const TRAIL* trail, const WAYPOINT* current, int mode, int* direction) {
    assert_trail(trail != nullptr, 0x1AC, original_data::str_005DB83C, original_data::str_005DB838);
    assert_trail(direction != nullptr, 0x1AD, original_data::str_005DB864, original_data::str_005DB860);
    assert_trail(current != nullptr, 0x1AE, original_data::str_005DB88C, original_data::str_005DB888);
    switch (mode) {
    case 0: {
        const bool reverse = *direction == 1;
        auto* next = reverse ? current->previous : current->next;
        auto* other = reverse ? current->next : current->previous;
        if (next) return next;
        *direction = reverse ? 0 : 1;
        return other;
    }
    case 1:
        return current->next ? current->next : trail->head;
    case 2:
        return current->next;
    default:
        log(1, 0x1D7, original_data::str_005DB8B0, original_data::str_005DB8D4, mode);
        return nullptr;
    }
}

WAYPOINT* Trail_FindWaypoint(const TRAIL* trail, int x, int y) {
    assert_trail(trail != nullptr, 0x1E5, original_data::str_005DB8F0, original_data::str_005DB8EC);
    for (auto* node = trail->head; node; node = node->next) {
        if (node->x == x && node->y == y) return node;
    }
    return nullptr;
}

} // namespace dk
