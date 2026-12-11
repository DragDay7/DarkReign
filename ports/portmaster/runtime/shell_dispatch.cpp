#include "shell_session.h"

#include "engine_platform.h"
#include "ai/ai.h"
#include "render/anim.h"
#include "sim/ap.h"
#include "render/backbuf.h"
#include "render/blip.h"
#include "render/bmp.h"
#include "sim/build.h"
#include "sim/building_type_records.h"
#include "sim/building_actor_record.h"
#include "audio/codemsg.h"
#include "sim/damage.h"
#include "render/display.h"
#include "render/effects.h"
#include "sim/endcond.h"
#include "core/engine_math_state.h"
#include "render/expl.h"
#include "audio/gamemsg.h"
#include "render/graph.h"
#include "core/id.h"
#include "ui/igidisp.h"
#include "ui/igievnt.h"
#include "ui/igiinit.h"
#include "ui/igizone.h"
#include "world/map.h"
#include "sim/mp_teams.h"
#include "sim/orders.h"
#include "render/ovl.h"
#include "render/palstuff.h"
#include "sim/parts.h"
#include "world/path.h"
#include "world/pathsrch.h"
#include "sim/prereq.h"
#include "render/phaseeff.h"
#include "core/random.h"
#include "world/region.h"
#include "world/seemap.h"
#include "save/save.h"
#include "platform/mouse.h"
#include "core/mlstring.h"
#include "sim/scenario_team_fields.h"
#include "menus/mm_instant_entry.h"
#include "ui/shell.h"
#include "render/sortdisp.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "render/swave.h"
#include "audio/syncstr.h"
#include "tactics_setup.h"
#include "sim/team.h"
#include "io/tftact.h"
#include "io/tfendcnd.h"
#include "io/tfscen.h"
#include "world/tile.h"
#include "core/timer.h"
#include "render/trail.h"
#include "sim/unitinit.h"
#include "sim/unit_actor_record.h"
#include "sim/unitact.h"
#include "sim/unitmisc.h"
#include "sim/unitproc.h"
#include "render/vortex.h"
#include "sim/weapon.h"

#include <cstdio>
#include <algorithm>
#include <bit>
#include <cstring>
#include <exception>
#include <vector>

namespace dk::portmaster {
namespace {
using Stage = void (*)();

struct SaveBodyError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

template<class T> T& slot(LegacyWord address) {
    return *EnginePlatform::current().memory().get(LegacyRef<T>{address});
}
const char* string_at(LegacyWord address) { return reinterpret_cast<const char*>(va_to_addr(address)); }

Stage mission_service(LegacyWord address, const char* name) {
    const auto service = EnginePlatform::current().find_function<Stage>(address);
    if (!service) throw std::logic_error(std::string("Campaign launch: missing native ") + name);
    return service;
}

template<class Fn>
Fn mission_callback(LegacyWord address, const char* name) {
    const auto service = EnginePlatform::current().find_function<Fn>(address);
    if (!service) throw std::logic_error(std::string("Campaign launch: missing native ") + name);
    return service;
}

void close_common(const std::vector<Stage>& cleanup) {
    const bool have_waves = std::find(cleanup.begin(), cleanup.end(), Swaves_Shutdown) != cleanup.end();
    const bool have_weapons = std::find(cleanup.begin(), cleanup.end(), Weapon_Close) != cleanup.end();
    for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) {
        // Stock closes waves first: each wave unlinks and recycles its projectile.
        if (*it == Swaves_Shutdown && have_weapons) continue;
        if (*it == Weapon_Close && have_waves) Swaves_Shutdown();
        (*it)();
    }
    slot<std::uint8_t>(0x0074F164U) = 0;
}

void log_cleanup_failure(const char* stage) noexcept {
    try { throw; }
    catch (const std::exception& error) { std::fprintf(stderr, "%s cleanup: %s\n", stage, error.what()); }
    catch (...) { std::fprintf(stderr, "%s cleanup: unknown error\n", stage); }
}

void Tactics_InitCommonGameSystems(std::vector<Stage>& rollback) {
    auto& memory = EnginePlatform::current().memory();
    auto& initialized = *memory.get(LegacyRef<std::uint8_t>{0x0074F164U});
    if (initialized) throw std::logic_error("Campaign launch: common game systems are already initialized");
    initialized = 1;
    const auto expansion = (slot<int>(0x0074F294U) && !Save_LoadPending()
        ? Tactics_ExpansionEditionSelected() : load_word(memory.resolve(0x00618B7DU, 4)) != 0)
        && Tactics_ExpansionInstalled();
    Tactics_ApplyScenarioEdition(expansion);
    auto& flags = *memory.get(LegacyRef<int[3]>{0x0074D708U});
    std::fill_n(flags, 3, 0);
    const auto display_cycles = [&]() -> auto& { return *memory.get(LegacyRef<std::uint32_t>{0x007275B8U}); };
    const auto game_timing = [&] { return memory.get(LegacyRef<int[4]>{0x005C54A0U})[0]; };
    const auto game_pack_class = [&]() -> auto& { return *memory.get(LegacyRef<int>{0x0074D6A8U}); };
    const auto alternate_pack_class = [&]() -> auto& { return *memory.get(LegacyRef<int>{0x0074D6ACU}); };
    const auto game_setting = [&]() -> auto& { return *memory.get(LegacyRef<int>{0x0074F284U}); };
    // The scenario has not loaded yet. Retire only services that initialized.
    const auto acquire = [&](Stage init, Stage close) {
        init();
        rollback.push_back(close);
    };
    const auto Sortdisp_Init = [&] { acquire(dk::Sortdisp_Init, Sortdisp_FreeLists); };
    const auto Swaves_Init = [&] { acquire(dk::Swaves_Init, Swaves_Shutdown); };
    const auto PhaseEff_Init = [&] { acquire(dk::PhaseEff_Init, PhaseEff_Shutdown); };
    const auto VORTEX_Init = [&] { acquire(dk::VORTEX_Init, VORTEX_Done); };
    const auto Path_Init = [&] { acquire(dk::Path_Init, Path_Shutdown); };
    const auto Trail_Init = [&] { acquire(dk::Trail_Init, Trail_Close); };
    const auto Effects_Init = [&] { acquire(dk::Effects_Init, Effects_Shutdown); };
    const auto Region_Init = [&] { acquire(dk::Region_Init, Region_Shutdown); };
    const auto AI_SpecialForcesInit = [&] { acquire(dk::AI_SpecialForcesInit, AI_SpecialForcesClose); };
    const auto AI_AIPInit = [&] { acquire(dk::AI_AIPInit, AI_AIPClose); };
    const auto Damage_Init = [&] { acquire(dk::Damage_Init, Damage_Close); };
    const auto Weapon_Init = [&] { acquire(dk::Weapon_Init, Weapon_Close); };
    const auto Sprite_Init = [&] { acquire(dk::Sprite_Init, Sprite_Done); };
    const auto Pathsrch_Init = [&](int capacity, unsigned initial, unsigned budget) {
        if (dk::Pathsrch_Init(capacity, initial, budget))
            throw std::runtime_error("Tactics_InitCommonGameSystems: Pathsrch_Init failed");
        rollback.push_back(Pathsrch_Shutdown);
    };
    const auto Mapsetup_Init = [&] {
        std::fill_n(memory.get(LegacyRef<unsigned[5]>{0x006195D0U})[0], 5, 0U);
    };
    const auto Build_Init = [&] { acquire(dk::Build_Init, Build_Close); };
    const auto Parts_Init = [&] { acquire(dk::Parts_Init, Parts_Close); };
    const auto Blip_Init = [&] { acquire(dk::Blip_Init, Blip_Close); };
    const auto GameMsg_Init = [&] {
        if (!dk::GameMsg_Init()) throw std::runtime_error("Tactics_InitCommonGameSystems: cannot reserve game-message voice");
        rollback.push_back(GameMsg_Close);
    };
    try {
#include "core/tactics_common_start.inl"
    } catch (...) {
        close_common(rollback);
        rollback.clear();
        throw;
    }
    rollback.push_back(MP_Teams_Delete);
}

void Progress_Open(int steps, int x, int y, const char* name) {
    char path[260]{};
    make_game_path(path, sizeof(path), string_at(0x0074E404U), name, string_at(0x005C5508U),
                   string_at(0x005C5504U), string_at(0x005C5500U));
    std::uint8_t* pixels{};
    int width{}, height{}, depth{};
    if (BMP_Read(path, &pixels, nullptr, &width, &height, &depth) || !pixels)
        throw std::runtime_error(std::string("Progress_Open cannot read ") + path);
    auto& bitmap = slot<TILE_BITMAP>(0x00615914U);
    if (depth != 8 || !Graph_BmpCreate(&bitmap, width, height, pixels)) {
        void* allocation = pixels;
        dk_free(&allocation);
        throw std::runtime_error("Progress_Open needs an indexed stock load bar");
    }
    bitmap.flags = 0;
    slot<int>(0x00615900U) = 0;
    slot<int>(0x00615904U) = steps;
    slot<int>(0x00615908U) = x;
    slot<int>(0x0061590CU) = y;
    slot<int>(0x00615910U) = 1;
}

void Progress_Update(const char*) {
    auto& bitmap = slot<TILE_BITMAP>(0x00615914U);
    const auto width = bitmap.width * ++slot<int>(0x00615900U) / slot<int>(0x00615904U);
    Graph_BmpCopy(Backbuf_GetBackbuffer(), nullptr, nullptr, slot<int>(0x00615908U), slot<int>(0x0061590CU),
                  &bitmap, 0, 0, width, bitmap.height);
    Graph_PageUpdate();
}

void Progress_Close() {
    if (!slot<int>(0x00615910U)) return;
    auto& bitmap = slot<TILE_BITMAP>(0x00615914U);
    dk_free(&bitmap.pixels);
    Graph_BmpDispose(&bitmap);
    bitmap = {};
    slot<int>(0x00615910U) = 0;
}

void Tactics_CloseGameSpecifics() {
    auto& initialized = slot<std::uint8_t>(0x0074F165U);
    if (!initialized) return;
    AI_Close();
    IGI_CloseEvent();
    IGI_CloseDisp();
    IGI_CloseZone();
    IGI_FreeGlobalInfo();
    AP_Close();
    Textfile_CloseCampaignScenario();
    Display_ShutdownTerrainBuffer();
    Orders_Close();
    if (Sound_RedbookOn()) Sound_StopCD();
    MLString_CloseAddons();
    initialized = 0;
}

void Tactics_InitGameSpecifics() {
    const auto game_initialized = []() -> auto& { return slot<std::uint8_t>(0x0074F165U); };
    const auto allow_surrender = []() -> auto& { return slot<std::uint8_t>(0x0074F176U); };
    const auto multiplayer = orig_fn<int (*)()>(0x0058D400U);
    if (multiplayer() || game_initialized()) throw std::logic_error("Campaign launch requires a cold solo mission");
    bool orders = false;
    bool terrain = false, scenario = false, ap = false, ai = false;
    bool hud_global = false, hud_zones = false, hud_display = false, hud_events = false;
    const auto Orders_Init = [&] {
        if (!dk::Orders_Init()) throw std::logic_error("Tactics_InitGameSpecifics: orders already initialized");
        orders = true;
    };
    const auto Display_InitTerrainBuffer = [&] { dk::Display_InitTerrainBuffer(); terrain = true; };
    const auto TraceScenarioLoad = [] { std::fprintf(stderr, "Tactics_InitGameSpecifics: loading %s\n", string_at(0x0074E718U)); };
    const auto Textfile_ScenarioLoad = [&](ScenarioProgress progress) {
        Textfile_LoadCampaignScenario(progress);
        scenario = true;
        std::fprintf(stderr, "Tactics_InitGameSpecifics: loaded SCN, END and FSM for %s\n", string_at(0x0074E718U));
    };
    // The existing ARM scenario loader initializes CRE immediately after FSM.
    const auto InitScenarioRegions = [] {};
    const auto AP_Init = [&] { dk::AP_Init(); ap = true; };
    const auto IGI_Init = [&] {
        IGI_InitMLSupport();
        IGI_InitGlobalInfo();
        hud_global = true;
        IGI_InitZone();
        hud_zones = true;
        IGI_InitDisp();
        hud_display = true;
        hud_events = true; // Event startup may allocate scroll lists before it finishes.
        IGI_InitEvent();
    };
    try {
#include "core/tactics_game_start.inl"
        Progress_Update(string_at(0x005C6114U));
        Tactics_TimingReset(1);
        Endcond_GrabCurrentState();
        Progress_Update(string_at(0x005C6118U));
        AI_Init();
        ai = true;
        for (int team = 0; team < ScenarioTeamFields::count; ++team)
            if (ScenarioTeamFields::get<ScenarioTeamFields::type>(team) == 2) AI_EnableTeam(team);
        Progress_Update(string_at(0x005C611CU));
        Endcond_LoadAIPs();
        Progress_Update(string_at(0x005C6120U));
        Endcond_InitStates();
        Progress_Update(string_at(0x005C6124U));
        if (Save_LoadPending()) {
            if (Save_ReadGame(Save_GameName(), 1) != 0)
                throw SaveBodyError("The save body could not be read for this mission");
            slot<int>(0x0074E60CU) = 2;
        }
        Display_InitPaletteCycling();
        Mouse_Show();
        allow_surrender() = 1;
        Progress_Close();
        Graph_BmpFill(Backbuf_GetBackbuffer(), nullptr, nullptr, slot<std::uint8_t>(0x00790100U));
        Graph_PageUpdate();
        Display_UseTilePalette();
        slot<std::uint8_t>(0x0074D690U) = 0;
        slot<std::uint8_t>(0x0074D660U) = 1;
        slot<StoredData<UNIT_TYPE>>(0x0074D6ECU) = nullptr;
        slot<std::uint8_t>(0x0074D668U) = 0;
        slot<int>(0x005C549CU) = 2;
        const auto& flags = slot<int[3]>(0x0074D708U);
        if (flags[2] || flags[1] || flags[0]) {
            const auto key = flags[2] ? 0x005C61BCU : flags[1] ? 0x005C61E4U : 0x005C6210U;
            const auto fallback = flags[2] ? 0x005C61A8U : flags[1] ? 0x005C61D0U : 0x005C61F8U;
            const auto add = EnginePlatform::current().find_function<void (*)(const char*, ...)>(0x00405490U);
            if (!add) throw std::logic_error("Campaign launch: missing native Display_AddMessage");
            add("%s", MLString_KeyLookupPtrDef(string_at(key), 1, string_at(fallback)));
        }
    } catch (...) {
        if (ai) AI_Close();
        if (hud_events) IGI_CloseEvent();
        if (hud_display) IGI_CloseDisp();
        if (hud_zones) IGI_CloseZone();
        if (hud_global) IGI_FreeGlobalInfo();
        if (ap) AP_Close();
        if (scenario) Textfile_CloseCampaignScenario();
        if (terrain) Display_ShutdownTerrainBuffer();
        if (orders) Orders_Close();
        Progress_Close();
        game_initialized() = 0;
        throw;
    }
}

void Tactics_ProcessSurrender() {
    using Fields = ScenarioTeamFields;
    auto& memory = EnginePlatform::current().memory();
    for (int team = 0; team < Fields::count; ++team) {
        const auto base = Fields::base + Fields::stride * team;
        auto& pending = slot<std::uint8_t>(base + 0x11CU);
        if (!pending) continue;
        bool found = false;
        for (auto* building = slot<StoredData<BUILDING>>(base + 0xF8U).get(); building;) {
            auto* next = building->team_next.get();
            mission_callback<void (*)(BUILDING*, int)>(0x004C93D0U, "Build_Damage")(building, 0);
            found = true;
            building = next;
        }
        for (unsigned offset = 0xE0; offset < 0xF8; offset += 4) {
            for (auto* unit = slot<StoredData<UNIT>>(base + offset).get(); unit;) {
                auto* next = memory.get(unit->next);
                if (offset == 0xE0) mission_callback<void (*)(UNIT*)>(0x004735E0U, "Units_DeleteOffMap")(unit);
                else mission_callback<void (*)(UNIT*, int)>(0x0046E7D0U, "Units_Damage")(unit, 0);
                found = true;
                unit = next;
            }
        }
        if (!found) pending = 0;
    }
}

void Tactics_CheckWinCond() {
    const int viewer = slot<int>(0x0074D664U);
    int winner{};
    const auto allied = [](int a, int b) {
        return a == b || (Team_GetRelation(a, b) == 4 && Team_GetRelation(b, a) == 4);
    };
    const bool finished = slot<std::uint8_t>(0x0074F162U) && Endcond_CheckEndCond(&winner) == 1;
    const bool won = finished && allied(viewer, winner);
    using Fields = ScenarioTeamFields;
    for (int team = 0; team < 8; ++team) Fields::get<0x23C>(team) = allied(team, winner);
    if (!finished &&
        (Fields::get<0x108>(viewer) || slot<LegacyWord>(Fields::base + Fields::stride * viewer + 0xF8U))) return;
    const auto show_debrief = mission_callback<void (*)(int)>(0x004AD130U, "IGI_DoMissionCompleteWindow");
    shellSaveWin(won);
    GameMsg_TriggerStd(slot<StoredData<GAME_MSG>>(won ? 0x00718310U : 0x00718314U));
    show_debrief(won);
    slot<int>(0x0074E60CU) = 4;
}

void Tactics_GamePlay(ShellSession& shell) {
    if (!shell.pump(0)) {
        slot<int>(0x0074E60CU) = 6;
        return;
    }
    // Stock IGI_RetryPause has no solo work; the normal pause bit
    // already gates this tick in tactics_main_game_loop.inl.
    Tactics_ProcessSurrender();
    AI_Process();
    Swaves_Update();
    VORTEX_UpdateDamage();
    Units_UpdateEmpPulses();
    Units_UpdatePowerSpikes();
    Build_Business();
    Pathsrch_ProcessQueue();
    Units_ProcessAll();
    Weapon_UpdateProjectiles();
    Expl_UpdateExplosions();
    Ovl_UpdateOverlayAndMiniBuildingVisibility();
    Tactics_CheckWinCond();
    Sound_CheckCD();
    ++timer_cycles();
    Orders_UpdateSelectedUnits();
    if (Orders_OrdersQueued())
        while (Orders_InterpretOrder()) {}
}

void Tactics_MainGameLoop(ShellSession& shell, ShellSession::GameplayTickObserver tick_observer, void* context) {
    const auto current_video_state = []() -> auto& { return slot<int>(0x0074E60CU); };
    const auto Tactics_InitGameSpecifics = [&] {
        portmaster::Tactics_InitGameSpecifics();
        if (current_video_state() != 0) shell.set_input_route(ShellInputSink::Route::gameplay);
    };
    const auto Tactics_CloseGameSpecifics = [&] {
        shell.set_input_route(ShellInputSink::Route::shell);
        portmaster::Tactics_CloseGameSpecifics();
    };
    const auto frame_interval = []() -> auto& { return slot<int>(0x0074D6C4U); };
    const auto speed = [] {
        const auto value = slot<int>(0x0074F28CU);
        if (value <= 0 || value > 60) throw std::logic_error("Tactics_MainGameLoop: invalid game speed");
        return value;
    };
    const auto game_timing = [] { return &slot<int[4]>(0x005C54A0U)[0]; };
    const auto timing_fields = [] { return &slot<int[6]>(0x0074D6D4U)[0]; };
    const auto menu_flag_b = [] { return slot<std::uint8_t>(0x0074F16FU); };
    const auto advance_game_clock = [&](int ticks) {
        const auto now = EnginePlatform::current().milliseconds();
        auto& epoch = slot<unsigned>(0x0074D6D0U);
        const auto interval = static_cast<unsigned>(frame_interval());
        if (now - epoch < interval) return false;
        epoch += interval;
        if (ticks < slot<int>(0x005C549CU)) return true;
        if (now - epoch > interval) epoch = now - interval;
        return false;
    };
    const auto Tactics_ProcessWinMessages = [&] { return shell.pump(0); };
    const auto Tactics_GamePlay = [&] {
        portmaster::Tactics_GamePlay(shell);
        if (tick_observer && current_video_state() == 3) tick_observer(context);
    };
    const auto Tactics_UpdateDisplay = [] {
        const auto cycles = timer_cycles();
        if (slot<std::uint8_t>(0x0074F169U) && cycles < slot<unsigned>(0x0074F158U) && cycles % 100U) return;
        Display_UpdatePaletteCycling();
        auto& display_cycles = slot<unsigned>(0x007275B8U);
        ++display_cycles;
        IGI_UpdateDisplay();
        if (display_cycles % 100U != 0) return;
        const auto team = static_cast<std::uint8_t>(slot<int>(0x0074D664U));
        auto& warning_type = slot<StoredData<UNIT_TYPE>>(0x0074D6ECU);
        auto& found = slot<std::uint8_t>(0x0074D668U);
        auto& scan = slot<std::uint8_t>(0x0074D660U);
        const auto& messages = slot<StoredData<GAME_MSG>[4]>(0x007183B4U);
        if (scan) {
            for (int i = 0; i < Units_UnitTypeCount() && !found; ++i) {
                auto* type = Units_GetTypePtr(i);
                warning_type = type;
                if ((type->flags & 0x20000000U) && ScenarioTeamFields::get<0x10C>(team) == type->side)
                    found = 1;
            }
            scan = 0;
        }
        if (found) {
            const auto* bytes = reinterpret_cast<const std::byte*>(warning_type.get());
            const auto* required = EnginePlatform::current().memory().get(
                LegacyRef<BUILDING_TYPE>{load_word(bytes + 0xF50)});
            if (!required) throw std::logic_error("Phase unit warning requires a building prerequisite");
            PrereqId id;
            std::memcpy(&id, required->prerequisite_data, sizeof(id));
            const bool available = PREREQ_HowMany(id, team) > 0;
            auto& previous = slot<std::uint8_t>(0x0074D690U);
            if (available != (previous != 0)) {
                previous = available;
                GameMsg_TriggerStd(messages[available ? 1 : 0]);
            }
        }
        const int capacity = ScenarioTeamFields::get<0xB0>(team), load = ScenarioTeamFields::get<0xAC>(team);
        if (capacity / 100 * 70 > load) GameMsg_TriggerStd(messages[2]);
        else if (load < capacity) GameMsg_TriggerStd(messages[3]);
    };
    const auto IGI_IsPopupWindowActive = &dk::IGI_IsPopupWindowActive;
    try {
#include "core/tactics_main_game_loop.inl"
    } catch (...) {
        const auto error = std::current_exception();
        try {
            Sound_StopAllVoices();
            Tactics_CloseGameSpecifics();
        } catch (...) { log_cleanup_failure("Mission"); }
        std::rethrow_exception(error);
    }
}

void launch_campaign(ShellSession& shell, ShellSession::GameplayTickObserver tick_observer, void* context) {
    auto& memory = EnginePlatform::current().memory();
    const auto* name = reinterpret_cast<const char*>(memory.resolve(0x0074E718U, 0x104));
    if (!*name) throw std::logic_error("Campaign launch requires a selected scenario");
    std::printf("Stock shell handed off %s %.259s (mode 2)\n",
                slot<int>(0x0074F294U) ? "Instant Action" : "campaign", name);
    std::fflush(stdout);
    // Resolve each stage when reached, so an unavailable later service cannot
    // mask the first missing dependency in stock startup order.
    std::vector<Stage> cleanup;
    cleanup.reserve(19);
    const auto Tactics_InitCommonGameSystems = [&] { portmaster::Tactics_InitCommonGameSystems(cleanup); };
    const auto Tactics_MainGameLoop = [&] { portmaster::Tactics_MainGameLoop(shell, tick_observer, context); };
    const auto Tactics_ScreenUpdate = [] {
        Mouse_Vis(0);
        const int state = slot<int>(0x0074E60CU);
        if (state != 2 && state != 7) return;
        if (Sound_RedbookOn()) Sound_PlayCD(Random_NonSync(Sound_GetCDTrackCount()) + 2);
        mission_callback<int (*)(const char*, const char*)>(0x00471D10U, "Pcx_LoadToScreen")(
            string_at(0x0074E404U), string_at(0x005C63E4U));
    };
    const auto Tactics_CloseCommonGameSystems = [&] {
        auto retiring = std::move(cleanup);
        cleanup.clear();
        close_common(retiring);
    };
    try {
#include "core/tactics_mission_launch.inl"
    } catch (...) {
        const auto error = std::current_exception();
        try { Tactics_CloseCommonGameSystems(); }
        catch (...) { log_cleanup_failure("Common game systems"); }
        std::rethrow_exception(error);
    }
}
}

int ShellSession::run_frontend(GameplayTickObserver tick_observer, void* context) {
    auto& engine = EnginePlatform::current();
    engine.bind(0x004A1430U, &Units_SOrderMove);
    engine.bind(0x004A1430U, &Units_PreflightSOrderMove);
    engine.bind(0x0058D400U, +[] { return slot<int>(0x0060F4F4U); });
    engine.bind(0x0049C750U, &Textfile_ParseDefineCondTree);
    engine.bind(0x004730C0U, &Units_NewAt);
    engine.bind(0x004C5480U, &Build_NewAtCompleted);
    engine.bind(0x004A1E00U, &Units_SOrderFollowLocalTrail);
    engine.bind(0x004A1FF0U, &Units_SOrderAutomove);
    engine.bind(0x00454FF0U, &Save_GetShockWave);
    engine.bind(0x00455CE0U, &Blip_NewInstance);
    engine.bind(0x0042A1B0U, &IGI_AddMessage);
    engine.bind(0x00405420U, &Display_GameMessage);
    auto& state = slot<int>(0x0074E60CU);
    const auto refuse_save = [&](const char* reason) {
        Save_CancelLoad();
        std::fprintf(stderr, "Dark Reign: cannot restore %s: %s\n", Save_GameName(), reason);
        shellNextMainMenu();
        state = 0;
    };
    for (;;) {
        // Stock Tactics_RefreshBeforeMenu seeds self-alliances before the SCN
        // parser sets relations between distinct teams and actors sweep fog.
        Team_SetDefaults();
        *reinterpret_cast<int*>(va_to_addr(0x0074D714U)) = 1; // Stock Tactics_Main, mode 0.
        auto launch = run_stock_shell();
        if (launch == 1 && slot<int>(0x0074F294U)) {
            slot<int>(0x0074D714U) = 0;
            input_->set_route(ShellInputSink::Route::instant_action);
            try {
                Mm_InstantAction_Main();
            } catch (...) {
                input_->set_route(ShellInputSink::Route::shell);
                throw;
            }
            input_->set_route(ShellInputSink::Route::shell);
            launch = state;
            if (launch == 0) continue;
        }
        if (launch == 2) {
            launch_campaign(*this, tick_observer, context);
            launch = state;
        } else if (launch != 7) {
            return launch;
        }
        while (launch == 7) {
            Team_SetDefaults();
            if (Save_ReadGame(Save_GameName(), 0) != 2) {
                refuse_save("choose a readable, compatible gameplay save");
                break;
            }
            Tactics_SetScenarioDir(Save_GameType());
            Tactics_SetScenarioName(Save_ScenarioName());
            if (!Textfile_ScenarioAssetsPresent()) {
                refuse_save("restore the selected mission's SCN and MAP from the owned game data");
                break;
            }
            const bool expansion = Save_GameExpansion();
            if (expansion && !Tactics_ExpansionInstalled()) {
                refuse_save("install the required Expansion data");
                break;
            }
            Tactics_SelectCampaignRules(expansion);
            try {
                launch_campaign(*this, tick_observer, context);
            } catch (const SaveBodyError& error) {
                refuse_save(error.what());
            }
            launch = state;
        }
        if (state != 0) return state;
    }
}

int ShellSession::run_stock_shell() {
    if (!input_) throw std::logic_error("Open shell services before dispatch");
    verify_installed_editions();
    shellRun();
    const auto launch = *reinterpret_cast<const int*>(va_to_addr(0x0074E60CU));
    if (launch == 6 && !Textfile_SaveUserSettings())
        throw std::runtime_error("Cannot persist port-local settings");
    return launch;
}
} // namespace dk::portmaster
