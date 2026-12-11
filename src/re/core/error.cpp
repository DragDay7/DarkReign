#include "core/error.h"
#include "core/dk_globals.h"

#include "core/debug.h"
#include "platform/dk_platform.h"
#include "render/graph.h"
#include "platform/input.h"
#include "platform/key.h"
#include "platform/mouse.h"
#include "audio/sound.h"
#include "core/tlog.h"
#include "render/video.h"

#ifdef _WIN32
#include <Windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dk {


namespace {

using Context = char[1024];
Context error_context_storage[3]{};
inline auto& error_context() noexcept { return error_context_storage; }
unsigned error_count_storage{};
inline auto& error_count() noexcept { return error_count_storage; }
int reporting_error_storage{};
inline auto& reporting_error() noexcept { return reporting_error_storage; }
inline const char*& source_file() noexcept { return ::dk::g_error_file; }
inline int& source_line() noexcept { return ::dk::g_error_line; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }

void append(char* buffer, std::size_t size, const char* text) {
    const auto used = std::strlen(buffer);
    std::snprintf(buffer + used, size - used, "%s", text);
}

[[noreturn]] void exit_game() {
    std::exit(EXIT_FAILURE);
}

const char* io_error() {
#pragma warning(suppress: 4996)
    return std::strerror(errno);
}

void log_error(const char* text) {
    log_file() = source_file();
    log_line() = source_line();
    tlog(1, "%s", text);
}

[[noreturn]] void report(int severity, const char* format, std::va_list args) {
    if (reporting_error()) {
        tlog(1, "ERR macro triggered twice");
        exit_game();
    }
    reporting_error() = 1;
    constexpr const char* titles[] = {
        "Unable to open file", "Unable to write file", "Text file parsing error", "Memory allocation error", "Fatal error",
    };
    char title[64]{};
    std::snprintf(title, sizeof(title), "TACTICS: %s",
                  severity >= 0 && severity < 5 ? titles[severity] : "Unhandled error");
    if (severity == 0 || severity == 1) Error_RegStr("Reason: %s", io_error());
    char message[1024]{};
    std::vsnprintf(message, sizeof(message), format, args);
    std::FILE* startup_log{};
    if (fopen_s(&startup_log, "native-startup.log", "a") == 0) {
        const auto* file = source_file();
        std::fprintf(startup_log, "%s: %s, line %d: %s\n", title, file ? file : "(unknown source)",
                     source_line(), message);
        for (unsigned i = 0; i < error_count() && i < 3; ++i) {
            std::fprintf(startup_log, "%s\n", error_context()[i]);
        }
        std::fclose(startup_log);
    }
    log_error(title);
    log_error(message);
    Debug_CallStackDump();
    Error_CriticalShutdown();
    char detail[4096]{};
    std::snprintf(detail, sizeof(detail), "%s\n\n", message);
    for (unsigned i = 0; i < error_count() && i < 3; ++i) {
        append(detail, sizeof(detail), error_context()[i]);
        append(detail, sizeof(detail), "\n");
        log_error(error_context()[i]);
    }
    if (error_count()) append(detail, sizeof(detail), "\n");
    if (tlog_initialised()) append(detail, sizeof(detail), "There may be further info in the file 'tactics.log'\n");
#ifdef _WIN32
    if (severity == 3) {
        MessageBoxA(nullptr, "Your machine has run out of memory.\nClose any other running applications.",
                    "No more available memory", MB_OK | MB_ICONERROR | MB_SYSTEMMODAL);
    } else {
        MessageBoxA(nullptr, detail, title, MB_OK | MB_ICONWARNING | MB_SYSTEMMODAL | MB_SETFOREGROUND);
    }
#else
    std::fprintf(stderr, "%s: %s\n", title, detail);
#endif
    exit_game();
}

} // namespace

void Error_CriticalShutdown() {
    const auto window = g_game_window;
    Sound_Close();
    Graph_ScreenClear();
    Video_Close(window);
    Mouse_Done();
    Key_Done();
    Input_Close(window);
#ifdef _WIN32
    ShowCursor(TRUE);
    if (window) ShowWindow(window, SW_SHOWMINIMIZED);
#endif
}

int Error_RegStr(const char* format, ...) {
    if (error_count() >= 3) return 0;
    std::va_list args;
    va_start(args, format);
    auto& entry = error_context()[error_count()];
    std::vsnprintf(entry, sizeof(entry), format, args);
    va_end(args);
    ++error_count();
    return 1;
}

void _error(int severity, const char* format, ...) {
    std::va_list args;
    va_start(args, format);
    report(severity, format, args);
}

void Error_ReportAt(const char* file, int line, int severity, const char* format, ...) {
    source_file() = file;
    source_line() = line;
    std::va_list args;
    va_start(args, format);
    report(severity, format, args);
}

} // namespace dk
