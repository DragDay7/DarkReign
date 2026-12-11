#include "sim/event.h"
#include "core/error.h"
#include "core/tactics.h"

#include "core/dk_globals.h"
#include "platform/key.h"
#include "platform/mouse.h"

namespace dk {
namespace {

inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


INPUT_EVENT* allocate_event(int line, const char* file, const char* message) {
    auto* event = static_cast<INPUT_EVENT*>(dk_calloc(1, sizeof(INPUT_EVENT)));
    if (!event) {
        error_file() = file;
        error_line() = line;
        ::dk::_error(3, message);
    }
    return event;
}

void append(INPUT_EVENT** tail, INPUT_EVENT** head, INPUT_EVENT* event) {
    if (*tail) {
        (*tail)->next = event;
    } else {
        *head = event;
    }
    *tail = event;
}

void free_queue(INPUT_EVENT* head) {
    while (head) {
        auto* next = head->next;
        void* allocation = head;
        dk_free(&allocation);
        head = next;
    }
}

} // namespace

void Event_PushEvent(INPUT_EVENT** tail, INPUT_EVENT** head) {
    ::dk::Tactics_ProcessWinMessages();
    int x{}, y{};
    std::uint32_t buttons{};
    Mouse_Current(&x, &y, &buttons);

    constexpr std::uint32_t flags[]{0, 0x40, 0x200, 0x20, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000};
    DK_MOUSE_EVENT mouse{};
    while (Mouse_GetBufferedEvent(&mouse)) {
        unsigned bit = 0;
        for (auto remaining = mouse.flags; remaining; remaining >>= 1, ++bit) {
            if (!(remaining & 1)) continue;
            auto* event = allocate_event(0x64, original_data::str_005E2F48, original_data::str_005E2F6C);
            if (!event) continue;
            event->flags = bit < sizeof(flags) / sizeof(flags[0]) ? flags[bit] : 0;
            event->x = mouse.x;
            event->y = mouse.y;
            event->motion = mouse.motion;
            event->modifiers = mouse.modifiers;
            event->double_click = bit == 5 || bit == 6;
            append(tail, head, event);
        }
    }

    DK_KEY_EVENT key{};
    while (Key_PeekBufferedKey(&key)) {
        Key_GetBufferedKey(&key);
        auto* event = allocate_event(0x83, original_data::str_005E2F74, original_data::str_005E2F98);
        if (!event) continue;
        event->flags = 0x80;
        event->x = x;
        event->y = y;
        event->key = key.key;
        event->scan = key.scan;
        event->modifiers = key.modifiers;
        append(tail, head, event);
    }
}

void Event_ClearEventQueue(INPUT_EVENT* head) {
    free_queue(head);
}

void Event_ResetEvents() {
    free_queue(input_event_head());
    input_event_tail() = nullptr;
    input_event_head() = nullptr;
}

void Event_ClearEvents(INPUT_EVENT** head, INPUT_EVENT**) {
    free_queue(*head);
}

int Event_PeekEvent(const INPUT_EVENT* head, INPUT_EVENT* event) {
    if (!head) return 0;
    *event = *head;
    return 1;
}

int Event_GetEvent(INPUT_EVENT** tail, INPUT_EVENT** head, INPUT_EVENT* event) {
    auto* current = *head;
    if (!current) return 0;
    *event = *current;
    if (current->next) {
        *head = current->next;
        void* allocation = current;
        dk_free(&allocation);
    } else {
        dk_free(reinterpret_cast<void**>(head));
        *head = nullptr;
        *tail = nullptr;
    }
    return 1;
}

} // namespace dk
