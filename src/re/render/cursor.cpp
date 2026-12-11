#include "render/cursor.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstring>
#ifdef _WIN32
#include <io.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include "core/debug.h"
#include "core/error.h"
#include "platform/mouse.h"
#include "core/tlog.h"

#include "core/dk_structs.h"
#include "core/timer.h"

namespace dk {
namespace {

int current_cursor_storage{};
inline auto& current_cursor() noexcept { return current_cursor_storage; }
int current_frame_storage{};
inline auto& current_frame() noexcept { return current_frame_storage; }
std::uint32_t last_update_storage{};
inline auto& last_update() noexcept { return last_update_storage; }
std::uint32_t image_count_storage{};
inline auto& image_count() noexcept { return image_count_storage; }
std::uint8_t* images_storage{};
inline auto& images() noexcept { return images_storage; }
int cursor_count_storage{};
inline auto& cursor_count() noexcept { return cursor_count_storage; }
CURSOR* cursors_storage{};
inline auto& cursors() noexcept { return cursors_storage; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }



void assert_cursor(bool success, int line, const char* file, const char* condition) {
    if (success) return;
    ::dk::Debug_Assert(line, file, condition);
}

[[noreturn]] void error(int level, int line, const char* file, const char* message, const char* path) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(level, message, path);
}

} // namespace

void Cursor_Init() {
    current_cursor() = -1;
    image_count() = 0;
    images() = nullptr;
    cursor_count() = 0;
    cursors() = nullptr;
    current_frame() = 0;
}

void Cursor_Done() {
    if (images()) {
        image_count() = 0;
        dk_free(reinterpret_cast<void**>(&images()));
        images() = nullptr;
    }
    if (cursors()) {
        for (int i = 0; i < cursor_count(); ++i) dk_free(reinterpret_cast<void**>(&cursors()[i].frames));
        cursor_count() = 0;
        dk_free(reinterpret_cast<void**>(&cursors()));
        cursors() = nullptr;
    }
}

int Cursor_Load(const char* path) {
    Cursor_Done();
    Cursor_Init();
    const auto file = ::dk::OPEN(path, 0x8000);
    if (file == -1) error(0, 0x67, original_data::str_005E38A0, original_data::str_005E38C4, path);
    char signature[4]{};
    if (::_read(file, signature, 4) != 4 || std::strncmp(original_data::str_005E38D8, signature, 4)) {
        error(4, 0x6D, original_data::str_005E38E0, original_data::str_005E3904, path);
    }
    int version = 0;
    if (::_read(file, &version, 4) != 4) error(4, 0x73, original_data::str_005E3920, original_data::str_005E3944, path);
    if (version != 0x200) {
        error(4, 0xBD, original_data::str_005E3B3C, original_data::str_005E3B60, path);
    }
    std::uint32_t count = 0;
    if (::_read(file, &count, 4) != 4) error(4, 0x81, original_data::str_005E3968, original_data::str_005E398C, path);
    image_count() = count;
    const auto bytes = count << 10;
    images() = static_cast<std::uint8_t*>(dk_malloc(bytes));
    assert_cursor(images() != nullptr, 0x89, original_data::str_005E39B8, original_data::str_005E39A4);
    if (::_read(file, images(), bytes) != static_cast<int>(bytes)) error(4, 0x8D, original_data::str_005E39DC, original_data::str_005E3A00, path);
    int entries = 0;
    if (::_read(file, &entries, 4) != 4) error(4, 0x93, original_data::str_005E3A18, original_data::str_005E3A3C, path);
    cursor_count() = entries;
    cursors() = static_cast<CURSOR*>(dk_malloc(static_cast<unsigned>(entries) * sizeof(CURSOR)));
    assert_cursor(cursors() != nullptr, 0x9A, original_data::str_005E3A68, original_data::str_005E3A54);
    for (int i = 0; i < entries; ++i) {
        auto& cursor = cursors()[i];
        cursor.x = cursor.y = 0;
        ::_read(file, &cursor.x, 4);
        ::_read(file, &cursor.y, 4);
        int frames = 0;
        if (::_read(file, &frames, 4) != 4) error(4, 0xA8, original_data::str_005E3A8C, original_data::str_005E3AB0, path);
        cursor.frame_count = frames;
        const auto frame_bytes = static_cast<unsigned>(frames) * sizeof(*cursor.frames);
        auto* data = static_cast<std::int32_t*>(dk_malloc(frame_bytes));
        assert_cursor(data != nullptr, 0xB0, original_data::str_005E3AD4, original_data::str_005E3AC8);
        if (::_read(file, data, static_cast<unsigned>(frame_bytes)) != static_cast<int>(frame_bytes)) {
            error(4, 0xB4, original_data::str_005E3AF8, original_data::str_005E3B1C, path);
        }
        cursor.frames = data;
    }
    ::_close(file);
    return 1;
}

int Cursor_NrCursors() {
    return cursor_count();
}

int Cursor_SetCursor(int index) {
    assert_cursor(index >= 0 && index < cursor_count(), 0xD1, original_data::str_005E3BA8, original_data::str_005E3B88);
    if (index == current_cursor()) return 0;
    current_frame() = -1;
    current_cursor() = index;
    last_update() = Timer_get_ms() - 67U;
    return Cursor_UpdateFrame();
}

int Cursor_UpdateFrame() {
    assert_cursor(cursor_count() > 0, 0xE5, original_data::str_005E3BE4, original_data::str_005E3BCC);
    std::uint32_t now = 0;
    if (Timer_time_lapsed_ms(last_update(), 66, &now)) {
        const auto previous = current_frame();
        last_update() = now;
        const auto& cursor = cursors()[current_cursor()];
        if (++current_frame() >= cursor.frame_count) current_frame() = 0;
        if (current_frame() != previous) {
            const auto offset = static_cast<unsigned>(cursor.frames[current_frame()]) << 10;
            ::dk::Mouse_SetCursor(
                images() + offset, 32, cursor.x, cursor.y);
        }
    }
    return cursors()[current_cursor()].frame_count <= current_frame() + 1;
}

} // namespace dk
