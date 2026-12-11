#include "ai/ai.h"
#include "ai/aibuild.h"
#include "ai/ai_team_records.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/building_minimap_record.h"
#include "core/crc32.h"
#include "render/effect_records.h"
#include "render/effects.h"
#include "core/engine_math_state.h"
#include "world/fog.h"
#include "ui/igievnt.h"
#include "ui/igizone_record.h"
#include "sim/iterate.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid_record.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_scrollbox.h"
#include "sim/orders.h"
#include "sim/part_actor_record.h"
#include "sim/prereq.h"
#include "sim/projectile_record.h"
#include "save/save.h"
#include "sim/scenario_team_fields.h"
#include "ui/shell.h"
#include "ui/shell_redwin.h"
#include "shell_session.h"
#include "core/slist.h"
#include "sim/team.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"
#include "sim/unitmove.h"
#include "sim/unitlist.h"
#include "render/video.h"

#include <SDL.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
using namespace dk;

template<class T> T& slot(portmaster::LegacyWord va) {
    return *portmaster::EnginePlatform::current().memory().get(portmaster::LegacyRef<T>{va});
}

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void push(SDL_Event& event) {
    require(SDL_PushEvent(&event) == 1, "Cannot enqueue SDL probe input");
}

void click(int x, int y) {
    auto* window = SDL_GL_GetCurrentWindow();
    int width{}, height{};
    SDL_GetWindowSize(window, &width, &height);
    require(x >= 0 && x < 640 && y >= 0 && y < 480 && width > 0 && height > 0, "Invalid probe click");
    const int w = std::min(width, height * 4 / 3), h = std::min(height, width * 3 / 4);
    SDL_Event event{};
    event.type = SDL_MOUSEBUTTONDOWN;
    event.button.windowID = SDL_GetWindowID(window);
    event.button.button = SDL_BUTTON_LEFT;
    event.button.state = SDL_PRESSED;
    event.button.x = (width - w) / 2 + x * w / 640;
    event.button.y = (height - h) / 2 + y * h / 480;
    push(event);
    event.type = SDL_MOUSEBUTTONUP;
    event.button.state = SDL_RELEASED;
    push(event);
}

void click_map(int x, int y) {
    click(x - slot<int>(0x005D3DF0U), y - slot<int>(0x005D3DF4U) + 32);
}

void quit() {
    SDL_Event event{};
    event.type = SDL_QUIT;
    push(event);
}

enum class ShellStage { main, single, campaign, briefing, mission };
ShellStage shell_stage{};
bool expansion_ai{};
bool instant_ai{};
int construction_tech_override{};
enum class InstantStage { shell, lobby, picker, selected, gameplay };
InstantStage instant_stage{};
SDL_TimerID skip_timer{};
Uint32 window_id{};

bool activate(portmaster::LegacyWord location) {
    using Action = RedwinControllerAction;
    RedwinControllerFocus focus{};
    if (!redwinControllerFocusSnapshot(focus)) {
        redwinControllerInput(Action::up);
        return false;
    }
    const auto* xy = &slot<int>(location);
    if (focus.x == xy[0] && focus.y == xy[1]) return redwinControllerInput(Action::activate);
    redwinControllerInput(focus.y > xy[1] ? Action::up : Action::down);
    return false;
}

void shell_frame(const RedwinPortSurface&) {
    const int screen = slot<int>(0x0060C220U);
    static unsigned frames;
    if (screen == 3 || screen == 10 || screen == 17 || screen == 19 || screen == 25 || screen == 32)
        require(++frames < 120, "Cannot enter stock campaign from the shell");
    if (instant_ai) {
        if (instant_stage == InstantStage::shell && screen == 3 && activate(0x0060BFFCU))
            instant_stage = InstantStage::lobby;
        return;
    }
    if (shell_stage == ShellStage::main && screen == 3) {
        if (activate(0x0060BFECU)) shell_stage = ShellStage::single;
    } else if (shell_stage == ShellStage::single && screen == 10 &&
               activate(expansion_ai ? 0x0060C03CU : 0x0060C044U)) {
        shell_stage = ShellStage::campaign;
        window_id = SDL_GetWindowID(SDL_GL_GetCurrentWindow());
        skip_timer = SDL_AddTimer(1000, [](Uint32, void*) -> Uint32 {
            SDL_Event event{};
            event.type = SDL_KEYDOWN;
            event.key.windowID = window_id;
            event.key.state = SDL_PRESSED;
            event.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
            event.key.keysym.sym = SDLK_ESCAPE;
            SDL_PushEvent(&event);
            event.type = SDL_KEYUP;
            event.key.state = SDL_RELEASED;
            SDL_PushEvent(&event);
            return 0;
        }, nullptr);
        require(skip_timer != 0, "Cannot schedule stock intro skip");
    } else if (shell_stage == ShellStage::campaign && expansion_ai && screen == 17) {
        click(437, 195);
        shell_stage = ShellStage::briefing;
    } else if (shell_stage == ShellStage::briefing && expansion_ai && screen == 17) {
        if (activate(0x0060C1E8U)) shell_stage = ShellStage::mission;
    } else if (shell_stage == ShellStage::mission && expansion_ai && screen == 19) {
        const std::string_view scenario(&slot<char>(0x0074E718U));
        if (scenario != "fgx1" && scenario != "FGX1") {
            std::fprintf(stderr, "Wrong Expansion campaign scenario: %s\n", scenario.data());
            quit();
            return;
        }
        click(300, 430);
    } else if (shell_stage == ShellStage::campaign && screen == 25) {
        shell_stage = ShellStage::briefing;
        click(257, 120);
    } else if (shell_stage == ShellStage::briefing && screen == 32) {
        require(std::string_view(&slot<char>(0x0074E718U)) == "m01f", "Wrong stock campaign scenario");
        shell_stage = ShellStage::mission;
        if (construction_tech_override) slot<int>(0x0074F288U) = construction_tech_override;
        click(300, 430);
    }
}

bool instant_ready() {
    using namespace mm_instant;
    auto* desktop = DesktopControllerActive();
    switch (instant_stage) {
    case InstantStage::shell:
        return false;
    case InstantStage::lobby:
        if (desktop) {
            instant_stage = InstantStage::picker;
            click(530, 231);
        }
        return false;
    case InstantStage::picker: {
        if (!desktop) return false;
        auto* list = DesktopFindLayer(desktop, nullptr, &slot<char>(0x00606110U));
        if (!list) return false;
        const auto* raw = reinterpret_cast<const std::byte*>(list);
        const auto* refs = reinterpret_cast<const StoredData<ScrollItem>*>(raw + 0x94);
        const int cell = *reinterpret_cast<const int*>(raw + 0x7C);
        const auto& rect = list->rect.coordinates;
        int index = 0;
        for (auto* row = refs->get(); row; row = row->next, ++index) {
            const auto& text = *reinterpret_cast<const String*>(reinterpret_cast<const std::byte*>(row) + 0x28);
            if (std::string_view(text.data.get(), text.length) != "2bah") continue;
            require(cell > 0 && index * cell < rect.height, "2bah is outside the initial list page");
            auto* confirm = DesktopFindLayer(desktop, nullptr, &slot<char>(0x00605F30U));
            require(confirm != nullptr, "Missing stock map confirmation button");
            const auto& button = confirm->rect.coordinates;
            instant_stage = InstantStage::selected;
            click(rect.x + 5, rect.y + index * cell + cell / 2);
            click(button.x + button.width / 2, button.y + button.height / 2);
            return false;
        }
        require(false, "Stock map picker did not list 2bah");
        return false;
    }
    case InstantStage::selected:
        if (std::string_view(&slot<char>(0x0074E718U)) == "2bah") {
            instant_stage = InstantStage::gameplay;
            click(310, 426);
        }
        return false;
    case InstantStage::gameplay:
        return !desktop;
    }
    return false;
}

const char* mission_name() {
    return instant_ai ? "2bah" : expansion_ai ? "FGX1" : "M01F";
}

struct Gameplay {
    static constexpr int target_id = 9134; // Authored Imperium camera in stock M01F.
    enum class Phase { queue, production, rally, hud_rig, hud_build_row, hud_build_site, hud_hq_upgrade, structure, sell, repair, power_down, power_up, pack, unpack,
                       move, post_load, select, aim, impact, select_passenger, board, select_carrier,
                       unload_click, unload, complete };
    Phase phase{};
    std::exception_ptr failure;
    unsigned last_cycle{}, production_start{}, shot_cycle{};
    bool hud_structure{}, builder_moved{}, battle_round_trip{};
    int battle_mover{}, battle_target_hp{}, battle_target_lowest_hp{};
    bool battle_loaded{}, battle_construction_resumed{}, battle_movement_resumed{}, battle_combat_resumed{};
    int restored_ticks{}, restored_x{}, restored_y{};
    int last_build_scroll = -1;
    bool decoy_rows{};
    int hud_bootstrap{};
    int upgraded_hq_type = -1;
    int team{}, credits_before{}, cost{}, crew_type{}, first_id{}, training_ticks{};
    int player_hq_id = 152;
    int battle_target_id = target_id;
    int produced_id{}, fighter_id{}, target_hp{}, target_x{}, target_y{}, projectile_id{};
    bool ticked{};
    bool round_trip{};
    bool structure{};
    bool factory_exit{};
    bool production_series{};
    bool factory_actions{};
    bool water_loop{};
    int water_source_id{-1}, water_sink_id{-1}, water_unit_id{-1};
    int water_last_cargo{}, water_stored_before{};
    unsigned water_loads{}, water_unloads{};
    bool phase_move{};
    int phase_facility_id{-1}, phase_unit_id{-1};
    int phase_home_x{}, phase_home_y{}, phase_ground_level{};
    bool phase_observed{};
    int series_factory_id{-1};
    std::array<int, 4> series_units{};
    std::array<std::pair<int, int>, 4> series_destinations{};
    std::array<bool, 4> series_arrived{};
    unsigned series_count{}, series_order_cycle{};
    unsigned series_group_cycle{};
    unsigned series_selection_cycle{};
    bool series_selection_verified{};
    unsigned series_refusal_cycle{};
    bool series_refusal_verified{};
    unsigned series_combat_cycle{};
    int series_enemy_team{-1}, series_victim_id{-1}, series_victim_hp{};
    bool series_attack_order{}, series_projectile{}, series_damage{};
    bool series_auto_acquire{};
    int series_service_id{-1}, series_aircraft_id{-1};
    unsigned series_service_cycle{};
    bool series_rearm_bay{};
    bool series_healing{};
    int series_service_hp{};
    enum class SeriesBuildingAction { none, repair, power_down, power_up, sell };
    SeriesBuildingAction series_building_action{};
    int series_action_credits{}, series_action_power{}, series_sale_refund{};
    bool sell_structure{};
    bool power_cycle{};
    bool pack_round_trip{};
    bool repair_hq{};
    bool observe_live_ai{};
    bool seed_live_ai{};
    bool contest_live_ai{};
    int contested_building{-1};
    bool transport_round_trip{};
    unsigned rally_start{};
    int from_x{}, from_y{}, move_x{}, move_y{};
    unsigned loaded_cycle{};
    int structure_type{}, structure_cost{}, structure_x{}, structure_y{}, structure_id{};
    PrereqId structure_prereq{};
    int structure_prereq_before{}, sale_credits{};
    bool selling{};
    PrereqId hq_prereq{};
    int hq_prereq_before{}, power_usage_before{};
    bool saw_action{};
    int mover_id{}, packed_hp{};
    int passenger_id{}, carrier_id{};
    Uint32 carrier_click_time{};
    unsigned ai_first_cycle{}, ai_last_cycle{}, ai_observed_ticks{};
    struct AiProgress {
        int first, second;
        unsigned changed, seen;
    };
    std::unordered_map<int, AiProgress> ai_moving_actors, ai_production_bays;
    unsigned ai_frozen_actors{}, ai_stalled_bays{}, ai_movement_samples{}, ai_bay_samples{};

    void watch_ai_progress(std::unordered_map<int, AiProgress>& states, unsigned& failures, const char* kind,
                           int id, int first, int second, unsigned cycle) {
        // Stock standing movement retries ten times, 50 cycles apart.
        // Allow one further 100-cycle window before diagnosing no progress.
        constexpr unsigned no_progress_budget = 600;
        auto [position, inserted] = states.try_emplace(id, AiProgress{first, second, cycle, cycle});
        auto& state = position->second;
        if (inserted) return;
        if (state.seen + 1 != cycle || state.first != first || state.second != second) {
            state = {first, second, cycle, cycle};
            return;
        }
        state.seen = cycle;
        if (cycle - state.changed == no_progress_budget) {
            ++failures;
            std::printf("%s AI %s=%d no progress from cycle %u to %u state=(%d,%d)\n",
                        mission_name(), kind, id, state.changed, cycle, first, second);
        }
    }
    bool ai_moved{}, ai_built{}, ai_produced{}, ai_fired{};
    static constexpr char save_name[] = "save/rg353v-m01f-round-trip.sav";
    static constexpr char battle_save_name[] = "save/rg353v-battle-round-trip.sav";

    struct UnitState {
        int id, team, x, y, px, py, hp;
        auto operator<=>(const UnitState&) const = default;
    };
    std::vector<UnitState> ai_starting_units;

    static std::vector<UnitState> snapshot_units() {
        std::vector<UnitState> result;
        ITERATOR units{};
        Iterate_UnitInitAll(&units);
        while (auto* u = Iterate_UnitNext(&units))
            result.push_back({u->id, u->team, u->tile_x, u->tile_y, u->pixel_x, u->pixel_y, u->hp});
        std::sort(result.begin(), result.end());
        return result;
    }

    static std::vector<std::array<int, 9>> snapshot_minimap() {
        std::vector<std::array<int, 9>> result;
        std::unordered_set<const MINI_BUILDING*> markers;
        const MINI_BUILDING* previous = nullptr;
        for (auto* marker = slot<StoredData<MINI_BUILDING>>(0x005FA914U).get(); marker; marker = marker->next.get()) {
            require(markers.insert(marker).second && marker->previous.get() == previous,
                    "Minimap marker list is cyclic or has a broken back link");
            result.push_back({marker->remove_on_reveal ? -1 : marker->identity.id,
                              marker->x, marker->y, marker->width, marker->height,
                              marker->team, marker->fogged, marker->remove_on_reveal, marker->displayable});
            previous = marker;
        }
        const auto& rows = slot<StoredData<StoredData<MAPGRID_CELL>>>(0x005CE46CU);
        for (int row = 0; row < slot<int>(0x005CE474U); ++row) {
            for (int col = 0; col < slot<int>(0x005CE470U); ++col) {
                previous = nullptr;
                for (auto* marker = rows[row][col].mini_building_head.get(); marker; marker = marker->grid_next.get()) {
                    require(markers.erase(marker) == 1 && marker->grid_previous.get() == previous &&
                            marker->x / 16 == col && marker->y / 16 == row,
                            "Minimap grid has a stale, duplicate or misplaced marker");
                    previous = marker;
                }
            }
        }
        require(markers.empty(), "Minimap marker missing from the spatial grid");
        return result;
    }

    static unsigned lower_order(const UNIT* unit) {
        return portmaster::load_word(reinterpret_cast<const std::byte*>(unit) + 0x188);
    }

    void observe_water_loop(unsigned cycle) {
        require(cycle < 3'500, "Stock water transport did not complete two trips");
        const auto bay = [](const BUILDING& building) {
            const auto nibble = [](unsigned value) { return static_cast<int>((value & 15U) ^ 8U) - 8; };
            const auto location = building.type->bay;
            return std::pair{building.tile_x + nibble(location), building.tile_y + nibble(location >> 4)};
        };
        if (water_source_id < 0) {
            auto* well_type = Build_FindType("impww");
            auto* pad_type = Build_FindType(ScenarioTeamFields::get<ScenarioTeamFields::side>(team) == 1 ? "implp" : "fglp");
            require(well_type && pad_type, "Missing stock water buildings");
            ITERATOR units{};
            Iterate_UnitInit(&units, team, 0, 6);
            const auto* anchor = Iterate_UnitNext(&units);
            require(anchor != nullptr, "Missing map anchor for water route");
            const auto place = [&](BUILDING_TYPE* definition, int owner, int x, int y, int separation) -> BUILDING* {
                for (int radius = separation; radius <= 12; ++radius) {
                    for (int dy = radius; dy >= -radius; --dy) {
                        for (int dx = -radius; dx <= radius; ++dx) {
                            if (std::max(std::abs(dx), std::abs(dy)) != radius ||
                                !Map_ValidLocation(x + dx, y + dy) ||
                                !Build_CanBuildHere(definition, x + dx, y + dy, nullptr, nullptr)) continue;
                            return Build_NewAt(definition, owner, x + dx, y + dy);
                        }
                    }
                }
                return nullptr;
            };
            auto* well = place(well_type, team, anchor->tile_x, anchor->tile_y, 4);
            require(well, "No legal placement for the private stock water extractor");
            auto* pad = place(pad_type, team, well->tile_x, well->tile_y, 5);
            require(pad, "No legal placement for the private stock water launch pad");
            water_source_id = well->id;
            water_sink_id = pad->id;
            std::printf("%s private water source=%d (%d,%d) sink=%d (%d,%d)\n", mission_name(), well->id,
                        well->tile_x, well->tile_y, pad->id, pad->tile_x, pad->tile_y);
            return;
        }
        auto* well = Build_ID2Pointer(water_source_id);
        auto* pad = Build_ID2Pointer(water_sink_id);
        require(well && pad, "Water route lost an endpoint");
        const auto [source_x, source_y] = bay(*well);
        const auto [sink_x, sink_y] = bay(*pad);
        if (water_unit_id < 0) {
            if (well->category != 0 || pad->category != 0) return;
            auto* type = Units_SymToTypePtr(ScenarioTeamFields::get<ScenarioTeamFields::side>(team) == 1 ?
                                           "ImpHoverTransporter" : "FGHoverTransporter");
            require(type != nullptr, "Missing stock water hover transporter");
            UNIT* hauler = nullptr;
            for (const int dx : {2, -2, 3, -3}) {
                if (!Map_ValidLocation(sink_x + dx, sink_y) || Build_TileIsBuilding(sink_x + dx, sink_y) ||
                    !Units_GetTileEffects(type, sink_x + dx, sink_y, nullptr, nullptr) ||
                    Units_UnitAtMapLevel(type->map_level, sink_x + dx, sink_y)) continue;
                hauler = Units_NewAt(type, team, -1, sink_x + dx, sink_y);
                if (hauler) break;
            }
            require(hauler && Units_Can_Reach_X_Y(hauler, source_x, source_y) &&
                    Units_Can_Reach_X_Y(hauler, sink_x, sink_y), "No shared water route from the hauler to both stock bays");
            water_unit_id = hauler->id;
            water_stored_before = pad->resources[0].stored;
            Units_SetupBuildingTrail(hauler, well, pad);
            return;
        }
        const auto* hauler = Units_IdToUnitPtr(water_unit_id, team);
        require(hauler && (hauler->flags & 0x80U), "Water transport disappeared");
        const int cargo = std::bit_cast<int>(portmaster::load_word(reinterpret_cast<const std::byte*>(hauler) + 0x40));
        if (cargo > 0 && water_last_cargo == 0) {
            require(hauler->tile_x == source_x && hauler->tile_y == source_y, "Water loaded away from the extractor bay");
            ++water_loads;
        }
        if (cargo == 0 && water_last_cargo > 0) {
            require(hauler->tile_x == sink_x && hauler->tile_y == sink_y &&
                    pad->resources[0].stored > water_stored_before, "Water did not unload into the launch pad");
            water_stored_before = pad->resources[0].stored;
            ++water_unloads;
        }
        water_last_cargo = cargo;
        if (water_loads >= 2 && water_unloads >= 2) {
            std::printf("PASS %s water transporter=%d trips=%u source=%d destination=%d cycle=%u\n",
                        mission_name(), water_unit_id, water_unloads, well->id, pad->id, cycle);
            phase = Phase::complete;
            quit();
        }
    }

    void observe_phase_move(unsigned cycle) {
        require(cycle < 3'000, "Stock phase/move did not finish");
        if (phase_facility_id < 0) {
            auto* type = Build_FindType(expansion_ai ? "fxt1" : "ft1");
            require(type != nullptr, "Missing stock phasing facility");
            ITERATOR units{};
            Iterate_UnitInit(&units, team, 0, 6);
            const auto* anchor = Iterate_UnitNext(&units);
            require(anchor != nullptr, "Missing map anchor for phase movement");
            for (int dy : {6, 8, 10, -6, -8, -10}) {
                for (int dx = -8; dx <= 8; ++dx) {
                    const int x = anchor->tile_x + dx, y = anchor->tile_y + dy;
                    if (!Map_ValidLocation(x, y) || !Build_CanBuildHere(type, x, y, nullptr, nullptr)) continue;
                    auto* facility = Build_NewAt(type, team, x, y);
                    require(facility != nullptr, "Could not commence stock phasing facility");
                    phase_facility_id = facility->id;
                    return;
                }
            }
            throw std::runtime_error("No legal placement for stock phasing facility");
        }
        auto* facility = Build_ID2Pointer(phase_facility_id);
        require(facility != nullptr, "Stock phasing facility was lost");
        if (phase_unit_id < 0) {
            if (facility->category != 0) return;
            auto* type = Units_SymToTypePtr(expansion_ai ? "FGXFreedomFighter" : "FGFreedomFighter");
            require(type != nullptr, "Missing stock phasing infantry");
            UNIT* unit = nullptr;
            for (int dy : {3, -3, 5, -5}) {
                for (int dx : {4, -4, 5, -5}) {
                    const int x = facility->tile_x + dx, y = facility->tile_y + dy;
                    if (!Map_ValidLocation(x, y) || Build_TileIsBuilding(x, y) ||
                        !Units_GetTileEffects(type, x, y, nullptr, nullptr) ||
                        Units_UnitAtMapLevel(type->map_level, x, y)) continue;
                    const auto tile = Map_TileId(x, y);
                    if (!(tile & 0x000FU) || !(tile & 0x00F0U) || !(tile & 0x0F00U) || !(tile & 0xF000U)) continue;
                    unit = Units_NewAt(type, team, -1, x, y);
                    if (unit) break;
                }
                if (unit) break;
            }
            require(unit && Units_AbleToPhase(unit), "Stock infantry cannot phase at the selected tile");
            phase_unit_id = unit->id;
            phase_home_x = unit->tile_x;
            phase_home_y = unit->tile_y;
            phase_ground_level = unit->map_level;
            issue_to(unit, [&](const UNIT_LIST* units) { Orders_QueuePhase(team, units); });
            return;
        }
        auto* unit = Units_IdToUnitPtr(phase_unit_id, team);
        require(unit && (unit->flags & 0x80U), "Phasing actor disappeared");
        if (!phase_observed) {
            if (!(unit->flags & 8U)) return;
            require(unit->map_level == 2 && unit->tile_x == phase_home_x && unit->tile_y == phase_home_y &&
                    Units_UnitAtMapLevel(2, phase_home_x, phase_home_y) == unit, "Phase did not move occupancy underground");
            phase_observed = true;
            for (const auto& [dx, dy] : {std::pair{5, 0}, {-5, 0}, {0, 5}, {0, -5}}) {
                const int x = phase_home_x + dx, y = phase_home_y + dy;
                if (!Map_ValidLocation(x, y) || Build_TileIsBuilding(x, y) ||
                    !Units_GetTileEffects(unit->type, x, y, nullptr, nullptr) ||
                    Units_UnitAtMapLevel(phase_ground_level, x, y) || !Units_Can_Reach_X_Y(unit, x, y)) continue;
                move_x = x;
                move_y = y;
                issue_to(unit, [&](const UNIT_LIST* units) { Orders_QueueMove(team, units, x, y, 0); });
                return;
            }
            throw std::runtime_error("No reachable stock movement destination after phase");
        }
        if (unit->tile_x != move_x || unit->tile_y != move_y || unit->interpolation) return;
        require(!(unit->flags & 8U) && unit->map_level == phase_ground_level &&
                Units_UnitAtMapLevel(phase_ground_level, move_x, move_y) == unit &&
                Units_UnitAtMapLevel(2, phase_home_x, phase_home_y) != unit,
                "Stock move order did not unphase or restore occupancy");
        std::printf("PASS %s phase/move actor=%d underground=(%d,%d) restored=(%d,%d) cycle=%u\n",
                    mission_name(), unit->id, phase_home_x, phase_home_y, move_x, move_y, cycle);
        phase = Phase::complete;
        quit();
    }

    void observe_series_combat(unsigned cycle) {
        auto* tank = Units_IdToUnitPtr(series_units[0], team);
        require(tank && tank->hp > 0, "Rallied tank was lost before the combat probe");
        if (!series_combat_cycle) {
            for (int owner = 0; owner < ScenarioTeamFields::count; ++owner) {
                if (AI_IsEnabled(owner) && Team_GetRelation(team, owner) == 1) {
                    series_enemy_team = owner;
                    break;
                }
            }
            require(series_enemy_team >= 0, "No authored hostile team for the combat probe");
            auto* type = Units_SymToTypePtr(ScenarioTeamFields::get<ScenarioTeamFields::side>(series_enemy_team) == 1 ?
                                           "IMPStrikeMarine" : "FGFreedomFighter");
            require(type != nullptr, "Missing stock combat opponent definition");
            UNIT* victim = nullptr;
            for (int range = 4; range >= 2 && !victim; --range) {
                for (const auto& [dx, dy] : {std::pair{range, 0}, {-range, 0}, {0, range}, {0, -range},
                                             {range, range}, {-range, range}}) {
                    const int x = tank->tile_x + dx, y = tank->tile_y + dy;
                    if (!Map_ValidLocation(x, y) || Build_TileIsBuilding(x, y) || !Fog_Visible(x, y, team) ||
                        !Units_GetTileEffects(type, x, y, nullptr, nullptr) ||
                        Units_UnitAtMapLevel(type->map_level, x, y) || !Units_Can_Reach_X_Y(tank, x, y)) continue;
                    victim = Units_NewAt(type, series_enemy_team, -1, x, y);
                    if (victim) break;
                }
            }
            require(victim != nullptr, "No reachable visible tile for the stock combat opponent");
            series_victim_id = victim->id;
            series_victim_hp = victim->hp;
            issue_to(tank, [&](const UNIT_LIST* units) {
                if (!series_auto_acquire) Orders_QueueFireAtUnit(team, units, series_victim_id, 0);
                else {
                    Orders_QueueSetAutonomy(team, units, 2);
                    Orders_QueueMove(team, units, victim->tile_x, victim->tile_y, 0);
                }
            });
            series_combat_cycle = cycle;
            return;
        }
        require(cycle - series_combat_cycle < 850, "Stock combat did not retire the damaged actor");
        series_attack_order |= portmaster::load_word(tank->unknown_0x58) == 1;
        for (auto* shot = slot<StoredData<PROJECTILE>>(0x005D9628U).get(); shot; shot = shot->next.get())
            if (shot->owner.id == tank->id) series_projectile = true;
        if (const auto* victim = Units_IdToUnitPtr(series_victim_id, series_enemy_team)) {
            series_damage |= victim->hp < series_victim_hp;
            return;
        }
        require(series_attack_order && series_projectile && series_damage, "Unit retired without complete combat evidence");
        ITERATOR units{};
        Iterate_UnitInitAll(&units);
        while (auto* unit = Iterate_UnitNext(&units))
            require(unit->id != series_victim_id, "Dead actor survived the TEAM traversal");
        std::printf("PASS %s %s standing order, projectile, HP damage and TEAM retirement at cycle %u\n",
                    mission_name(), series_auto_acquire ? "attack-move auto-acquire" : "attack-unit", cycle);
        if (!series_auto_acquire) {
            series_auto_acquire = true;
            series_combat_cycle = 0;
            series_attack_order = series_projectile = series_damage = false;
            return;
        }
        start_series_service(*tank);
    }

    void start_series_service(const UNIT& anchor) {
        const bool imperium = ScenarioTeamFields::get<ScenarioTeamFields::side>(team) == 1;
        auto* type = Build_FindType(series_healing ? (imperium ? "impho" : "fgho") : (imperium ? "impar" : "fgar"));
        require(type != nullptr, "Missing stock service building definition");
        BUILDING* pad = nullptr;
        for (int dy = -9; dy <= 9 && !pad; ++dy) {
            for (int dx = -9; dx <= 9; ++dx) {
                if (std::abs(dx) < 4 && std::abs(dy) < 4) continue;
                const int x = anchor.tile_x + dx, y = anchor.tile_y + dy;
                if (!Map_ValidLocation(x, y) || !Build_CanBuildHere(type, x, y, nullptr, nullptr)) continue;
                pad = Build_NewAt(type, team, x, y);
                if (pad) break;
            }
        }
        require(pad != nullptr, "No legal placement for the stock service bay");
        series_service_id = pad->id;
        series_service_cycle = 0;
        series_rearm_bay = false;
    }

    void observe_series_rearm(unsigned cycle) {
        auto* pad = Build_ID2Pointer(series_service_id);
        require(pad != nullptr, "Service bay was lost");
        if (!Build_Available(pad) && !series_service_cycle) return;
        const auto nibble = [](unsigned value) { return static_cast<int>((value & 15U) ^ 8U) - 8; };
        const int x = pad->tile_x + nibble(pad->type->bay), y = pad->tile_y + nibble(pad->type->bay >> 4);
        if (!series_service_cycle) {
            const bool imperium = ScenarioTeamFields::get<ScenarioTeamFields::side>(team) == 1;
            auto* type = Units_SymToTypePtr(series_healing ? (imperium ? "IMPStrikeMarine" : "FGFreedomFighter") :
                                           (imperium ? "ImpVTOL" : "FGSkyBike"));
            require(type != nullptr, "Missing stock service actor definition");
            UNIT* aircraft = nullptr;
            for (const auto& [dx, dy] : {std::pair{2, 0}, {-2, 0}, {0, 2}, {0, -2}, {4, 0}, {-4, 0}}) {
                if (!Map_ValidLocation(x + dx, y + dy) || Units_UnitAtMapLevel(type->map_level, x + dx, y + dy) ||
                    !Units_GetTileEffects(type, x + dx, y + dy, nullptr, nullptr) ||
                    (series_healing && Build_TileIsBuilding(x + dx, y + dy))) continue;
                const auto* cell = Line_GetElement(x + dx, y + dy, __FILE__, __LINE__);
                const int effect = (cell->height_word >> 5) & 31;
                unsigned strength{};
                if (series_healing && (effect == 31 ? Effects_GetTerrainOffense(cell->tile_variants & 15,
                    (cell->tile_variants >> 6) & 7, &strength) : Effects_GetEffectOffense(effect, &strength)) != -1) continue;
                aircraft = Units_NewAt(type, team, -1, x + dx, y + dy);
                if (aircraft) break;
            }
            require(aircraft != nullptr, "Could not stage a stock service actor");
            if (series_healing) {
                Units_SetHitpoints(aircraft, aircraft->type->max_hp - 10);
                require(aircraft->hp == aircraft->type->max_hp - 10, "Infantry did not take fixture damage");
            } else {
                require(Units_AmmoMax(aircraft) > 2 && aircraft->primary_part && aircraft->primary_part->ammo[0].remaining > 2,
                        "Aircraft primary weapon lacks the required ammo");
                aircraft->primary_part->ammo[0].remaining -= 2;
                require(Units_AmmoLeft(aircraft) == Units_AmmoMax(aircraft) - 2, "Aircraft ammo did not decrease");
            }
            series_aircraft_id = aircraft->id;
            series_service_hp = aircraft->hp;
            series_service_cycle = cycle;
            issue_to(aircraft, [&](const UNIT_LIST* units) {
                if (series_healing) Orders_QueueGotoRepair(team, units, pad->id);
                else Orders_QueueGotoRearm(team, units, pad->id);
            });
            return;
        }
        require(cycle - series_service_cycle < 850, "Stock service did not complete and release its actor");
        auto* aircraft = Units_IdToUnitPtr(series_aircraft_id, team);
        if (!aircraft || !(aircraft->flags & 0x80U)) {
            std::printf("%s service actor=%d bay=%d cycle=%u start=%u on_map=%d live=%d\n", mission_name(),
                        series_aircraft_id, pad->id, cycle, series_service_cycle,
                        aircraft && (aircraft->flags & 0x80U), aircraft != nullptr);
            throw std::runtime_error("Actor disappeared during service");
        }
        if (aircraft->hp < series_service_hp)
            std::printf("%s service actor=%d damage=%d->%d tile=(%d,%d) cycle=%u\n", mission_name(), aircraft->id,
                        series_service_hp, aircraft->hp, aircraft->tile_x, aircraft->tile_y, cycle);
        series_service_hp = aircraft->hp;
        if (aircraft->tile_x == x && aircraft->tile_y == y) {
            series_rearm_bay |= portmaster::load_word(aircraft->unknown_0x58) == (series_healing ? 13U : 14U);
            return;
        }
        const bool complete = series_healing ? aircraft->hp == aircraft->type->max_hp :
                                              Units_AmmoLeft(aircraft) == Units_AmmoMax(aircraft);
        if (!series_rearm_bay || !complete ||
            lower_order(aircraft) || portmaster::load_word(aircraft->unknown_0x58)) return;
        require(Units_UnitAtMapLevel(aircraft->map_level, aircraft->tile_x, aircraft->tile_y) == aircraft,
                "Actor released from service was not enrolled at its new position");
        std::printf("PASS %s actor=%d %s at bay=%d and cleared service at cycle %u\n",
                    mission_name(), aircraft->id, series_healing ? "healed" : "rearmed", pad->id, cycle);
        if (!series_healing) {
            series_healing = true;
            start_series_service(*aircraft);
            return;
        }
        phase = Phase::complete;
        quit();
    }

    void observe_series_building_actions(BUILDING* factory, unsigned cycle) {
        const int credits = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
        const int power = ScenarioTeamFields::get<0xB0>(team);
        if (series_building_action == SeriesBuildingAction::sell) {
            if (factory) return;
            require(credits == series_action_credits + series_sale_refund, "Factory sale did not refund stock credits");
            std::printf("PASS %s factory sale id=%d refund=%d cycle=%u\n",
                        mission_name(), series_factory_id, series_sale_refund, cycle);
            phase = Phase::complete;
            quit();
            return;
        }
        require(factory != nullptr, "Factory lost before stock repair or power action completed");
        switch (series_building_action) {
        case SeriesBuildingAction::repair:
            if (factory->repairing || factory->hp != factory->type->hitpoints) return;
            require(credits < series_action_credits, "Factory repair did not consume credits");
            std::printf("PASS %s factory repaired id=%d hp=%d cycle=%u\n",
                        mission_name(), factory->id, factory->hp, cycle);
            series_action_power = power;
            Orders_QueuePowerToggle(team, factory->id);
            series_building_action = SeriesBuildingAction::power_down;
            break;
        case SeriesBuildingAction::power_down:
            if (factory->category != 9) return;
            require((factory->state_flags & 2U) && power == series_action_power - factory->type->resources[2].required,
                    "Factory power-down did not clear its power requirement");
            Orders_QueuePowerToggle(team, factory->id);
            series_building_action = SeriesBuildingAction::power_up;
            break;
        case SeriesBuildingAction::power_up:
            if (factory->category != 0) return;
            require(!(factory->state_flags & 2U) && power == series_action_power,
                    "Factory power-up did not restore its power requirement");
            std::printf("PASS %s factory power cycle id=%d power=%d cycle=%u\n", mission_name(), factory->id, power, cycle);
            series_action_credits = credits;
            series_sale_refund = 0;
            for (auto* definition = factory->type.get(); definition; definition = definition->upgrade_of.get())
                series_sale_refund += definition->sell_value * 3 / 4; // Full health, stock per-upgrade refund.
            Orders_QueueSellBuilding(team, factory->id);
            series_building_action = SeriesBuildingAction::sell;
            break;
        default: break;
        }
    }

    void observe_production_series(unsigned cycle) {
        const bool imperium = ScenarioTeamFields::get<ScenarioTeamFields::side>(team) == 1;
        const char* ground_symbol = imperium ? "IMPPlasmaTank" : "FGMediumTank";
        const char* hover_symbol = imperium ? "ImpHoverTransporter" : "FGHoverTransporter";
        auto* ground = Units_SymToTypePtr(ground_symbol);
        auto* hover = Units_SymToTypePtr(hover_symbol);
        require(ground && hover, "Missing stock ground or hover production type");
        auto* factory = series_factory_id < 0 ? nullptr : Build_ID2Pointer(series_factory_id);
        const auto queue = [&](BUILDING* maker, unsigned index) {
            auto* product = index % 2 ? hover : ground;
            Orders_QueueConstructUnit(team, product->index, maker);
            series_order_cycle = cycle;
        };
        if (series_factory_id < 0) {
            auto* type = Build_FindType(imperium ? "ic2" : "fc2");
            require(type != nullptr, "Missing stock level-two factory");
            ITERATOR units{};
            Iterate_UnitInit(&units, team, 0, 6);
            const auto* anchor = Iterate_UnitNext(&units);
            require(anchor != nullptr, "No starting unit to anchor the private factory fixture");
            const auto place = [&](BUILDING_TYPE* definition) -> BUILDING* {
                for (int dy = 4; dy <= 20; ++dy) {
                    for (int dx = -12; dx <= 12; ++dx) {
                        for (int direction : {1, -1}) {
                            const int x = anchor->tile_x + direction * dx, y = anchor->tile_y + direction * dy;
                            if (!Map_ValidLocation(x, y) || !Build_CanBuildHere(definition, x, y, nullptr, nullptr))
                                continue;
                            if (definition != type) return Build_NewAt(definition, team, x, y);
                            const auto* footprint = type->footprint.get();
                            require(footprint != nullptr, "Stock factory has no terrain footprint");
                            const auto sample = [&] {
                                std::vector<std::array<unsigned, 3>> result;
                                for (int row = y; row < y + footprint->height; ++row) {
                                    for (int col = x; col < x + footprint->width; ++col) {
                                        const auto* cell = Line_GetElement(col, row, __FILE__, __LINE__);
                                        result.push_back({cell->height_word, cell->tile_variants,
                                                          static_cast<unsigned>(Fog_Visible(col, row, team) != 0)});
                                    }
                                }
                                return result;
                            };
                            const auto before = sample();
                            auto* building = Build_NewAt(definition, team, x, y);
                            const auto after = sample();
                            unsigned heights_changed = 0, effects_changed = 0, texture_heights_changed = 0, tiles_changed = 0;
                            unsigned newly_visible = 0;
                            for (std::size_t i = 0; i < before.size(); ++i) {
                                const auto change = before[i][0] ^ after[i][0];
                                heights_changed += (change & 0x001FU) != 0;
                                effects_changed += (change & 0x03E0U) != 0;
                                texture_heights_changed += (change & 0x7C00U) != 0;
                                tiles_changed += before[i][1] != after[i][1];
                                newly_visible += after[i][2] && !before[i][2];
                            }
                            std::printf("%s factory footprint %s (%d,%d) image=%s cells=%zu height_changes=%u "
                                        "effect_changes=%u texture_height_changes=%u tile_changes=%u newly_visible=%u\n",
                                        mission_name(), type->symbol, x, y, type->base_image, before.size(), heights_changed,
                                        effects_changed, texture_heights_changed, tiles_changed, newly_visible);
                            return building;
                        }
                    }
                }
                return nullptr;
            };
            factory = place(type);
            require(factory != nullptr, "No legal placement for the private stock factory");
            auto* power = Build_FindType(imperium ? "imppp" : "fgpp");
            require(power && place(power), "No legal placement for private factory power");
            series_factory_id = factory->id;
            Team_ChangeCredits(team, 10'000);
            std::printf("%s private production factory=%d type=%s rally=(%d,%d)\n", mission_name(), factory->id,
                        type->symbol, factory->rally_x, factory->rally_y);
            return;
        }
        if (series_building_action != SeriesBuildingAction::none) {
            observe_series_building_actions(factory, cycle);
            return;
        }
        require(factory != nullptr, "Production factory was lost");
        if (!series_order_cycle) {
            if (Build_Available(factory) && Build_EfficiencyPercentage(factory) > 0) {
                if (factory_actions) {
                    require(factory->hp > 20 && factory->type->repair_rate > 0 &&
                            factory->type->resources[2].required > 0, "Factory cannot exercise stock repair and power actions");
                    series_action_credits = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
                    Build_DoDamaged(factory, factory->hp - factory->type->repair_rate);
                    Orders_QueueRepairBuilding(team, factory->id);
                    series_building_action = SeriesBuildingAction::repair;
                } else queue(factory, 0);
            }
            return;
        }
        const auto nibble = [](unsigned value) { return static_cast<int>((value & 15U) ^ 8U) - 8; };
        const int bay_x = factory->tile_x + nibble(factory->type->bay);
        const int bay_y = factory->tile_y + nibble(factory->type->bay >> 4);
        if (series_service_id >= 0) {
            observe_series_rearm(cycle);
            return;
        }
        if (series_combat_cycle || series_auto_acquire) {
            observe_series_combat(cycle);
            return;
        }
        if (series_group_cycle) {
            require(cycle - series_group_cycle < 600, "Stock mixed group did not reach its formation");
            for (unsigned i = 0; i < series_units.size(); ++i) {
                const auto* unit = Units_IdToUnitPtr(series_units[i], team);
                require(unit && (unit->flags & 0x80U), "Moved actor left TEAM/on-map state");
                const auto [x, y] = series_destinations[i];
                if (unit->tile_x != x || unit->tile_y != y || unit->interpolation) return;
                require(Units_UnitAtMapLevel(unit->map_level, x, y) == unit,
                        "Group arrival missing from Line occupancy");
            }
            std::printf("PASS %s mixed ground/hover group maintained formation for four actors at cycle %u\n",
                        mission_name(), cycle);
            observe_series_combat(cycle);
            return;
        }
        if (series_count < series_units.size()) {
            auto* product = series_count % 2 ? hover : ground;
            if (auto* unit = Units_UnitAtMapLevel(product->map_level, bay_x, bay_y);
                unit && unit->team == team && unit->type.get() == product &&
                unit->building_handle_2d0.pointer && unit->building_handle_2d0.id == factory->id &&
                std::find(series_units.begin(), series_units.end(), unit->id) == series_units.end()) {
                require(portmaster::load_word(unit->unknown_0x58) == 2, "Produced unit received no standing rally order");
                series_units[series_count] = unit->id;
                const int x = std::bit_cast<int>(portmaster::load_word(unit->unknown_0x58 + 8));
                const int y = std::bit_cast<int>(portmaster::load_word(unit->unknown_0x58 + 12));
                require(x != bay_x || y != bay_y, "Stock rally destination did not clear the bay");
                series_destinations[series_count] = {x, y};
                std::printf("PASS %s production %u unit=%d symbol=%s bay=(%d,%d) destination=(%d,%d) cycle=%u\n",
                            mission_name(), series_count + 1, unit->id,
                            series_count % 2 ? hover_symbol : ground_symbol, bay_x, bay_y, x, y, cycle);
                ++series_count;
                if (series_count < series_units.size()) queue(factory, series_count);
            } else {
                if (cycle - series_order_cycle >= 1'600)
                    std::printf("%s factory timeout id=%d category=%d hp=%d timer=%d efficiency=%d credits=%d\n",
                                mission_name(), factory->id, factory->category, factory->hp, factory->action_remaining_ticks,
                                Build_EfficiencyPercentage(factory), ScenarioTeamFields::get<ScenarioTeamFields::credits>(team));
                require(cycle - series_order_cycle < 1'600, "Stock production did not deliver the next unit to its bay");
            }
        }
        for (unsigned i = 0; i < series_count; ++i) {
            const auto* unit = Units_IdToUnitPtr(series_units[i], team);
            require(unit && (unit->flags & 0x80U), "Produced actor left TEAM/on-map state");
            const auto [x, y] = series_destinations[i];
            if (series_arrived[i] || unit->tile_x != x || unit->tile_y != y) continue;
            require(Units_UnitAtMapLevel(unit->map_level, unit->tile_x, unit->tile_y) == unit,
                    "Rallied unit is missing from Line occupancy");
            series_arrived[i] = true;
            std::printf("PASS %s rally unit=%d tile=(%d,%d) cycle=%u\n",
                        mission_name(), unit->id, unit->tile_x, unit->tile_y, cycle);
        }
        if (series_count != series_units.size() ||
            !std::all_of(series_arrived.begin(), series_arrived.end(), [](bool arrived) { return arrived; })) return;

        std::array<UNIT*, 4> group{};
        int center_x = 0, center_y = 0;
        for (unsigned i = 0; i < group.size(); ++i) {
            auto* unit = Units_IdToUnitPtr(series_units[i], team);
            if (lower_order(unit) || portmaster::load_word(unit->unknown_0x58) || unit->interpolation) return;
            group[i] = unit;
            center_x += unit->tile_x;
            center_y += unit->tile_y;
        }
        if (!series_selection_verified) {
            if (!series_selection_cycle) {
                Map_ScrollTo(group[0]->pixel_x - 216, group[0]->pixel_y - 216);
                SDL_Event key{};
                key.type = SDL_KEYDOWN;
                key.key.windowID = SDL_GetWindowID(SDL_GL_GetCurrentWindow());
                key.key.state = SDL_PRESSED;
                key.key.keysym.scancode = SDL_SCANCODE_LALT;
                key.key.keysym.sym = SDLK_LALT;
                push(key);
                click_map(group[0]->pixel_x, group[0]->pixel_y);
                key.type = SDL_KEYUP;
                key.key.state = SDL_RELEASED;
                push(key);
                series_selection_cycle = cycle;
                return;
            }
            if (!IGI_SelUnitsFind(group[0]) || !IGI_SelUnitsFind(group[2])) {
                require(cycle - series_selection_cycle < 120, "Stock Alt-click did not select both same-type units");
                return;
            }
            require(!IGI_SelUnitsFind(group[1]) && !IGI_SelUnitsFind(group[3]),
                    "Stock Alt-click selected a different type");
            series_selection_verified = true;
            std::printf("PASS %s HUD Alt-click selected both ground units and neither hover unit\n", mission_name());
        }
        if (!series_refusal_verified) {
            if (!series_refusal_cycle) {
                for (int y = 1; Map_ValidLocation(1, y) && !series_refusal_cycle; ++y) {
                    for (int x = 1; Map_ValidLocation(x, y); ++x) {
                        if (Build_TileIsBuilding(x, y) ||
                            Units_UnitAtMapLevel(group[0]->map_level, x, y) ||
                            !Fog_Visible(x, y, team) || Units_Can_Reach_X_Y(group[0], x, y) ||
                            Units_GetTileEffects(group[0]->type, x, y, nullptr, nullptr)) continue;
                        Map_ScrollTo(24 * x - 216, 24 * y - 216);
                        const int screen_x = 24 * x - slot<int>(0x005D3DF0U);
                        const int screen_y = 24 * y - slot<int>(0x005D3DF4U) + 32;
                        if (screen_x < 8 || screen_x > 439 || screen_y < 40 || screen_y > 471) continue;
                        for (const unsigned i : {0U, 2U})
                            series_destinations[i] = {group[i]->tile_x, group[i]->tile_y};
                        click_map(x * 24, y * 24);
                        series_refusal_cycle = cycle;
                        std::printf("%s clicked unreachable ground tile (%d,%d) at cycle %u\n", mission_name(), x, y, cycle);
                        break;
                    }
                }
                require(series_refusal_cycle != 0, "No visible unreachable ground tile for the stock HUD click");
                return;
            }
            if (cycle - series_refusal_cycle < 20) return;
            for (const unsigned i : {0U, 2U}) {
                require(group[i]->tile_x == series_destinations[i].first &&
                        group[i]->tile_y == series_destinations[i].second &&
                        !lower_order(group[i]) && !portmaster::load_word(group[i]->unknown_0x58),
                        "Unreachable click moved a ground unit or left an active request");
            }
            series_refusal_verified = true;
            std::printf("PASS %s stock HUD refused an unreachable ground click; simulation continued\n", mission_name());
        }
        center_x /= static_cast<int>(group.size());
        center_y /= static_cast<int>(group.size());
        for (int distance = 6; distance >= 4; --distance) {
            for (const auto& [dx, dy] : {std::pair{distance, 0}, {-distance, 0}, {0, distance}, {0, -distance},
                                         {distance, distance}, {-distance, distance}}) {
                const auto usable = [&](const UNIT* unit) {
                    const int x = unit->tile_x + dx, y = unit->tile_y + dy;
                    return x > 0 && y > 0 && Map_ValidLocation(x, y) && !Build_TileIsBuilding(x, y) &&
                        !Units_UnitAtMapLevel(unit->map_level, x, y) &&
                        Units_GetTileEffects(unit->type, x, y, nullptr, nullptr) && Units_Can_Reach_X_Y(unit, x, y);
                };
                if (std::any_of(group.begin(), group.end(), [&](const UNIT* unit) { return !usable(unit); })) continue;
                UNIT_LIST selection{};
                Units_ListInit(&selection);
                struct CloseSelection { UNIT_LIST& list; ~CloseSelection() { Units_ListClose(&list); } } close{selection};
                for (unsigned i = 0; i < group.size(); ++i) {
                    auto* unit = group[i];
                    series_destinations[i] = {unit->tile_x + dx, unit->tile_y + dy};
                    Units_ListAppend(&selection, unit, unit->id);
                }
                Orders_QueueMove(team, &selection, center_x + dx, center_y + dy, 1);
                series_group_cycle = cycle;
                return;
            }
        }
        throw std::runtime_error("No reachable stock formation destination for the mixed group");
    }

    template<class Order>
    void issue_to(UNIT* unit, Order issue) {
        UNIT_LIST selection{};
        Units_ListInit(&selection);
        struct CloseSelection { UNIT_LIST& list; ~CloseSelection() { Units_ListClose(&list); } } close{selection};
        Units_ListAdd(&selection, unit, unit->id, team);
        issue(&selection);
    }

    UNIT* stage_fighter(int x, int y) const {
        auto* type = Units_SymToTypePtr(ScenarioTeamFields::get<ScenarioTeamFields::side>(team) == 1 ?
                                       "IMPStrikeMarine" : "FGFreedomFighter");
        require(type != nullptr, "Stock combat definition missing");
        for (int dy : {2, -2, 0, 3, -3}) {
            for (int dx : {-3, 3, -4, 4}) {
                const int tx = x + dx, ty = y + dy;
                if (!Map_ValidLocation(tx, ty) || Build_TileIsBuilding(tx, ty) ||
                    !Units_GetTileEffects(type, tx, ty, nullptr, nullptr) ||
                    Units_UnitAtMapLevel(type->map_level, tx, ty)) continue;
                if (auto* fighter = Units_NewAt(type, team, -1, tx, ty)) return fighter;
            }
        }
        return nullptr;
    }

    void start_battle_fixture(BUILDING* target) {
        require(target && Team_GetRelation(team, target->team) == 1, "Battle save requires the authored enemy target");
        auto* fighter = stage_fighter(target->tile_x, target->tile_y);
        auto* mover = stage_fighter(from_x, from_y);
        require(fighter && mover, "Cannot stage stock fighter and mover for battle save");
        fighter_id = fighter->id;
        battle_mover = mover->id;
        for (int range = 8; range >= 3 && !move_x; --range) {
            for (const auto& [dx, dy] : {std::pair{range, 0}, {-range, 0}, {0, range}, {0, -range}}) {
                const int x = mover->tile_x + dx, y = mover->tile_y + dy;
                if (!Map_ValidLocation(x, y) || Build_TileIsBuilding(x, y) ||
                    !Units_GetTileEffects(mover->type, x, y, nullptr, nullptr) ||
                    Units_UnitAtMapLevel(mover->map_level, x, y) || !Units_Can_Reach_X_Y(mover, x, y)) continue;
                move_x = x;
                move_y = y;
                break;
            }
        }
        require(move_x, "No reachable long movement route for battle save");
        issue_to(mover, [&](const UNIT_LIST* units) { Orders_QueueMove(team, units, move_x, move_y, 0); });
        issue_to(fighter, [&](const UNIT_LIST* units) { Orders_QueueFireAtBuilding(team, units, target->id, 0); });
    }

    const PROJECTILE* battle_projectile(int id = -1) const {
        for (auto* shot = slot<StoredData<PROJECTILE>>(0x005D9628U).get(); shot; shot = shot->next.get()) {
            if (shot->owner.id == fighter_id && (id == -1 || shot->id == id)) return shot;
        }
        return nullptr;
    }

    void battle_snapshot(BUILDING* site, BUILDING* target, unsigned cycle) {
        auto* mover = Units_IdToUnitPtr(battle_mover, team);
        auto* fighter = Units_IdToUnitPtr(fighter_id, team);
        require(mover && fighter && target, "A battle fixture actor disappeared before the save");
        const auto* shot = battle_projectile();
        if (!shot || lower_order(mover) != 1 || mover->interpolation <= 0 || mover->interpolation >= 100 ||
            portmaster::load_word(fighter->unknown_0x58) != 1 || !site->builder || site->action_remaining_ticks <= 0)
            return;

        auto& platform = portmaster::EnginePlatform::current();
        const auto saved = platform.save_directory() / std::filesystem::path(battle_save_name).filename();
        require(!std::filesystem::exists(saved), "Refusing to overwrite an existing diagnostic battle save");
        struct DisposableSave {
            portmaster::EnginePlatform& platform;
            bool created{};
            ~DisposableSave() { if (created) platform.remove_save(battle_save_name); }
        } cleanup{platform};
        const int id = shot->id;
        const float px = shot->impact_x, py = shot->impact_y;
        const auto before = snapshot_units();
        const auto minimap_before = snapshot_minimap();
        restored_ticks = site->action_remaining_ticks;
        restored_x = mover->pixel_x;
        restored_y = mover->pixel_y;
        battle_target_lowest_hp = battle_target_hp = target->hp;
        require(Save_WriteGame(battle_save_name, 0) == 1, "Cannot save while construction, movement and combat are active");
        cleanup.created = true;
        require(Save_ReadGame(battle_save_name, 1) == 0, "Cannot reload the active battle snapshot");
        const auto* rebuilt_site = Build_ID2Pointer(structure_id);
        const auto* rebuilt_target = Build_ID2Pointer(battle_target_id);
        const auto* rebuilt_mover = Units_IdToUnitPtr(battle_mover, team);
        const auto* rebuilt_fighter = Units_IdToUnitPtr(fighter_id, team);
        const auto* projectile = battle_projectile(id);
        require(rebuilt_site && rebuilt_site != site && rebuilt_site->category == 2 &&
                rebuilt_site->action_remaining_ticks == restored_ticks && rebuilt_site->builder &&
                rebuilt_site->builder->id == produced_id && rebuilt_target && rebuilt_target->hp == battle_target_hp &&
                rebuilt_mover && rebuilt_mover != mover && lower_order(rebuilt_mover) == 1 &&
                rebuilt_fighter && portmaster::load_word(rebuilt_fighter->unknown_0x58) == 1 &&
                projectile && projectile->impact_x == px && projectile->impact_y == py && snapshot_units() == before,
                "Active battle graph was not restored with its construction timer, moving actor and projectile");
        require(snapshot_minimap() == minimap_before, "Battle reload did not preserve the minimap markers");
        std::printf("PASS battle minimap markers=%zu retained=%zu\n", minimap_before.size(),
                    static_cast<std::size_t>(std::count_if(minimap_before.begin(), minimap_before.end(),
                        [](const auto& marker) { return marker[7] != 0; })));
        require(platform.remove_save(battle_save_name) && !std::filesystem::exists(saved), "Cannot remove battle save");
        cleanup.created = false;
        battle_loaded = true;
        std::printf("PASS battle snapshot cycle=%u site=%d mover=%d fighter=%d projectile=%d\n",
                    cycle, structure_id, battle_mover, fighter_id, id);
    }

    void start_move(UNIT* fighter) {
        from_x = fighter->tile_x;
        from_y = fighter->tile_y;
        for (const auto& [dx, dy] : {std::pair{0, 1}, {0, -1}, {-1, 0}, {1, 0}}) {
            const int x = from_x + dx, y = from_y + dy;
            if (!Map_ValidLocation(x, y) || !Units_GetTileEffects(fighter->type, x, y, nullptr, nullptr) ||
                Units_UnitAtMapLevel(fighter->map_level, x, y) || !Units_Can_Reach_X_Y(fighter, x, y)) continue;
            move_x = x;
            move_y = y;
            break;
        }
        require(move_x && move_y, "No reachable move tile for save fixture");
        UNIT_LIST selection{};
        Units_ListInit(&selection);
        struct CloseSelection { UNIT_LIST& list; ~CloseSelection() { Units_ListClose(&list); } } close{selection};
        Units_ListAdd(&selection, fighter, fighter->id, team);
        Orders_QueueMove(team, &selection, move_x, move_y, 0);
    }

    void save_and_reload(unsigned cycle) {
        auto& platform = portmaster::EnginePlatform::current();
        const auto path = platform.save_directory() / std::filesystem::path(save_name).filename();
        require(!std::filesystem::exists(path), "Refusing to overwrite an existing diagnostic save");
        struct DisposableSave {
            portmaster::EnginePlatform& platform;
            bool created{};
            ~DisposableSave() { if (created) platform.remove_save(save_name); }
        } cleanup{platform};
        const auto before = snapshot_units();
        const int faction = ScenarioTeamFields::get<ScenarioTeamFields::side>(team);
        const int credits = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
        auto* const old_unit = Units_IdToUnitPtr(fighter_id, team);
        const auto* paths = platform.memory().resolve(0x0074D7CEU, 0xE3EU);
        const std::vector<std::byte> live_paths(paths, paths + 0xE3EU);
        require(Save_WriteGame(save_name, 0) == 1, "Save_WriteGame failed");
        cleanup.created = true;
        require(std::filesystem::is_regular_file(path), "Disposable gameplay save is absent");
        require(Save_WriteGame(save_name, 0) == 0, "Gameplay save replaced an existing file");
        auto& game_type = slot<int>(0x0074E714U);
        const auto expected_game_type = game_type;
        game_type = (expected_game_type + 1) % 4;
        const int rejected_context = Save_ReadGame(save_name, 1);
        game_type = expected_game_type;
        require(rejected_context == 3 && Units_IdToUnitPtr(fighter_id, team) == old_unit,
                "Mismatched live context was not rejected before restore");
        // Corrupt the first global payload, not the header, in this private file.
        constexpr auto offset = 4 + 0x3D4 + 4 + 4 + 16;
        const auto change_byte = [&](bool corrupt, char original) {
            std::fstream stream(path, std::ios::in | std::ios::out | std::ios::binary);
            stream.seekg(offset);
            if (corrupt) stream.get(original);
            stream.seekp(offset);
            stream.put(corrupt ? static_cast<char>(original ^ 1) : original);
            stream.flush();
            require(bool(stream), "Could not edit disposable save CRC fixture");
            return original;
        };
        const auto original = change_byte(true, 0);
        const auto rejected_crc = Save_ReadGame(save_name, 1);
        change_byte(false, original);
        require(rejected_crc == 1 && snapshot_units() == before && Units_IdToUnitPtr(fighter_id, team) == old_unit,
                "Corrupt gameplay payload changed the old unit graph");
        std::puts("PASS save no-replace, live-context refusal and CRC rollback");
        {
            // Write foreign paths and a foreign selected-definition handle
            // with a valid CRC: only the Linux live slots may survive restore.
            constexpr auto tactics_payload = offset + 9 * (16 + 4);
            constexpr auto path_offset = 0x0074D7CEU - 0x0074D6ECU;
            std::vector<std::byte> context(sizeof(UNIT_TYPE));
            std::fstream stream(path, std::ios::in | std::ios::out | std::ios::binary);
            stream.seekg(tactics_payload);
            stream.read(reinterpret_cast<char*>(context.data()), context.size());
            require(bool(stream), "Could not read Tactics wire payload");
            std::fill_n(context.begin() + path_offset, live_paths.size(), std::byte{0x5C});
            const auto crc = CRC32_buff(context.data(), context.size());
            stream.seekp(tactics_payload - 4);
            stream.write(reinterpret_cast<const char*>(&crc), sizeof(crc));
            stream.write(reinterpret_cast<const char*>(context.data()), context.size());
            stream.flush();
            require(bool(stream), "Could not stage foreign Tactics paths");
        }
        Team_ChangeCredits(team, -1);
        require(Save_ReadGame(save_name, 1) == 0, "Save_ReadGame body failed");
        require(std::string_view(&slot<char>(0x0074E718U)) == "m01f" &&
                slot<int>(0x0074D664U) == team && ScenarioTeamFields::get<ScenarioTeamFields::side>(team) == faction,
                "Mission or faction was not restored");
        require(ScenarioTeamFields::get<ScenarioTeamFields::credits>(team) == credits, "Credits were not restored");
        require(snapshot_units() == before && Units_IdToUnitPtr(fighter_id, team) != old_unit,
                "Unit positions/HP or relocation did not round-trip");
        require(std::equal(live_paths.begin(), live_paths.end(), paths), "Linux paths were overwritten by load");
        require(platform.remove_save(save_name) && !std::filesystem::exists(path), "Could not delete the disposable save");
        cleanup.created = false;
        std::printf("PASS round-trip m01f team=%d faction=%d credits=%d units=%zu move=(%d,%d)->(%d,%d) saved_cycle=%u\n",
                    team, faction, credits, before.size(), from_x, from_y, move_x, move_y, cycle);
        loaded_cycle = timer_cycles();
        last_cycle = loaded_cycle;
    }

    void seed_m01f_ai(int viewer) {
        const auto* pad = Build_ID2Pointer(130);
        const auto* tower = Build_ID2Pointer(target_id);
        require(pad && tower && pad->team == tower->team && Team_GetRelation(viewer, pad->team) == 1 &&
                ScenarioTeamFields::get<ScenarioTeamFields::type>(pad->team) == 2,
                "M01F seeded AI fixture requires the authored Imperium opponent");
        const auto place = [](const char* name, int owner, int left, int top) -> UNIT* {
            auto* type = Units_SymToTypePtr(name);
            require(type != nullptr, "Missing stock seeded AI fixture unit type");
            for (int dy = 0; dy < 6; ++dy) {
                for (int dx = 0; dx < 6; ++dx) {
                    const int x = left + dx, y = top + dy;
                    if (!Map_ValidLocation(x, y) || Build_TileIsBuilding(x, y) ||
                        !Units_GetTileEffects(type, x, y, nullptr, nullptr) ||
                        Units_UnitAtMapLevel(type->map_level, x, y)) continue;
                    if (auto* unit = Units_NewAt(type, owner, -1, x, y)) return unit;
                }
            }
            throw std::runtime_error("No clear stock tile for seeded AI fixture unit");
        };
        auto* rig = place("IMPConstructionCrew", pad->team, pad->tile_x - 8, pad->tile_y - 4);
        AI_UnitAppeared(rig);
        constexpr int credits = 4'000;
        Team_ChangeCredits(pad->team, credits);
        AI_UnspentCreditAdd(pad->team, credits);
        const auto* fighter = place("FGFreedomFighter", viewer, tower->tile_x - 3, tower->tile_y);
        std::printf("M01F diagnostic seed: AI team=%d rig=%d credits=+%d opposing fighter=%d\n",
                    pad->team, rig->id, credits, fighter->id);
    }

    void start_contested_skirmish(int viewer) {
        BUILDING* target = expansion_ai ? Build_ID2Pointer(4448) : nullptr; // Authored ShadowHand Nexus.
        if (instant_ai) {
            for (int owner = 0; owner < ScenarioTeamFields::count && !target; ++owner) {
                if (!AI_IsEnabled(owner) || Team_GetRelation(viewer, owner) != 1) continue;
                ITERATOR buildings{};
                Iterate_BuildInit(&buildings, owner, 0);
                while (auto* building = Iterate_BuildNext(&buildings)) {
                    if (building->category == 0) {
                        target = building;
                        break;
                    }
                }
            }
        }
        if (instant_ai && !target) return; // Let the stock starting crews establish their first facility.
        require(target && AI_IsEnabled(target->team) && Team_GetRelation(viewer, target->team) == 1,
                "Contested skirmish requires an authored hostile AI facility");
        const char* symbol = expansion_ai ? "FGXMediumTank" :
            ScenarioTeamFields::get<ScenarioTeamFields::side>(viewer) == 1 ? "IMPPlasmaTank" : "FGMediumTank";
        auto* type = Units_SymToTypePtr(symbol);
        require(type != nullptr, "Missing stock skirmish tank definition");
        team = viewer;
        contested_building = target->id;
        UNIT_LIST attackers{};
        Units_ListInit(&attackers);
        struct CloseSelection { UNIT_LIST& list; ~CloseSelection() { Units_ListClose(&list); } } close{attackers};
        for (int radius = 2; radius <= 6 && Units_ListSize(&attackers) < 3; ++radius) {
            for (int dy = -radius; dy <= radius && Units_ListSize(&attackers) < 3; ++dy) {
                for (int dx = -radius; dx <= radius && Units_ListSize(&attackers) < 3; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dy)) != radius) continue;
                    const int x = target->tile_x + dx, y = target->tile_y + dy;
                    if (!Map_ValidLocation(x, y) || Build_TileIsBuilding(x, y) ||
                        !Units_GetTileEffects(type, x, y, nullptr, nullptr) ||
                        Units_UnitAtMapLevel(type->map_level, x, y)) continue;
                    auto* actor = Units_NewAt(type, viewer, -1, x, y);
                    if (actor) Units_ListAppend(&attackers, actor, actor->id);
                }
            }
        }
        require(Units_ListSize(&attackers) == 3, "Could not stage three stock player tanks");
        if (expansion_ai) {
            // The authored base already satisfies the facility counts in its AIP.
            // Open a replacement request through normal building destruction;
            // the probe never orders or creates the replacement for the AI.
            Build_DoDamaged(target, 0);
        }
        else Orders_QueueFireAtBuilding(viewer, &attackers, contested_building, 0);
        std::printf("%s private contested start: target=%d player=%d tanks=%s count=3 staged_loss=%d\n",
                    mission_name(), contested_building, viewer, symbol, expansion_ai);
    }

    void report_fgx1_ai(int viewer, unsigned cycle) const {
        const auto* rig_type = Units_SymToTypePtr("SHConstructionCrew");
        for (int owner = 0; owner < ScenarioTeamFields::count; ++owner) {
            if (ScenarioTeamFields::get<ScenarioTeamFields::type>(owner) != 2 ||
                Team_GetRelation(viewer, owner) != 1) continue;
            int rigs = 0, sites = 0;
            ITERATOR units{};
            Iterate_UnitInitAll(&units);
            while (auto* unit = Iterate_UnitNext(&units)) {
                if (unit->team != owner || unit->type.get() != rig_type) continue;
                ++rigs;
                const auto* order = unit->unknown_0x58;
                const auto kind = portmaster::load_word(order);
                std::printf("FGX1 AI rig=%d cycle=%u tile=(%d,%d) standing=%u lower=%u\n",
                            unit->id, cycle, unit->tile_x, unit->tile_y, kind,
                            portmaster::load_word(reinterpret_cast<const std::byte*>(unit) + 0x188));
                if (kind == 3)
                    std::printf("FGX1 AI rig=%d build_type=%u destination=(%u,%u) attempts=%u\n", unit->id,
                                portmaster::load_word(order + 12), portmaster::load_word(order + 16),
                                portmaster::load_word(order + 20), portmaster::load_word(order + 8));
            }
            ITERATOR buildings{};
            Iterate_BuildInit(&buildings, owner, 0);
            while (auto* building = Iterate_BuildNext(&buildings)) {
                if (building->category == 2 || building->category == 5) ++sites;
                if (building->category != 6 && building->category != 7) continue;
                std::printf("FGX1 AI building=%d type=%s category=%d cycle=%u remaining=%d cost=%d\n",
                            building->id, building->type->symbol, building->category, cycle,
                            building->action_remaining_ticks, building->pending_cost);
            }
            const auto* strategy = slot<StoredData<STRATEGY_MAP>>(0x005EB7E8U).get();
            const auto& construction = strategy->teams[owner]->construction;
            std::printf("FGX1 AI team=%d cycle=%u credits=%d rigs=%d sites=%d building=%d crew_list=%d pending=%d base=(%d,%d)\n",
                        owner, cycle, ScenarioTeamFields::get<ScenarioTeamFields::credits>(owner),
                        rigs, sites, AIBuild_AreFacilitiesUnderConstruction(owner), construction.lists[0].count,
                        construction.pending_credits, construction.base_x, construction.base_y);
            const auto* counts = slot<StoredData<int>[9]>(0x00732F90U)[owner].get();
            for (int type = 0; type < slot<int>(0x0071791CU); ++type) {
                const auto* definition = Build_GetType(type);
                const auto* prereq = definition->prerequisite_data;
                const auto id = static_cast<PrereqId>(prereq[4] | (unsigned(prereq[5]) << 8));
                if (!id) continue;
                const auto& site = construction.sites[type];
                if (counts[id] || site.searching)
                    std::printf("FGX1 AI team=%d facility=%s count=%d search=%d radius=%d timeout=%d\n",
                                owner, definition->symbol, counts[id], site.searching, site.radius, site.timeout);
            }
        }
    }

    void observe() {
        const unsigned cycle = timer_cycles();
        if (observe_live_ai) {
            if (cycle == ai_last_cycle || cycle < 30 || phase == Phase::complete) return;
            ai_last_cycle = cycle;
            const int viewer = slot<int>(0x0074D664U);
            if (!ai_first_cycle) {
                ai_first_cycle = cycle;
                if (seed_live_ai) seed_m01f_ai(viewer);
                first_id = next_id();
                ai_starting_units = snapshot_units();
                if (expansion_ai) report_fgx1_ai(viewer, cycle);
            }
            if (contest_live_ai && contested_building == -1 && (!expansion_ai || cycle >= 2'100))
                start_contested_skirmish(viewer);
            ++ai_observed_ticks;
            ITERATOR units{};
            Iterate_UnitInitAll(&units);
            while (auto* unit = Iterate_UnitNext(&units)) {
                if (ScenarioTeamFields::get<ScenarioTeamFields::type>(unit->team) != 2 ||
                    Team_GetRelation(viewer, unit->team) != 1) continue;
                if (!ai_moved && (unit->flags & 0x80U)) {
                    const auto previous = std::lower_bound(ai_starting_units.begin(), ai_starting_units.end(),
                        unit->id, [](const auto& state, int id) { return state.id < id; });
                    if (previous != ai_starting_units.end() && previous->id == unit->id &&
                        previous->team == unit->team &&
                        (previous->x != unit->tile_x || previous->y != unit->tile_y)) ai_moved = true;
                }
                if (unit->building_handle_2d0.pointer && unit->id >= first_id) ai_produced = true;
                const auto* raw = reinterpret_cast<const std::byte*>(unit);
                const auto standing = portmaster::load_word(unit->unknown_0x58);
                const auto motion = portmaster::load_word(raw + 0x188);
                const bool timed_wait = motion == 4 && portmaster::load_word(raw + 0x1E4) > cycle;
                if ((unit->flags & 0x80U) && !(unit->flags & 8U) && !timed_wait &&
                    (standing == 2 || (motion >= 1 && motion <= 3))) {
                    ++ai_movement_samples;
                    const auto previous_failures = ai_frozen_actors;
                    watch_ai_progress(ai_moving_actors, ai_frozen_actors, "moving actor", unit->id,
                                      unit->pixel_x, unit->pixel_y, cycle);
                    if (ai_frozen_actors != previous_failures)
                        std::printf("%s AI actor=%d team=%d type=%d standing=%u lower=%u deferred=%u "
                                    "destination=(%d,%d) path_ready=%u flags=%x interpolation=%u\n",
                                    mission_name(), unit->id, unit->team, unit->type->index, standing, motion,
                                    portmaster::load_word(raw + 0x18C), unit->path_target_x, unit->path_target_y,
                                    std::to_integer<unsigned>(raw[0x1E8]), unit->flags, unsigned(unit->interpolation));
                }
            }
            for (int owner = 0; owner < ScenarioTeamFields::count; ++owner) {
                if (ScenarioTeamFields::get<ScenarioTeamFields::type>(owner) != 2 ||
                    Team_GetRelation(viewer, owner) != 1) continue;
                ITERATOR buildings{};
                Iterate_BuildInit(&buildings, owner, 0);
                while (auto* building = Iterate_BuildNext(&buildings)) {
                    if (building->id >= first_id && building->category == 0) ai_built = true;
                    if (building->category == 6 && !Build_IsPaused(building) &&
                        ScenarioTeamFields::get<ScenarioTeamFields::credits>(owner) >= building->pending_cost) {
                        ++ai_bay_samples;
                        watch_ai_progress(ai_production_bays, ai_stalled_bays, "production bay", building->id,
                                          building->action_remaining_ticks, building->pending_cost, cycle);
                    }
                }
            }
            for (auto* shot = slot<StoredData<PROJECTILE>>(0x005D9628U).get(); shot; shot = shot->next.get()) {
                if (static_cast<unsigned>(shot->team) < ScenarioTeamFields::count &&
                    ScenarioTeamFields::get<ScenarioTeamFields::type>(shot->team) == 2 &&
                    Team_GetRelation(viewer, shot->team) == 1) ai_fired = true;
            }
            const auto elapsed = cycle - ai_first_cycle;
            const bool target_destroyed = !contest_live_ai ||
                (contested_building != -1 && !Build_ID2Pointer(contested_building));
            const bool exercised = ai_moved && ai_built && ai_produced && ai_fired && target_destroyed;
            const unsigned deadline = expansion_ai || instant_ai ? 4'000 : 2'000;
            if (elapsed >= 2'000 && (elapsed >= deadline || exercised)) {
                if (expansion_ai) report_fgx1_ai(viewer, cycle);
                std::printf("%s AI ticks=%u observed=%u moved=%d built=%d produced=%d fired=%d\n",
                            mission_name(), cycle - ai_first_cycle, ai_observed_ticks,
                            ai_moved, ai_built, ai_produced, ai_fired);
                require(ai_observed_ticks == cycle - ai_first_cycle + 1, "Live AI observer missed a simulation tick");
                std::printf("%s AI movement samples=%u production samples=%u frozen=%u stalled=%u\n",
                            mission_name(), ai_movement_samples, ai_bay_samples, ai_frozen_actors, ai_stalled_bays);
                require(ai_movement_samples && ai_bay_samples && !ai_frozen_actors && !ai_stalled_bays,
                        "Live AI did not keep movement and funded production progressing");
                require(target_destroyed, "Player attack did not retire the contested building");
                require(exercised,
                        "Live AI did not demonstrate movement, completed construction, production and a projectile");
                phase = Phase::complete;
                quit();
            }
            return;
        }
        if (cycle == last_cycle || cycle < 30 || phase == Phase::complete) return;
        last_cycle = cycle;
        if (production_series) {
            require(cycle < 6'500, "Production series exceeded its cycle budget");
            team = slot<int>(0x0074D664U);
            observe_production_series(cycle);
            return;
        }
        if (water_loop) {
            team = slot<int>(0x0074D664U);
            observe_water_loop(cycle);
            return;
        }
        if (phase_move) {
            team = slot<int>(0x0074D664U);
            observe_phase_move(cycle);
            return;
        }
        const bool remote_map = expansion_ai || instant_ai;
        require(cycle < (remote_map && hud_structure ? 5'400U : 1'200U), "Gameplay probe exceeded its cycle budget");
        auto* hq = Build_ID2Pointer(player_hq_id);
        require(hq != nullptr || remote_map || phase == Phase::pack || phase == Phase::unpack, "Stock HQ #152 missing");
        auto* target = Build_ID2Pointer(battle_target_id);
        switch (phase) {
        case Phase::queue: {
            team = slot<int>(0x0074D664U);
            if (remote_map && hud_structure) {
                ITERATOR units{};
                Iterate_UnitInit(&units, team, 0, 6);
                while (auto* rig = Iterate_UnitNext(&units)) {
                    if (!(rig->type->flags & 0x100U) || !(rig->flags & 0x80U)) continue;
                    produced_id = rig->id;
                    break;
                }
                require(produced_id != 0, "Stock opening does not have a construction rig");
                hud_bootstrap = 1;
                credits_before = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
                phase = Phase::hud_rig;
                break;
            }
            if (transport_round_trip) {
                auto* infantry = Units_SymToTypePtr(expansion_ai ? "FGXFreedomFighter" : "FGFreedomFighter");
                auto* transport = Units_SymToTypePtr(expansion_ai ? "FGXIFV" : "FGIFV");
                require(infantry && transport && infantry->map_level == transport->map_level,
                        "Missing compatible stock transport definitions");
                const auto clear = [&](UNIT_TYPE* type, int x, int y) {
                    return Map_ValidLocation(x, y) && !Build_TileIsBuilding(x, y) && Fog_Seen(x, y, team) &&
                        Units_GetTileEffects(type, x, y, nullptr, nullptr) &&
                        !Units_UnitAtMapLevel(type->map_level, x, y);
                };
                UNIT* carrier = nullptr;
                UNIT* passenger = nullptr;
                int anchor_x{}, anchor_y{};
                if (remote_map) {
                    ITERATOR units{};
                    Iterate_UnitInit(&units, team, 0, 6);
                    const auto* anchor = Iterate_UnitNext(&units);
                    require(anchor != nullptr, "Missing anchor for private transport staging");
                    anchor_x = anchor->tile_x;
                    anchor_y = anchor->tile_y - 9;
                } else {
                    require(hq != nullptr, "Stock HQ #152 missing");
                    anchor_x = hq->tile_x;
                    anchor_y = hq->tile_y;
                }
                for (int y = anchor_y + 5; y < anchor_y + 13 && !carrier; ++y) {
                    for (int x = anchor_x - 2; x < anchor_x + 8; ++x) {
                        if (!clear(transport, x, y) || !clear(infantry, x + 3, y) ||
                            !clear(infantry, x + 2, y) || !clear(infantry, x + 1, y)) continue;
                        carrier = Units_NewAt(transport, team, -1, x, y);
                        passenger = Units_NewAt(infantry, team, -1, x + 3, y);
                        break;
                    }
                }
                require(carrier && passenger && Units_HoldAvailable(carrier, passenger) &&
                        Units_Can_Reach_X_Y(passenger, carrier->tile_x, carrier->tile_y),
                        "Cannot place the stock passenger and transport on a shared route");
                carrier_id = carrier->id;
                passenger_id = passenger->id;
                Map_ScrollTo(carrier->pixel_x - 224, carrier->pixel_y - 224);
                click_map(passenger->pixel_x, passenger->pixel_y);
                phase = Phase::select_passenger;
                break;
            }
            require(hq && hq->team == team && hq->category == 0, "HQ #152 not available to player");
            if (repair_hq) {
                require(hq->type->repair_rate == 10 && hq->type->repair_cost == 8 && !hq->repairing &&
                        hq->hp == hq->type->hitpoints, "Stock HQ repair inputs do not match the fixture");
                credits_before = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
                Build_DoDamaged(hq, hq->hp - 10);
                require(hq->hp == hq->type->hitpoints - 10, "Stock damage did not lower the HQ's HP");
                Orders_QueueRepairBuilding(team, hq->id);
                phase = Phase::repair;
                break;
            }
            if (pack_round_trip) {
                require(hq->type->transport_unit && hq->hp == hq->type->hitpoints,
                        "Stock HQ cannot be packed at full health");
                structure_x = hq->tile_x;
                structure_y = hq->tile_y;
                structure_type = hq->type->index;
                crew_type = hq->type->transport_unit->index;
                packed_hp = hq->hp;
                ITERATOR units{};
                Iterate_UnitInitAll(&units);
                while (auto* unit = Iterate_UnitNext(&units)) first_id = std::max(first_id, unit->id + 1);
                Orders_QueuePackBuilding(team, hq->id);
                phase = Phase::pack;
                break;
            }
            if (power_cycle) {
                hq_prereq = static_cast<PrereqId>(hq->type->prerequisite_data[4] |
                    (unsigned(hq->type->prerequisite_data[5]) << 8));
                require(hq_prereq && hq->type->resources[2].required == 100 && !(hq->state_flags & 2U),
                        "Stock HQ power prerequisites do not match the fixture");
                hq_prereq_before = PREREQ_HowMany(hq_prereq, team);
                power_usage_before = ScenarioTeamFields::get<0xB0>(team);
                require(hq_prereq_before > 0 && power_usage_before >= 100, "Stock HQ is not enrolled in power accounting");
                Orders_QueuePowerToggle(team, hq->id);
                phase = Phase::power_down;
                break;
            }
            auto* type = Units_SymToTypePtr("FGConstructionCrew");
            require(type != nullptr, "Stock construction rig definition missing");
            crew_type = type->index;
            credits_before = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
            cost = 300; // Stock FGConstructionCrew SetCost(300 9).
            ITERATOR units{};
            Iterate_UnitInitAll(&units);
            first_id = 0;
            while (auto* unit = Iterate_UnitNext(&units)) first_id = std::max(first_id, unit->id + 1);
            Orders_QueueConstructUnit(team, crew_type, hq);
            production_start = cycle;
            phase = Phase::production;
            break;
        }
        case Phase::production: {
            if (hq->category == 6) {
                if (training_ticks && hq->action_remaining_ticks < training_ticks) ticked = true;
                training_ticks = hq->action_remaining_ticks;
                return;
            }
            if (!ticked) {
                require(cycle < production_start + 10, "HQ did not process real construction ticks");
                return;
            }
            const int credits = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
            require(credits == credits_before - cost, "HQ production did not debit the stock cost");
            ITERATOR units{};
            Iterate_UnitInit(&units, team, 0, 6);
            while (auto* unit = Iterate_UnitNext(&units)) {
                if (unit->id >= first_id && unit->type->index == crew_type) {
                    require((unit->flags & 0x80U) && Units_IdToUnitPtr(unit->id, team) == unit,
                            "Produced unit missing from TEAM/on-map state");
                    require(Units_UnitAtMapLevel(unit->map_level, unit->tile_x, unit->tile_y) == unit,
                            "Produced unit missing from Line occupancy");
                    ITERATOR spatial{};
                    Iterate_UnitInitMapGrid(&spatial, team, 0, 6, unit->tile_x - 1, unit->tile_y - 1,
                                            unit->tile_x + 1, unit->tile_y + 1);
                    while (auto* found = Iterate_UnitNextMapGrid(&spatial))
                        if (found == unit) produced_id = unit->id;
                    require(produced_id != 0, "Produced unit missing from Mapgrid");
                    std::printf("PASS production HQ=%d start=%u finish=%u credits=%d->%d unit=%d tile=(%d,%d) TEAM/Line/Mapgrid valid\n",
                                hq->id, production_start, cycle, credits_before, credits, produced_id, unit->tile_x, unit->tile_y);
                    break;
                }
            }
            require(produced_id != 0, "Completed HQ order did not create an on-map rig");
            if (factory_exit) {
                auto* rig = Units_IdToUnitPtr(produced_id, team);
                from_x = rig->tile_x;
                from_y = rig->tile_y;
                rally_start = cycle;
                std::printf("Factory exit: rig=%d spawn=(%d,%d) configured rally=(%d,%d) reachable=%d\n",
                            produced_id, from_x, from_y, hq->rally_x, hq->rally_y,
                            Units_Can_Reach_X_Y(rig, hq->rally_x, hq->rally_y));
                phase = Phase::rally;
                break;
            }
            if (hud_structure) {
                phase = Phase::hud_rig;
                break;
            }
            if (structure) {
                auto* rig = Units_IdToUnitPtr(produced_id, team);
                auto* type = Build_FindType("fu1_decoy");
                require(rig && type, "Missing construction fixture definitions");
                structure_type = type->index;
                structure_cost = type->cost;
                if (sell_structure) {
                    structure_prereq = static_cast<PrereqId>(type->prerequisite_data[4] |
                        (unsigned(type->prerequisite_data[5]) << 8));
                    require(structure_prereq != 0, "Stock decoy prerequisite ID is absent");
                    structure_prereq_before = PREREQ_HowMany(structure_prereq, team);
                }
                int staging_x{}, staging_y{};
                for (int y = 1; y < map_height() && !structure_x; ++y)
                    for (int x = 1; x < map_width() && !structure_x; ++x) {
                        if (!Fog_Seen(x, y, team) || !Build_CanUnitBuildHere(rig, type, x, y, nullptr)) continue;
                        for (int dy = 0; dy < 7 && !structure_x; ++dy)
                            for (int dx = 0; dx < 7; ++dx) {
                                const int tx = x + dx, ty = y + dy;
                                if (!Map_ValidLocation(tx, ty) ||
                                    !Build_IsInBuildingArea(type, x, y, tx, ty) ||
                                    !Units_GetTileEffects(rig->type, tx, ty, nullptr, nullptr) ||
                                    Units_UnitAtMapLevel(rig->map_level, tx, ty)) continue;
                                structure_x = x;
                                structure_y = y;
                                staging_x = tx;
                                staging_y = ty;
                                break;
                            }
                    }
                require(structure_x != 0, "No legal stock structure site in explored M01F terrain");
                // This route isolates construction from the separate factory-bay pathfinding limit.
                Units_RemoveFromMap(rig);
                Units_SetUnitPosition(rig, staging_x, staging_y);
                Units_AddToMap(rig);
                Orders_QueueConstructBuilding(team, produced_id, structure_type, structure_x, structure_y);
                phase = Phase::structure;
                break;
            }
            require(target && Team_GetRelation(team, target->team) == 1, "Authored enemy building missing");
            auto* type = Units_SymToTypePtr("FGFreedomFighter");
            require(type != nullptr, "Stock combat definition missing");
            UNIT* fighter = nullptr;
            for (int dx : {-3, 3, -4, 4}) {
                const int x = target->tile_x + dx, y = target->tile_y + 2;
                if (Map_ValidLocation(x, y) && Units_GetTileEffects(type, x, y, nullptr, nullptr) &&
                    !Units_UnitAtMapLevel(type->map_level, x, y)) {
                    fighter = Units_NewAt(type, team, -1, x, y);
                    break;
                }
            }
            require(fighter != nullptr, "Cannot place diagnostic stock Freedom Fighter near authored target");
            fighter_id = fighter->id;
            if (round_trip) {
                start_move(fighter);
                phase = Phase::move;
                break;
            }
            target_hp = target->hp;
            Map_ScrollTo(target->tile_x * 24 - 224, target->tile_y * 24 - 224);
            for (int y = target->tile_y; y < target->tile_y + 5 && !target_x; ++y)
                for (int x = target->tile_x; x < target->tile_x + 5; ++x)
                    if (IGI_GetBuildingAtMapXY(x * 24, y * 24) == target) {
                        target_x = x * 24;
                        target_y = y * 24;
                        break;
                    }
            require(target_x != 0, "Enemy building is not eligible for a real HUD hit test");
            require(IGI_GetUnitAtMapXY(fighter->pixel_x, fighter->pixel_y) == fighter, "Fighter failed HUD hit test");
            click_map(fighter->pixel_x, fighter->pixel_y);
            phase = Phase::select;
            break;
        }
        case Phase::rally: {
            const auto* rig = Units_IdToUnitPtr(produced_id, team);
            require(rig != nullptr, "Produced rig disappeared while leaving the factory");
            if (!Build_IsInBuildingArea(hq->type, hq->tile_x, hq->tile_y, rig->tile_x, rig->tile_y) &&
                (rig->tile_x != from_x || rig->tile_y != from_y)) {
                std::printf("PASS factory exit: rig=%d moved (%d,%d)->(%d,%d) without an injected order at cycle %u\n",
                            produced_id, from_x, from_y, rig->tile_x, rig->tile_y, cycle);
                phase = Phase::complete;
                quit();
            } else require(cycle - rally_start < 200, "Produced rig did not leave its factory bay");
            break;
        }
        case Phase::structure: {
            if (hud_structure) {
                if (auto* rig = Units_IdToUnitPtr(produced_id, team)) {
                    if (portmaster::load_word(rig->unknown_0x58) == 3) saw_action = true;
                    if (rig->tile_x != from_x || rig->tile_y != from_y) builder_moved = true;
                }
            }
            ITERATOR buildings{};
            Iterate_BuildInit(&buildings, team, 0);
            while (auto* building = Iterate_BuildNext(&buildings)) {
                if (building->type->index != structure_type || building->tile_x != structure_x ||
                    building->tile_y != structure_y) continue;
                if (building->category == 2) {
                    structure_id = building->id;
                    if (hud_structure && !hud_bootstrap) {
                        require(building->builder && building->builder->id == produced_id,
                                "Stock HUD site does not own the original builder");
                        if (training_ticks && building->action_remaining_ticks < training_ticks) ticked = true;
                        training_ticks = building->action_remaining_ticks;
                    }
                    if (battle_round_trip && !hud_bootstrap) {
                        if (!fighter_id) {
                            if (remote_map) {
                                for (int owner = 0; owner < ScenarioTeamFields::count && !target; ++owner) {
                                    if (!AI_IsEnabled(owner) || Team_GetRelation(team, owner) != 1) continue;
                                    ITERATOR enemies{};
                                    Iterate_BuildInit(&enemies, owner, 0);
                                    while (auto* enemy = Iterate_BuildNext(&enemies)) {
                                        if (enemy->category != 0) continue;
                                        target = enemy;
                                        battle_target_id = enemy->id;
                                        break;
                                    }
                                }
                            }
                            start_battle_fixture(target);
                        }
                        else if (!battle_loaded) {
                            battle_snapshot(building, target, cycle);
                            return; // A successful load invalidates the borrowed world pointers.
                        } else {
                            const auto* mover = Units_IdToUnitPtr(battle_mover, team);
                            require(mover != nullptr, "Moving actor was lost after battle reload");
                            battle_construction_resumed |= building->action_remaining_ticks < restored_ticks;
                            battle_movement_resumed |= mover->pixel_x != restored_x || mover->pixel_y != restored_y;
                            battle_target_lowest_hp = std::min(battle_target_lowest_hp, target ? target->hp : 0);
                            battle_combat_resumed |= battle_target_lowest_hp < battle_target_hp;
                        }
                    }
                }
                if (building->category == 0) {
                    if (battle_round_trip && !hud_bootstrap && battle_loaded) {
                        const auto* mover = Units_IdToUnitPtr(battle_mover, team);
                        require(mover != nullptr, "Moving actor was lost after battle reload");
                        battle_movement_resumed |= mover->pixel_x != restored_x || mover->pixel_y != restored_y;
                        battle_target_lowest_hp = std::min(battle_target_lowest_hp, target ? target->hp : 0);
                        battle_combat_resumed |= battle_target_lowest_hp < battle_target_hp;
                        if (!battle_movement_resumed || !battle_combat_resumed ||
                            mover->tile_x != move_x || mover->tile_y != move_y) break;
                    }
                    if (remote_map)
                        std::printf("%s HUD completion id=%d expected_id=%d hp=%d/%d credits=%d expected=%d type=%s\n",
                                    mission_name(), building->id, structure_id, building->hp, building->type->hitpoints,
                                    ScenarioTeamFields::get<ScenarioTeamFields::credits>(team),
                                    credits_before - cost - structure_cost, building->type->symbol);
                    const bool stock_health = remote_map ? building->hp > 0 && building->hp <= building->type->hitpoints :
                        building->hp == building->type->hitpoints;
                    require(structure_id == building->id && stock_health && !building->pending_hp && !building->pending_cost &&
                            ScenarioTeamFields::get<ScenarioTeamFields::credits>(team) == credits_before - cost - structure_cost,
                            "Structure completion did not match stock cost, HP and identity");
                    std::printf("PASS structure construction id=%d tile=(%d,%d) finish=%u\n",
                                structure_id, structure_x, structure_y, cycle);
                    if (hud_structure && hud_bootstrap) {
                        require(saw_action && builder_moved && !Units_IdToUnitPtr(produced_id, team),
                                "Bootstrapping building did not consume its construction rig");
                        if (hud_bootstrap == 1) player_hq_id = building->id;
                        hq = Build_ID2Pointer(player_hq_id);
                        require(hq != nullptr, "Bootstrapped HQ is missing");
                        ++hud_bootstrap;
                        ITERATOR units{};
                        Iterate_UnitInit(&units, team, 0, 6);
                        UNIT* spare{};
                        while (auto* unit = Iterate_UnitNext(&units)) {
                            if (unit->id != produced_id && (unit->type->flags & 0x100U)) {
                                spare = unit;
                                break;
                            }
                        }
                        credits_before = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
                        saw_action = builder_moved = ticked = false;
                        last_build_scroll = -1;
                        decoy_rows = false;
                        if (spare) crew_type = spare->type->index;
                        if (hud_bootstrap == 4) {
                            const auto* upgrade = hq->type->upgrade.get();
                            require(upgrade != nullptr && Build_CanUpgrade(hq) == 0, "Stock HQ upgrade prerequisites did not enroll");
                            upgraded_hq_type = upgrade->index;
                            Orders_QueueUpgradeBuilding(team, hq->id);
                            hud_bootstrap = 0;
                            phase = Phase::hud_hq_upgrade;
                        } else {
                            require(spare != nullptr, "No spare stock rig for base prerequisites");
                            produced_id = spare->id;
                            phase = Phase::hud_rig;
                        }
                        break;
                    }
                    if (hud_structure) {
                        auto* rig = Units_IdToUnitPtr(produced_id, team);
                        std::printf("%s HUD construction evidence: ordered=%d moved=%d ticked=%d builder_attached=%d "
                                    "rig_live=%d prereq=%d->%d power=%d->%d expected_delta=%d\n",
                                    mission_name(), saw_action, builder_moved, ticked, bool(building->builder), rig != nullptr,
                                    structure_prereq_before, PREREQ_HowMany(structure_prereq, team),
                                    power_usage_before, ScenarioTeamFields::get<0xB0>(team), building->type->resources[2].required);
                        require(saw_action && builder_moved && ticked && !building->builder && rig &&
                                (rig->flags & 0x80U) &&
                                Units_UnitAtMapLevel(rig->map_level, rig->tile_x, rig->tile_y) == rig &&
                                PREREQ_HowMany(structure_prereq, team) == structure_prereq_before + 1 &&
                                ScenarioTeamFields::get<0xB0>(team) == power_usage_before + building->type->resources[2].required,
                                "HUD construction did not move, release, or update prerequisite/power state");
                        std::printf("PASS %s HUD builder=%d released, prerequisite=%u power=%d->%d\n",
                                    mission_name(), produced_id, static_cast<unsigned>(structure_prereq),
                                    power_usage_before, ScenarioTeamFields::get<0xB0>(team));
                    }
                    if (battle_round_trip) {
                        auto* mover = Units_IdToUnitPtr(battle_mover, team);
                        require(battle_loaded && battle_construction_resumed && battle_movement_resumed &&
                                battle_combat_resumed && mover && mover->tile_x == move_x && mover->tile_y == move_y,
                                "Construction, movement and projectile damage did not all resume after battle reload");
                        std::printf("PASS battle continuation cycle=%u site=%d mover=(%d,%d) target_hp=%d min=%d\n",
                                    cycle, structure_id, move_x, move_y, battle_target_hp, battle_target_lowest_hp);
                    }
                    if (sell_structure) {
                        auto* rig = Units_IdToUnitPtr(produced_id, team);
                        require(!building->builder && rig && (rig->flags & 0x80U) &&
                                Units_UnitAtMapLevel(rig->map_level, rig->tile_x, rig->tile_y) == rig &&
                                PREREQ_HowMany(structure_prereq, team) == structure_prereq_before + 1,
                                "Stock decoy construction did not release its builder and enroll its prerequisite");
                        sale_credits = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
                        Orders_QueueSellBuilding(team, structure_id);
                        phase = Phase::sell;
                        break;
                    }
                    phase = Phase::complete;
                    quit();
                }
                break;
            }
            break;
        }
        case Phase::sell: {
            if (const auto* building = Build_ID2Pointer(structure_id)) {
                if (building->category == 3) selling = true;
                break;
            }
            require(selling && PREREQ_HowMany(structure_prereq, team) == structure_prereq_before &&
                    ScenarioTeamFields::get<ScenarioTeamFields::credits>(team) == sale_credits + 75 &&
                    Units_IdToUnitPtr(produced_id, team),
                    "Stock decoy sale did not preserve the released builder, refund 75 credits and retire its prerequisite");
            std::printf("PASS sale id=%d refund=75 builder=%d prerequisite=%u cycle=%u\n",
                        structure_id, produced_id, static_cast<unsigned>(structure_prereq), cycle);
            phase = Phase::complete;
            quit();
            break;
        }
        case Phase::power_down:
            if (hq->category == 11) saw_action = true;
            if (hq->category == 9) {
                require(saw_action && (hq->state_flags & 2U) && !Build_EfficiencyPercentage(hq) &&
                        PREREQ_HowMany(hq_prereq, team) == hq_prereq_before - 1 &&
                        ScenarioTeamFields::get<0xB0>(team) == power_usage_before - 100,
                        "Power-down did not disable HQ efficiency, prerequisite and demand");
                std::printf("PASS power down HQ=%d demand=%d->%d cycle=%u\n",
                            hq->id, power_usage_before, power_usage_before - 100, cycle);
                Orders_QueuePowerToggle(team, hq->id);
                saw_action = false;
                phase = Phase::power_up;
            }
            break;
        case Phase::repair:
            if (hq->repairing) saw_action = true;
            if (saw_action && !hq->repairing) {
                require(hq->hp == hq->type->hitpoints &&
                        ScenarioTeamFields::get<ScenarioTeamFields::credits>(team) == credits_before - 8 &&
                        !hq->indicator_overlay, "Repair did not restore HP, debit 8 credits and remove its indicator");
                std::printf("PASS repair HQ=%d HP=%d credits=%d->%d cycle=%u\n",
                            hq->id, hq->hp, credits_before, credits_before - 8, cycle);
                phase = Phase::complete;
                quit();
            }
            break;
        case Phase::power_up:
            if (hq->category == 10) saw_action = true;
            if (hq->category == 0) {
                require(saw_action && !(hq->state_flags & 2U) &&
                        PREREQ_HowMany(hq_prereq, team) == hq_prereq_before &&
                        ScenarioTeamFields::get<0xB0>(team) == power_usage_before,
                        "Power-up did not restore HQ availability, prerequisite and demand");
                std::printf("PASS power up HQ=%d demand=%d cycle=%u\n", hq->id, power_usage_before, cycle);
                phase = Phase::complete;
                quit();
            }
            break;
        case Phase::pack: {
            if (hq) {
                if (hq->category == 4) saw_action = true;
                break;
            }
            require(saw_action, "Stock HQ vanished without entering packing");
            ITERATOR units{};
            Iterate_UnitInit(&units, team, 0, 6);
            UNIT* mover = nullptr;
            while (auto* unit = Iterate_UnitNext(&units)) {
                if (unit->id >= first_id && unit->type->index == crew_type) {
                    mover = unit;
                    break;
                }
            }
            require(mover && mover->hp == mover->type->max_hp && (mover->flags & 0x80U),
                    "Packing did not publish an on-map base mover at full health");
            require(Build_CanUnitBuildHere(mover, Build_GetType(structure_type), structure_x, structure_y, nullptr),
                    "The stock base mover cannot unpack at the vacated site");
            mover_id = mover->id;
            Orders_QueueUnpackBuilding(team, mover_id, structure_x, structure_y);
            std::printf("PASS pack HQ=152 mover=%d cycle=%u\n", mover_id, cycle);
            phase = Phase::unpack;
            break;
        }
        case Phase::unpack: {
            ITERATOR buildings{};
            Iterate_BuildInit(&buildings, team, 0);
            while (auto* building = Iterate_BuildNext(&buildings)) {
                if (building->type->index != structure_type || building->tile_x != structure_x ||
                    building->tile_y != structure_y) continue;
                if (building->category == 5) structure_id = building->id;
                if (building->category == 0) {
                    require(structure_id == building->id && building->hp == packed_hp &&
                            !Units_IdToUnitPtr(mover_id, team),
                            "HQ did not finish unpacking with stock health and retired mover");
                    std::printf("PASS unpack HQ=%d mover=%d HP=%d cycle=%u\n",
                                structure_id, mover_id, packed_hp, cycle);
                    phase = Phase::complete;
                    quit();
                }
                break;
            }
            break;
        }
        case Phase::hud_rig: {
            auto* rig = Units_IdToUnitPtr(produced_id, team);
            require(rig != nullptr, "Produced rig disappeared before HUD construction");
            if (portmaster::load_word(reinterpret_cast<const std::byte*>(rig) + 0x188) ||
                portmaster::load_word(rig->unknown_0x58)) break;
            from_x = rig->tile_x;
            from_y = rig->tile_y;
            Map_ScrollTo(rig->pixel_x - 224, rig->pixel_y - 224);
            click_map(rig->pixel_x, rig->pixel_y);
            phase = Phase::hud_build_row;
            break;
        }
        case Phase::hud_build_row: {
            auto* rig = Units_IdToUnitPtr(produced_id, team);
            require(rig && slot<StoredData<UNIT>>(0x00743D80U).get() == rig, "HUD did not select the produced rig");
            require(slot<int>(0x00747144U) == 1, "Selecting the rig did not open the stock building list");
            auto* list = slot<StoredData<SList>>(0x00747150U).get();
            require(list && list->column_width > 0 && list->row_height > 0, "Stock building list has no layout");
            const auto nibble = [](unsigned value) { return static_cast<int>((value & 15U) ^ 8U) - 8; };
            const auto* raw = reinterpret_cast<const std::byte*>(rig->type.get());
            const auto maker = static_cast<PrereqId>(std::to_integer<unsigned>(raw[0xFA2]) |
                                                   std::to_integer<unsigned>(raw[0xFA3]) << 8);
            const auto funds = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
            std::vector<int> tried;
            for (int sy = list->top + 1; sy <= list->bottom; sy += std::max(1, list->row_height / 2)) {
                for (int sx = list->left + 1; sx <= list->right; sx += std::max(1, list->column_width / 2)) {
                    void* data{};
                    if (SList_PeekAtXY(list, sx, sy, nullptr, &data, nullptr) == -1 || !data) continue;
                    const auto* type = static_cast<const BUILDING_TYPE*>(data);
                    if (std::find(tried.begin(), tried.end(), type->index) != tried.end()) continue;
                    tried.push_back(type->index);
                    const auto* prereq = type->prerequisite_data;
                    const auto id = static_cast<PrereqId>(prereq[4] | (unsigned(prereq[5]) << 8));
                    const std::string_view symbol = type->symbol;
                    const bool eligible = hud_bootstrap == 1 ? symbol == "ih1" || symbol == "fh1" :
                        hud_bootstrap == 2 ? symbol == "iu1" || symbol == "fu1" :
                        hud_bootstrap == 3 ? symbol == "ic1" || symbol == "fc1" : (type->flags & 0x1000U) != 0;
                    if (!eligible || type->cost > funds ||
                        !PREREQ_CanMake(id, team) || !PREREQ_CanThisMakeThat(maker, id, team))
                        continue;
                    for (int y = std::max(1, slot<int>(0x005D3DF4U) / 24); y < std::min(map_height(), from_y + 20); ++y) {
                        for (int x = std::max(1, slot<int>(0x005D3DF0U) / 24); x < std::min(map_width(), from_x + 20); ++x) {
                            if (Build_IsInBuildingArea(type, x, y, from_x, from_y) ||
                                !Build_CanUnitBuildHere(rig, type, x, y, nullptr)) continue;
                            const int px = (x + nibble(type->placement >> 16) / 2 - 1) * 24;
                            const int py = (y + nibble(type->placement >> 20) / 2 - 1) * 24;
                            const int screen_x = px - slot<int>(0x005D3DF0U), screen_y = py - slot<int>(0x005D3DF4U) + 32;
                            if (screen_x < 0 || screen_x > 447 || screen_y < 32 || screen_y > 479) continue;
                            int approach_x{}, approach_y{};
                            if (!Build_CalcBuildingPos(type, x, y, rig, from_x, from_y, (type->flags >> 13) & 1U,
                                                       -1, &approach_x, &approach_y) ||
                                !Units_Can_Reach_X_Y(rig, approach_x, approach_y)) continue;
                            structure_x = x;
                            structure_y = y;
                            target_x = px;
                            target_y = py;
                            structure_type = type->index;
                            structure_cost = type->cost;
                            structure_prereq = id;
                            structure_prereq_before = PREREQ_HowMany(id, team);
                            power_usage_before = ScenarioTeamFields::get<0xB0>(team);
                            click(sx, sy);
                            phase = Phase::hud_build_site;
                            return;
                        }
                    }
                }
            }
            std::printf("%s HUD building page scroll=%d rows=%zu\n", mission_name(), list->scroll_y, tried.size());
            if (list->scroll_y == last_build_scroll && !decoy_rows) {
                decoy_rows = true;
                last_build_scroll = -1;
                const auto& zone = igi_zones()[0x2A];
                click((zone.left + zone.right) / 2, (zone.top + zone.bottom) / 2);
                break;
            }
            require(list->scroll_y != last_build_scroll, "No builder-releasing stock row with a reachable HUD placement site");
            last_build_scroll = list->scroll_y;
            click(484, 329);
            break;
        }
        case Phase::hud_build_site:
            require(slot<int>(0x00743CE4U) == 9 && slot<std::uint16_t>(0x00747148U) == structure_type,
                    "HUD build row did not enter stock placement mode");
            click_map(target_x, target_y);
            ticked = false;
            training_ticks = 0;
            phase = Phase::structure;
            break;
        case Phase::hud_hq_upgrade:
            require(hq != nullptr, "HQ disappeared during stock upgrade");
            if (hq->type->index == upgraded_hq_type && hq->category == 0) {
                credits_before = ScenarioTeamFields::get<ScenarioTeamFields::credits>(team);
                std::printf("PASS %s HQ upgrade id=%d type=%s cycle=%u\n", mission_name(), hq->id, hq->type->symbol, cycle);
                auto* type = Units_SymToTypePtr(ScenarioTeamFields::get<ScenarioTeamFields::side>(team) == 1 ?
                                               "IMPConstructionCrew" : "FGConstructionCrew");
                require(type != nullptr, "Stock faction has no production rig");
                crew_type = type->index;
                const auto* raw = reinterpret_cast<const std::byte*>(type);
                cost = std::to_integer<unsigned>(raw[0x1A8]) | (std::to_integer<unsigned>(raw[0x1A9]) << 8);
                first_id = next_id();
                training_ticks = 0;
                Orders_QueueConstructUnit(team, crew_type, hq);
                production_start = cycle;
                phase = Phase::production;
            }
            break;
        case Phase::move: {
            const auto* fighter = Units_IdToUnitPtr(fighter_id, team);
            require(fighter != nullptr, "Movement fixture actor was lost");
            if (fighter->tile_x != move_x || fighter->tile_y != move_y ||
                fighter->pixel_x != move_x * 24 || fighter->pixel_y != move_y * 24) break;
            save_and_reload(cycle);
            phase = Phase::post_load;
            break;
        }
        case Phase::post_load:
            if (cycle - loaded_cycle >= 55) {
                require(Units_IdToUnitPtr(produced_id, team) && Units_IdToUnitPtr(fighter_id, team),
                        "A verified actor was lost during post-load ticks");
                std::printf("PASS post-load simulation ticks=%u\n", cycle - loaded_cycle);
                phase = Phase::complete;
                quit();
            }
            break;
        case Phase::select: {
            const auto* selected = slot<StoredData<UNIT>>(0x00743D80U).get();
            require(selected && selected->id == fighter_id, "SDL click did not select the combat unit");
            require(target && target->hp == target_hp, "Target was damaged before the attack click");
            click_map(target_x, target_y);
            shot_cycle = cycle;
            phase = Phase::aim;
            break;
        }
        case Phase::aim: case Phase::impact: {
            for (auto* shot = slot<StoredData<PROJECTILE>>(0x005D9628U).get(); shot; shot = shot->next.get()) {
                if (shot->owner.id == fighter_id) {
                    projectile_id = shot->id;
                    phase = Phase::impact;
                    break;
                }
            }
            require(cycle < shot_cycle + 350, "HUD attack did not yield projectile impact");
            if (projectile_id && (!target || target->hp < target_hp)) {
                std::printf("PASS combat fighter=%d target=%d click=%u impact=%u projectile=%d HP=%d->%d\n",
                            fighter_id, target_id, shot_cycle, cycle, projectile_id, target_hp, target ? target->hp : 0);
                phase = Phase::complete;
                quit();
            }
            break;
        }
        case Phase::select_passenger: {
            const auto* selected = slot<StoredData<UNIT>>(0x00743D80U).get();
            const auto* carrier = Units_IdToUnitPtr(carrier_id, team);
            require(selected && selected->id == passenger_id && carrier, "HUD did not select the transport passenger");
            click_map(carrier->pixel_x, carrier->pixel_y);
            carrier_click_time = SDL_GetTicks();
            phase = Phase::board;
            break;
        }
        case Phase::board: {
            auto* carrier = Units_IdToUnitPtr(carrier_id, team);
            require(carrier != nullptr, "Transport disappeared while boarding");
            if (const auto* passenger = Units_IdToUnitPtr(passenger_id, team)) {
                if (portmaster::load_word(passenger->unknown_0x58) == 10) saw_action = true;
                break;
            }
            require(saw_action && Units_HoldHowMany(carrier) == 1 && Units_IdToUnitPtrOffMap(passenger_id, team),
                    "HUD boarding did not publish order 10 and transfer passenger ownership");
            if (SDL_GetTicks() - carrier_click_time <= slot<std::uint32_t>(0x0070C008U)) break;
            click_map(carrier->pixel_x, carrier->pixel_y);
            carrier_click_time = SDL_GetTicks();
            phase = Phase::select_carrier;
            break;
        }
        case Phase::select_carrier: {
            const auto* selected = slot<StoredData<UNIT>>(0x00743D80U).get();
            require(selected && selected->id == carrier_id, "HUD did not select the loaded carrier");
            phase = Phase::unload_click;
            break;
        }
        case Phase::unload_click: {
            if (SDL_GetTicks() - carrier_click_time <= slot<std::uint32_t>(0x0070C008U)) break;
            const auto* selected = slot<StoredData<UNIT>>(0x00743D80U).get();
            require(selected && selected->id == carrier_id, "Loaded carrier selection was lost");
            click_map(selected->pixel_x, selected->pixel_y);
            phase = Phase::unload;
            break;
        }
        case Phase::unload:
            if (auto* passenger = Units_IdToUnitPtr(passenger_id, team)) {
                auto* carrier = Units_IdToUnitPtr(carrier_id, team);
                require(carrier && !Units_HoldHowMany(carrier) && !Units_IdToUnitPtrOffMap(passenger_id, team) &&
                        Units_UnitAtMapLevel(passenger->map_level, passenger->tile_x, passenger->tile_y) == passenger,
                        "HUD unloading did not restore the passenger to the world");
                std::printf("PASS HUD transport carrier=%d passenger=%d boarded with order 10 and unloaded at cycle %u\n",
                            carrier_id, passenger_id, cycle);
                phase = Phase::complete;
                quit();
            }
            break;
        case Phase::complete: break;
        }
    }
};
}

int main(int argc, char** argv) try {
    const std::string_view mode = argc == 3 ? argv[2] : "";
    require(argc == 2 || mode == "--round-trip" || mode == "--structure" || mode == "--factory-exit" ||
            mode == "--sell-structure" || mode == "--power-cycle" || mode == "--pack-round-trip" ||
            mode == "--repair-hq" || mode == "--live-ai" || mode == "--live-ai-seeded" || mode == "--transport" ||
             mode == "--fgx1-live-ai" || mode == "--2bah-live-ai" || mode == "--hud-structure-tech40" ||
             mode == "--battle-round-trip" || mode == "--fgx1-live-ai-contested" || mode == "--2bah-live-ai-contested" ||
             mode == "--fgx1-hud-structure" || mode == "--2bah-hud-structure" ||
             mode == "--fgx1-battle-round-trip" || mode == "--2bah-battle-round-trip" ||
             mode == "--production-series" || mode == "--fgx1-production-series" || mode == "--2bah-production-series" ||
             mode == "--water-loop" || mode == "--fgx1-water-loop" || mode == "--2bah-water-loop" ||
             mode == "--phase-move" || mode == "--fgx1-phase-move" || mode == "--2bah-phase-move" ||
             mode == "--fgx1-transport" || mode == "--2bah-transport" ||
             mode == "--factory-actions" || mode == "--fgx1-factory-actions" || mode == "--2bah-factory-actions",
            "Usage: native-m01f-gameplay-probe <private gamedata> "
            "[--round-trip|--structure|--factory-exit|--sell-structure|--power-cycle|--pack-round-trip|"
             "--repair-hq|--live-ai|--live-ai-seeded|--transport|--fgx1-live-ai|--2bah-live-ai|"
             "--hud-structure-tech40|--battle-round-trip|--fgx1-live-ai-contested|--2bah-live-ai-contested|"
             "--fgx1-hud-structure|--2bah-hud-structure|--fgx1-battle-round-trip|--2bah-battle-round-trip|"
             "--production-series|--fgx1-production-series|--2bah-production-series|"
             "--water-loop|--fgx1-water-loop|--2bah-water-loop|--phase-move|--fgx1-phase-move|--2bah-phase-move|"
             "--fgx1-transport|--2bah-transport|--factory-actions|--fgx1-factory-actions|--2bah-factory-actions]");
    expansion_ai = mode.starts_with("--fgx1-");
    instant_ai = mode.starts_with("--2bah-");
    if (mode == "--hud-structure-tech40" || mode == "--battle-round-trip") construction_tech_override = 40;
    if (mode == "--production-series") construction_tech_override = 50;
    portmaster::EnginePlatform platform(argv[1]);
    portmaster::ShellSession shell;
    shell.open(shell_frame);
    require(SDL_InitSubSystem(SDL_INIT_TIMER) == 0, SDL_GetError());
    struct TimerScope {
        ~TimerScope() {
            if (skip_timer) SDL_RemoveTimer(skip_timer);
            SDL_QuitSubSystem(SDL_INIT_TIMER);
        }
    } timer;
    Gameplay state;
    state.round_trip = mode == "--round-trip";
    state.sell_structure = mode == "--sell-structure";
    state.power_cycle = mode == "--power-cycle";
    state.pack_round_trip = mode == "--pack-round-trip";
    state.repair_hq = mode == "--repair-hq";
    state.battle_round_trip = mode.ends_with("-battle-round-trip");
    state.hud_structure = construction_tech_override != 0 || mode.ends_with("-hud-structure") || state.battle_round_trip;
    state.transport_round_trip = mode.ends_with("-transport");
    state.seed_live_ai = mode == "--live-ai-seeded";
    state.contest_live_ai = mode == "--fgx1-live-ai-contested" || mode == "--2bah-live-ai-contested";
    state.observe_live_ai = mode == "--live-ai" || state.seed_live_ai || state.contest_live_ai ||
        mode == "--fgx1-live-ai" || mode == "--2bah-live-ai";
    state.structure = mode == "--structure" || state.sell_structure;
    state.factory_exit = mode == "--factory-exit";
    state.factory_actions = mode.ends_with("-factory-actions");
    state.production_series = mode.ends_with("-production-series") || state.factory_actions;
    state.water_loop = mode.ends_with("-water-loop");
    state.phase_move = mode.ends_with("-phase-move");
    struct ObserverScope {
        ~ObserverScope() { Video_SetPresentObserver(nullptr, nullptr); }
    } observer;
    Video_SetPresentObserver(+[](const std::uint32_t*, int, int, void* context) noexcept {
        auto& gameplay = *static_cast<Gameplay*>(context);
        if (gameplay.failure) return;
        try {
            const bool ready = !instant_ai || instant_ready();
            if (ready && !gameplay.observe_live_ai && !gameplay.production_series && !gameplay.water_loop && !gameplay.phase_move &&
                slot<int>(0x0074E60CU) == 3 && Map_ReadyToDraw())
                gameplay.observe();
        } catch (...) {
            gameplay.failure = std::current_exception();
            SDL_Event event{};
            event.type = SDL_QUIT;
            SDL_PushEvent(&event);
        }
    }, &state);
    shellNextMainMenu();
    const auto observe_tick = +[](void* context) { static_cast<Gameplay*>(context)->observe(); };
    const int result = shell.run_frontend(state.observe_live_ai || state.production_series || state.water_loop || state.phase_move ?
                                          observe_tick : nullptr, &state);
    if (state.failure) std::rethrow_exception(state.failure);
    require(result == 6 && state.phase == Gameplay::Phase::complete, "Gameplay or clean shutdown not verified");
    std::printf("PASS clean %s shutdown at cycle %u\n", mission_name(), static_cast<unsigned>(timer_cycles()));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "M01F gameplay: %s\n", error.what());
    return 1;
}
