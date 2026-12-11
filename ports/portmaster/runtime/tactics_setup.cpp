#include "tactics_setup.h"

#include "ai/ai.h"
#include "ai/ai_match.h"
#include "ai/ai_parts.h"
#include "ai/ai_team.h"
#include "ai/aibuild.h"
#include "sim/ap.h"
#include "render/anim.h"
#include "render/blend.h"
#include "sim/build.h"
#include "sim/buildid.h"
#include "world/cre.h"
#include "sim/damage.h"
#include "platform/dk_platform.h"
#include "render/effects.h"
#include "sim/endcond.h"
#include "engine_platform.h"
#include "render/expl.h"
#include "world/fog.h"
#include "world/grassfire.h"
#include "render/hlthexpl.h"
#include "audio/gamemsg.h"
#include "ui/igiinit.h"
#include "ini_profile.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "render/ovl.h"
#include "sim/orders.h"
#include "io/packman.h"
#include "render/palstuff.h"
#include "sim/partid.h"
#include "sim/parts.h"
#include "sim/prereq.h"
#include "world/path.h"
#include "world/pathsrch.h"
#include "world/pathsrch_trace.h"
#include "world/pathsrch_unit.h"
#include "core/random.h"
#include "save/save.h"
#include "world/seemap.h"
#include "sim/schedule.h"
#include "sim/squad.h"
#include "render/sprite.h"
#include "world/stratmap.h"
#include "sim/target.h"
#include "sim/team.h"
#include "world/terrain.h"
#include "io/tfbuild.h"
#include "io/tfendcnd.h"
#include "io/tfovl.h"
#include "io/tfparse.h"
#include "io/tfscen.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "world/tile.h"
#include "render/trail.h"
#include "sim/unitact.h"
#include "sim/unitid.h"
#include "sim/unitinit.h"
#include "sim/unitlist.h"
#include "sim/unitmisc.h"
#include "sim/unitproc.h"
#include "sim/unitmove.h"
#include "user_profile.h"
#include "sim/weapon.h"
#include "sim/scenario_team_fields.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <strings.h>

namespace dk::portmaster {
namespace {
constexpr std::size_t path_capacity = 0x104;
bool prefer_expansion;

char* text(std::uintptr_t va) { return reinterpret_cast<char*>(va_to_addr(va)); }

template<class T>
T& cell(std::uintptr_t va) { return *reinterpret_cast<T*>(va_to_addr(va)); }

void scenario_paths() {
    const auto* name = text(0x0074E718U);
    auto* path = text(0x0074E81CU);
    make_game_path(path, path_capacity, text(0x0074E0F8U), name, text(0x005C662CU),
                   text(0x005C6628U), text(0x005C6624U));
    make_game_path(text(0x0074E920U), path_capacity, path, text(0x005C663CU), text(0x005C6638U),
                   name, text(0x005C6630U));
    make_game_path(text(0x0074EA24U), path_capacity, path, text(0x005C664CU), text(0x005C6648U),
                   name, text(0x005C6640U));
    make_game_path(text(0x0074EB28U), path_capacity, path, text(0x005C6660U), text(0x005C665CU),
                   text(0x005C6654U), text(0x005C6650U));
}
}

void make_game_path(char* output, std::size_t capacity, const char* root, const char* part1,
                    const char* part2, const char* part3, const char* suffix) {
    std::string path(root ? root : "");
    const char* parts[]{part1, part2, part3};
    for (unsigned i = 0; i < 3; ++i) {
        if (!parts[i] || !*parts[i]) continue;
        if (!path.empty() && path.back() != '\\' && path.back() != '/' && path.back() != ':')
            path += text(0x005D4730U + i * 4U);
        path += parts[i];
    }
    if (suffix) path += suffix;
    if (path.size() >= capacity) throw std::length_error("Legacy Tactics path does not fit");
    std::memcpy(output, path.c_str(), path.size() + 1);
}

void seed_tactics_paths() {
    std::memcpy(text(0x0074D7CEU), ".", 2);
}

void set_scenario_directory(int index) {
    // The audited scenario directory table is four 13-byte rows.
    if (index < 0 || index >= 4) throw std::out_of_range("Invalid scenario directory index");
    cell<int>(0x0074E714U) = index;
    make_game_path(text(0x0074E0F8U), path_capacity, text(0x0074E1FCU),
                   text(0x005B20C8U + static_cast<unsigned>(index) * 13U),
                   text(0x005C54FCU), text(0x005C54F8U), text(0x005C54F4U));
    scenario_paths();
}

void set_scenario_name(const char* scenario) {
    const auto length = std::strlen(scenario);
    if (length >= path_capacity) throw std::length_error("Legacy scenario name does not fit");
    std::memmove(text(0x0074E718U), scenario, length + 1);
    scenario_paths();
}

void update_peer_interval(int speed) {
    const auto peer_latency = cell<std::uint32_t>(0x00715920U);
    cell<std::uint32_t>(0x0074D6C0U) = std::max(1U, peer_latency * static_cast<unsigned>(speed) / 1000U);
}

void set_game_speed(int value) {
    const auto speed = std::clamp(value, 1, 60);
    cell<int>(0x0074F28CU) = speed;
    update_peer_interval(speed);
    cell<std::uint32_t>(0x0074D6D0U) = EnginePlatform::current().milliseconds();
}

void verify_installed_editions() {
    auto& engine = EnginePlatform::current();
    if (std::string_view(text(0x0074D9D6U)) != ".\\dark")
        throw std::runtime_error("PortMaster requires HomeDir=. and GameName=dark in conf/TACTICS.CFG");
    const auto check = [&engine](const char* path) {
        auto* stream = engine.open_asset_stream(path);
        engine.close_asset_stream(stream);
    };
    for (const auto* input : {"$GAME/packman.cfg", "$GAME/packmnex.cfg",
                             "$GAME/graphics/sprites.ftg", "$GAME/graphics/spriteEx.ftg",
                             "$GAME/sndfx/sounds.ftg", "$GAME/sndfx/soundsex.ftg",
                             "$GAME/scenario/multi/2bah/tactics.mm", "$GAME/scenario/multi/2bah/2bah.map",
                             "$GAME/scenario/multi/2bah/2bah.scn"})
        check(input);
    for (const auto* name : {"ANIMATE", "BUILD", "DAMAGE", "GENERAL", "OVERLAY", "OVLEFF", "TRNEFF", "UNITS", "WEAPON"}) {
        for (const auto* rules : {"$GAME/deftxt/", "$GAME/deftxtex/"})
            check((std::string(rules) + name + ".TXT").c_str());
    }
    const auto mission = [&](const std::string& name) {
        for (const auto* ext : {".map", ".scn"})
            check(("$GAME/scenario/fixed/" + name + "/" + name + ext).c_str());
    };
    for (int i = 1; i <= 12; ++i)
        for (const auto side : {'F', 'I'})
            mission(std::string(i < 10 ? "M0" : "M") + std::to_string(i) + side);
    for (int i = 1; i <= 7; ++i)
        for (const auto* side : {"FGX", "SH"})
            mission(side + std::to_string(i));
    for (const auto* extra : {"M13T", "T1", "T2", "T3", "T4"}) mission(extra);

    char edition[32]{};
    profile_value(read_user_profile(), "DarkReignRE", "Edition", "Original", edition, sizeof(edition));
    if (::strcasecmp(edition, "Original") && ::strcasecmp(edition, "Expansion"))
        throw std::runtime_error("Unknown campaign edition in conf/TACTICS.CFG");
    prefer_expansion = ::strcasecmp(edition, "Expansion") == 0;
    cell<int>(0x0074D6F4U) = 1;
    cell<int>(0x0074D6F8U) = 1;
    cell<int>(0x0074D6FCU) = 1;
    cell<int>(0x0074D700U) = 1;
    cell<std::uint16_t>(0x0060C232U) = 1;
    cell<int>(0x0074D704U) = 0;
    Tactics_SelectCampaignRules(false);
}

void install_scenario_asset_bindings(EnginePlatform& engine) {
    engine.bind(0x004639E0U, &GameMsg_TriggerVarXY);
    engine.bind(0x0048E300U, &Save_Block_);
    engine.bind(0x0048E300U, +[](int flags, void* address, int type, std::uint32_t length) {
        Save_Block_(flags, address, type, static_cast<int>(length));
    });
    auto* pack_class = &cell<int>(0x0074D6A8U);
    PalStuff_SetPackClass(pack_class);
    Tile_SetPackClass(pack_class);
    install_blend_bindings(engine);
    install_terrain_bindings(engine);
    install_mapgrid_bindings(engine);
    install_fog_bindings(engine);
    install_unit_id_bindings(engine);
    install_unit_occupancy_binding(engine);
    install_unit_location_bindings(engine);
    install_unit_transport_trail_bindings(engine);
    install_unit_construct_queue_bindings(engine);
    install_build_minimap_bindings(engine);
    engine.bind(0x004898B0U, &AI_BuildingRemoveUnderConstruction);
    engine.bind(0x0043C450U, &Map_SetEffects);
    engine.bind(0x0043CBF0U, &Map_TileId);
    engine.bind(0x0043CD80U, &Map_SeenTileId);
    engine.bind(0x0043D090U, &Map_GetMap);
    engine.bind(0x0043DC70U, &Map_ForceRedrawNextDisplay);
    engine.bind(0x0043DCA0U, &Map_ScrollTo);
    engine.bind(0x0043DDB0U, &Map_ScrollBy);
    engine.bind(0x0043DE40U, &Map_JumpScroll);
    engine.bind(0x0043E740U, &Map_MouseViewConvert);
    engine.bind(0x00407000U, &Pathsrch_Reset);
    engine.bind(0x00473630U, &Units_SymToTypePtr);
    engine.bind(0x00473680U, &Units_GetTypePtr);
    engine.bind(0x004736C0U, &Units_UnitTypeCount);
    engine.bind(0x00472860U, &Units_New);
    engine.bind(0x004728F0U, &Units_NewInit);
    engine.bind(0x00473600U, &Units_ResetIdleDelay);
    engine.bind(0x00494690U, &Random_Sync);
    engine.bind(0x00471EC0U, &Units_ClaimTile);
    engine.bind(0x00471FF0U, &Units_UnClaimTile);
    engine.bind(0x004739E0U, &Units_SetUnitPosition);
    engine.bind(0x004A1FA0U, &Units_SOrderPickUp);
    engine.bind(0x004A1830U, &Units_SOrderConstruct);
    engine.bind(0x004A1F50U, &Units_SOrderBoardBuilding);
    engine.bind(0x004A66C0U, &Units_ProcessSOBoardBuilding);
    engine.bind(0x004A6810U, &Units_ProcessSOPickUp);
    engine.bind(0x004706C0U, &Units_CanBoardBuilding);
    engine.bind(0x004C9CF0U, &Build_HoldAvailable);
    engine.bind(0x004C9D70U, &Build_HoldHowMany);
    engine.bind(0x004C9D80U, &Build_HoldAddUnit);
    engine.bind(0x004C9DF0U, &Build_HoldEjectUnit);
    engine.bind(0x004C9FD0U, &Build_HoldEjectAll);
    engine.bind(0x004CA030U, &Build_HoldDeleteAll);
    engine.bind(0x004CA080U, &Build_HoldEjectAllCritical);
    engine.bind(0x004CA130U, &Build_HoldEjectLast);
    engine.bind(0x004A0E60U, &Units_SOrderServiceSelf);
    engine.bind(0x004A0EE0U, &Units_SOrderRepairSelf);
    engine.bind(0x004A0F70U, &Units_SOrderRearmSelf);
    engine.bind(0x004A42C0U, &Units_ProcessAutoHeal);
    engine.bind(0x004A43D0U, &Units_ProcessAutoRearm);
    engine.bind(0x004A48C0U, &Units_ProcessSOServiceSelf);
    engine.bind(0x004A4C40U, &Units_ProcessSORepairSelf);
    engine.bind(0x004A4C50U, &Units_ProcessSORearmSelf);
    engine.bind(0x004A4C60U, &Units_ProcessSOMove);
    engine.bind(0x00498F40U, &Textfile_ParseDefineRegion);
    engine.bind(0x004986A0U, &Textfile_ParseDefineSpecialForces);
    engine.bind(0x00489DF0U, &AI_SpecialForcesInit);
    engine.bind(0x00489E40U, &AI_SpecialForcesClose);
    engine.bind(0x0048A8E0U, &AI_IdToSpecialForces);
    engine.bind(0x0048A960U, &AI_SpecialForcesTrigger);
    engine.bind(0x0048A5F0U, &AI_IsSpecialForcePtr);
    engine.bind(0x0048A750U, &AI_UnitRemoveFromSpecialForces);
    engine.bind(0x00487E60U, &AI_GetMap);
    engine.bind(0x00487E70U, &AI_PartIntoTeam);
    engine.bind(0x00487FB0U, &AI_BuildingIntoTeam);
    engine.bind(0x00487FF0U, &AI_InitTeam);
    engine.bind(0x00488220U, &AI_Init);
    engine.bind(0x00488BC0U, &AI_Close);
    engine.bind(0x00488E20U, &AI_EnableTeam);
    engine.bind(0x0048AE60U, &AI_RegionTweak);
    engine.bind(0x00458250U, &AI_Parts_AddBuildingToTeam);
    engine.bind(0x004583C0U, &AI_Parts_AddUnitToTeam);
    engine.bind(0x00467CA0U, &Parts_SetDisplayInfo);
    engine.bind(0x00468EA0U, &Parts_Process);
    engine.bind(0x00467940U, +[](PART* part) { return Parts_GetDisplaySprite(part); });
    engine.bind(0x00467B20U, &Parts_UpdateDisplayRotation);
    engine.bind(0x004684C0U, &Parts_CanAttackTarget);
    engine.bind(0x00468590U, &Parts_TargetInRange);
    engine.bind(0x00468680U, &Parts_WeaponRange);
    engine.bind(0x00468790U, &Parts_AddAmmo);
    engine.bind(0x00468830U, &Parts_OrderRotate);
    engine.bind(0x00468930U, &Parts_OrderFire);
    engine.bind(0x00468B10U, &Parts_OrderFireOnce);
    engine.bind(0x00468C10U, &Parts_OrderMoveAndRotate);
    engine.bind(0x00468CF0U, &Parts_SetAnimation);
    engine.bind(0x00468E10U, &Parts_StopAnimation);
    engine.bind(0x00468E70U, &Parts_AnimationDone);
    engine.bind(0x00469D80U, &Parts_TriggerHealthExplosions);
    engine.bind(0x00469D20U, &Parts_SetOrientation);
    engine.bind(0x00469F50U, &Parts_AvailablePart);
    engine.bind(0x00469FA0U, &Parts_AmmoMax);
    engine.bind(0x0046A000U, &Parts_AmmoLeft);
    engine.bind(0x0046FEE0U, &Units_AmmoLeft);
    engine.bind(0x0046FF10U, &Units_AmmoMax);
    engine.bind(0x00452F10U, &Expl_MakeExplosion);
    engine.bind(0x00453990U, &Expl_ValidExpl);
    engine.bind(0x004539D0U, &Expl_TerminateExpl);
    engine.bind(0x00450740U, &Weapon_UnitShootable);
    engine.bind(0x00450810U, &Weapon_CanShoot);
    engine.bind(0x00450960U, &Weapon_TargetInRange);
    engine.bind(0x00450330U, &Projectile_Free);
    engine.bind(0x00450360U, &Projectile_Unlink);
    engine.bind(0x00452A30U, &ProjectileId_Clear);
    engine.bind(0x00452A60U, &ProjectileId_Setup);
    engine.bind(0x00452A90U, &ProjectileId_Valid);
    engine.bind(0x00452AF0U, &ProjectileId_Ptr);
    engine.bind(0x00452B50U, &ProjectileId_Id);
    engine.bind(0x0046CDF0U, &Units_VeteranToNewUnit);
    engine.bind(0x0046E6E0U, &Units_HoldDropLast);
    engine.bind(0x0046E4A0U, &Units_HoldHowMany);
    engine.bind(0x0046E4B0U, &Units_HoldDropAll);
    engine.bind(0x0046E560U, &Units_HoldDeleteAll);
    engine.bind(0x0046E5C0U, &Units_HoldDropAllCritical);
    engine.bind(0x0046ED40U, &Units_AddAmmo);
    engine.bind(0x004CAE20U, &Build_EfficiencyPercentage);
    engine.bind(0x00416E00U, &Units_UpdatePickUp);
    engine.bind(0x00416E30U, &Units_UpdateSpecialGroupLOSUser);
    engine.bind(0x004175B0U, &Units_UpdateSpecialGroupAggressionUser);
    engine.bind(0x00417F50U, &Units_UpdateBoost);
    engine.bind(0x0046E7D0U, &Units_SetHitpoints);
    engine.bind(0x0046E8F0U, &Units_ChangeUnitType);
    engine.bind(0x004700B0U, &Units_DoAlternateState);
    engine.bind(0x004704A0U, &Units_PlayAnimation);
    engine.bind(0x00470500U, &Units_AnimationDone);
    engine.bind(0x00453CB0U, &Units_ListDelete);
    engine.bind(0x00453BB0U, &Units_ListInit);
    engine.bind(0x00453C10U, &Units_ListAdd);
    engine.bind(0x00453E20U, &Units_ListAppendList);
    engine.bind(0x004540A0U, &Units_ListFind);
    engine.bind(0x004540D0U, &Units_ListClear);
    engine.bind(0x00454250U, &Units_ListGetFirst);
    engine.bind(0x00464100U, &BuildId_Valid);
    engine.bind(0x00473B10U, &Units_AddToMap);
    engine.bind(0x00473CD0U, &Units_RemoveFromMap);
    engine.bind(0x004733B0U, &Units_ActuallyDelete);
    engine.bind(0x004735E0U, &Units_Delete);
    engine.bind(0x004735F0U, &Units_DeleteKeepPtr);
    engine.bind(0x00489000U, &AI_UnitAdd);
    engine.bind(0x00488F30U, &AI_IsAITeam);
    engine.bind(0x00489050U, &AI_UnitAppeared);
    engine.bind(0x00489410U, &AI_UnitRemove);
    engine.bind(0x00489680U, &AI_UnitConstructing);
    engine.bind(0x00489690U, &AI_UnitNotConstructing);
    engine.bind(0x004896A0U, &AI_BuildingCommenced);
    engine.bind(0x00489710U, &AI_BuildingCompleted);
    engine.bind(0x00489780U, &AI_BuildingUpgradeCompleted);
    engine.bind(0x00489BA0U, &AI_SpentCreditRemove);
    engine.bind(0x00489D40U, &AI_UnspentCreditAdd);
    engine.bind(0x00489D70U, &AI_UnspentCreditRemove);
    engine.bind(0x00489DC0U, &AI_UnspentCredits);
    engine.bind(0x00441B50U, &Units_DoMorphUnit);
    engine.bind(0x00441C60U, &Units_DoMorphOverlay);
    engine.bind(0x004424A0U, &Units_ProcessOrderState);
    install_unitmove_bindings(engine);
    engine.bind(0x00406540U, &Pathsrch_UnitAllowed);
    engine.bind(0x00406670U, &Pathsrch_CloseEnoughRadius);
    engine.bind(0x00408F30U, &Pathsrch_ContinueTraceSearch);
    engine.bind(0x00406E90U, &Pathsrch_Init);
    engine.bind(0x00406F50U, &Pathsrch_Shutdown);
    engine.bind(0x00407220U, &Pathsrch_ProcessQueue);
    engine.bind(0x004099A0U, &Pathsrch_PrepareLine);
    engine.bind(0x004055A0U, &Path_CleanUp);
    engine.bind(0x00405610U, &Path_Init);
    engine.bind(0x00405670U, &Path_Shutdown);
    engine.bind(0x00405810U, &Path_New);
    engine.bind(0x00405820U, &Path_Clear);
    engine.bind(0x00405890U, &Path_Push);
    engine.bind(0x00405D40U, &Path_Pop);
    engine.bind(0x00405E70U, &Path_Peek);
    engine.bind(0x0047E2C0U, &Endcond_CheckMoveUnitsToRegion);
    engine.bind(0x0047E380U, &Endcond_CheckDestroyBuilding);
    engine.bind(0x0047E640U, &Endcond_CheckDestroyUnit);
    engine.bind(0x0047E7C0U, &Endcond_CheckCaptureUnit);
    engine.bind(0x0047DF70U, &Endcond_CheckBuildBuilding);
    engine.bind(0x0047E0B0U, &Endcond_CheckBeginBuildBuilding);
    engine.bind(0x0047EE50U, &Endcond_CheckCriteria);
    engine.bind(0x0047DA30U, &Endcond_CheckEnemyInRegion);
    engine.bind(0x0047DB90U, &Endcond_CheckTeamInRegion);
    engine.bind(0x0047DD00U, &Endcond_CheckInRegion);
    engine.bind(0x0047F840U, &Endcond_EnterState);
    engine.bind(0x0047FD10U, &Endcond_ProcessCondTree);
    engine.bind(0x00480210U, &Endcond_CheckEndCond);
    engine.bind(0x0047D430U, &Endcond_Init);
    engine.bind(0x00480390U, &Endcond_InitStates);
    engine.bind(0x00480440U, &Endcond_LoadAIPs);
    engine.bind(0x0048AFD0U, &AI_AIPInit);
    engine.bind(0x0048B020U, &AI_AIPLoad);
    engine.bind(0x0048B160U, &AI_AIPSwitch);
    engine.bind(0x0048B1F0U, &AI_AIPClose);
    engine.bind(0x004256F0U, &Strategy_Map_New);
    engine.bind(0x00425750U, &Strategy_Map_Delete);
    engine.bind(0x00462390U, &Grassfire_Init);
    engine.bind(0x00462420U, &Grassfire_Xform);
    engine.bind(0x00462780U, &Grassfire_Trash);
    engine.bind(0x00477870U, &AI_Team_New);
    engine.bind(0x00477960U, &AI_Team_Delete);
    engine.bind(0x00477CD0U, &AI_Team_Assign_AIP);
    install_ai_team_tick_bindings(engine);
    engine.bind(0x00477520U, &AITeam_TargetsNew);
    engine.bind(0x00477600U, &AITeam_TargetsDelete);
    engine.bind(0x004776A0U, &AI_Team_Initialize_Regions_Of_Control);
    engine.bind(0x004777E0U, &AI_Team_Trash_Regions_Of_Control);
    engine.bind(0x0044F080U, &AIBuild_Init);
    install_aibuild_tick_bindings(engine);
    engine.bind(0x0044A7C0U, &AIBuild_UnassignedCCAdd);
    engine.bind(0x0044A980U, &AIBuild_UnassignedTransportAdd);
    engine.bind(0x0044ADF0U, &AIBuild_ResourceConsumerAdd);
    engine.bind(0x00435B30U, &AP_IsEnabled);
    engine.bind(0x00435B40U, &AP_Init);
    engine.bind(0x00435C00U, &AP_Close);
    engine.bind(0x00435DE0U, &AP_AddBuilding);
    engine.bind(0x004363E0U, &AP_SetPrimaryBuilding);
    engine.bind(0x00436670U, &AP_BeginConstructUnit);
    engine.bind(0x00436750U, &AP_EndConstructUnit);
    engine.bind(0x004368A0U, &AP_QueueStatus);
    engine.bind(0x00436B70U, &AP_PauseConstructQueue);
    engine.bind(0x00436E50U, &AP_UnpauseConstructQueue);
    engine.bind(0x00437380U, &AP_IsAnyConstructQueuePaused);
    engine.bind(0x004374E0U, &AP_EfficiencyPercentage);
    engine.bind(0x00437600U, &AP_PrimaryMakerOfThisUnitType);
    engine.bind(0x00437710U, &AP_GetSpecificMakeList);
    engine.bind(0x004C3900U, &Build_Available);
    engine.bind(0x004C3A40U, &Build_UpdateActionIndicator);
    engine.bind(0x004C3DE0U, &Build_ChangeOrder);
    engine.bind(0x004C93D0U, &Build_DoDamaged);
    engine.bind(0x004C55A0U, &Build_ConstructUnit);
    engine.bind(0x004C6E00U, &Build_DoPackBuilding);
    engine.bind(0x004C7050U, &Build_DoUnpackBuilding);
    engine.bind(0x004D4A50U, &Orders_QueuePackBuilding);
    engine.bind(0x004CAAC0U, &Build_UpgradeBuilding);
    engine.bind(0x004C5970U, &Build_TileIsBuilding);
    engine.bind(0x004C59F0U, &Build_IsSolidBuildingAtXY);
    engine.bind(0x004CBA00U, &Build_CalcAttackPos);
    engine.bind(0x004CBB90U, &Build_CalcBuildingPos);
    engine.bind(0x004C7950U, &Build_ProcessUnitConstruction);
    engine.bind(0x004C9B40U, &Build_GetFreeMaker);
    engine.bind(0x004CC530U, &Build_IsPaused);
    engine.bind(0x004CC510U, &Build_PauseConstruction);
    engine.bind(0x004CC520U, &Build_UnpauseConstruction);
    engine.bind(0x004CC540U, &Build_CancelConstruction);
    engine.bind(0x004D4310U, &Orders_QueueConstructUnit);
    engine.bind(0x004D2440U, &Orders_QueueFireAtGround);
    engine.bind(0x004D2E90U, &Orders_QueueFireAtUnit);
    engine.bind(0x004D3050U, &Orders_QueueFireAtBuilding);
    engine.bind(0x004D48D0U, &Orders_QueuePauseConstruct);
    engine.bind(0x004D4950U, &Orders_QueueUnpauseConstruct);
    engine.bind(0x004D49D0U, &Orders_QueueCancelConstruct);
    engine.bind(0x004D47D0U, &Orders_QueueUpgradeBuilding);
    engine.bind(0x004CB130U, +[](BUILDING* building) { return Build_CanUpgrade(building); });
    engine.bind(0x004C5C50U, &Build_CanUnitBuildHere);
    engine.bind(0x004CBF20U, &Build_FindRepairBuilding);
    engine.bind(0x004CC0F0U, &Build_FindRearmBuilding);
    engine.bind(0x004CC850U, &Build_UnitQueueGetLocation);
    engine.bind(0x004CC970U, &Build_UnitQueueValidateRemoveUnit);
    engine.bind(0x004CCC10U, &Build_UnitQueueAddUnit);
    engine.bind(0x004CCCF0U, &Build_UnitQueueRemoveUnit);
    engine.bind(0x004CCD00U, &Build_UnitQueueBuildingRemoved);
    engine.bind(0x004CCDC0U, &Build_UnitQueueCleanUp);
    engine.bind(0x004CD080U, &Build_UnitQueueGetClosestUnit);
    engine.bind(0x0045B900U, &AI_Match_Team_Unit_Strength_Recalculate);
    engine.bind(0x0045B970U, &AI_Match_Init);
    engine.bind(0x0045BAB0U, &AI_Match_Team_Init);
    engine.bind(0x0045BB00U, &AI_Match_Get_Unit_Strength);
#define BIND_TACTICS_HOOK(address, name, object) engine.bind(address, &name);
    DK_LINKLIST_HOOKS(BIND_TACTICS_HOOK)
    DK_SQUAD_HOOKS(BIND_TACTICS_HOOK)
    DK_TARGET_HOOKS(BIND_TACTICS_HOOK)
#undef BIND_TACTICS_HOOK
    engine.bind(0x004257B0U, &PartId_Clear);
    engine.bind(0x004257E0U, &PartId_Setup);
    engine.bind(0x00425810U, &PartId_Valid);
    engine.bind(0x00425870U, &PartId_Ptr);
    engine.bind(0x004A3BD0U, &Units_Tactical_Hit_Response);
    engine.bind(0x00470320U, &Units_CanShootAnyFlyer);
    engine.bind(0x004703E0U, &Units_CanShootAnyGround);
    engine.bind(0x00470770U, &Units_Can_Reach_X_Y);
    engine.bind(0x004967B0U, &Schedule_Planning_Status_Reset);
    engine.bind(0x00496800U, &Schedule_Clean_Up);
    engine.bind(0x00497CE0U, &Schedule_Allocate_Remaining_Troops);
    engine.bind(0x00497FD0U, &Schedule_Send_Groups_On_Missions);
    engine.bind(0x0047D110U, &Endcond_DeadItemCheckSingleUnit);
    engine.bind(0x0047D1A0U, &Endcond_DeadItemCheckSingleBuilding);
    engine.bind(0x0047D230U, &Endcond_DeadItemCheckCriteria);
    engine.bind(0x0047D2D0U, &Endcond_DeadItemCheckCondition);
    engine.bind(0x0047D3A0U, &Endcond_DeadItemAdd);
    engine.bind(0x0047E420U, &Endcond_CheckTeamDestroyBuilding);
    engine.bind(0x0047E6F0U, &Endcond_CheckTeamDestroyUnit);
    engine.bind(0x00401280U, &CRE_Get_Region_For_X_Y);
    engine.bind(0x00401430U, &CRE_X_Y_Valid_For_Mobility);
    engine.bind(0x00401670U, &CRE_Init);
    engine.bind(0x00401880U, &CRE_Shutdown);
    engine.bind(0x00455190U, &MP_Teams_Place_Unit);
    engine.bind(0x004552A0U, &MP_Teams_Place_Starting_Units);
    engine.bind(0x00455330U, &MP_Teams_Place_All_Teams_Default_Starting_Units);
    engine.bind(0x004802E0U, &Endcond_GrabCurrentState);
    engine.bind(0x0047ECD0U, &Endcond_CheckDefaultWinCond);
    engine.bind(0x0047EB70U, &Endcond_CheckKillAll);
    engine.bind(0x0047EC30U, &Endcond_CheckKillAllAndAllies);
    engine.bind(0x0047E8D0U, &Endcond_CheckKillTeamUnits);
    engine.bind(0x0047E910U, &Endcond_CheckDestroyTeamBuildings);
    engine.bind(0x0047EA30U, &Endcond_CheckKillEnemyUnits);
    engine.bind(0x0047EAD0U, &Endcond_CheckDestroyEnemyBuildings);
    engine.bind(0x00474250U, &Units_PostScenarioLoadProcessing);
    engine.bind(0x00456710U, &Trail_AddWaypoint);
    engine.bind(0x00457250U, &Seemap_Init);
    engine.bind(0x00457270U, &Seemap_Get);
    engine.bind(0x004573D0U, &Seemap_Unget);
    engine.bind(0x004574B0U, &Seemap_Bytemap);
    engine.bind(0x00468000U, &Parts_New);
    engine.bind(0x00468350U, &Parts_Delete);
    engine.bind(0x004677B0U, &Parts_GetDisplayPos);
    engine.bind(0x00467AC0U, &Parts_UpdateDisplayPos);
    engine.bind(0x004C65F0U, &Build_MaybeUnFogAll);
    engine.bind(0x004CDE90U, &Build_CanBuildHere);
    engine.bind(0x004C91E0U, &Build_FindNearestSuitableOneOfType);
    engine.bind(0x004CADC0U, &Build_BuildingWithBayAt);
    engine.bind(0x004C4340U, &Build_ChangeStoredResource);
    engine.bind(0x004C3D20U, &Build_UpdateAnimation);
    engine.bind(0x004754E0U, &Ovl_SetRenderType);
    engine.bind(0x00475500U, &Ovl_SetFrame);
    engine.bind(0x00475580U, &Ovl_GetFrame);
    engine.bind(0x00475860U, &Ovl_UpdateOverlayAndMiniBuildingVisibility);
    engine.bind(0x00475D80U, &Ovl_UpdateAnimation);
    engine.bind(0x00475F00U, &Ovl_PlayAnimation);
    engine.bind(0x004C10B0U, &PREREQ_Init);
    engine.bind(0x004C1D60U, &PREREQ_Done);
    engine.bind(0x004C2070U, &PREREQ_Add);
    engine.bind(0x004C21A0U, &PREREQ_Remove);
    engine.bind(0x00498060U, &Healthexpl_Add);
    engine.bind(0x004980E0U, &Healthexpl_FreeList);
    engine.bind(building_equivalence_add_va, &MP_Teams_Add_Equivalent_Buildings);
    engine.bind(building_equivalence_resolve_va, &MP_Teams_Convert_Equivalents_To_Buildingtypeptrs);
    engine.bind(0x00410380U, &Tactics_SetTerrainName);
    engine.bind(0x00410680U, &Tactics_PostScenarioLoadProcessing);
    engine.bind(0x004110B0U, &Tactics_TimingReset);
    engine.bind(0x0040D7B0U, &Tactics_LoadPackConfigFiles);
    engine.bind(0x00405040U, &Palstuff_Init);
    engine.bind(0x00418B70U, &Tile_Init);
    engine.bind(0x004019A0U, &Team_GetLowestCommonRelation);
    engine.bind(0x00401BB0U, &Team_SetRelation);
    engine.bind(0x0040CD00U, &Tactics_SetScenarioDir);
    engine.bind(0x004102C0U, &Tactics_SetScenarioName);
    engine.bind(0x00411280U, &Tactics_SetGameSpeed);
}
} // namespace dk::portmaster

namespace dk {
bool Tactics_ExpansionInstalled() { return portmaster::cell<int>(0x0074D6F4U) != 0; }
bool Tactics_ExpansionEditionSelected() {
    return Tactics_ExpansionInstalled() && portmaster::prefer_expansion;
}
void Tactics_SelectEdition(bool expansion) {
    if (expansion && !Tactics_ExpansionInstalled())
        throw std::runtime_error("The staged Expansion data has not been verified");
    const portmaster::ProfileUpdate update{"DarkReignRE", "Edition", expansion ? "Expansion" : "Original"};
    portmaster::write_user_profile(std::span(&update, 1));
    portmaster::prefer_expansion = expansion;
}
void Tactics_SelectCampaignRules(bool expansion) {
    auto& memory = portmaster::EnginePlatform::current().memory();
    portmaster::store_word(memory.resolve(0x00618B7DU, 4), expansion ? 10U : 0U);
    portmaster::cell<StoredData<const char>>(0x0074DDE8U) =
        portmaster::text(expansion ? 0x0074DCE2U : 0x0074DBDEU);
    set_packman_edition(expansion);
}
void Tactics_ApplyScenarioEdition(bool expansion) {
    Tactics_SelectCampaignRules(expansion);
    portmaster::cell<int>(0x0074D704U) = expansion;
    for (int team = 0; team < ScenarioTeamFields::count; ++team)
        ScenarioTeamFields::get<ScenarioTeamFields::unrestricted_side>(team) = expansion;
}

void Tactics_PrepareScenarioTeams(int human, int side) {
    if (human < 0 || human >= ScenarioTeamFields::count - 1 || side < -1 || side >= 6)
        throw std::invalid_argument("Invalid scenario player team or faction");
    portmaster::cell<int>(0x0074D664U) = human;
    Team_SetDefaults();
    if (side >= 0) Team_SetSide(human, side);
    Team_InitTeamData();
}
int Tactics_CDOk() { return portmaster::cell<int>(0x0074D6FCU); }
void Tactics_SetScenarioDir(int index) { portmaster::set_scenario_directory(index); }
void Tactics_SetScenarioName(const char* name) { portmaster::set_scenario_name(name); }
void __fastcall Utils_MakeFN(char* output, const char* root, const char* part1, const char* part2,
                             const char* part3, const char* suffix) {
    portmaster::make_game_path(output, 0x104, root, part1, part2, part3, suffix);
}
void Tactics_SetGameSpeed(int speed) { portmaster::set_game_speed(speed); }
void Tactics_TimingReset(std::uint8_t reset_network) {
    using namespace portmaster;
    const auto speed = cell<int>(0x0074F28CU);
    if (speed < 1 || speed > 60) throw std::logic_error("Invalid scenario game speed");
    const auto now = EnginePlatform::current().milliseconds();
    auto& previous = cell<int>(0x005C54D4U);
    if (previous != speed) {
        previous = speed;
        cell<std::uint32_t>(0x0074D6D0U) = now;
        cell<int>(0x0074D6CCU) = 10;
        cell<int>(0x0074D6C4U) = 1000 / speed;
    }
    if (reset_network) {
        update_peer_interval(speed);
        cell<std::array<int, 6>>(0x0074D6D4U) = {0, 0, 1, 1, 1, 0};
        cell<int>(0x0074D6CCU) = 10;
        cell<int>(0x0074D6C4U) = 1000 / speed;
    }
}
void Tactics_SetTerrainName(const char* name) {
    using namespace portmaster;
    const auto* root = text(0x0074D9D6U);
    char directory[path_capacity]{};
    unsigned delta = 0;
    if (!PackMan_GetTerrainDir(root, text(0x005C6664U), name, directory, sizeof(directory))) {
        if (!PackMan_GetTerrainDir(root, text(0x005C66A4U), name, directory, sizeof(directory)))
            throw std::runtime_error("Cannot resolve stock terrain " + std::string(name));
        delta = 0x3C;
    }
    const auto length = std::strlen(name);
    if (length >= 13) throw std::length_error("Legacy terrain name does not fit");
    auto* terrain = text(0x0074EC2CU);
    std::memmove(terrain, name, length + 1);
    make_game_path(text(0x0074EC39U), path_capacity, directory, text(0x005C6680U + delta),
                   text(0x005C667CU + delta), text(0x005C6678U + delta), text(0x005C6674U + delta));
    make_game_path(text(0x0074ED3DU), path_capacity, directory, text(0x005C6690U + delta),
                   text(0x005C668CU + delta), terrain, text(0x005C6684U + delta));
    make_game_path(text(0x0074EE41U), path_capacity, directory, text(0x005C66A0U + delta),
                   text(0x005C669CU + delta), terrain, text(0x005C6694U + delta));
}
void Tactics_LoadPackConfigFiles() {
    using namespace portmaster;
    for (std::uintptr_t va = 0x0074D6A0U; va <= 0x0074D6B0U; va += 4)
        PackMan_ClearClassPacks(&cell<int>(va));
    constexpr std::uintptr_t roots[]{0x0074D9D6U, 0x0074EC39U, 0x0074E81CU};
    constexpr std::uintptr_t configs[]{0x005C590CU, 0x005C5918U, 0x005C5924U, 0x005C5930U, 0x005C5940U, 0x005C5950U};
    for (unsigned i = 0; i < std::size(configs); ++i) PackMan_AddConfig(text(roots[i % 3]), text(configs[i]));

    MLString_CloseAddons();
    if (cell<int>(0x0074D704U) && !MLString_Open("$GAME/local/MlstrnEx.cfg", 0, 0))
        throw std::runtime_error("Cannot load stock Expansion localization");

    char name[path_capacity]{};
    make_game_path(name, sizeof(name), text(0x0074EC39U), text(0x005C58FCU), text(0x005C58F8U),
                   text(0x0074D7A7U), text(0x005C58F4U));
    MLString_Open(name, 0, 0);
    MLString_Open(name, 1, 0);
    make_game_path(name, sizeof(name), text(0x0074E81CU), text(0x005C5908U), text(0x005C5904U),
                   text(0x0074D7A7U), text(0x005C5900U));
    MLString_Open(name, 0, 0);
}

namespace {
void load_scenario_text(const char* name, int apply_patches, TacticsTextLoader load, bool require_nonempty) {
    using namespace portmaster;
    if (!name || !*name || !load) throw std::invalid_argument("Invalid scenario definition loader");
    char path[path_capacity]{};
    const auto attempt = [&](const char* filename, bool packed, bool patch = false) {
        if (require_nonempty && !patch) {
            const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> parser(
                Textfile_Open(filename, packed), Textfile_Close);
            char token[64]{};
            if (parser && !Textfile_NextToken(parser.get(), token, sizeof(token)))
                throw std::runtime_error(std::string("Empty stock scenario definition ") + filename);
        }
        if (load(filename, packed)) return true;
        if (Textfile_SourceExists(filename, packed))
            throw std::runtime_error(std::string("Cannot parse stock scenario definition ") + filename);
        return false;
    };
    const auto loose = [&](const char* root, std::uintptr_t recipe, const char* filename, bool patch = false) {
        if (!root || !*root) return false;
        make_game_path(path, sizeof(path), root, text(recipe + 8), text(recipe + 4), filename, text(recipe));
        return attempt(path, false, patch);
    };
    const auto* scenario = text(0x0074E81CU);
    const auto* terrain = text(0x0074EC39U);
    const char* defaults = cell<StoredData<const char>>(0x0074DDE8U);
    if (!loose(scenario, 0x005C642CU, name) && !attempt(name, true) &&
        !loose(terrain, 0x005C6438U, name) && !loose(defaults, 0x005C6444U, name))
        throw std::runtime_error(std::string("Cannot load stock scenario definition ") + name);
    if (!apply_patches) return;

    std::string patch(name);
    const auto extension = patch.find_last_of('.');
    const auto separator = patch.find_last_of("\\/");
    if (extension != std::string::npos && (separator == std::string::npos || extension > separator))
        patch.resize(extension);
    patch += text(0x005C6524U);
    loose(terrain, 0x005C652CU, patch.c_str(), true);
    attempt(patch.c_str(), true, true);
    loose(scenario, 0x005C659CU, patch.c_str(), true);
}
} // namespace

void Tactics_DoTextFile(const char* name, int apply_patches, TacticsTextLoader load) {
    load_scenario_text(name, apply_patches, load, false);
}

void Tactics_LoadScenarioEffectDefinitions(void (*progress)(const char*)) {
    using namespace portmaster;
    Effects_Init();
    try {
        if (progress) progress(text(0x005C671CU));
        load_scenario_text(text(0x0074D759U), 1, &Textfile_LoadEffectTypes, true);
        if (!Effects_TypeCount()) throw std::runtime_error("TRNEFF supplied no movement effect types");
        if (progress) progress(text(0x005C6730U));
        load_scenario_text(text(0x0074D773U), 1, &Textfile_LoadOvlEffects, true);
    } catch (...) {
        Effects_Shutdown();
        throw;
    }
}

void Tactics_LoadScenarioAnimationDefinitions(void (*progress)(const char*)) {
    using namespace portmaster;
    Expl_Init();
    Anim_Init();
    Sprite_SetPackClass(&cell<int>(0x0074D6A8U), &cell<int>(0x0074D6ACU));
    try {
        if (progress) progress(text(0x005C674CU));
        Tactics_DoTextFile(text(0x0074D732U), 1, &Textfile_LoadAnimationFile);
    } catch (...) {
        Expl_Init();
        Anim_Init();
        throw;
    }
}

void Tactics_LoadScenarioDamageDefinitions(void (*progress)(const char*)) {
    using namespace portmaster;
    Damage_Init();
    try {
        if (progress) progress(text(0x005C6764U));
        Tactics_DoTextFile(text(0x0074D74CU), 1, &Textfile_LoadDamageFile);
    } catch (...) {
        Damage_Close();
        throw;
    }
}

void Tactics_LoadScenarioWeaponDefinitions(void (*progress)(const char*)) {
    using namespace portmaster;
    Weapon_Init();
    try {
        if (progress) progress(text(0x005C6778U));
        Tactics_DoTextFile(text(0x0074D78DU), 1, &Textfile_LoadWeaponFile);
    } catch (...) {
        Weapon_Close();
        throw;
    }
}

void Tactics_CloseScenarioUnitDefinitions() {
    MP_Teams_Delete();
    Units_ResetTypeRegistry();
    Parts_ResetTypeRegistry();
}

void Tactics_LoadScenarioUnitDefinitions(void (*progress)(const char*)) {
    using namespace portmaster;
    Tactics_CloseScenarioUnitDefinitions();
    MP_Teams_Init();
    try {
        if (progress) progress(text(0x005C678CU));
        load_scenario_text(text(0x0074D780U), 1, &Textfile_LoadUnitTypes, true);
        MP_Teams_Convert_Equivalents_To_Unittypeptrs();
    } catch (...) {
        Tactics_CloseScenarioUnitDefinitions();
        throw;
    }
}

void Tactics_LoadScenarioOverlayDefinitions(void (*progress)(const char*)) {
    using namespace portmaster;
    Ovl_DeleteAllOverlayTypes();
    try {
        orig_fn<void (__fastcall*)()>(0x00405550U)();
        if (progress) progress(text(0x005C67A0U));
        load_scenario_text(text(0x0074D766U), 1, &Textfile_LoadOvlTypes, true);
    } catch (...) {
        Ovl_DeleteAllOverlayTypes();
        throw;
    }
}

void Tactics_CloseScenarioBuildingDefinitions() {
    MP_Teams_ResetBuildingEquivalences();
    Build_Close();
}

void Tactics_LoadScenarioBuildingDefinitions(void (*progress)(const char*)) {
    using namespace portmaster;
    Tactics_CloseScenarioBuildingDefinitions();
    Build_Init();
    try {
        if (progress) progress(text(0x005C67B4U));
        load_scenario_text(text(0x0074D73FU), 1, &Textfile_LoadBuildingTypes, true);
        MP_Teams_Convert_Equivalents_To_Buildingtypeptrs();
    } catch (...) {
        Tactics_CloseScenarioBuildingDefinitions();
        throw;
    }
}

void Tactics_CloseScenarioDefinitions() {
    Tactics_CloseScenarioBuildingDefinitions();
    Ovl_DeleteAllOverlayTypes();
    Tactics_CloseScenarioUnitDefinitions();
    Weapon_Close();
    Damage_Close();
    Expl_Init();
    Anim_Init();
    Effects_Shutdown();
    Textfile_ClearScenarioTeamScriptNames();
    orig_fn<void (*)()>(0x00463A50U)();
}
} // namespace dk
