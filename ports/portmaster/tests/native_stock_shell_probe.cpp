#include "platform/dk_platform.h"
#include "sim/building_actor_record.h"
#include "core/engine_math_state.h"
#include "world/fog.h"
#include "ui/igievnt.h"
#include "core/line.h"
#include "world/map.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_scrollbox.h"
#include "sim/scenario_team_fields.h"
#include "ui/shell.h"
#include "ui/shell_redsmk.h"
#include "shell_session.h"
#include "tactics_setup.h"
#include "sim/unit_actor_record.h"
#include "sim/unitmisc.h"
#include "render/video.h"

#include <SDL.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <span>
#include <string_view>

namespace {
enum class Route { enter_single, single, campaign, briefing, quit, done };
enum class Edition { neither, original, expansion };
Route route = Route::enter_single;
Edition edition = Edition::neither;
unsigned observed_frames;
unsigned focus_attempts;
SDL_TimerID skip_timer;
Uint32 skip_window;
bool mission_handoff;
bool mission_move;
bool mission_building_hud;
bool solo_route;
enum class SoloStage { shell, lobby, picker, selected, editing, hover, option, gameplay, done };
SoloStage solo_stage = SoloStage::shell;
char briefing_faction;

void pointer_edge(int x, int y, std::uint8_t button, bool down) {
    auto* window = SDL_GL_GetCurrentWindow();
    int width{}, height{};
    SDL_GetWindowSize(window, &width, &height);
    if (width <= 0 || height <= 0) throw std::runtime_error("No SDL shell viewport");
    const int view_width = std::min(width, height * 4 / 3);
    const int view_height = std::min(height, width * 3 / 4);
    SDL_Event event{};
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.windowID = SDL_GetWindowID(window);
    event.button.button = button;
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.button.x = (width - view_width) / 2 + x * view_width / 640;
    event.button.y = (height - view_height) / 2 + y * view_height / 480;
    if (SDL_PushEvent(&event) != 1) throw std::runtime_error("Cannot enqueue shell pointer edge");
}

void click(int x, int y, std::uint8_t button = SDL_BUTTON_LEFT) {
    pointer_edge(x, y, button, true);
    pointer_edge(x, y, button, false);
}

void post_quit() {
    SDL_Event quit{};
    quit.type = SDL_QUIT;
    if (SDL_PushEvent(&quit) != 1) throw std::runtime_error("Cannot enqueue diagnostic SDL quit");
    route = Route::done;
}

template<class T>
T& slot(dk::portmaster::LegacyWord address) {
    return *dk::portmaster::EnginePlatform::current().memory().get(dk::portmaster::LegacyRef<T>{address});
}

template<class T>
T& widget_cell(dk::mm_instant::Layer* widget, std::size_t offset) {
    return *reinterpret_cast<T*>(reinterpret_cast<std::byte*>(widget) + offset);
}

void check_map_scroll_edit(dk::mm_instant::Layer* list) {
    using namespace dk::mm_instant_ui;
    using Edit = ControllerEditInput;
    auto* slider = widget_cell<dk::StoredData<dk::mm_instant::Layer>>(list, 0x80).get();
    const int position = widget_cell<int>(list, 0x64), selection = widget_cell<int>(list, 0x50);
    const int step = widget_cell<int>(list, 0x7C);
    if (!slider || step <= 0 ||
        !controller_widget_edit(slider, Edit::activate) || !controller_widget_edit(nullptr, Edit::down) ||
        widget_cell<int>(list, 0x64) != position || !controller_widget_edit(nullptr, Edit::cancel) ||
        controller_widget_edit_active() || widget_cell<int>(list, 0x64) != position)
        throw std::runtime_error("Map scrollbar draft or rollback changed the bound viewport");
    if (!controller_widget_edit(slider, Edit::activate) || !controller_widget_edit(nullptr, Edit::down) ||
        !controller_widget_edit(nullptr, Edit::activate) || widget_cell<int>(list, 0x64) != position + step ||
        widget_cell<int>(list, 0x50) != selection || !controller_widget_edit(slider, Edit::activate) ||
        !controller_widget_edit(nullptr, Edit::up) || !controller_widget_edit(nullptr, Edit::activate) ||
        widget_cell<int>(list, 0x64) != position || widget_cell<int>(list, 0x50) != selection)
        throw std::runtime_error("Map scrollbar edit did not commit one step independently of selection");
}

void check_fog_edit_rollback(dk::mm_instant::Layer* fog) {
    using namespace dk::mm_instant_ui;
    using Edit = ControllerEditInput;
    const auto snapshot = [&] {
        return std::array{widget_cell<int>(fog, 0x50), widget_cell<int>(fog, 0x54),
                          widget_cell<int>(fog, 0x60), widget_cell<int>(fog, 0x64),
                          slot<int>(0x0070F554U), slot<int>(0x00713F28U)};
    };
    const auto saved = snapshot();
    if (!controller_widget_edit(fog, Edit::activate) || !controller_widget_edit(nullptr, Edit::down) ||
        widget_cell<int>(fog, 0x54) != 1 || slot<int>(0x0070F554U) != saved[4] ||
        slot<int>(0x00713F28U) != saved[5] || !controller_widget_edit(nullptr, Edit::cancel) ||
        controller_widget_edit_active() || snapshot() != saved)
        throw std::runtime_error("Fog dropdown draft notified the rules or failed exact rollback");
}

// Both M01F opening freighters follow stock transport routes. Stop the
// power-plant freighter through the HUD, then clear the setup selection so
// the unchanged move check has to select an idle unit itself.
struct OpeningMoveInput {
    enum class Stage { select, stop, deselect, ready, complete };
    Stage stage = Stage::select;

    bool ready() {
        if (stage == Stage::complete) return true;
        auto* selected = slot<dk::StoredData<dk::UNIT>>(0x00743D80U).get();
        if (!selected && (stage == Stage::ready || dk::timer_cycles() >= 30)) {
            stage = Stage::complete;
            return true;
        }
        switch (stage) {
        case Stage::select:
            click(6 * 24 - slot<int>(0x005D3DF0U), 42 * 24 - slot<int>(0x005D3DF4U) + 32);
            stage = Stage::stop;
            break;
        case Stage::stop:
            if (selected && (selected->tile_x != 6 || selected->tile_y != 42)) {
                click(416, 15);
                stage = Stage::deselect;
            }
            break;
        case Stage::deselect:
            if (selected) {
                const auto ref = dk::portmaster::EnginePlatform::current().memory().encode(selected);
                if (!slot<int>(ref + 0x58) && !slot<int>(ref + 0x188)) {
                    click(32, 64, SDL_BUTTON_RIGHT);
                    stage = Stage::ready;
                }
            }
            break;
        case Stage::ready:
        case Stage::complete:
            break;
        }
        return false;
    }
};

struct BuildingHudSelection {
    enum class Stage { select, open_special, deselect, done };
    Stage stage = Stage::select;
    dk::BUILDING* target{};

    bool ready() {
        auto* selected = slot<dk::StoredData<dk::BUILDING>>(0x00743D84U).get();
        switch (stage) {
        case Stage::select: {
            const int view_x = slot<int>(0x005D3DF0U), view_y = slot<int>(0x005D3DF4U);
            const int team = slot<int>(0x0074D664U);
            for (int y = 64; y < 448; y += 12)
                for (int x = 32; x < 416; x += 12) {
                    if (dk::IGI_GetUnitAtMapXY(x + view_x, y + view_y - 32)) continue;
                    auto* building = dk::IGI_GetBuildingAtMapXY(x + view_x, y + view_y - 32);
                    if (!building || building->team != team) continue;
                    target = building;
                    stage = Stage::open_special;
                    click(x, y);
                    return false;
                }
            throw std::runtime_error("No own building in the stock opening viewport");
        }
        case Stage::open_special:
            if (selected != target) return false;
            if (slot<int>(0x00743CE0U) != 6) {
                click(608, 48);
                return false;
            }
            stage = Stage::deselect;
            click(32, 64, SDL_BUTTON_RIGHT);
            return false;
        case Stage::deselect:
            if (selected) return false;
            std::puts("PASS stock building selection, Special HUD refresh and right-click deselection");
            stage = Stage::done;
            return true;
        case Stage::done:
            return true;
        }
        return false;
    }
};

struct PlayerMove {
    dk::UNIT* unit{};
    int from_x{}, from_y{}, to_x{}, to_y{};
    unsigned selected_at{}, moved_at{}, deadline{};
    const char* error{};
    bool passed{};

    void observe() {
        const auto cycle = dk::timer_cycles();
        if (error || passed) return;
        if (deadline && cycle > deadline) {
            error = selected_at ? "Player unit did not reach its SDL click destination" : "SDL selection did not reach stock HUD";
            post_quit();
            return;
        }
        const int view_x = slot<int>(0x005D3DF0U), view_y = slot<int>(0x005D3DF4U);
        const int team = slot<int>(0x0074D664U);
        if (!unit) {
            const auto heads = dk::ScenarioTeamFields::base + dk::ScenarioTeamFields::stride * static_cast<unsigned>(team) + 0xE4U;
            auto& memory = dk::portmaster::EnginePlatform::current().memory();
            for (auto* candidate = slot<dk::StoredData<dk::UNIT>[5]>(heads)[3].get();
                 candidate; candidate = memory.get(candidate->next)) {
                if (!(candidate->flags & 0x80U) || candidate->map_level != 1 || candidate->type->part_count != 1 ||
                    (reinterpret_cast<const std::uint8_t*>(candidate->type.get())[0x1AF]) ||
                    slot<int>(memory.encode(candidate) + 0x58) || !candidate->visibility[team]) continue;
                const int x = candidate->pixel_x - view_x, y = candidate->pixel_y - view_y + 32;
                if (x < 32 || x >= 416 || y < 64 || y >= 448 ||
                    dk::IGI_GetUnitAtMapXY(candidate->pixel_x, candidate->pixel_y) != candidate) continue;
                constexpr int steps[][2]{{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (const auto& [dx, dy] : steps) {
                    const int nx = candidate->tile_x + dx, ny = candidate->tile_y + dy;
                    if (!dk::Map_ValidLocation(nx, ny) || !dk::Fog_Visible(nx, ny, team) ||
                        dk::Units_UnitAtMapLevel(1, nx, ny) || dk::IGI_GetUnitAtMapXY(nx * 24, ny * 24) ||
                        dk::IGI_GetBuildingAtMapXY(nx * 24, ny * 24) ||
                        !dk::Units_GetTileEffects(candidate->type.get(), nx, ny, nullptr, nullptr)) continue;
                    const auto* start = dk::Line_GetElement(candidate->tile_x, candidate->tile_y, "stock SDL move probe", 0);
                    const auto* end = dk::Line_GetElement(nx, ny, "stock SDL move probe", 0);
                    if ((start->height_word & 31U) != (end->height_word & 31U)) continue;
                    unit = candidate;
                    from_x = candidate->tile_x;
                    from_y = candidate->tile_y;
                    to_x = nx;
                    to_y = ny;
                    deadline = cycle + 300;
                    click(x, y);
                    return;
                }
            }
            if (cycle < 30) return;
            std::fprintf(stderr, "Opening move scan: viewed_team=%d camera=(%d,%d)\n", team, view_x, view_y);
            for (int category = -1; category < 5; ++category) {
                for (auto* candidate = slot<dk::StoredData<dk::UNIT>>(heads + 4 * category).get();
                     candidate; candidate = memory.get(candidate->next)) {
                    const auto type_1af = reinterpret_cast<const std::uint8_t*>(candidate->type.get())[0x1AF];
                    const auto off_58 = slot<int>(memory.encode(candidate) + 0x58);
                    const auto* hit = dk::IGI_GetUnitAtMapXY(candidate->pixel_x, candidate->pixel_y);
                    std::fprintf(stderr,
                                 "  own unit id=%d cat=%d tile=(%d,%d) px=(%d,%d) lvl=%d parts=%d flags=0x%x "
                                 "type1af=%u off58=%d vis=%d hit_ok=%d\n",
                                 candidate->id, category, candidate->tile_x, candidate->tile_y,
                                 candidate->pixel_x, candidate->pixel_y, candidate->map_level,
                                 candidate->type->part_count, candidate->flags, type_1af, off_58,
                                 candidate->visibility[team], hit == candidate);
                }
            }
            error = "No selectable stock ground unit with an adjacent open tile on the opening camera";
            post_quit();
            return;
        }
        if (!selected_at) {
            if (slot<dk::StoredData<dk::UNIT>>(0x00743D80U).get() != unit) return;
            selected_at = cycle;
            click(to_x * 24 - view_x, to_y * 24 - view_y + 32);
            return;
        }
        const auto motion = slot<int>(dk::portmaster::EnginePlatform::current().memory().encode(unit) + 0x188);
        if (!moved_at && cycle > selected_at && unit->tile_x == to_x && unit->tile_y == to_y &&
            unit->pixel_x == to_x * 24 && unit->pixel_y == to_y * 24 && motion == 0) moved_at = cycle;
        if (moved_at && cycle >= moved_at + 2) {
            passed = true;
            std::printf("PASS SDL gameplay click selected unit %d at cycle %u and moved it (%d,%d)->(%d,%d) by cycle %u; simulation reached %u\n",
                        unit->id, selected_at, from_x, from_y, to_x, to_y, moved_at, cycle);
            post_quit();
        }
    }
};

bool activate(std::uintptr_t location) {
    using Action = dk::RedwinControllerAction;
    dk::RedwinControllerFocus focus{};
    if (!dk::redwinControllerFocusSnapshot(focus)) {
        dk::redwinControllerInput(Action::up);
        return false;
    }
    const auto* target = reinterpret_cast<const int*>(dk::va_to_addr(location));
    if (focus.x == target[0] && focus.y == target[1])
        return dk::redwinControllerInput(Action::activate);
    if (++focus_attempts > 12) throw std::runtime_error("Cannot focus expected stock shell button");
    dk::redwinControllerInput(focus.y > target[1] ? Action::up : Action::down);
    return false;
}

void check_briefing_cadence(char faction) {
    const auto stats = dk::redsmkPlaybackStats();
    if (stats.briefing_faction != faction || !stats.reached_end || stats.frames_presented != 8)
        throw std::runtime_error("Expected a complete eight-frame faction briefing iris");
    const std::span frames(stats.presentations.data(), 8);
    std::printf("BRIEF_%c.SMK elapsed_us=%llu\n", faction,
                static_cast<unsigned long long>(stats.elapsed_us));
    bool valid = stats.elapsed_us >= 480'000 && stats.elapsed_us <= 570'000;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& frame = frames[i];
        const auto since_previous = i && frame.at_us >= frames[i - 1].at_us ? frame.at_us - frames[i - 1].at_us : 0;
        std::printf("frame=%llu present_us=%llu interval_us=%llu swaps=%llu\n",
                    static_cast<unsigned long long>(frame.frame), static_cast<unsigned long long>(frame.at_us),
                    static_cast<unsigned long long>(since_previous), static_cast<unsigned long long>(frame.swaps));
        valid &= frame.frame == i && frame.swaps == 1;
        if (i) valid &= since_previous >= 45'000 && since_previous <= 82'000;
    }
    const auto span = frames.back().at_us - frames.front().at_us;
    valid &= span >= 7 * 57'000 && span <= 7 * 69'000;
    const auto last_hold = stats.elapsed_us >= frames.back().at_us ? stats.elapsed_us - frames.back().at_us : 0;
    valid &= last_hold >= 40'000 && last_hold <= 82'000;
    if (!valid) throw std::runtime_error("Briefing iris missed the 16 fps pacing or frame-order bounds");
    std::puts("PASS stock briefing iris presented every frame once at the expected cadence");
}

void observe_shell(const dk::RedwinPortSurface& frame) {
    const auto screen = *reinterpret_cast<const int*>(dk::va_to_addr(0x0060C220U));
    const auto campaign_screen = edition == Edition::expansion ? 17 : 25;
    if ((screen != 3 && screen != 10 && screen != campaign_screen && !(briefing_faction && screen == 32)) || !frame.pixels ||
        frame.width != 640 || frame.height != 480 || frame.pitch != 640) return;
    const auto [low, high] = std::minmax_element(frame.pixels, frame.pixels + 640 * 480);
    if (*high == *low) return;
    if (++observed_frames > 120) throw std::runtime_error("Stock menu diagnostic did not complete its route");
    if (solo_route) {
        if (solo_stage == SoloStage::shell && screen == 3 && activate(0x0060BFFCU))
            solo_stage = SoloStage::lobby;
        return;
    }

    if (route == Route::enter_single && screen == 3) {
        if (activate(0x0060BFECU)) {
            route = Route::single;
            focus_attempts = 0;
        }
    } else if (route == Route::single && screen == 10) {
        if (edition == Edition::neither) {
            if (dk::redwinControllerInput(dk::RedwinControllerAction::back)) route = Route::quit;
        } else if (activate(edition == Edition::expansion ? 0x0060C03CU : 0x0060C044U)) {
            skip_window = SDL_GetWindowID(SDL_GL_GetCurrentWindow());
            if (!skip_window) throw std::runtime_error("No SDL window for campaign intro input");
            if (briefing_faction) skip_timer = SDL_AddTimer(1000, [](Uint32, void*) -> Uint32 {
                SDL_Event event{};
                event.type = SDL_KEYDOWN;
                event.key.windowID = skip_window;
                event.key.state = SDL_PRESSED;
                event.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
                event.key.keysym.sym = SDLK_ESCAPE;
                SDL_PushEvent(&event);
                event.type = SDL_KEYUP;
                event.key.state = SDL_RELEASED;
                SDL_PushEvent(&event);
                return 0;
            }, nullptr);
            if (briefing_faction && !skip_timer) throw std::runtime_error(SDL_GetError());
            route = Route::campaign;
        }
    } else if (route == Route::quit && screen == 3) {
        post_quit();
    } else if (route == Route::campaign && screen == campaign_screen) {
        const auto media = briefing_faction ? dk::redsmkPlaybackStats() : dk::redsmkIntroPlaybackStats();
        if ((!briefing_faction && (!media.frames_presented || media.reached_end)) ||
            dk::Tactics_ExpansionEditionSelected() != (edition == Edition::expansion)) {
            std::fprintf(stderr, "Campaign diagnostic: intro frames=%u reached_end=%d expansion=%d\n",
                         media.frames_presented, media.reached_end, dk::Tactics_ExpansionEditionSelected());
            throw std::runtime_error("Campaign page did not follow the selected edition and skipped intro");
        }
        if (briefing_faction) {
            click(briefing_faction == 'F' ? 257 : 387, 120);
            route = Route::briefing;
        } else post_quit();
    } else if (route == Route::briefing && screen == 32) {
        const auto* scenario = reinterpret_cast<const char*>(dk::va_to_addr(0x0074E718U));
        if (std::string_view(scenario) != (briefing_faction == 'F' ? "m01f" : "m01i"))
            throw std::runtime_error("Stock UI did not select the expected first faction mission");
        check_briefing_cadence(briefing_faction);
        if (mission_handoff) {
            click(300, 430);
            route = Route::done;
        } else post_quit();
    }
}
}

int main(int argc, char** argv) try {
    const std::string_view mode = argc == 3 ? argv[2] : "menu";
    if (argc < 2 || argc > 3 || (mode != "menu" && mode != "original" && mode != "expansion" && mode != "instant" &&
        mode != "m01f-handoff" && mode != "m01f-move" && mode != "m01f-building-hud" &&
        mode != "briefing-f" && mode != "briefing-i")) {
        std::fputs("usage: native-stock-shell-probe <gamedata> [menu|original|expansion|instant|m01f-handoff|m01f-move|m01f-building-hud|briefing-f|briefing-i]\n",
                   stderr);
        return 2;
    }
    mission_move = mode == "m01f-move";
    mission_building_hud = mode == "m01f-building-hud";
    solo_route = mode == "instant";
    mission_handoff = mission_move || mission_building_hud || mode == "m01f-handoff";
    briefing_faction = mission_handoff || mode == "briefing-f" ? 'F' : mode == "briefing-i" ? 'I' : '\0';
    if (mode == "original" || briefing_faction) edition = Edition::original;
    if (mode == "expansion") edition = Edition::expansion;
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::portmaster::ShellSession shell;
    shell.open(observe_shell);
    struct TimerScope {
        bool enabled;
        ~TimerScope() {
            if (skip_timer) SDL_RemoveTimer(skip_timer);
            if (enabled) SDL_QuitSubSystem(SDL_INIT_TIMER);
        }
    } timer{briefing_faction != '\0'};
    if (timer.enabled && SDL_InitSubSystem(SDL_INIT_TIMER) != 0) {
        timer.enabled = false;
        throw std::runtime_error(SDL_GetError());
    }
    // The target is the selected campaign's intro, not the optional
    // startup greeting or replay intro that precedes the Main Menu.
    if (edition != Edition::neither || solo_route) dk::shellNextMainMenu();
    bool intro_skip_posted = false;
    if (edition != Edition::neither && !briefing_faction)
        dk::Video_SetPresentObserver(+[](const std::uint32_t*, int, int, void* context) noexcept {
            auto& posted = *static_cast<bool*>(context);
            const auto screen = *reinterpret_cast<const int*>(dk::va_to_addr(0x0060C220U));
            const int intro_screen = edition == Edition::original ? 24 : 18;
            if (posted || route != Route::campaign || screen != intro_screen ||
                !dk::redsmkPlaybackActive() || !dk::redsmkPlaybackStats().frames_presented)
                return;
            SDL_Event event{};
            event.type = SDL_KEYDOWN;
            event.key.windowID = skip_window;
            event.key.state = SDL_PRESSED;
            event.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
            event.key.keysym.sym = SDLK_ESCAPE;
            posted = SDL_PushEvent(&event) == 1;
            event.type = SDL_KEYUP;
            event.key.state = SDL_RELEASED;
            SDL_PushEvent(&event);
        }, &intro_skip_posted);
    struct MissionPresentation {
        unsigned ready_swaps{};
        bool terrain_varied{}, hud_varied{};
        bool handoff_quit_requested{};
        BuildingHudSelection building;
        std::exception_ptr building_failure;
        OpeningMoveInput opening_input;
        PlayerMove move;
    } mission;
    if (mission_handoff)
        dk::Video_SetPresentObserver(+[](const std::uint32_t* pixels, int width, int height, void* context) noexcept {
            const auto state = *reinterpret_cast<const int*>(dk::va_to_addr(0x0074E60CU));
            if (state != 3 || !dk::Map_ReadyToDraw() || width != 640 || height != 480) return;
            auto& result = *static_cast<MissionPresentation*>(context);
            ++result.ready_swaps;
            const auto varied = [&](int left, int top, int right, int bottom) {
                const auto first = pixels[top * width + left];
                for (int y = top; y < bottom; ++y)
                    for (int x = left; x < right; ++x)
                        if (pixels[y * width + x] != first) return true;
                return false;
            };
            result.terrain_varied |= varied(0, 32, 448, 480);
            result.hud_varied |= varied(448, 0, 640, 480);
            if (mission_building_hud) {
                if (result.handoff_quit_requested) return;
                try {
                    if (result.building.ready() || dk::timer_cycles() >= 120) {
                        result.handoff_quit_requested = true;
                        post_quit();
                    }
                } catch (...) {
                    result.building_failure = std::current_exception();
                    result.handoff_quit_requested = true;
                    post_quit();
                }
            } else if (mission_move) {
                try { if (result.opening_input.ready()) result.move.observe(); }
                catch (const std::exception& error) {
                    std::fprintf(stderr, "SDL move probe: %s\n", error.what());
                    result.move.error = "SDL move observation failed";
                    SDL_Event quit{};
                    quit.type = SDL_QUIT;
                    SDL_PushEvent(&quit);
                }
            } else if (dk::timer_cycles() >= 1900 && !result.handoff_quit_requested) {
                // Run beyond the authored opening routes, then exercise the normal quit path.
                result.handoff_quit_requested = true;
                post_quit();
            }
        }, &mission);
    const auto report_mission = [&] {
        dk::Video_SetPresentObserver(nullptr, nullptr);
        std::fprintf(stderr, "Mission timer cycles: %u; ready-map swaps: %u; nonuniform terrain=%d HUD=%d\n",
                     dk::timer_cycles(), mission.ready_swaps, mission.terrain_varied, mission.hud_varied);
        if (mission_move) {
            const auto& move = mission.move;
            const char* phase = move.passed ? "complete" : move.moved_at ? "verify-live-ticks" :
                                move.selected_at ? "move" : move.unit ? "select" : "find-unit";
            std::fprintf(stderr, "SDL move outcome: phase=%s; selected_cycle=%u; landed_cycle=%u; error=%s\n",
                         phase, move.selected_at, move.moved_at, move.error ? move.error : "none");
        }
    };
    const auto launch = [&] {
        if (solo_route) {
            struct SoloPresentation {
                std::exception_ptr failure;
                SoloStage stage = SoloStage::shell;
                std::uint64_t since = SDL_GetTicks64();
                int option_y{};
                PlayerMove move;
            } solo;
            dk::Video_SetPresentObserver(+[](const std::uint32_t*, int, int, void* context) noexcept {
                auto& state = *static_cast<SoloPresentation*>(context);
                try {
                    if (state.failure) return;
                    if (state.stage != solo_stage) {
                        state.stage = solo_stage;
                        state.since = SDL_GetTicks64();
                    } else if (solo_stage != SoloStage::done && SDL_GetTicks64() - state.since > 12000) {
                        throw std::runtime_error("Instant Action stalled at stage " +
                                                 std::to_string(static_cast<int>(solo_stage)));
                    }
                    if (solo_stage == SoloStage::lobby) {
                        if (!dk::mm_instant::DesktopControllerActive()) return;
                        solo_stage = SoloStage::picker;
                        click(530, 231);
                    } else if (solo_stage == SoloStage::picker) {
                        auto* desktop = dk::mm_instant::DesktopControllerActive();
                        if (!desktop) return;
                        using namespace dk::mm_instant;
                        auto* list = DesktopFindLayer(desktop, nullptr,
                            reinterpret_cast<const char*>(dk::va_to_addr(0x00606110U)));
                        if (!list) return;
                        check_map_scroll_edit(list);
                        auto* refs = reinterpret_cast<const dk::StoredData<ScrollItem>*>(
                            reinterpret_cast<const std::byte*>(list) + 0x94);
                        int index = 0;
                        for (auto* row = refs->get(); row; row = row->next, ++index) {
                            const auto& text = *reinterpret_cast<const String*>(
                                reinterpret_cast<const std::byte*>(row) + 0x28);
                            if (std::string_view(text.data.get(), text.length) != "2bah") continue;
                            const auto& coords = list->rect.coordinates;
                            const int cell = *reinterpret_cast<const int*>(reinterpret_cast<const std::byte*>(list) + 0x7C);
                            if (index * cell >= coords.height) throw std::runtime_error("2bah is outside the initial list page");
                            solo_stage = SoloStage::selected;
                            click(coords.x + 5, coords.y + index * cell + cell / 2);
                            auto* confirm = DesktopFindLayer(desktop, nullptr,
                                reinterpret_cast<const char*>(dk::va_to_addr(0x00605F30U)));
                            if (!confirm) throw std::runtime_error("Missing stock map confirmation button");
                            const auto& button = confirm->rect.coordinates;
                            click(button.x + button.width / 2, button.y + button.height / 2);
                            break;
                        }
                    } else if (solo_stage == SoloStage::selected &&
                               std::string_view(reinterpret_cast<const char*>(dk::va_to_addr(0x0074E718U))) == "2bah") {
                        auto* fog = slot<dk::StoredData<dk::mm_instant::Layer>>(0x0070F5BCU).get();
                        check_fog_edit_rollback(fog);
                        solo_stage = SoloStage::editing;
                        pointer_edge(500, 267, SDL_BUTTON_LEFT, true);
                    } else if (solo_stage == SoloStage::editing) {
                        auto* desktop = dk::mm_instant::DesktopControllerActive();
                        auto* fog = slot<dk::StoredData<dk::mm_instant::Layer>>(0x0070F5BCU).get();
                        if (!desktop || !fog) return;
                        const auto flags = *reinterpret_cast<const unsigned*>(reinterpret_cast<const std::byte*>(fog) + 0x164);
                        if (!(flags & 1U)) return;
                        const int cell = *reinterpret_cast<const int*>(reinterpret_cast<const std::byte*>(fog) + 0x7C);
                        solo_stage = SoloStage::hover;
                        state.option_y = 278 + cell + cell / 2;
                        SDL_Event motion{};
                        motion.type = SDL_MOUSEMOTION;
                        auto* window = SDL_GL_GetCurrentWindow();
                        motion.motion.windowID = SDL_GetWindowID(window);
                        int w{}, h{};
                        SDL_GetWindowSize(window, &w, &h);
                        motion.motion.x = w * 500 / 640;
                        motion.motion.y = h * state.option_y / 480;
                        if (SDL_PushEvent(&motion) != 1) throw std::runtime_error("Cannot move onto the fog option");
                    } else if (solo_stage == SoloStage::hover) {
                        auto* fog = slot<dk::StoredData<dk::mm_instant::Layer>>(0x0070F5BCU).get();
                        const int cell = *reinterpret_cast<const int*>(reinterpret_cast<const std::byte*>(fog) + 0x7C);
                        const int row = *reinterpret_cast<const int*>(reinterpret_cast<const std::byte*>(fog) + 0x50);
                        if (cell <= 0 || row != 1) return;
                        solo_stage = SoloStage::option;
                        pointer_edge(500, state.option_y, SDL_BUTTON_LEFT, false);
                    } else if (solo_stage == SoloStage::option) {
                        if (slot<int>(0x0070F554U) != 1) return;
                        solo_stage = SoloStage::gameplay;
                        click(310, 426);
                    } else if (solo_stage == SoloStage::gameplay) {
                        if (!dk::mm_instant::DesktopControllerActive() && dk::Map_ReadyToDraw() &&
                            slot<int>(0x0074E60CU) == 3) {
                            state.move.observe();
                            if (state.move.error) throw std::runtime_error(state.move.error);
                            if (state.move.passed) solo_stage = SoloStage::done;
                        }
                    }
                } catch (...) {
                    state.failure = std::current_exception();
                    SDL_Event quit{};
                    quit.type = SDL_QUIT;
                    SDL_PushEvent(&quit);
                }
            }, &solo);
            struct ClearObserver { ~ClearObserver() { dk::Video_SetPresentObserver(nullptr, nullptr); } } clear;
            const auto result = shell.run_frontend();
            if (solo.failure) std::rethrow_exception(solo.failure);
            return result;
        }
        if (!mission_handoff) {
            const auto result = shell.run_stock_shell();
            dk::Video_SetPresentObserver(nullptr, nullptr);
            return result;
        }
        try {
            const auto result = shell.run_frontend();
            report_mission();
            return result;
        } catch (...) {
            report_mission();
            throw;
        }
    }();
    if (mission_building_hud) {
        if (mission.building_failure) std::rethrow_exception(mission.building_failure);
        if (launch != 6 || mission.building.stage != BuildingHudSelection::Stage::done)
            throw std::runtime_error("M01F building HUD test did not complete");
        return 0;
    }
    if (solo_route) {
        if (launch != 6 || solo_stage != SoloStage::done) {
            std::fprintf(stderr, "Instant Action diagnostic: stage=%d result=%d\n", static_cast<int>(solo_stage), launch);
            throw std::runtime_error("Live Instant Action did not reach gameplay and quit");
        }
        std::puts("PASS stock Instant Action scrollbar commit, fog rollback, 2bah selection, SDL move and quit");
        return 0;
    }
    if (mission_move) {
        if (mission.move.error) throw std::runtime_error(mission.move.error);
        if (!mission.move.passed || !mission.terrain_varied || !mission.hud_varied || launch != 6)
            throw std::runtime_error("M01F SDL gameplay move or clean quit was not verified");
        return 0;
    }
    if (launch == 6 && route == Route::done && dk::redwinPortCloseRequested()) {
        if (edition == Edition::neither)
            std::puts("PASS stock shell swaps, controller focus/activation into Single Player, back to Main Menu and SDL quit");
        else if (!briefing_faction)
            std::printf("PASS stock shell focus selected %s, skipped the original intro and presented the campaign page\n",
                        argv[2]);
        return 0;
    }
    std::fprintf(stderr, "Stock shell returned launch request %d before the diagnostic route completed (stage %d)\n",
                 launch, static_cast<int>(route));
    return 3;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Dark Reign: %s\n", error.what());
    return 1;
}
