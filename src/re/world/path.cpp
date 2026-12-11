#include "world/path.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/tlog.h"

#include "core/dk_globals.h"

#include <bit>

namespace dk {

namespace {

using Int = std::int32_t;
using Word = std::uint32_t;

Word initialized_storage{};
inline auto& initialized() noexcept { return initialized_storage; }
Word high_water_storage{};
inline auto& high_water() noexcept { return high_water_storage; }
Word allocated_storage{};
inline auto& allocated() noexcept { return allocated_storage; }
inline auto& pooled() noexcept { return path_pooled_blocks; }
inline auto& free_head() noexcept { return path_free_head; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline Int& log_line() noexcept { return ::dk::g_trace_line; }

struct Site {
    Int line;
    const char* file;
    const char* message;
};

constexpr Site allocate_site{0x2D, original_data::str_005C3098, original_data::str_005C3094};
constexpr Site tail_site{0x51, original_data::str_005C30C4, original_data::str_005C30BC};
constexpr Site push_bounds[] = {
    {0xBB, original_data::str_005C32FC, original_data::str_005C32F4}, {0xBC, original_data::str_005C3328, original_data::str_005C3320},
    {0xBD, original_data::str_005C335C, original_data::str_005C334C}, {0xBE, original_data::str_005C3390, original_data::str_005C3380}
};
constexpr Site optimal_bounds[] = {
    {0xE9, original_data::str_005C3410, original_data::str_005C3408}, {0xEA, original_data::str_005C343C, original_data::str_005C3434},
    {0xEB, original_data::str_005C3470, original_data::str_005C3460}, {0xEC, original_data::str_005C34A4, original_data::str_005C3494}
};
constexpr Site pop_bounds[] = {
    {0x134, original_data::str_005C3524, original_data::str_005C351C}, {0x135, original_data::str_005C3550, original_data::str_005C3548},
    {0x136, original_data::str_005C3584, original_data::str_005C3574}, {0x137, original_data::str_005C35B8, original_data::str_005C35A8}
};
constexpr Site push_delta{0xD2, original_data::str_005C33B4, original_data::str_005C33D8};
constexpr Site optimal_delta{0x110, original_data::str_005C34C8, original_data::str_005C34EC};


void debug_assert(const Site& site) {
    ::dk::Debug_Assert(site.line, site.file, site.message);
}

template<class... Args>
void log(Int level, const Site& site, Args... args) {
    log_file() = site.file;
    log_line() = site.line;
    ::dk::tlog(level, site.message, args...);
}

void check_bounds(const Int& x, const Int& y, const Site (&sites)[4]) {
    if (x <= 0) debug_assert(sites[0]);
    if (y <= 0) debug_assert(sites[1]);
    if (x >= map_width()) debug_assert(sites[2]);
    if (y >= map_height()) debug_assert(sites[3]);
}

Int subtract(Int left, Int right) {
    return std::bit_cast<Int>(static_cast<Word>(left) - static_cast<Word>(right));
}

Int signed_two_bits(Word value) {
    const auto bits = value & 3U;
    return static_cast<Int>(bits) - (bits & 2U ? 4 : 0);
}

void walk_back(const PathBlock* block, Word slot, Int& x, Int& y) {
    x = subtract(x, signed_two_bits(block->steps[slot]));
    y = subtract(y, signed_two_bits(block->steps[slot] >> 2));
}

bool adjacent_delta(Int dx, Int dy) {
    return dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1;
}

void warn_delta(const PATH* path, Int dx, Int dy, const Site& site) {
    if (!adjacent_delta(dx, dy) || (!dx && !dy && path->count != 0)) {
        log(2, site, dx, dy);
    }
}

void free_pooled_blocks() {
    while (auto* block = free_head()) {
        free_head() = block->next;
        *block = {};
        --pooled();
        void* allocation = block;
        dk_free(&allocation);
        --allocated();
    }
}

void recycle_tail(PATH* path) {
    if (!path->tail) debug_assert(tail_site);
    auto* block = path->tail;
    auto* previous = block->previous;
    path->tail = previous;
    if (path->head == block) path->head = nullptr;
    if (previous) previous->next = nullptr;
    block->next = free_head();
    free_head() = block;
    ++pooled();
}

void push_slot(PATH* path, Word slot, Int x, Int y, Int dx, Int dy) {
    if (!slot) {
        auto* block = free_head();
        if (block) {
            free_head() = block->next;
            *block = {};
            --pooled();
        } else {
            block = static_cast<PathBlock*>(dk_malloc(sizeof(PathBlock)));
            if (!block) debug_assert(allocate_site);
            *block = {};
            ++allocated();
        }
        block->previous = path->tail;
        if (path->tail) path->tail->next = block;
        if (!path->head) path->head = block;
        const Word blocks = (path->count >> 5U) + 1U;
        path->tail = block;
        if (high_water() < blocks) high_water() = blocks;
    }
    auto& step = path->tail->steps[slot];
    step = static_cast<std::uint8_t>((step & 0xFCU) | (static_cast<Word>(dx) & 3U));
    step = static_cast<std::uint8_t>((step & 0xF3U) | ((static_cast<Word>(dy) & 3U) << 2U));
    path->last_x = x;
    path->last_y = y;
    ++path->count;
}

} // namespace

void Path_CleanUp() {
    free_pooled_blocks();
}

void Path_Init() {
    if (initialized()) {
        log(0x82, {0x79, original_data::str_005C30E8, original_data::str_005C310C});
        return;
    }
    initialized() = 1;
    free_head() = nullptr;
    allocated() = 0;
    pooled() = 0;
    high_water() = 0;
}

void Path_Shutdown() {
    if (!initialized()) {
        log(2, {0x8D, original_data::str_005C3134, original_data::str_005C3158});
        return;
    }
    log(0x80, {0x94, original_data::str_005C3190, original_data::str_005C31B4});
    const Word total = allocated();
    log(0x80, {0x95, original_data::str_005C31C4, original_data::str_005C31E8}, total, total * 0x28U);
    const Word max_blocks = high_water();
    log(0x80, {0x96, original_data::str_005C3210, original_data::str_005C3234}, max_blocks, max_blocks * 0x28U);
    if (pooled() != allocated()) {
        log(1, {0x9B, original_data::str_005C325C, original_data::str_005C3280});
        const Word dead = pooled();
        const Word live_total = allocated();
        log(1, {0x9C, original_data::str_005C32A8, original_data::str_005C32CC}, live_total, dead,
            std::bit_cast<Int>(live_total - dead));
    }
    free_pooled_blocks();
    initialized() = 0;
}

std::uint32_t Path_New(PATH* path) {
    path->head = nullptr;
    path->tail = nullptr;
    path->count = 0;
    return 0;
}

void Path_Clear(PATH* path) {
    while (path->tail) recycle_tail(path);
    path->count = 0;
}

std::int32_t Path_Push(PATH* path, Int x, Int y) {
    check_bounds(x, y, push_bounds);
    const Word count = path->count;
    const Int dx = count ? subtract(x, path->last_x) : 0;
    const Int dy = count ? subtract(y, path->last_y) : 0;
    if (!adjacent_delta(dx, dy) || (!dx && !dy && count != 0)) {
        log(2, push_delta, dx, dy);
    }
    push_slot(path, count & 31U, x, y, dx, dy);
    return 1;
}

std::int32_t Path_PushOptimal(PATH* path, Int x, Int y) {
    check_bounds(x, y, optimal_bounds);
    Int previous_x = path->last_x;
    Int previous_y = path->last_y;
    const Word count = path->count;
    Word slot = count & 31U;
    Int dx = count ? subtract(x, previous_x) : 0;
    Int dy = count ? subtract(y, previous_y) : 0;
    if (count > 1U) {
        walk_back(path->tail, (count - 1U) & 31U, previous_x, previous_y);
        const Int replacement_x = subtract(x, previous_x);
        const Int replacement_y = subtract(y, previous_y);
        if (adjacent_delta(replacement_x, replacement_y)) {
            dx = replacement_x;
            dy = replacement_y;
            Path_Pop(path, &previous_x, &previous_y);
            slot = path->count & 31U;
        }
    }
    warn_delta(path, dx, dy, optimal_delta);
    push_slot(path, slot, x, y, dx, dy);
    return 1;
}

std::int32_t Path_Pop(PATH* path, Int* x, Int* y) {
    const Word count = path->count;
    if (!count) return 0;
    const Int last_x = path->last_x;
    path->count = count - 1U;
    const Word slot = (count - 1U) & 31U;
    *x = last_x;
    *y = path->last_y;
    walk_back(path->tail, slot, path->last_x, path->last_y);
    if (!slot) recycle_tail(path);
    check_bounds(*x, *y, pop_bounds);
    return 1;
}

std::int32_t Path_Peek(const PATH* path, Int* x, Int* y, Word depth) {
    const Word count = path->count;
    if (depth >= count) return 0;
    Word slot = (count - 1U) & 31U;
    *x = path->last_x;
    *y = path->last_y;
    auto* block = path->tail;
    while (depth) {
        walk_back(block, slot, *x, *y);
        if (!slot) {
            block = block->previous;
            slot = 32U;
        }
        --slot;
        --depth;
    }
    return 1;
}

PathPoolSaveState Path_GetPoolSaveState() {
    return {allocated(), high_water()};
}

void Path_ApplyPoolSaveState(PathPoolSaveState state) {
    allocated() = state.allocated;
    high_water() = state.high_water;
}

} // namespace dk
