#include "core/dk_data.h"
#include "core/dk_structs.h"
#include "platform/handheld_input.h"
#include "core/mlstring.h"
#include "ui/shell.h"
#include "ui/shell_redwin.h"

#include <array>
#include <iostream>
#include <string_view>

namespace dk {
bool Shell_IsMainMenuTargetAllowed(int screen_id) noexcept;
void standalone_startup_stage(const char*) {}
}

namespace {

bool test_targets() {
    for (const int screen : {2, 3, 4, 6, 10, 11, 12, 14, 15}) {
        if (!dk::Shell_IsMainMenuTargetAllowed(screen)) {
            std::cerr << "Supported menu target disabled: " << screen << '\n';
            return false;
        }
    }
    return true;
}

bool test_layout(dk::REDWIN_WINDOW* menu) {
    using dk::PadAction;
    constexpr unsigned text = 0x54455854U, button = 0x4254544EU;
    const auto& layout = dk::original_data::shell_layout_defaults;
    const auto* handheld = dk::redwinFindWindow(menu, layout[12] + 80, layout[13] + 15);
    if (!handheld || handheld->type != button || handheld->action != 6 || handheld->flags & 1 ||
        handheld->width != 160 || handheld->height != 30 || !handheld->children ||
        handheld->children->type != text || std::string_view(handheld->children->text) != "Handheld Options") {
        std::cerr << "Handheld Options did not replace the Construction Kit button\n";
        return false;
    }
    dk::redwinSendMsg(menu, 0x30, 6, 0, 0, 0);
    if (menu->data != 6) return false;
    menu->data = 0;

    const int multiplayer_x = layout[8], multiplayer_y = layout[9];
    auto* multiplayer = dk::redwinFindWindow(menu, multiplayer_x + 80, multiplayer_y + 15);
    if (!multiplayer || multiplayer->x != multiplayer_x || multiplayer->y != multiplayer_y ||
        multiplayer->type != button || multiplayer->action != 11) {
        std::cerr << "Multiplayer hit target is not the action 11 button\n";
        return false;
    }
    dk::redwinSendMsg(menu, 0x30, 11, 0, 0, 0);
    if (menu->data != 11) return false;
    menu->data = 0;

    const dk::REDWIN_WINDOW* credit{};
    const dk::REDWIN_WINDOW* quit{};
    for (auto* child = menu->children; child; child = child->next) {
        if (child->type == text && std::string_view(child->text) == "recompiled by DragDay7")
            credit = child;
        if (child->type == button && child->action == 4) quit = child;
    }
    if (!credit || !quit || credit->flags != 0xA1 || credit->normal_x != 0 ||
        credit->x + credit->width / 2 != 320 || credit->x + credit->width / 2 != quit->x + quit->width / 2 ||
        credit->y < quit->y + quit->height + 6 || credit->y + credit->height > menu->height - 10 ||
        dk::redwinFindWindow(menu, 320, credit->y + credit->height / 2) != menu) {
        std::cerr << "Main Menu credit is missing, misplaced, or accepts mouse input\n";
        return false;
    }

    for (auto* child = menu->children; child; child = child->next) {
        if (child->type == button && (child->action == 2 || child->action == 15)) return false;
        if (child->type != button) continue;
        for (auto direction : {PadAction::down, PadAction::up, PadAction::left, PadAction::right}) {
            const auto* next = dk::RedwinPadNext(menu, child, direction);
            if (!next || next->type != button) return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (!test_targets()) return 1;
    std::string error;
    if (argc != 3 || !dk::original_data::LoadFromExecutable(argv[1], error)) {
        std::cerr << "Expected packed GOG executable and local string table: " << error << '\n';
        return 1;
    }
    dk::original_data::RefreshShellRuntimeData();
    dk::MLString_Init();
    const auto* strings = dk::MLString_Open(argv[2], 0, 0);
    dk::redwinStartup();
    constexpr unsigned main_menu = 0x4D41494EU;
    dk::redwinClassInit(main_menu, dk::shellProcMain);
    auto* menu = dk::redwinInit(main_menu, nullptr, 0, 0, 0, 640, 480, 0, 0, 0, 0);
    const bool passed = strings && menu && test_layout(menu);
    if (menu) dk::redwinSendMsg(menu, 2, 0, 0, 0, 0);
    dk::redwinShutdown();
    dk::MLString_Shutdown();
    if (!strings) std::cerr << "Could not open the local string table\n";
    if (!menu) std::cerr << "Could not initialize the Main Menu\n";
    if (!passed) std::cerr << "Main Menu layout or interaction did not match expectations\n";
    return passed ? 0 : 1;
}
