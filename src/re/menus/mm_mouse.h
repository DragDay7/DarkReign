#pragma once

#include "platform/dk_platform.h"

namespace dk::mm_instant {

struct MenuCursorWorker {
    unsigned long id;
    void* thread;
};
struct MenuCursorEvents {
    void* stop;
    int created_stop;
    void* stopped;
    int created_stopped;
    std::uint8_t cleanup_flags;
};
inline MenuCursorWorker* menu_cursor_worker{};
inline MenuCursorEvents menu_cursor_events{};

void MenuMouseStart();
void MenuMouseEnd();

} // namespace dk::mm_instant

#define DK_MM_MOUSE_BINDINGS(X) \
    X(0x005783E0U, mm_instant::MenuMouseStart, "MultiMenu:mm_mouse.obj") \
    X(0x00578480U, mm_instant::MenuMouseEnd, "MultiMenu:mm_mouse.obj")
