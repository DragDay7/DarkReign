#include "core/priqueue.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/error.h"


#include <cstring>

namespace dk {
namespace {

void shift_up(PRIQUEUE* queue, std::int32_t index) {
    const auto item = queue->items[index];
    while (queue->items[index / 2].priority > item.priority) {
        queue->items[index] = queue->items[index / 2];
        index /= 2;
    }
    queue->items[index] = item;
}

void shift_down(PRIQUEUE* queue, std::int32_t index) {
    const auto item = queue->items[index];
    for (auto child = index * 2; child <= queue->count; child = index * 2) {
        if (child < queue->count && queue->items[child + 1].priority < queue->items[child].priority) ++child;
        if (queue->items[child].priority > item.priority) break;
        queue->items[index] = queue->items[child];
        index = child;
    }
    queue->items[index] = item;
}

void allocation_error(const char* file, std::int32_t line, const char* text) {
    ::dk::g_error_file = file;
    ::dk::g_error_line = line;
    ::dk::_error(3, text);
}

} // namespace

// 0x0045F9D0
void Priqueue_ShiftUp(PRIQUEUE* queue, std::int32_t index) {
    shift_up(queue, index);
}

// 0x0045FA70
PRIQUEUE* Priqueue_Create(std::int32_t capacity) {
    auto* queue = static_cast<PRIQUEUE*>(dk_malloc(sizeof(PRIQUEUE)));
    if (!queue) allocation_error(original_data::str_005E0DDC, 0x55, original_data::str_005E0E04);
    const std::uint32_t bytes = (static_cast<std::uint32_t>(capacity) + 1U) * sizeof(PRIQUEUE_ITEM);
    *queue = {};
    queue->capacity = capacity;
    queue->items = static_cast<PRIQUEUE_ITEM*>(dk_malloc(bytes));
    if (!queue->items) allocation_error(original_data::str_005E0E10, 0x5D, original_data::str_005E0E38);
    std::memset(queue->items, 0, bytes);
    queue->items[0].priority = 0;
    return queue;
}

// 0x0045FB30
void Priqueue_Destroy(PRIQUEUE* queue) {
    dk_free(reinterpret_cast<void**>(&queue->items));
    void* storage = queue;
    dk_free(&storage);
}

// 0x0045FB50
void Priqueue_Clear(PRIQUEUE* queue) {
    queue->count = 0;
}

// 0x0045FB60
void Priqueue_Push(PRIQUEUE* queue, const PRIQUEUE_ITEM* item) {
    if (queue->count < queue->capacity) ++queue->count;
    else if (queue->items[queue->count].priority <= item->priority) return;
    queue->items[queue->count] = *item;
    shift_up(queue, queue->count);
}

// 0x0045FC40; the correlated 0045FC4B is past the prologue and TEST.
int Priqueue_Pop(PRIQUEUE* queue, PRIQUEUE_ITEM* result) {
    if (queue->count == 0) return 0;
    *result = queue->items[1];
    const auto last = queue->count--;
    queue->items[1] = queue->items[last];
    shift_down(queue, 1);
    return 1;
}

// 0x0045FD30; 0045FD2E is the two-byte alignment instruction after Pop.
void Priqueue_ChangePri(PRIQUEUE* queue, const PRIQUEUE_ITEM* item) {
    std::uint32_t i = 1;
    while (i <= static_cast<std::uint32_t>(queue->count) &&
           (queue->items[i].x != item->x || queue->items[i].y != item->y)) ++i;
    const auto index = static_cast<std::int32_t>(i);
    const auto old = queue->items[index].priority;
    queue->items[index].priority = item->priority;
    if (old < item->priority) shift_up(queue, index);
    else if (old > item->priority) shift_down(queue, index);
}

} // namespace dk
