#include "render/anim.h"
#include "sim/damage.h"
#include "render/effects.h"
#include "render/expl.h"
#include "world/fog.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "io/packman.h"
#include "sim/parts.h"
#include "sim/prereq.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "render/trail.h"
#include "sim/unitinit.h"
#include "sim/unitlist.h"
#include "sim/unitmisc.h"

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void check(EnginePlatform& engine) {
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init() && Sound_Init(0, 0), "Cannot initialize stock asset services");
    Sprite_Init();
    MLString_Init();
    require(MLString_Open("$GAME/LOCAL/MLSTRING.CFG", 0, 1), "Cannot load stock localization");
    auto& memory = engine.memory();
    auto* sprites = memory.get(LegacyRef<int>{0x0074D6A8U});
    auto* sounds = memory.get(LegacyRef<int>{0x0074D6A0U});
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("sounds", sounds),
            "Cannot register stock archive classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    Sprite_SetPackClass(sprites, sprites);
    Sound_SetPackClass(sounds, sounds);
    Sound_SetMaxCache(1024 * 1024);
    engine.bind(0x00433030U, &Sound_InitEffect);
    engine.bind(0x004C2070U, &PREREQ_Add);
    engine.bind(0x004C21A0U, &PREREQ_Remove);
    install_fog_bindings(engine);
    install_mapgrid_bindings(engine);
    install_unit_occupancy_binding(engine);
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    MP_Teams_Init();
    Trail_Init();
    Seemap_Init();
    Sortdisp_Init();
    Team_SetDefaults();
    require(Textfile_LoadDamageFile("$GAME/DEFTXT/DAMAGE.TXT", 0) &&
            Textfile_LoadEffectTypes("$GAME/DEFTXT/TRNEFF.TXT", 0) &&
            Textfile_LoadAnimationFile("$GAME/DEFTXT/ANIMATE.TXT", 0), "Cannot load unit rule dependencies");
    {
        const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> file(
            Textfile_Open("$GAME/DEFTXT/UNITS.TXT", 0), Textfile_Close);
        char token[64]{};
        require(file && Textfile_NextToken(file.get(), token, sizeof(token)) &&
                std::string_view(token) == "DefineUnitType" && Textfile_ParseUnitType(file.get()),
                "Cannot parse stock construction rig definition");
    }
    auto* rig = Units_FindType("FGConstructionCrew");
    require(rig, "Cannot find stock construction rig");
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    Mapgrid_InitRows();
    Fog_InitTerrainState("dark\\graphics\\fogtile.fog", 1, 1);

    auto* first = Units_NewAt(rig, 0, 100, 15, 15);
    auto* rival = Units_NewAt(rig, 1, 200, 14, 15);
    auto* off_map = Units_New(rig, 0, 300);
    require(Units_IdToUnitPtr(100, 0) == first && Units_IdToUnitPtr(200, 1) == rival &&
            Units_IdToUnitPtrOffMap(300, 0) == off_map, "Probe actors were not enrolled by the real constructors");

    auto& allocated = *memory.get(LegacyRef<int>{0x005D9E48U});
    const auto& free = *memory.get(LegacyRef<StoredData<UNIT_LIST_NODE>>{0x005D9E44U});
    require(!allocated && !free, "UNIT_LIST pool was not cold");
    UNIT_LIST selection, group;
    Units_ListInit(&selection);
    Units_ListInit(&group);
    const auto add = orig_fn<decltype(&Units_ListAdd)>(0x00453C10U);
    add(&selection, nullptr, 100, 1);
    add(&selection, nullptr, 300, 0);
    require(Units_ListEmpty(&selection) && !allocated, "Lookup enrolled a wrong-team or off-map unit");
    add(&selection, nullptr, 100, 0);
    auto* initial_node = selection.head.get();
    add(&selection, rival, 200, 1);
    Units_ListAppend(&selection, off_map, 300);
    require(Units_ListSize(&selection) == 3 && Units_ListGetFirst(&selection) == rival &&
            selection.head->next.get() == initial_node && selection.tail->handle.id == 300,
            "Stock prepend and append order differ");
    require(Units_ListAppendList(&group, &selection) == 3 && Units_ListAreSame(&selection, &group) &&
            group.head.get() != selection.head.get(), "Group copy did not own a separate, ordered chain");
    Units_ListValidateTeam(&group, 0);
    require(Units_ListSize(&group) == 2 && Units_ListGetFirst(&group) == first &&
            Units_ListFind(&group, 300) == group.tail.get(), "Team filter removed the wrong actor");
    Units_ListValidateTeamOnMap(&group, 0);
    require(Units_ListSize(&group) == 1 && group.head.get() == group.tail.get() &&
            Units_ListGetFirst(&group) == first, "On-map filter did not repair the group tail");
    add(&selection, first, 100, 0);
    Units_ListDelete(&selection, 100);
    require(Units_ListSize(&selection) == 3 && Units_ListFind(&selection, 100) == initial_node,
            "ID deletion removed more than the first matching node");
    Units_ListDelete(&selection, 300);
    require(selection.tail.get() == initial_node, "Tail deletion did not repair the tail");
    UNIT* removed = nullptr;
    int id = -1;
    require(Units_ListRemoveFirst(&selection, &removed, &id) && removed == rival && id == 200 &&
            Units_ListGetFirst(&selection) == first, "Removing the head did not return its stored pair");

    Units_ListAppend(&group, nullptr, 200);
    Units_ListUpdatePtrs(&group, 1);
    Units_ListValidate(&group);
    require(Units_ListSize(&group) == 1 && Units_ListGetFirst(&group) == rival, "ID-based group restore differed");
    Units_RetirePlacedActor(first);
    require(!Units_ListGetFirst(&selection) && !Units_ListFind(&selection, 100),
            "Retiring a real actor did not invalidate selection");
    Units_ListValidate(&selection);
    require(Units_ListEmpty(&selection) && !selection.head && !selection.tail, "Invalid node was not recycled");
    Units_ListAppend(&selection, rival, 999);
    require(Units_ListSize(&selection) == 1 && !Units_ListGetFirst(&selection),
            "Validation accepted a stored ID that did not match the live actor");
    Units_ListValidate(&selection);
    require(Units_ListEmpty(&selection), "Mismatched ID remained in selection");
    Units_RetirePlacedActor(rival);
    Units_RetireOffMapActor(off_map);
    Units_FlushAvailList();
    Units_ListValidate(&group);
    require(Units_ListEmpty(&group), "Group retained a released actor allocation");

    Units_ListAppend(&group, nullptr, 999);
    require(allocated == 6, "List append failed to reuse a returned node");
    Units_FlushUnitIdAvailList();
    require(allocated == 1 && !free && Units_ListSize(&group) == 1, "Pool flush retired a live list node");
    Units_ListClear(&group);
    Units_ListClose(&selection);
    Units_ListClose(&group);
    Units_FlushUnitIdAvailList();
    require(!allocated && !free && !Units_ListRemoveFirst(&group, nullptr, nullptr), "Final list teardown leaked nodes");

    Parts_FlushAvailList();
    Fog_Done();
    Mapgrid_Done();
    Line_Closedown();
    Sortdisp_FreeLists();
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
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform engine(argv[1]);
    engine.bind(0x00453C10U, &dk::Units_ListAdd);
    check(engine);
    std::puts("PASS stock actor selection/group order, validation, recycling and teardown");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
