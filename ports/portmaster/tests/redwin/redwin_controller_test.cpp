#include "render/backbuf.h"
#include "platform/dk_platform.h"
#include "core/dk_structs.h"
#include "sim/event.h"
#include "render/graph.h"
#include "ui/shell_chunks.h"
#include "ui/shell_redwin.h"
#include "render/video.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace dk;
using Action = RedwinControllerAction;

alignas(16) std::array<std::byte, kStandaloneDataEnd - kStandaloneDataBegin> image{};
std::array<std::uint8_t, 640 * 480> pixels{};
TILE_BITMAP backbuffer{pixels.data(), 1, 640, 480};
REDWIN_WINDOW* root;
REDWIN_WINDOW* active_list;
bool nested;
bool nested_parent_motion;
bool outline_seen;
int calls_to_present, driver_frame, native_movements, presses, releases, selected, escapes, scroll;
unsigned last_action;
std::array<char, 256> selected_name{};

template<class T> T& slot(std::uintptr_t va) { return *reinterpret_cast<T*>(va_to_addr(va)); }
RedwinWord word(const void* value) { return reinterpret_cast<RedwinWord>(value); }

void check(bool result, const char* message) {
    if (result) return;
    std::fprintf(stderr, "REDWIN controller fixture: %s\n", message);
    std::abort();
}

int __fastcall dialog_proc(REDWIN_WINDOW* window, unsigned message, RedwinWord a, RedwinWord b,
                            RedwinWord c, RedwinWord d) {
    switch (message & 0xFFFFU) {
    case 0x20:
        ++native_movements;
        break;
    case 0x2C:
        check(a == 27 && b == 1 && !c, "B uses the native Escape message and scan");
        ++escapes;
        window->data = nested ? 9 : 3;
        break;
    case 0x31: ++presses; break;
    case 0x30:
        ++releases;
        last_action = a;
        break;
    case 0x6B:
        ++selected;
        redwinSendMsg(reinterpret_cast<REDWIN_WINDOW*>(a), 0x71, word(selected_name.data()), 0, 0, 0);
        break;
    }
    return redwinProcDefault(window, message, a, b, c, d);
}

constexpr RedwinWord fixture_type = 0x54535430U;

REDWIN_WINDOW* button(REDWIN_WINDOW* owner, int x, int y, RedwinWord action) {
    return redwinInit(0x4254544EU, owner, 0, x, y, 50, 14, action, 0, 0, 0);
}

void focus_at(int x, int y, int width, int height) {
    RedwinControllerFocus focus{};
    check(redwinControllerFocusSnapshot(focus) && focus.x == x && focus.y == y &&
          focus.width == width && focus.height == height, "focus resolves to actual clipped widget bounds");
}

void send(Action action) { check(redwinControllerInput(action), "action accepted by active REDWIN dialog"); }

void add_rows() {
    for (const char* name : {"Alpha", "Beta", "Gamma", "Delta"}) {
        redwinSendMsg(active_list, 0x60, word(name), 0, 0, 0);
    }
}

int list_scroll() {
    auto* list = *reinterpret_cast<REDWIN_WINDOW**>(reinterpret_cast<std::byte*>(active_list) + 0x6C);
    return redwinSendMsg(list, 0x51, 0, 0, 0, 0);
}

} // namespace

namespace dk {

std::uintptr_t va_to_addr(std::uintptr_t va) noexcept {
    if (va < kStandaloneDataBegin || va >= kStandaloneDataEnd) std::abort();
    return reinterpret_cast<std::uintptr_t>(image.data()) + va - kStandaloneDataBegin;
}
void* dk_malloc(std::uint32_t size) noexcept { return std::calloc(1, size); }
void dk_free(void** ptr) noexcept { std::free(*ptr); *ptr = nullptr; }
void standalone_startup_stage(const char*) {}
void __fastcall Debug_Assert(int, const char*, const char*) { std::abort(); }
void* __fastcall chunkLoad(const char*, std::uint32_t, void*) { return nullptr; }
const void* __fastcall chunkFind(const void*, std::uint32_t) { return nullptr; }
void __fastcall chunkEnumDirectory(ShellDirectoryCallback, const char*, void*, int) { std::abort(); }
TILE_BITMAP* __fastcall Backbuf_GetBackbuffer() { return &backbuffer; }
int __fastcall Font_Height(int) { return 12; }
int __fastcall Font_Width(const char*, int) { return 10; }
void __fastcall Font_XPrint(int, int, const char*, int, int, const std::uint8_t*, const GRAPH_CLIP_RECT*, TILE_BITMAP*) {}
void __fastcall Graph_BmpCopy(TILE_BITMAP*, const GRAPH_CLIP_RECT*, GRAPH_DIRTY_GRID*, int, int,
                              const TILE_BITMAP*, int, int, int, int) {}
void __fastcall Graph_BmpOverlay(TILE_BITMAP*, const GRAPH_CLIP_RECT*, GRAPH_DIRTY_GRID*, int, int,
                                 const TILE_BITMAP*, int, int, int, int) {}
void __fastcall Graph_BmpHollowBox(TILE_BITMAP*, const GRAPH_CLIP_RECT*, GRAPH_DIRTY_GRID*, int, int, int, int, int) {}
void __fastcall Graph_BmpFilledBox(TILE_BITMAP*, const GRAPH_CLIP_RECT*, GRAPH_DIRTY_GRID*, int, int, int, int, int) {}
void __fastcall Graph_ScreenClear() {}
int __fastcall Video_SetPalette(const void*, int, int) { return 0; }
void __cdecl tlog(std::uint32_t, const char*, ...) {}
bool Tactics_WindowCloseRequested() noexcept { return false; }
void __fastcall Mouse_Current(int* x, int* y, unsigned* buttons) {
    *x = 500; *y = 410; *buttons = 0;
}
void __fastcall Graph_PageUpdate() {
    ++calls_to_present;
    if (pixels[20 * 640 + 10] == 0 && pixels[21 * 640 + 11] == 255) outline_seen = true;
}
int __fastcall Event_GetEvent(INPUT_EVENT**, INPUT_EVENT**, INPUT_EVENT*) { return 0; }
void __fastcall Event_PushEvent(INPUT_EVENT**, INPUT_EVENT**) {
    if (nested) {
        send(Action::down);
        focus_at(308, 208, 42, 14);
        send(Action::back);
        return;
    }
    const int motion = native_movements;
    switch (driver_frame++) {
    case 0: {
        send(Action::right);
        focus_at(10, 20, 50, 14);
        send(Action::activate);
        check(presses == 1 && releases == 1 && last_action == 243, "A takes actual button press and release path");
        send(Action::back);
        check(!root->data && escapes == 1, "stock main-menu Escape keeps root open");
        break;
    }
    case 1: {
        check(outline_seen && pixels[20 * 640 + 10] == 33 && pixels[21 * 640 + 11] == 33,
              "logical focus outline is presented and removed from backing pixels");
        send(Action::right);
        focus_at(110, 20, 50, 14);
        active_list->flags |= 1U;
        send(Action::right);
        focus_at(110, 20, 50, 14);
        active_list->flags &= ~1U;
        send(Action::down);
        focus_at(112, 64, 90, 12);
        send(Action::down);
        send(Action::down);
        check(list_scroll() == 1 && !selected,
              "D-pad reveals a real list item by scrolling without selecting");
        redwinSendMsg(active_list, 0x61, 0, 0, 0, 0);
        for (const char* name : {"New", "Alpha", "Beta", "Gamma", "Delta"}) {
            redwinSendMsg(active_list, 0x60, word(name), 0, 0, 0);
        }
        send(Action::activate);
        check(selected == 1 && std::strcmp(selected_name.data(), "Gamma") == 0,
              "A selects same semantic row with native list notice after rebuild");
        check(presses == 1 && releases == 1, "list activation did not activate a button");
        scroll = list_scroll();
        check(scroll == 2, "semantic row was re-revealed at its new index");
        break;
    }
    case 2: {
        auto* modal = redwinInit(fixture_type, nullptr, 0, 300, 200, 50, 28, 0, 0, 0, 0);
        button(modal, 8, 8, 9);
        nested = true;
        check(redwinDialogRun(modal) == 9, "nested dialog has exclusive focus and native back");
        nested = false;
        redwinSendMsg(modal, 2, 0, 0, 0, 0);
        focus_at(112, 76, 90, 12);
        slot<int>(0x0060C220U) = 15;
        send(Action::back);
        check(root->data == 3 && escapes == 3, "non-root B follows stock back to main");
        nested_parent_motion = native_movements > motion;
        return;
    }
    default: check(false, "desktop exceeded bounded fixture steps");
    }
    check(native_movements == motion, "pad actions emitted no pointer movement");
}

} // namespace dk

int main() {
    pixels.fill(33);
    check(!redwinControllerInput(Action::activate), "no route to gameplay outside REDWIN");
    redwinStartup();
    slot<int>(0x0060F084U) = 8;
    slot<int>(0x0060F088U) = 4;
    slot<int>(0x0060C220U) = 3;
    std::array<std::uint8_t, 3> white{63, 63, 63};
    redwinPaletteSet(white.data(), 255, 1);
    redwinClassInit(fixture_type, dialog_proc, 0);
    root = redwinInit(fixture_type, nullptr, 0, 0, 0, 640, 480, 0, 0, 0, 0);
    button(root, 10, 20, 243);
    button(root, 110, 20, 244);
    button(root, 210, 20, 245)->flags |= 1U;
    button(root, 310, 20, 246);
    redwinInit(fixture_type, root, 0, 310, 20, 50, 14, 0, 0, 0, 0);
    active_list = redwinInit(0x4C424F58U, root, 0, 110, 64, 100, 24, 8, 0, 0, 0);
    add_rows();
    check(redwinDialogRun(root) == 3 && nested_parent_motion, "root uses native dialog loop");
    redwinSendMsg(root, 2, 0, 0, 0, 0);
    check(!redwinControllerInput(Action::back) && calls_to_present >= 4, "active focus does not survive dialog lifetime");
    redwinShutdown();
    std::puts("PASS native REDWIN controller focus, activation, list rebuild, modal and outline fixture");
}
