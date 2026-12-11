#include "net/net_update.h"
#include "core/dk_data.h"
#include <cstdlib>
#include "core/error.h"
#include "net/net.h"

#include "core/dk_globals.h"
#include "core/dk_imports.h"
#include "core/tlog.h"

#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {
namespace {

anet::AnetAppParameters update_app_storage{};
inline auto& update_app() noexcept { return update_app_storage; }
[[maybe_unused]] inline auto& game_window() noexcept { return ::dk::g_game_window; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }


constexpr const char* source_file = original_data::str_00611B9C;

template<class... Args>
void log(int line, std::uint32_t mask, const char* format, Args... args) {
    log_file() = source_file;
    log_line() = line;
    ::dk::tlog(mask, format, args...);
}

} // namespace

int NET_UPDATE_check() {
    const int result = anet::dpGetAppVersion(net_anet_context(), &update_app());
    if (result == 0 || result == 2) {
        log(58, 0x8000, original_data::str_00611B68, update_app().session_type, update_app().platform,
            update_app().language);
    }
    if (result == 2) {
        log(64, 4, original_data::str_00611B4C);
        return 1;
    }
    if (result == 0) {
        log(70, 4, original_data::str_00611B34);
        return 0;
    }
    ::dk::NET_check_result(result, original_data::str_00611B24, source_file, 74);
    return 1;
}

void NET_UPDATE_get() {
#ifdef _WIN32
    const auto change_window = &::ShowWindow;
    const auto change_cursor = &::ShowCursor;
    change_window(game_window(), SW_MINIMIZE);
    change_cursor(TRUE);
    const int result = anet::dpDownloadUpdate(net_anet_context(), &update_app());
    if (result == 0) {
        log(96, 4, original_data::str_00611BE4);
        ::dk::Error_CriticalShutdown();
        std::exit(1);
    }
    change_cursor(FALSE);
    change_window(game_window(), SW_RESTORE);
    ::dk::NET_check_result(result, original_data::str_00611BD0, source_file, 104);
#endif
}

} // namespace dk
