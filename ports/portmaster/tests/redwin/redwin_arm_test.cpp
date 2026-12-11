#include "ui/shell_redwin.h"
#include "sim/event.h"
#include "platform/key.h"
#include "ui/shell_chunks.h"
#include "render/video.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dk::portmaster {
// REDWIN arena fixture only: do not link the production GOG loader or read a
// commercial file for this input and native callback/layout test.
StartupImage::StartupImage(const std::filesystem::path&)
    : storage_(data_end - data_begin), addresses_(data_begin, storage_) {}
} // namespace dk::portmaster

namespace {

using namespace dk;
constexpr RedwinWord dialog_type = 0x54455354, button_type = 0x4254544E;
std::array<std::uint8_t, 640 * 480> pixels{};
std::array<unsigned, 8> actions{};
unsigned presses{}, releases{}, keys_seen{}, pumps{}, presentations{};
REDWIN_WINDOW* viewport{};
REDWIN_WINDOW* thumb{};

void check(bool passed, const char* message) {
    if (passed) return;
    std::fprintf(stderr, "AArch64 REDWIN fixture: %s\n", message);
    std::abort();
}

int dialog(REDWIN_WINDOW* window, unsigned message, RedwinWord a, RedwinWord b, RedwinWord c, RedwinWord d) {
    if (message == 0x31) ++presses;
    if (message == 0x30) actions.at(releases++) = a;
    if (message == 0x2C) {
        check(a == 27 && b == 1, "native key message");
        ++keys_seen;
        window->data = 9;
    }
    return redwinProcDefault(window, message, a, b, c, d);
}

void edge(bool down, int x, std::uint32_t tick) {
    check(Mouse_NativeButton(PortMouseButton::left, down, x, 15, tick, 0), "queue native pointer edge");
}

bool pump(void*) {
    if (viewport) {
        using Action = RedwinControllerAction;
        const auto scroll = [] { return redwinSendMsg(viewport, 0x51, 0, 0, 0, 0); };
        const int initial_y = thumb->y;
        check(scroll() == 1 && redwinControllerInput(Action::activate) && redwinControllerEditing(),
              "first A edits the distinct scrollbar thumb");
        check(redwinControllerInput(Action::right) && scroll() == 1 &&
              redwinControllerInput(Action::down) && scroll() == 2 && thumb->y > initial_y,
              "vertical draft scrolls native geometry, horizontal direction does not");
        check(redwinControllerInput(Action::back) && !redwinControllerEditing() &&
              scroll() == 1 && thumb->y == initial_y && keys_seen == 1,
              "editing B restores the exact viewport without sending Escape");
        check(redwinControllerInput(Action::activate) && redwinControllerInput(Action::down) &&
              redwinControllerInput(Action::activate) && !redwinControllerEditing() && scroll() == 2,
              "second A keeps the native viewport without selecting a list row");
        check(redwinControllerInput(Action::activate) && redwinControllerInput(Action::down) && scroll() == 3,
              "another draft starts from the committed position");
        redwinPortCancelPointer(3);
        check(!redwinControllerEditing() && scroll() == 2, "input loss restores the committed viewport");
        return redwinControllerInput(Action::back);
    }
    switch (pumps++) {
    case 0:
        // Both taps are in the same pump; final pointer position and held
        // mask describe neither tap.
        edge(true, 15, 1000); edge(false, 15, 1001);
        edge(true, 55, 1010); edge(false, 55, 1011);
        Mouse_NativeMotion(400, 200);
        break;
    case 1:
        check(presses == 2 && releases == 2 && actions[0] == 243 && actions[1] == 244,
              "both batched taps preserved in order at original coordinates");
        edge(true, 15, 2000);
        check(redwinPortInputCheckpoint() && presses == 3 && releases == 2, "checkpoint runs physical press");
        check(redwinControllerInput(RedwinControllerAction::activate) && releases == 2,
              "same-batch A cannot interrupt an earlier held pointer press");
        Mouse_NativeCancelButton(PortMouseButton::left);
        redwinPortCancelPointer(1);
        check(redwinPortInputCheckpoint() && releases == 2, "canceled pointer does not release");
        edge(true, 55, 3000); edge(false, 55, 3001);
        check(redwinPortInputCheckpoint() && actions[2] == 244, "checkpoint delivers earlier tap");
        check(Key_NativeEvent(1, 27, true, false), "queue native Escape");
        check(redwinPortInputCheckpoint() && keys_seen == 1, "checkpoint delivers Escape after tap");
        edge(true, 15, 4000); edge(false, 15, 4001);
        break;
    default: check(false, "unbounded dialog pump");
    }
    return true;
}

RedwinPortSurface surface(void*) { return {pixels.data(), 640, 640, 480}; }
void present(void*) { ++presentations; }
void clear(void*) { pixels.fill(0); }
void blit(void*, const RedwinPortClip*, int, int, RedwinPortBitmap, int, int, int, int, bool) {
    check(false, "unexpected graphics asset in focused input test");
}
void box(void*, const RedwinPortClip*, int, int, int, int, int, bool) {}
int font_width(void*, const char*, int) { return 8; }
int font_height(void*, int) { return 12; }
void font_print(void*, int, int, const char*, int, const RedwinPortClip*) {}

} // namespace

namespace dk {

void* chunkLoad(const char*, std::uint32_t, void*) { return nullptr; }
const void* chunkFind(const void*, std::uint32_t) { return nullptr; }
void chunkEnumDirectory(ShellDirectoryCallback, const char*, void*, int) { std::abort(); }
int Video_SetPalette(const void*, int, int) { return 0; }
void Video_StagePalette(const VideoPaletteEntry* palette) { Video_SetPalette(palette, 0, 256); }

} // namespace dk

int main() {
    portmaster::EnginePlatform engine(".");
    Mouse_Init();
    Key_Clear();
    const RedwinPortServices services{nullptr, pump, surface, present, clear, blit, box,
                                      font_width, font_height, font_print};
    redwinSetPortServices(&services);
    redwinStartup();
    check(redwinClassInit(dialog_type, dialog, 0) == 0, "bind typed native dialog callback");
    auto* root = redwinInit(dialog_type, nullptr, 0, 0, 0, 640, 480, 0, 0, 0, 0);
    auto* left = redwinInit(button_type, root, 0, 10, 10, 20, 20, 243, 0, 0, 0);
    auto* right = redwinInit(button_type, root, 0, 50, 10, 20, 20, 244, 0, 0, 0);
    check(root && left && right && redwinDataPointer(redwinDataWord(right), sizeof(*right)) == right &&
          root->children.get() == right && right->next.get() == left && right->parent.get() == root &&
          root->proc == dialog, "four-byte arena references and typed callback dispatch");
    check(redwinDialogRun(root) == 9 && pumps == 2 && presentations == 2 && presses == 4 && releases == 3 &&
          keys_seen == 1 && !redwinPortInputCheckpoint(), "single pump, no actions after transition");
    redwinSendMsg(root, 2, 0, 0, 0, 0);
    auto& memory = engine.memory();
    *memory.get(portmaster::LegacyRef<int>{0x0060F084U}) = 10;
    *memory.get(portmaster::LegacyRef<int>{0x0060F088U}) = 8;
    root = redwinInit(dialog_type, nullptr, 0, 0, 0, 640, 480, 0, 0, 0, 0);
    auto* box_window = redwinInit(0x53424F58U, root, 0, 20, 40, 100, 60, 0, 0, 0, 0);
    check(box_window != nullptr, "create a native scroll-only box");
    viewport = box_window->children;
    check(viewport && viewport->proc == redwinProcLIST && viewport->next &&
          viewport->next->proc == redwinProcSCRL, "native scroll box owns list and scrollbar");
    thumb = viewport->next->children;
    check(thumb && thumb->proc == redwinProcGRAB, "native scrollbar owns its thumb");
    auto* caption = reinterpret_cast<char*>(memory.resolve(0x0060F1E0U, 8));
    std::memcpy(caption, "Row", 4);
    for (int i = 0; i < 10; ++i) redwinSendMsg(box_window, 0x60, redwinDataWord(caption), 0, 0, 0);
    redwinSendMsg(box_window, 0x50, 1, 0, 0, 0);
    check(redwinDialogRun(root) == 9 && keys_seen == 2, "normal back exits after closing the edit");
    redwinSendMsg(root, 2, 0, 0, 0, 0);
    redwinShutdown();
    redwinSetPortServices(nullptr);
    std::puts("PASS AArch64 REDWIN layout, ordered input, cancellation and native scrollbar edits");
}
