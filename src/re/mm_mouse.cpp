#include "mm_mouse.h"

#include "cursor.h"
#include "dk_platform.h"
#include "graph.h"
#include "mm_instant_entry.h"

#ifdef _WIN32
#include <windows.h>
#else
#include "dk_platform_posix.h"
#endif

namespace dk::mm_instant {
namespace {

using Worker = MenuCursorWorker;
auto& worker() noexcept { return menu_cursor_worker; }
auto& stop_event() noexcept { return menu_cursor_events.stop; }
auto& stopped_event() noexcept { return menu_cursor_events.stopped; }

DWORD WINAPI update_cursor(void*) {
    const auto wait_for_event = &::WaitForSingleObject;
    while (wait_for_event(stop_event(), 10) != WAIT_OBJECT_0) {
        Cursor_UpdateFrame();
        Graph_PageUpdate();
    }
    ::SetEvent(stopped_event());
    return 1;
}

} // namespace

void MenuMouseStart() {
    if (worker()) return;
    Cursor_SetCursor(0x36);
    auto* storage = static_cast<Worker*>(AllocateObject(sizeof(Worker)));
    if (storage) {
#ifdef _WIN32
        storage->thread = ::CreateThread(nullptr, 0, update_cursor, nullptr, 0, &storage->id);
#else
        storage->id = 0;
        storage->thread = dk_create_thread(update_cursor, nullptr);
#endif
    }
    worker() = storage;
}

void MenuMouseEnd() {
    if (!worker()) return;
    ::SetEvent(stop_event());
    ::WaitForSingleObject(stopped_event(), INFINITE);
#ifndef _WIN32
    dk_join_thread(worker()->thread);
#endif
    DeleteObject(worker());
    worker() = nullptr;
    Cursor_SetCursor(0x35);
}

} // namespace dk::mm_instant
