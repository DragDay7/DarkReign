#include "render/backbuf.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "platform/dderrno.h"
#include "core/debug.h"
#include "core/error.h"
#include "render/graph.h"
#include "core/tlog.h"
#include "render/video.h"


namespace dk {
namespace {

TILE_BITMAP* backbuffer_storage{};
inline auto& backbuffer() noexcept { return backbuffer_storage; }
int locked_storage{};
inline auto& locked() noexcept { return locked_storage; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }


void assertion(int line, const char* file, const char* condition) {
    ::dk::Debug_Assert(line, file, condition);
}

void clear_buffer() {
    if (!backbuffer()) assertion(0x1E, original_data::str_005F4450, original_data::str_005F4444);
    *backbuffer() = {nullptr, 1, 0, 0};
}

void log_video_error(int result, int line, const char* file, const char* format) {
    trace_file() = file;
    trace_line() = line;
    const auto* reason = ::dk::ddstrerror(result);
    ::dk::tlog(2, format, reason);
}

TILE_BITMAP* lock_buffer() {
    if (!locked()) {
        const auto result = ::dk::Video_LockOffScreen();
        if (result == 0) {
            if (!backbuffer()) assertion(0x4B, original_data::str_005F44B0, original_data::str_005F44A4);
            backbuffer()->pixels = ::dk::Video_OffScreenPtr();
            backbuffer()->width = ::dk::Video_OffScreenPitch();
            backbuffer()->height = ::dk::Video_OffScreenYSize();
            backbuffer()->flags = 1;
            if (backbuffer()->width <= 0) assertion(__LINE__, __FILE__, "backbuffer width > 0");
            if (backbuffer()->height <= 0) assertion(__LINE__, __FILE__, "backbuffer height > 0");
            locked() = 1;
        } else {
            log_video_error(result, 0x56, original_data::str_005F4564, original_data::str_005F4588);
            clear_buffer();
        }
    }
    return locked() ? backbuffer() : nullptr;
}

} // namespace

void Backbuf_Init() {
    backbuffer() = static_cast<TILE_BITMAP*>(dk_malloc(sizeof(TILE_BITMAP)));
    if (!backbuffer()) {
        error_file() = original_data::str_005F4474;
        error_line() = 0x2A;
        ::dk::_error(3, original_data::str_005F4498);
    }
    clear_buffer();
    auto* target = lock_buffer();
    ::dk::Graph_BmpFill(target, 0, map_dirty_grid, 0);
}

void Backbuf_Done() {
    if (backbuffer()) {
        dk_free(reinterpret_cast<void**>(&backbuffer()));
        backbuffer() = nullptr;
    }
}

TILE_BITMAP* Backbuf_GetBackbuffer() {
    return lock_buffer();
}

void Backbuf_SyncToVideo() {
    if (backbuffer() && locked()) {
        backbuffer()->pixels = Video_OffScreenPtr();
        backbuffer()->width = Video_OffScreenPitch();
        backbuffer()->height = Video_OffScreenYSize();
    }
}

void Backbuf_UngetBackbuffer() {
    if (!locked()) return;
    const auto result = ::dk::Video_UnlockOffScreen();
    if (result == 0) {
        clear_buffer();
        locked() = 0;
    } else {
        log_video_error(result, 0x6C, original_data::str_005F45A8, original_data::str_005F45CC);
    }
}

} // namespace dk
