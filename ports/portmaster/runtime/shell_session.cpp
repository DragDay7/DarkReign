#include "shell_session.h"
#include "ui/shell.h"
#include "sim/unitact.h"

#include "render/display.h"
#include "ui/igidisp.h"
#include "audio/gamemsg.h"
#include "render/sortdisp.h"

#include "audio_backend.h"
#include "ai/ai.h"
#include "render/backbuf.h"
#include "render/cursor.h"
#include "ui/edit.h"
#include "sim/event.h"
#include "render/font.h"
#include "render/graph.h"
#include "render/graph_blit.h"
#include "ui/igievnt.h"
#include "ui/igiinit.h"
#include "ui/igizone.h"
#include "core/mlstring.h"
#include "world/map.h"
#include "io/packman.h"
#include "render/phaseeff.h"
#include "core/random.h"
#include "save/save.h"
#include "audio/sound.h"
#include "audio/syncstr.h"
#include "tactics_setup.h"
#include "io/tfparse.h"
#include "io/tftact.h"
#include "core/timer.h"
#include "user_profile.h"
#include "render/video.h"

namespace dk::portmaster {
namespace {
template<class T>
T& cell(std::uintptr_t va) { return *reinterpret_cast<T*>(va_to_addr(va)); }

const char* text(std::uintptr_t va) { return &cell<char>(va); }

void require(bool condition, const char* error) {
    if (!condition) throw std::runtime_error(error);
}

const GRAPH_CLIP_RECT* convert_clip(const RedwinPortClip* clip, GRAPH_CLIP_RECT& output) {
    if (!clip) return nullptr;
    output = {clip->x, clip->y, clip->width, clip->height};
    return &output;
}

RedwinPortServices graph_services(ShellSession::PresentObserver* observer) {
    RedwinPortServices services{};
    services.context = observer;
    services.surface = +[](void*) -> RedwinPortSurface {
        const auto* target = Backbuf_GetBackbuffer();
        return {target->pixels, target->width, target->width, target->height};
    };
    services.present = +[](void* context) {
        const auto observe = *static_cast<ShellSession::PresentObserver*>(context);
        const auto before = observe ? Video_PresentedFrames() : 0;
        Graph_PageUpdate();
        if (observe && Video_PresentedFrames() != before) {
            const auto* bitmap = Backbuf_GetBackbuffer();
            observe({bitmap->pixels, bitmap->width, bitmap->width, bitmap->height});
        }
    };
    services.clear = +[](void*) { Graph_ScreenClear(); };
    services.blit = +[](void*, const RedwinPortClip* clip, int x, int y, RedwinPortBitmap source,
                        int sx, int sy, int width, int height, bool overlay) {
        TILE_BITMAP bitmap{const_cast<std::uint8_t*>(source.pixels), 1, source.width, source.height};
        GRAPH_CLIP_RECT bounds{};
        const auto draw = overlay ? Graph_BmpOverlay : Graph_BmpCopy;
        draw(Backbuf_GetBackbuffer(), convert_clip(clip, bounds), nullptr, x, y, &bitmap, sx, sy, width, height);
    };
    services.box = +[](void*, const RedwinPortClip* clip, int x, int y, int width, int height,
                      int colour, bool filled) {
        GRAPH_CLIP_RECT bounds{};
        const auto draw = filled ? Graph_BmpFilledBox : Graph_BmpHollowBox;
        draw(Backbuf_GetBackbuffer(), convert_clip(clip, bounds), nullptr, x, y, width, height, colour);
    };
    services.font_width = +[](void*, const char* value, int index) { return Font_Width(value, index); };
    services.font_height = +[](void*, int index) { return Font_Height(index); };
    services.font_print = +[](void*, int x, int y, const char* value, int index, const RedwinPortClip* clip) {
        GRAPH_CLIP_RECT bounds{};
        const auto* colors = reinterpret_cast<const std::uint8_t*>(va_to_addr(0x0076A000U));
        Font_XPrint(x, y, value, 0, index, colors, convert_clip(clip, bounds), Backbuf_GetBackbuffer());
    };
    return services;
}
}

void ShellSession::open(PresentObserver observer) {
    if (video_) throw std::logic_error("Shell services are already open");
    auto& engine = EnginePlatform::current();
    seed_tactics_paths();
    seed_user_profile();
    require(Textfile_ParseINI(user_profile_name) != 0, "Cannot parse port-local TACTICS.CFG");
    SyncStr_Init();
    VideoWindowOptions options{};
    options.allocate_offscreen = +[](std::size_t bytes) {
        if (bytes > UINT32_MAX) throw std::bad_alloc();
        return static_cast<std::uint8_t*>(dk_malloc(static_cast<std::uint32_t>(bytes)));
    };
    options.release_offscreen = +[](std::uint8_t* pixels) noexcept {
        void* allocation = pixels;
        dk_free(&allocation);
    };
    auto* window = Video_CreateWindow("Dark Reign", options);
    if (!window) throw std::runtime_error(Video_LastPresentationError());
    video_ = true;
    if (!Video_Init(window, 640, 480, 8, 1)) throw std::runtime_error(Video_LastPresentationError());
    Graph_ScreenOpen();

    install_pack_io(engine);
    install_packman_io(engine);
    set_packman_edition(false);
    packs_ = PackMan_Init() != 0;
    require(packs_, "Cannot initialize PackMan");
    constexpr std::uintptr_t class_names[]{0x005C5DB4U, 0x005C5DBCU, 0x005C5DC8U, 0x005C5DD0U, 0x005C5DDCU};
    for (unsigned i = 0; i < 5; ++i)
        require(PackMan_RegisterClass(text(class_names[i]), &cell<int>(0x0074D6A0U + i * 4U)) != 0,
                "Cannot register a stock archive class");
    install_scenario_asset_bindings(engine);
    engine.bind(0x004AB5C0U, &IGI_PlayEffectAtLocation);
    engine.bind(0x00490E40U, +[](UNIT* unit) { PhaseEff_Add(unit); });
    engine.bind(0x00490ED0U, +[](int id) { PhaseEff_Delete(static_cast<std::uint32_t>(id)); });
    engine.bind(0x004AE700U, &IGI_SetCommsMessageBox);
    engine.bind(0x00416980U, &IGI_InitMLSupport);
    engine.bind(0x004169B0U, &IGI_InitGlobalInfo);
    engine.bind(0x00416CD0U, &IGI_FreeGlobalInfo);
    engine.bind(0x004BFEA0U, &IGI_InitEventInfo);
    install_igi_misc_bindings(engine);
    engine.bind(0x004BDE70U, &IGI_SetupZonesMisc);
    engine.bind(0x00428BB0U, &IGI_GetUnitAtMapXY);
    engine.bind(0x00428C80U, &IGI_GetBuildingAtMapXY);
    engine.bind(0x004C0360U, &IGI_CloseEvent);
    engine.bind(0x00586E40U, &shellSaveStatistics);
    engine.bind(0x0049FFA0U, &Graph_BmpFogBuffer);
    engine.bind(0x004D6F48U, &graph_bmpoverlayfog);
    install_igi_display_bindings(engine);
    engine.bind(0x004287E0U, &IGI_SetUpdateForEntireScreen);
    engine.bind(0x0045A6B0U, &Font_Width);
    engine.bind(0x0045ABF0U, &Font_Height);
    engine.bind(0x0049CBA0U, &Backbuf_GetBackbuffer);
    engine.bind(0x0049EC90U, &Graph_BmpCopy);
    engine.bind(0x004A0290U, &Graph_BmpCreate);
    engine.bind(0x004A02F0U, &Graph_BmpDispose);
    engine.bind(0x0049CFC0U, &Graph_BmpFill);
    engine.bind(0x0049FBE0U, &Graph_BmpRleSpriteRender);
    engine.bind(0x0049F2E0U, &Graph_BmpScaledCopy);
    engine.bind(0x00405550U, &Display_SetupRemapColours);
    engine.bind(0x00432280U, &IGI_InitDisp);
    engine.bind(0x004324E0U, &IGI_CloseDisp);
    engine.bind(0x004311A0U, &IGI_UpdateStaticScreenRegions);
    engine.bind(0x0047CCF0U, &Sortdisp_GetExtent);
    engine.bind(0x0043DEE0U, &Map_DisplayMapView);
    engine.bind(0x0043E7C0U, &Map_DirtyArea);
    Textfile_SetPackClass(&cell<int>(0x0074D6B0U));
    MLString_SetPackClass(&cell<int>(0x0074D6B0U));

    audio::set_asset_root(engine.gamedata().c_str());
    const int digital = cell<std::uint8_t>(0x0074F17AU);
    const int music = cell<std::uint8_t>(0x0074F17BU);
    sound_ = true;
    if (!Sound_Init(digital, music) || (digital && !Sound_DigitalOn()) || (music && !Sound_RedbookOn()))
        throw std::runtime_error(audio::last_error());
    Sound_SetPackClass(&cell<int>(0x0074D6A0U), &cell<int>(0x0074D6A4U));
    engine.bind(0x00433030U, &Sound_InitEffect);
    engine.bind(0x00433D80U, &Sound_SetDigitalVolume);
    engine.bind(0x00433E20U, &Sound_SetCdVolume);
    engine.bind(0x00433E50U, &Sound_GetCdVolume);
    engine.bind(0x004345C0U, &Sound_DigitalOn);
    engine.bind(0x004345D0U, &Sound_RedbookOn);
    engine.bind(0x004638B0U, &GameMsg_SymToData);
    engine.bind(0x00463A50U, &GameMsg_Close);
    engine.bind(0x004639C0U, &GameMsg_TriggerStdXY);
    engine.bind(0x00463940U, &GameMsg_TriggerStd);
    // The native preflight and dispatch share the same timestamp for condition actions.
    engine.bind(0x00463940U, &GameMsg_PreflightStdAt);
    engine.bind(0x00463940U, &GameMsg_TriggerStdAt);
    engine.bind(0x0048B780U, &AI_FSMAdd);
    engine.bind(0x0048B6C0U, &AI_FSMNew);
    engine.bind(0x00410530U, &Tactics_SetupScenarioDefinitions);
    const auto cache = cell<int>(0x0074F290U);
    require(cache >= 0 && cache <= INT32_MAX / 1024, "Invalid SoundCache setting");
    Sound_SetMaxCache(cache * 1024);
    Sound_SetDigitalVolume(cell<int>(0x0074F2A8U));

    observer_ = observer;
    input_.emplace(*window, graph_services(&observer_));
    cursor_ = true;
    Cursor_Init();
    char path[260]{};
    make_game_path(path, sizeof(path), text(0x0074E404U), text(0x005C5E38U),
                   text(0x005C5E34U), text(0x005C5E28U), text(0x005C5E24U));
    require(Cursor_Load(path) != 0 && Cursor_NrCursors() > 55, "Cannot load the stock shell cursor in mouse.crs");
    Cursor_SetCursor(55);
    backbuffer_ = true;
    Backbuf_Init();
    Event_ResetEvents();
    fonts_ = true;
    Font_ModuleInit();
    strings_ = true;
    MLString_Init();
    make_game_path(path, sizeof(path), text(0x0074DEF0U), text(0x005C5E7CU),
                   text(0x005C5E78U), text(0x0074D7A7U), text(0x005C5E74U));
    require(MLString_Open(path, 0, 1) != nullptr, "Cannot load stock localization table");
    make_game_path(path, sizeof(path), text(0x0074DEF0U), text(0x005C5E88U),
                   text(0x005C5E84U), text(0x0074D7B4U), text(0x005C5E80U));
    require(MLString_Open(path, 0, 1) != nullptr, "Cannot load stock game message localization");
    EDIT_multilang();
    Save_Init();
    AI_FSMInit();
    fsm_ = true;
    Random_NonSyncInit(Timer_get_ms());
}

ShellSession::~ShellSession() {
    if (fsm_) AI_FSMClose();
    if (strings_) MLString_Shutdown();
    if (fonts_) Font_ModuleShutdown();
    if (cursor_) Cursor_Done();
    input_.reset();
    if (backbuffer_) Backbuf_Done();
    if (sound_) Sound_Close();
    if (packs_) PackMan_Done();
    if (video_) Video_DestroyWindow();
}

bool ShellSession::pump(int wait_ms) {
    return input_ && input_->pump(wait_ms);
}

void ShellSession::set_input_route(ShellInputSink::Route route) {
    input_->set_route(route);
}

} // namespace dk::portmaster
