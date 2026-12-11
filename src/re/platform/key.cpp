#include "platform/key.h"
#include "core/dk_data.h"
#include <cstdio>
#include "core/tlog.h"

#include "core/dk_globals.h"
#include "core/mlstring.h"
#include "core/timer.h"

#include <cstring>

namespace dk {
namespace {

int installed_storage{};
inline auto& installed() noexcept { return installed_storage; }
std::uint32_t slow_repeat_storage{};
inline auto& slow_repeat() noexcept { return slow_repeat_storage; }
std::uint32_t repeat_start_storage{};
inline auto& repeat_start() noexcept { return repeat_start_storage; }
DK_KEY_EVENT held_key_storage{};
inline auto& held_key() noexcept { return held_key_storage; }
std::uint32_t repeat_delay_storage{};
inline auto& repeat_delay() noexcept { return repeat_delay_storage; }
std::uint8_t normal_keys_storage[184]{};
inline auto& normal_keys() noexcept { return normal_keys_storage; }
std::uint8_t shifted_keys_storage[184]{};
inline auto& shifted_keys() noexcept { return shifted_keys_storage; }
std::uint8_t keyboard_state_storage[256]{};
inline auto& keyboard_state() noexcept { return keyboard_state_storage; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
bool acquired;


std::uint8_t lookup_scan(const char* format, int scan, std::uint8_t character) {
    char key[50]{};
    const char fallback[]{static_cast<char>(character), '\0'};
    std::sprintf(key, format, scan);
    return static_cast<std::uint8_t>(*MLString_KeyLookupPtrDef(key, 1, fallback));
}

struct ScanGlyph {
    std::uint8_t scan, normal, shifted;
};

constexpr ScanGlyph scan_glyphs[]{
    {2, '1', '!'}, {3, '2', '@'}, {4, '3', '#'}, {5, '4', '$'}, {6, '5', '%'},
    {7, '6', '^'}, {8, '7', '&'}, {9, '8', '*'}, {10, '9', '('}, {11, '0', ')'},
    {12, '-', '_'}, {13, '=', '+'},
    {16, 'q', 'Q'}, {17, 'w', 'W'}, {18, 'e', 'E'}, {19, 'r', 'R'}, {20, 't', 'T'},
    {21, 'y', 'Y'}, {22, 'u', 'U'}, {23, 'i', 'I'}, {24, 'o', 'O'}, {25, 'p', 'P'},
    {26, '[', '{'}, {27, ']', '}'},
    {30, 'a', 'A'}, {31, 's', 'S'}, {32, 'd', 'D'}, {33, 'f', 'F'}, {34, 'g', 'G'},
    {35, 'h', 'H'}, {36, 'j', 'J'}, {37, 'k', 'K'}, {38, 'l', 'L'}, {39, ';', ':'},
    {40, '\'', '"'}, {41, '`', '~'}, {43, '\\', '|'},
    {44, 'z', 'Z'}, {45, 'x', 'X'}, {46, 'c', 'C'}, {47, 'v', 'V'}, {48, 'b', 'B'},
    {49, 'n', 'N'}, {50, 'm', 'M'}, {51, ',', '<'}, {52, '.', '>'}, {53, '/', '?'},
    {55, '*', '*'}, {57, ' ', ' '}, {74, '-', '-'}, {78, '+', '+'},
    {28, '\r', '\r'}, {156, '\r', '\r'}, {83, '\b', '\b'}, {14, '\b', '\b'},
    {15, '\t', '\t'}, {1, 27, 27},
};

void reset_queue(KEY_QUEUE& queue) {
    queue.count = queue.write = queue.read = 0;
}

void clear_state() {
    std::memset(keyboard_state(), 0, sizeof(keyboard_state()));
}

bool pressed(int scan) {
    return (keyboard_state()[scan] & 0x80) != 0;
}

int modifiers() {
    return (pressed(0x2A) ? 2 : 0) | (pressed(0x36) ? 1 : 0) |
           (pressed(0x1D) || pressed(0x9D) ? 4 : 0) |
           (pressed(0x38) || pressed(0xB8) ? 8 : 0) | (pressed(0x0F) ? 0x10 : 0);
}

int advance(const KEY_QUEUE& queue, int index) {
    return static_cast<unsigned>(queue.capacity) - static_cast<unsigned>(index) == 1
        ? 0 : static_cast<int>(static_cast<unsigned>(index) + 1);
}

int put(KEY_QUEUE& queue, const DK_KEY_EVENT& event) {
    if (queue.count == queue.capacity) return 0;
    trace_file() = original_data::str_005CF4AC;
    trace_line() = 0x103;
    ::dk::tlog(0x200, original_data::str_005CF4CC, event.key);
    queue.events[queue.write] = event;
    queue.write = advance(queue, queue.write);
    ++queue.count;
    return 1;
}

int peek(const KEY_QUEUE& queue, DK_KEY_EVENT& event) {
    if (!queue.count) return 0;
    event = queue.events[queue.read];
    return 1;
}

int get(KEY_QUEUE& queue, DK_KEY_EVENT& event) {
    if (!peek(queue, event)) return 0;
    queue.read = advance(queue, queue.read);
    --queue.count;
    return 1;
}

} // namespace

void Key_SetupXlate() {
    std::memset(normal_keys(), 0, sizeof(normal_keys()));
    for (const auto& glyph : scan_glyphs) normal_keys()[glyph.scan] = lookup_scan(original_data::str_005CF490, glyph.scan, glyph.normal);
    std::memset(shifted_keys(), 0, sizeof(shifted_keys()));
    for (const auto& glyph : scan_glyphs) shifted_keys()[glyph.scan] = lookup_scan(original_data::str_005CF49C, glyph.scan, glyph.shifted);
}

std::uint8_t mlscancode(int scan, std::uint8_t fallback) {
    return lookup_scan(original_data::str_005CF490, scan, fallback);
}

std::uint8_t mlsscancode(int scan, std::uint8_t fallback) {
    return lookup_scan(original_data::str_005CF49C, scan, fallback);
}

int KeyboardQ_IsEmpty(const KEY_QUEUE* queue) {
    return queue->count == 0;
}

int KeyboardQ_IsFull(const KEY_QUEUE* queue) {
    return queue->count == queue->capacity;
}

void KeyboardQ_Init(KEY_QUEUE* queue) {
    queue->capacity = KEY_QUEUE::storage_capacity;
    reset_queue(*queue);
}

int KeyboardQ_Put(KEY_QUEUE* queue, const DK_KEY_EVENT* event) {
    return put(*queue, *event);
}

int KeyboardQ_Get(KEY_QUEUE* queue, DK_KEY_EVENT* event) {
    return get(*queue, *event);
}

int KeyboardQ_Peek(const KEY_QUEUE* queue, DK_KEY_EVENT* event) {
    return peek(*queue, *event);
}

void KeyboardQ_Flush(KEY_QUEUE* queue) {
    reset_queue(*queue);
    clear_state();
}

void Key_Clear() {
    clear_state();
    held_key().scan = 0;
}

long Key_Init() {
    acquired = false;
    clear_state();
    held_key().scan = 0;
    KeyboardQ_Init(&keyboard_queue());
    std::memset(normal_keys(), 0, sizeof(normal_keys()));
    std::memset(shifted_keys(), 0, sizeof(shifted_keys()));
    installed() = 1;
    return 0;
}

void Key_Done() {
    Key_Unacquire();
    installed() = 0;
}

void Key_Acquire() {
    if (!installed()) return;
    acquired = true;
    Key_Clear();
}

void Key_Unacquire() {
    acquired = false;
    Key_FlushBuffer();
}

int Key_ReadState() {
    return acquired;
}

int Key_Pressed(int scan) {
    return scan >= 0 && scan < 256 ? keyboard_state()[scan] & 0x80 : 0;
}

int Key_CustomKeyState() {
    return modifiers();
}

void Key_HandleScan(std::uint8_t scan, bool down) {
    if (!acquired || !scan) return;
    keyboard_state()[scan] = down ? 0x80 : 0;
    auto& held = held_key();
    if (!down) {
        if (held.scan == scan) held.scan = 0;
        return;
    }

    const auto modifier = modifiers();
    held.scan = scan;
    held.key = scan < 184
        ? (pressed(0x2A) || pressed(0x36) ? shifted_keys()[scan] : normal_keys()[scan])
        : 0;
    held.modifiers = static_cast<std::uint8_t>(modifier);
    repeat_start() = Timer_get_ms();
    repeat_delay() = slow_repeat() ? 200 : 400;
    if ((modifier & 0xE) == 0xE && (scan == 0x4E || scan == 0x4A)) {
        slow_repeat() = scan == 0x4E;
        return;
    }
    put(keyboard_queue(), held);
}

void Key_UpdateEvents() {
    if (!acquired) return;
    const auto now = Timer_get_ms();
    if (now - repeat_start() <= repeat_delay() || !held_key().scan) return;
    put(keyboard_queue(), held_key());
    repeat_delay() = slow_repeat() ? 20 : 50;
    repeat_start() = now;
}

void Key_FlushBuffer() {
    reset_queue(keyboard_queue());
    Key_Clear();
}

int Key_GetBufferedKey(DK_KEY_EVENT* event) {
    return get(keyboard_queue(), *event);
}

int Key_PeekBufferedKey(DK_KEY_EVENT* event) {
    return peek(keyboard_queue(), *event);
}

} // namespace dk
