#include "ai/ai.h"
#include "render/anim.h"
#include "sim/build.h"
#include "sim/building_actor_record.h"
#include "sim/damage.h"
#include "render/effects.h"
#include "render/expl.h"
#include "world/fog.h"
#include "core/id.h"
#include "ui/igidisp.h"
#include "ui/igievnt.h"
#include "ui/igiinit.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "render/ovl.h"
#include "io/packman.h"
#include "sim/parts.h"
#include "sim/prereq.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "core/slist.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "render/trail.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;

auto& memory() { return EnginePlatform::current().memory(); }
template<class T> T& cell(LegacyWord address) { return *memory().get(LegacyRef<T>{address}); }

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class F> void refuses(F run, std::string_view expected) {
    try { run(); }
    catch (const std::logic_error& error) {
        require(std::string_view(error.what()) == expected, "HUD rejected for an unexpected reason");
        return;
    }
    throw std::runtime_error("Unavailable HUD event service appeared to succeed");
}

int local_month() {
    const auto now = std::time(nullptr);
    std::tm local{};
    return ::localtime_r(&now, &local) ? local.tm_mon : 0;
}

void check_info(EnginePlatform& engine) {
    engine.bind(0x004BFEA0U, &IGI_InitEventInfo);
    auto& data = cell<IGI_EventInfo>(0x00746FE8U);
    data.mouse_changed = 0;
    std::memset(data.reserved, 0x73, sizeof(data.reserved));
    data.local_month = -1;
    cell<std::uint32_t>(0x00747050U) = 0xABCDEF01U;
    const auto month_before = local_month();
    orig_fn<decltype(&IGI_InitEventInfo)>(0x004BFEA0U)();
    const auto month_after = local_month();
    constexpr std::uint32_t expected[]{
        0xB77BBB5B, 0x20B4F4CC, 0xC448FD8B, 0x53E56772, 0xA2F8CF20, 0x32EEDB8E,
        0x01E2D5EB, 0x60F1C2C6, 0x82CC90DD, 0x82CC90DD, 0x71A6313E, 0xA4747426,
        0x9E1B5D65, 0xE784318C, 0xE21D5AE4, 0x857E74B7, 0x81BF6900, 0x4A40BF86,
        0x8CFC4FD9, 0xB9F0D4BD, 0xB072EFD3, 0x5BD8D057, 0xBA9537EC, 0x12F1ECCC,
    };
    require(data.mouse_changed == 1 && !std::memcmp(expected, data.words, sizeof(expected)) &&
            (data.local_month == month_before || data.local_month == month_after) &&
            data.reserved[0] == std::byte{0x73} && data.reserved[1] == std::byte{0x73} &&
            data.reserved[2] == std::byte{0x73} && cell<std::uint32_t>(0x00747050U) == 0xABCDEF01U,
            "Stock event table, month, or neighboring bytes differ");
}

void check_zones() {
    IGI_InitZone();
    refuses([] { (void)IGI_GetInitialZoneRect(0x24); }, "HUD zone requires initialized display geometry");
    // Inputs are the published stock M01F minimap geometry and standard button sizes.
    cell<std::uint16_t>(0x0074713CU) = 488;
    cell<std::uint16_t>(0x0074713EU) = 381;
    cell<std::uint16_t>(0x00747140U) = 60;
    cell<std::uint16_t>(0x00747142U) = 60;
    cell<std::uint8_t>(0x00746A20U) = 71;
    cell<std::uint8_t>(0x00746A21U) = 22;
    cell<std::uint8_t>(0x00746A28U) = 103;
    cell<std::uint8_t>(0x00746A29U) = 22;
    struct Expected {
        int zone;
        LegacyWord handler;
        IGI_InitialZoneRect rect;
    };
    const Expected zones[]{
        {0x25, 0x004B2A90, {0, 32, 447, 479}}, {0x24, 0x004B33F0, {488, 381, 547, 440}},
        {3, 0x004B3DC0, {49, 96, 398, 415}}, {4, 0x004B44A0, {49, 96, 398, 415}},
        {2, 0x004B47B0, {164, 196, 283, 235}}, {0x17, 0x004B5060, {6, 0, 54, 31}},
        {0x18, 0x004B5090, {55, 0, 103, 31}}, {0x19, 0x004B50C0, {104, 0, 152, 31}},
        {0x1B, 0x004B5160, {294, 0, 342, 31}}, {0x1C, 0x004B51A0, {343, 0, 391, 31}},
        {0x1D, 0x004B51E0, {392, 0, 440, 31}}, {0x1E, 0x004B52A0, {448, 0, 511, 31}},
        {0x21, 0x004B52E0, {512, 0, 575, 31}}, {0x22, 0x004B5320, {576, 0, 639, 31}},
        {0x1F, 0x004B54C0, {448, 32, 511, 63}}, {0x20, 0x004B5360, {512, 32, 575, 63}},
        {0x23, 0x004B5500, {576, 32, 639, 63}}, {0x1A, 0x004B50F0, {153, 0, 293, 31}},
        {0x26, 0x004B3C90, {588, 342, 639, 375}}, {0x27, 0x004B3D90, {588, 376, 639, 479}},
        {0x14, 0x004B4C20, {220, 180, 369, 369}}, {0x12, 0x004B4D40, {230, 220, 359, 329}},
        {0x13, 0x004B4D60, {244, 340, 346, 361}}, {0x16, 0x004B4E50, {220, 180, 411, 279}},
        {0x15, 0x004B4F70, {244, 250, 346, 271}}, {0xE, 0x004B48E0, {134, 130, 313, 229}},
        {0xD, 0x004B4A00, {174, 200, 276, 221}}, {0x11, 0x004B4A40, {134, 130, 313, 229}},
        {0xF, 0x004B4BA0, {144, 200, 214, 221}}, {0x10, 0x004B4BE0, {234, 200, 304, 221}},
    };
    const auto before = std::to_array(igi_zones());
    for (const auto& [zone, handler, rectangle] : zones) {
        const auto actual = IGI_GetInitialZoneRect(zone);
        require(!std::memcmp(&actual, &rectangle, sizeof(actual)), "Original HUD rectangle differs");
        char address[11];
        std::snprintf(address, sizeof(address), "0x%08X", handler);
        refuses([=] { IGI_SetupInitialZone(zone); },
                "Missing native HUD Misc zone " + std::to_string(zone) + " handler at " + address);
    }
    refuses([] { IGI_SetupZonesMisc(); }, "Missing native HUD Misc zone 37 handler at 0x004B2A90");
    require(!igi_zone_count() && !std::memcmp(before.data(), igi_zones(), sizeof(igi_zones())),
            "Missing handlers published an inert or partial HUD");
    IGI_CloseZone();
}

void check_teardown() {
    IGI_CloseEvent();
    IGI_CloseEvent();
    auto& latin = cell<int>(0x0072BFE0U);
    auto& japanese_slot = cell<LegacyWord>(0x00743FA0U);
    auto& build_slot = cell<LegacyWord>(0x0074714CU);
    const auto reserved = memory().allocate(1);
    japanese_slot = reserved.value;
    latin = 1;
    IGI_CloseEvent();
    require(japanese_slot == reserved.value, "Latin close should not read the Japanese list slot");
    latin = 0;
    refuses([] { IGI_CloseEvent(); }, "Missing native SList_Destroy at 0x00434CB0 for HUD event teardown");
    require(japanese_slot == reserved.value, "Japanese close dropped an unretired list reference");
    japanese_slot = 0;
    build_slot = reserved.value;
    refuses([] { IGI_FreeScrollLists(); }, "Missing native SList_Destroy at 0x00434CB0 for HUD event teardown");
    require(build_slot == reserved.value && memory().allocation_size(reserved) == 1,
            "Event close mutated live list state before resolving the destructor");
    build_slot = 0;
    memory().release(reserved);
}

void check_comms_setup(EnginePlatform& engine) {
    IGI_InitZone();
    MLString_Init();
    require(MLString_Open("$GAME/LOCAL/MLSTRING.CFG", 0, 1), "Cannot load Comms localization");
    install_igi_misc_bindings(engine);
    auto& multiplayer = cell<int>(0x0060F4F4U);
    require(!multiplayer, "Expected solo startup");
    IGI_SetupZonesCommsMfd();
    constexpr std::array<std::pair<int, LegacyWord>, 12> callbacks{{
        {0x47, 0x004B84C0U}, {0x48, 0x004B8670U}, {0x4A, 0x004B8C80U}, {0x4B, 0x004B8ED0U},
        {0x4C, 0x004B9120U}, {0x4D, 0x004B9370U}, {0x4E, 0x004B95C0U}, {0x44, 0x004B7EF0U},
        {0x45, 0x004B7FC0U}, {0x46, 0x004B83A0U}, {0x49, 0x004B88D0U}, {1, 0x004B8C60U},
    }};
    require(igi_zone_count() == callbacks.size(), "Stock Comms zone count differs");
    for (const auto& [index, address] : callbacks) {
        const auto handler = engine.find_function<IGI_ZoneHandler>(address);
        const auto& zone = igi_zones()[index];
        require(handler && static_cast<IGI_ZoneHandler>(zone.handler) == handler && zone.flags == 0x40,
                "Comms registered a different handler or zone group");
    }
    const auto& chat = igi_zones()[1];
    const auto& cash = igi_zones()[0x49];
    require(chat.kind == 1 && cash.kind == 1 && !IGI_ZoneEnabled(1) && !multiplayer &&
            load_word(chat.unknown_0x24 + 0x40) == 0x007473A3U &&
            load_word(cash.unknown_0x24 + 0x40) == 0x007472A4U,
            "Solo Comms setup changed chat availability or edit buffer references");
    for (const auto address : {0x004B55C0U, 0x004B6950U, 0x004B6C90U})
        require(engine.find_function<IGI_ZoneHandler>(address) != nullptr, "Missing stock Build callback");
    IGI_CloseZone();
    MLString_Shutdown();
    std::puts("PASS stock Build callback bindings and 12 solo Comms zones");
}

void check_menu_setup(EnginePlatform& engine) {
    IGI_InitZone();
    MLString_Init();
    require(MLString_Open("$GAME/LOCAL/MLSTRING.CFG", 0, 1), "Cannot load Menu localization");
    IGI_InitMLSupport();
    cell<std::uint8_t>(0x00746A30U) = 153;
    cell<std::uint8_t>(0x00746A31U) = 22;
    cell<int>(0x0072BFE0U) = 1;
    require(Sound_Init(0, 0), "Cannot initialize disabled sound devices");
    engine.bind(0x00433D80U, &Sound_SetDigitalVolume);
    engine.bind(0x00433E50U, &Sound_GetCdVolume);
    engine.bind(0x004345C0U, &Sound_DigitalOn);
    engine.bind(0x004345D0U, &Sound_RedbookOn);
    install_igi_list_bindings(engine);
    IGI_SetupZonesMenuMfd();
    require(igi_zone_count() == 18 && !IGI_ZoneEnabled(0xC) && IGI_ZoneEnabled(0x55) &&
            !IGI_ZoneEnabled(0x56) && !IGI_ZoneEnabled(0x50) && !IGI_ZoneEnabled(0x51),
            "Menu MFD did not preserve solo and sound availability");
    const auto& slider = igi_zones()[0x53];
    require(slider.kind == 2 && slider.left == 528 && slider.right == 630 &&
            static_cast<IGI_ZoneHandler>(slider.handler) == engine.find_function<IGI_ZoneHandler>(0x004BA650U),
            "Stock scroll-speed slider bounds or callback differ");
    IGI_SetupZonesMisc();
    IGI_UseZoneGroup(0x80);
    cell<int>(0x00743CE0U) = 5;
    int left{}, top{}, right{}, bottom{};
    bool editing{};
    using Action = IGI_HandheldFocusAction;
    require(IGI_HandheldFocusInput(Action::activate) &&
            IGI_HandheldFocusBounds(left, top, right, bottom, editing) &&
            left == 6 && top == 0 && right == 55 && bottom == 32 && !editing &&
            cell<int>(0x00743CE4U) == 0,
            "First HUD focus repair did not use half-open Sell bounds or activated a control");
    require(IGI_HandheldFocusInput(Action::right) &&
            IGI_HandheldFocusBounds(left, top, right, bottom, editing) && left == 55 && right == 104,
            "HUD right direction did not select the stock Power control");
    IGI_SetZoneEnabled(0xC, 1);
    require(!IGI_HandheldFocusBounds(left, top, right, bottom, editing),
            "HUD focused an underlying control while the modal had no eligible children");
    IGI_SetZoneEnabled(0xC, 0);
    require(IGI_BeginHandheldSlider(0x53) && IGI_HandheldFocusInput(Action::right) &&
            IGI_HandheldFocusInput(Action::back) && !IGI_HandheldSliderEditing(),
            "HUD edit direction and Back did not route to the stock transaction");
    IGI_CancelHandheldFocusInput();
    require(!IGI_HandheldFocusBounds(left, top, right, bottom, editing), "HUD focus survived input cancellation");
    // The real list owns the label copy and borrows only a checked arena reference.
    auto* borrowed = &cell<int>(0x0074D664U);
    auto* list = SList_Create(448, 64, 639, 314, 0, 50,
                              engine.find_function<SListDrawCallback>(0x004299F0U), nullptr);
    cell<StoredData<SList>>(0x0074714CU) = list;
    SList_SetColumns(list, 3, 64);
    char name[] = "Construction Rig";
    require(SList_Add(list, -4, name, borrowed, 7, 64) == 0, "Stock SList append returned the wrong row");
    name[0] = '?';
    void* data{};
    char* label{};
    int number{};
    require(SList_PeekAtXY(list, 450, 66, &label, &data, &number) == 0 &&
            std::string_view(label) == "Construction Rig" && data == borrowed && number == 7 &&
            SList_SelectAtXY(list, 450, 66, 0) == 0 && SList_GetSelected(list, nullptr, nullptr, nullptr) == 0,
            "Native list did not preserve copied label, borrowed payload or row selection");
    const auto owned = memory().reference(list);
    IGI_CloseEvent();
    require(!cell<StoredData<SList>>(0x0074714CU), "Closing HUD lists did not clear the root slot");
    bool released = false;
    try { (void)memory().allocation_size({owned.value}); }
    catch (const std::out_of_range&) { released = true; }
    require(released, "Closing HUD lists left an allocation");
    IGI_CloseZone();
    MLString_Shutdown();
    Sound_Close();
    std::puts("PASS stock solo Menu MFD geometry, slider bindings and native HUD list lifetime");
}

void check_hits(EnginePlatform& engine) {
    engine.bind(0x00428BB0U, &IGI_GetUnitAtMapXY);
    engine.bind(0x00428C80U, &IGI_GetBuildingAtMapXY);
    const auto unit_at = orig_fn<decltype(&IGI_GetUnitAtMapXY)>(0x00428BB0U);
    const auto building_at = orig_fn<decltype(&IGI_GetBuildingAtMapXY)>(0x00428C80U);
    require(!unit_at(0, 0) && !building_at(0, 0), "Cold world returned a hit");

    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init() && Sound_Init(0, 0), "Cannot initialize stock hit-test assets");
    auto* sprites = &cell<int>(0x0074D6A8U);
    auto* sounds = &cell<int>(0x0074D6A0U);
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("sounds", sounds),
            "Cannot register stock archive classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    require(PackMan_AddPackFile("$GAME\\graphics\\barren", "sprites.ftg", sprites), "Cannot register stock FH1 artwork");
    Sprite_Init();
    Sprite_SetPackClass(sprites, sprites);
    Sound_SetPackClass(sounds, sounds);
    Sound_SetMaxCache(1024 * 1024);
    MLString_Init();
    require(MLString_Open("$GAME/LOCAL/MLSTRING.CFG", 0, 1), "Cannot load stock localization");
    install_mapgrid_bindings(engine);
    install_fog_bindings(engine);
    install_unit_occupancy_binding(engine);
    install_build_minimap_bindings(engine);
    install_unit_construct_queue_bindings(engine);
    engine.bind(0x00433030U, &Sound_InitEffect);
    engine.bind(0x004C2070U, &PREREQ_Add);
    engine.bind(0x004C21A0U, &PREREQ_Remove);
    engine.bind(0x0047CCF0U, &Sortdisp_GetExtent);
    engine.bind(0x004C65F0U, &Build_MaybeUnFogAll);
    engine.bind(0x004754E0U, &Ovl_SetRenderType);
    engine.bind(0x00475500U, &Ovl_SetFrame);
    engine.bind(0x004898B0U, &AI_BuildingRemoveUnderConstruction);
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    Build_Init();
    MP_Teams_Init();
    Trail_Init();
    Seemap_Init();
    Sortdisp_Init();
    Team_SetDefaults();
    Id_Reset();
    Units_InitConstructQueues();
    require(Textfile_LoadDamageFile("$GAME/DEFTXT/DAMAGE.TXT", 0) &&
            Textfile_LoadEffectTypes("$GAME/DEFTXT/TRNEFF.TXT", 0) &&
            Textfile_LoadAnimationFile("$GAME/DEFTXT/ANIMATE.TXT", 0) &&
            Textfile_LoadOvlEffects("$GAME/DEFTXT/OVLEFF.TXT", 0), "Cannot load stock hit-test definitions");
    {
        const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> file(
            Textfile_Open("$GAME/DEFTXT/UNITS.TXT", 0), Textfile_Close);
        char token[64]{};
        require(file && Textfile_NextToken(file.get(), token, sizeof(token)) &&
                std::string_view(token) == "DefineUnitType" && Textfile_ParseUnitType(file.get()),
                "Cannot parse stock construction rig");
    }
    auto* rig = Units_FindType("FGConstructionCrew");
    require(rig, "Cannot find stock construction rig");
    Map_LoadTerrainLayer("dark/scenario/FIXED/M01F/M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);

    auto* type = Build_NewType();
    require(type, "Cannot allocate HQ definition");
    std::strcpy(type->base_image, "NFHQT1L0.SPR");
    type->footprint = Effects_FindOvlEffect(type->base_image);
    type->overlay_sprites[0] = Sprite_Load("nfhqt1l0.spr", 0, 0);
    type->overlay_sprites[1] = Sprite_Load("tfhqt1l0.spr", 0, 0);
    require(type->footprint && type->overlay_sprites[0] && type->overlay_sprites[1], "Cannot load genuine FH1 footprint and art");
    type->placement = (5U << 16) | (6U << 20);
    type->pixel_size = 120U | (144U << 12);
    type->hitpoints = 1200;
    type->prerequisite_data[0] = 8; // Sight.
    auto* right = Units_NewAt(rig, 0, 100, 15, 16);
    auto* left = Units_NewAt(rig, 1, 200, 14, 16);
    auto* building = Build_NewAtCompleted(type, 0, 300, 10, 10);
    require(Build_ID2Pointer(300) == building && Units_IdToUnitPtr(100, 0) == right &&
            Units_IdToUnitPtr(200, 1) == left, "Real hit-test actors were not enrolled");

    auto& viewer = cell<int>(0x0074D664U);
    viewer = 7; // No sight at the two placed rigs.
    require(!Fog_Visible(15, 16, viewer) && unit_at(360, 384) == right &&
            unit_at(348, 384) == left && unit_at(349, 384) == right &&
            unit_at(360, 396) == right && !unit_at(360, 397) && !unit_at(-100, 384),
            "Stock unit order, inclusive pick box, map bounds, or lack of fog gate differed");
    constexpr int bx = 10 * 24, by = 12 * 24;
    require(!Fog_Visible(10, 12, viewer) && !building_at(bx, by), "Fog concealed building was returned");
    viewer = 0;
    require(Fog_Visible(10, 12, viewer) && building_at(bx, by) == building &&
            building_at(bx - 12, by) == building && !building_at(bx - 13, by) &&
            !building_at(bx, 10 * 24) && !building_at(-100, by),
            "Stock building rounding, visible footprint, hole or map bounds differed");
    auto* tile = Line_GetElement(10, 12, __FILE__, __LINE__);
    const auto saved_height = tile->height_word;
    tile->height_word |= 0x3E0U;
    require(!building_at(bx, by), "Line hole did not veto a Mapgrid footprint hit");
    tile->height_word = saved_height;
    auto& bridge_hidden = cell<std::uint8_t>(0x00743DA5U);
    auto& action = cell<int>(0x00743CE4U);
    bridge_hidden = 1;
    action = 0;
    require(building_at(bx, by) == building, "Bridge hide affected a non-bridge");
    type->flags |= 0x100U; // Exercise bridge filtering on the same live footprint.
    require(!building_at(bx, by), "Bridge hide was ignored");
    action = 1;
    require(building_at(bx, by) == building, "Stock action override did not expose the bridge");
    action = 0;
    bridge_hidden = 0;
    type->flags &= ~0x100U;

    Build_RetireCompletedActor(building);
    require(!building_at(bx, by), "Retired building survived hit testing");
    Units_RetirePlacedActor(left);
    require(unit_at(348, 384) == right, "Retired left unit still won a shared hit");
    Units_RetirePlacedActor(right);
    require(!unit_at(348, 384), "Retired unit survived hit testing");
    Units_FlushAvailList();
    Parts_FlushAvailList();
    Ovl_Close();
    Build_Close();
    Sortdisp_FreeLists();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Trail_Close();
    MP_Teams_Delete();
    Units_ResetTypeRegistry();
    Parts_ResetTypeRegistry();
    Expl_Init();
    Anim_Init();
    Effects_Shutdown();
    Damage_Close();
    MLString_Shutdown();
    Sprite_Done();
    Sound_Close();
    PackMan_Done();
    std::puts("PASS M01F world hits: real unit and FH1 enrollment, fog, bridge gates and retirement");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    check_info(engine);
    check_zones();
    check_teardown();
    std::puts("PASS stock IGI event defaults, 30 Misc rectangles, and fail-closed event teardown");
    check_comms_setup(engine);
    check_menu_setup(engine);
    check_hits(engine);
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
