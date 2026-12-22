// Run twice from a scratch PortMaster directory with a gamedata/ tree: write, then read.
#include "platform/audio_backend.h"
#include "render/backbuf.h"
#include "core/dk_data.h"
#include "core/dk_globals.h"
#include "platform/dk_platform.h"
#include "render/font.h"
#include "render/graph.h"
#include "platform/handheld_input.h"
#include "platform/handheld_options.h"
#include "editor/me.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_instant_desktop_live.h"
#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_layers.h"
#include "menus/mm_instant_poll.h"
#include "platform/mouse.h"
#include "platform/sdl_video_options.h"
#include "ui/shell.h"
#include "core/tactics.h"
#include "render/video.h"
#include "render/video_display.h"

#include <SDL.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace dk;

using sdl_video::ScalingFilter;
static_assert(!sdl_video::ScalingFilterAvailable(ScalingFilter::Xbrz2x));
static_assert(sdl_video::CycleScalingFilter(ScalingFilter::Sai2x, true) == ScalingFilter::Hq4x);
static_assert(sdl_video::CycleScalingFilter(ScalingFilter::Hq4x, false) == ScalingFilter::Sai2x);
static_assert(sdl_video::CycleScalingFilter(ScalingFilter::Hq4x, true) == ScalingFilter::Off);

constexpr std::array options{HandheldOption::swap_shoulders, HandheldOption::swap_face_buttons,
                             HandheldOption::fixed_resolution};
constexpr std::array labels{"Swap Bumpers/Triggers", "SWAP A/B X/Y", "FIXED 640X480"};
constexpr std::array buttons{"SwapShoulders", "SwapFaces", "FixedResolution"};
bool read_back;
bool multiplayer_reference;
bool menu_opened;
int main_visits;
SDL_JoystickID pad_id = -1;
std::size_t pad_step{};
std::array<const mm_instant::TIButton*, options.size()> option_buttons{};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void push(SDL_Event event) {
    require(SDL_PushEvent(&event) == 1, "Could not enqueue test input");
}

void schedule_tick() {
    require(SDL_AddTimer(60, [](Uint32, void*) -> Uint32 {
        SDL_Event tick{};
        tick.type = SDL_CONTROLLERBUTTONUP;
        tick.cbutton.which = -1;
        SDL_PushEvent(&tick);
        return 0;
    }, nullptr) != 0, "Could not schedule controller verification");
}

void tap_controller(SDL_GameControllerButton button) {
    for (bool down : {true, false}) {
        SDL_Event input{};
        input.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
        input.cbutton.which = pad_id;
        input.cbutton.button = button;
        input.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
        push(input);
    }
}

void save_frame(const char* path) {
    std::uint8_t palette[1024]{};
    Graph_PaletteGet(palette, 0, 256);
    Graph_SavePCX(path, Backbuf_GetBackbuffer(), palette);
    Backbuf_UngetBackbuffer();
}

void verify_frame() {
    auto* window = SDL_GL_GetCurrentWindow();
    int w{}, h{};
    SDL_GL_GetDrawableSize(window, &w, &h);
    require(w > 640 || h > 480, "Test requires a display larger than 640x480");
    Video_SetDynamicGameplayMode(true);
    Backbuf_SyncToVideo();
    require(Video_DynamicGameplayMode() == !read_back &&
            Video_OffScreenXSize() == (read_back ? 640 : std::max(640, w)) &&
            Video_OffScreenYSize() == (read_back ? 480 : std::max(480, h)),
            "Gameplay frame did not honor the loaded resolution option");
    SDL_Event resize{};
    resize.type = SDL_WINDOWEVENT;
    resize.window.windowID = SDL_GetWindowID(window);
    resize.window.event = SDL_WINDOWEVENT_RESIZED;
    push(resize);
    require(Video_PumpEvents(false, nullptr), "Display resize interrupted the test");
    int pending_w{}, pending_h{};
    require(!Video_PollGameplayResize(&pending_w, &pending_h) &&
            Video_OffScreenXSize() == (read_back ? 640 : std::max(640, w)) &&
            Video_OffScreenYSize() == (read_back ? 480 : std::max(480, h)),
            "Display resize changed the logical frame unexpectedly");
    std::printf("PASS %s gameplay frame %dx%d (drawable %dx%d)\n", read_back ? "fixed" : "native",
                Video_OffScreenXSize(), Video_OffScreenYSize(), w, h);
    Video_SetDynamicGameplayMode(false);
    Backbuf_SyncToVideo();
}

void click_menu_entry() {
    auto* window = SDL_GL_GetCurrentWindow();
    const auto& layout = original_data::shell_layout_defaults;
    const auto entry = multiplayer_reference ? 8 : 12;
    const int x = layout[entry] + 80, y = layout[entry + 1] + 15;
    Mouse_SetPosition(x, y);
    for (bool down : {true, false}) {
        SDL_Event event{};
        event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        event.button.windowID = SDL_GetWindowID(window);
        event.button.button = SDL_BUTTON_LEFT;
        event.button.x = x;
        event.button.y = y;
        push(event);
    }
}

void verify_title(const mm_instant::TIButton& button, std::size_t i, bool enabled) {
    const auto expected = std::string(labels[i]) +
        (i == 0 ? (enabled ? ": On" : ": Off") : (enabled ? ": ON" : ": OFF"));
    require(button.title.data == expected, "Options row did not display its label and current state");
    for (const auto* font : {button.normal_font, button.focus_font, button.active_font}) {
        require(Font_Width(button.title.data, font->index) < button.rect.coordinates.width,
                "Options text does not fit in the standard button");
    }
}

void verify_layout() {
    using namespace mm_instant;
    auto* page = ActiveMenu()->backdrop->child;
    require(page && std::string_view(page->name.data) == "HandheldOptions", "Handheld Options did not open");
    const auto& bounds = reinterpret_cast<const BitmapLayer*>(page)->bitmap.rect.coordinates;
    require(bounds.x == 0 && bounds.y == 0 && bounds.width == 640 && bounds.height == 480,
            "Options page does not match the Multiplayer frame");
    bool back_seen{};
    for (const auto* layer = page->child; layer; layer = layer->next) {
        const std::string_view name(layer->name.data);
        const auto& rect = layer->rect.coordinates;
        if (name == original_data::str_0060B3D8) {
            require(!back_seen && rect.x == 266 && rect.y == 410 && rect.width == 110 && rect.height == 32,
                    "Back button does not match Multiplayer");
            back_seen = true;
            continue;
        }
        const auto row = std::ranges::find(buttons, name);
        require(row != buttons.end(), "Options contains an extra label or widget");
        const auto i = static_cast<std::size_t>(row - buttons.begin());
        require(!option_buttons[i] && rect.x == 226 && rect.y == 186 + static_cast<int>(i) * 52 &&
                rect.width == 188 && rect.height == 30, "Options row does not match Multiplayer");
        const auto* button = reinterpret_cast<const TIButton*>(layer);
        require(button->normal_font->index == 1 && button->focus_font->index == 2 &&
                button->active_font->index == 3, "Options row does not use Multiplayer's standard fonts");
        option_buttons[i] = button;
    }

    require(back_seen, "Handheld Options is missing Back");
    for (std::size_t i = 0; i < options.size(); ++i) {
        require(option_buttons[i] && HandheldOptionEnabled(options[i]) == read_back,
                "Option button is missing or did not load from the user profile");
        verify_title(*option_buttons[i], i, read_back);
    }
}

void verify_options(const SDL_Event& event) {
    if (event.type != SDL_CONTROLLERBUTTONUP || event.cbutton.which != -1) return;
    const auto callbacks = Handheld_GetFocusCallbacks();
    if (!callbacks.action) {
        // The desktop can present its initial frame before installing its input callbacks.
        schedule_tick();
        return;
    }
    using namespace mm_instant;
    if (pad_step == 0) {
        require(callbacks.secondary_is_back(), "Menu has no controller Back route");
        for (int i = 0; i < SDL_NumJoysticks() && pad_id < 0; ++i) {
            const auto id = SDL_JoystickGetDeviceInstanceID(i);
            if (SDL_GameControllerFromInstanceID(id)) pad_id = id;
        }
        require(pad_id >= 0, "Test requires an active SDL controller");
    }
    if (multiplayer_reference) {
        require(lobby_main_page, "Multiplayer menu did not open");
        if (pad_step == 0) {
            save_frame("multiplayer-reference.pcx");
            Mouse_SetPosition(0, 0);
        } else {
            const auto* focus = DesktopPadFocusedLayer();
            require(callbacks.has_focus() && focus, "Multiplayer D-pad did not retain focus");
            const bool on_internet = std::string_view(focus->name.data) == "MainActiveNet";
            require(on_internet == (pad_step == 2), "Multiplayer D-pad did not move between the first two rows");
        }
        constexpr std::array moves{SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
                                   SDL_CONTROLLER_BUTTON_DPAD_UP};
        if (pad_step < moves.size()) {
            tap_controller(moves[pad_step++]);
            schedule_tick();
            return;
        }
        menu_opened = true;
        SDL_Event quit{};
        quit.type = SDL_QUIT;
        push(quit);
        return;
    }
    if (pad_step == 0) {
        verify_layout();
        Mouse_SetPosition(0, 0);
    } else {
        constexpr std::array focused_rows{0u, 1u, 0u, 0u, 1u, 1u, 2u, 2u};
        const auto* expected = option_buttons[focused_rows[pad_step - 1]];
        require(callbacks.has_focus() && DesktopPadFocusedLayer() == reinterpret_cast<const Layer*>(expected),
                "SDL D-pad did not highlight the expected row on the next frame");
        const auto& rect = expected->rect.coordinates;
        const auto* back = Backbuf_GetBackbuffer();
        const auto color = back->pixels[rect.y * back->width + rect.x + rect.width / 2];
        Backbuf_UngetBackbuffer();
        require(color == interface_frame_palette[6], "D-pad focus did not use the stock focused frame color");
        for (const auto* button : option_buttons)
            require(!(button->flags & 0x400U), "Controller confirm left mouse hover on a toggle");
    }

    constexpr std::array directions{SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
                                    SDL_CONTROLLER_BUTTON_DPAD_UP};
    constexpr std::array write_steps{SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_B};
    if (pad_step < directions.size()) {
        tap_controller(directions[pad_step]);
    } else if (!read_back && pad_step < directions.size() + write_steps.size()) {
        tap_controller(write_steps[pad_step - directions.size()]);
    } else {
        for (std::size_t i = 0; i < options.size(); ++i) {
            require(HandheldOptionEnabled(options[i]), "SDL Confirm did not toggle the focused option");
            verify_title(*option_buttons[i], i, true);
        }
        if (!read_back) save_frame("handheld-options.pcx");
        menu_opened = true;
        tap_controller(SDL_CONTROLLER_BUTTON_A); // A is Back after enabling the face swap.
        return;
    }
    ++pad_step;
    schedule_tick();
}

} // namespace

namespace dk {

void standalone_startup_stage(const char* stage) {
    const std::string_view name(stage);
    if (name == "Main Menu dispatch") {
        if (++main_visits == 1) {
            if (!multiplayer_reference) verify_frame();
            click_menu_entry();
        } else {
            SDL_Event quit{};
            quit.type = SDL_QUIT;
            push(quit);
        }
    } else if (name == (multiplayer_reference ? "MultiMenu: load and run desktop" : "Handheld Options")) {
        SDL_Event tick{};
        tick.type = SDL_CONTROLLERBUTTONUP;
        tick.cbutton.which = -1;
        push(tick);
    }
}

} // namespace dk

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    const std::string_view mode(argv[1]);
    if (mode != "write" && mode != "read" && mode != "multiplayer") return 2;
    read_back = mode == "read";
    multiplayer_reference = mode == "multiplayer";
    posix::ConfigureRoots("gamedata", "conf", "save");
    require(posix::SeedUserConfig(), "Could not initialize the scratch profile");
    std::string error;
    require(original_data::LoadFromExecutable("gamedata/dkreign.exe", error), "Could not load the stock executable");
    original_data::RefreshGraphRuntimeData();
    original_data::RefreshShellRuntimeData();
    SDL_SetMainReady();
    audio::set_asset_root(std::filesystem::current_path() / "gamedata");
    sdl_video::Config config{};
    config.fullscreen = true;
    sdl_video::SetConfig(config);
    me::InitializeEditorSingleton();
    mm_instant::InitializeChatWaitEvents();
    Video_SetControllerEventCallback(verify_options);
    shellNextMainMenu();
    char command[] = "";
    const int status = Tactics_WinMain(nullptr, nullptr, command, 0);
    mm_instant::DestroyChatWaitEvents();
    SDL_Quit();
    require(status == 0 && menu_opened && main_visits == (multiplayer_reference ? 1 : 2),
            "The requested menu did not complete its navigation");
    std::printf("PASS %s\n", multiplayer_reference ? "Multiplayer reference and SDL navigation" : argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
