#include "ai/ai_match.h"
#include "ai/aip_records.h"
#include "render/anim.h"
#include "sim/damage.h"
#include "render/effects.h"
#include "render/expl.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "io/packman.h"
#include "io/parse_it.h"
#include "sim/part_type_record.h"
#include "sim/parts.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "io/tfovl.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "sim/unit_actor_record.h"
#include "sim/unitinit.h"
#include "sim/weapon.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;
using Row = float[unit_type_capacity];

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

auto& memory() { return EnginePlatform::current().memory(); }

template<class T> T& data(LegacyWord va) { return *memory().get(LegacyRef<T>{va}); }

void path(LegacyWord va, const char* value) {
    const auto size = std::strlen(value) + 1;
    std::memcpy(memory().resolve(va, size), value, size);
}

void load_definitions(EnginePlatform& engine) {
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "initialize stock packs");
    Sprite_Init();
    MLString_Init();
    require(Sound_Init(0, 0) && MLString_Open("$GAME\\LOCAL\\MLSTRING.CFG", 0, 1), "stock sound and strings");
    auto* sprites = &data<int>(0x0074D6A8U);
    auto* sounds = &data<int>(0x0074D6A0U);
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("sounds", sounds),
            "register stock pack classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    Sprite_SetPackClass(sprites, sprites);
    Sound_SetPackClass(sounds, sounds);
    Sound_SetMaxCache(1024 * 1024);
    engine.bind(0x00433030U, &Sound_InitEffect);
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    Weapon_Init();
    MP_Teams_Init();
    require(Textfile_LoadDamageFile("$GAME\\deftxt\\DAMAGE.TXT", 0) &&
            Textfile_LoadEffectTypes("$GAME\\deftxt\\TRNEFF.TXT", 0) &&
            Textfile_LoadAnimationFile("$GAME\\deftxt\\ANIMATE.TXT", 0) &&
            Textfile_LoadWeaponFile("$GAME\\deftxt\\WEAPON.TXT", 0) &&
            Textfile_LoadUnitTypes("$GAME\\deftxt\\UNITS.TXT", 0) && Units_UnitTypeCount() == 112,
            "load real stock weapon, part and unit definitions");
}

void close_definitions() {
    MP_Teams_Delete();
    Units_ResetTypeRegistry();
    Parts_ResetTypeRegistry();
    Weapon_Close();
    Expl_Init();
    Anim_Init();
    Damage_Close();
    Effects_Shutdown();
    Sound_ClearInitialisedEffects();
    Sound_Close();
    MLString_Shutdown();
    Sprite_Done();
    PackMan_Done();
}

void stock_weights(AIP& aip) {
    path(0x0074E81CU, "$GAME\\scenario\\FIXED\\M01F");
    path(0x0074DFF4U, "$GAME\\aip");
    std::fill_n(aip.unit_weights, AIP::type_count, 1.0f);
    const std::unique_ptr<IParseDomain, decltype(&IParse_Trash_Domain)> input(IParse_New_Domain(), IParse_Trash_Domain);
    require(!IParse_Parse_File("$GAME\\scenario\\FIXED\\M01F\\m01f.aip", input.get()), "read stock AIP weights");
    int error = 0;
    const auto count = IParse_Get_Struct_Array_Element_Count(input.get(), "My_Matchings", &error);
    require(!error && count == 2, "stock matching row count");
    char key[80]{}, symbol[80]{};
    for (int i = 0; i < count; ++i) {
        std::snprintf(key, sizeof(key), "My_Matchings[%d].unit_name", i);
        require(IParse_Get_Runtime_String_Field(input.get(), key, &error, symbol) && !error, "read stock unit symbol");
        auto* unit = Units_FindType(symbol);
        require(unit, "find weighted stock unit");
        std::snprintf(key, sizeof(key), "My_Matchings[%d].multiplier", i);
        aip.unit_weights[unit->index] = static_cast<float>(IParse_Get_Runtime_Float_Field(input.get(), key, &error));
        require(!error, "read stock unit multiplier");
    }
}

void check(EnginePlatform& engine) {
    engine.bind(0x0045B900U, &AI_Match_Team_Unit_Strength_Recalculate);
    const auto recalculate =
        engine.find_function<decltype(&AI_Match_Team_Unit_Strength_Recalculate)>(0x0045B900U);
    require(recalculate != nullptr, "typed strength recalculation binding");
    auto* mercenary = Units_FindType("FGMercenary");
    auto* rig = Units_FindType("FGConstructionCrew");
    auto* saboteur = Units_FindType("FGSaboteur");
    require(mercenary && rig && saboteur, "real stock mercenary, rig and saboteur definitions");
    int damage{}, period{};
    AI_Match_Get_Weapon_Details(mercenary, &damage, &period);
    require(damage == 11 && period == 11 && AI_Match_Get_Unit_Type_Per_Hitpoint_Strength(mercenary) == 1.0f,
            "stock RailGun offense/period");
    auto* part = mercenary->part_types[0].get();
    auto* rail = Weapon_FindType("RailGun");
    auto* alternate = Weapon_FindType("DoubleRailGun");
    require(part && rail && alternate, "stock ordered weapon slot inputs");
    const auto first = part->weapons[0], second = part->weapons[1], third = part->weapons[2];
    const int slots = part->weapon_count, authored_damage = rail->offense.base, authored_period = rail->field_54;
    part->weapon_count = 3;
    part->weapons[0].type = nullptr;
    part->weapons[1].type = rail;
    part->weapons[2].type = alternate;
    rail->offense.base = -13;
    rail->field_54 = 0;
    AI_Match_Get_Weapon_Details(mercenary, &damage, &period);
    require(damage == 13 && period == 0 && AI_Match_Get_Unit_Type_Per_Hitpoint_Strength(mercenary) == 13.0f,
            "skip empty slot, select first populated weapon, absolute damage and zero-period path");
    rail->offense.base = authored_damage;
    rail->field_54 = authored_period;
    part->weapon_count = slots;
    part->weapons[0] = first;
    part->weapons[1] = second;
    part->weapons[2] = third;
    AI_Match_Get_Weapon_Details(rig, &damage, &period);
    require(damage == 0 && period == 1 && AI_Match_Get_Unit_Type_Basic_Strength(rig) == 0.0f,
            "stock weaponless and basic-strength defaults");

    constexpr int last = unit_type_capacity - 1, selected = 8;
    auto& rates = data<Row>(0x00631038U);
    auto& bases = data<Row>(0x00631358U);
    auto& weighted_rates = data<Row[9]>(0x00631678U);
    auto& weighted_bases = data<Row[9]>(0x00633298U);
    rates[last] = 2.0f;
    bases[last] = 4.0f;
    AI_Match_Init();
    require(rates[mercenary->index] == 1.0f && bases[mercenary->index] == 0.0f &&
            rates[rig->index] == 0.0f && bases[rig->index] == 0.0f &&
            rates[saboteur->index] == 0.75f && bases[saboteur->index] == 25.0f &&
            rates[last] == 2.0f && bases[last] == 4.0f, "stock base rows and inactive tail");

    const auto team_ref = memory().allocate(0x1028);
    auto* team = reinterpret_cast<AI_TEAM*>(memory().resolve(team_ref.value, 0x1028));
    data<int>(team_ref.value) = selected;
    AI_Match_Team_Init(team);
    require(weighted_rates[selected][last] == 1.0f && weighted_bases[selected][last] == 1.0f,
            "stock team defaults span the whole row");
    auto& slot = data<LegacyRef<AIP>>(team_ref.value + 0x48);
    bool rejected = false;
    try { recalculate(team); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && weighted_rates[selected][mercenary->index] == 1.0f, "refuse missing AIP without writing rows");
    const auto profile = memory().allocate(sizeof(AIP));
    auto& aip = data<AIP>(profile.value);
    stock_weights(aip);
    require(aip.unit_weights[mercenary->index] == 1.1f, "stock M01F multiplier");
    aip.unit_weights[last] = -0.5f;
    slot = {profile.value};
    weighted_rates[7][last] = 7.0f;
    weighted_bases[7][last] = 9.0f;
    recalculate(team);
    require(weighted_rates[selected][mercenary->index] == 1.1f && weighted_bases[selected][mercenary->index] == 0.0f &&
            weighted_rates[selected][saboteur->index] == 0.75f && weighted_bases[selected][saboteur->index] == 25.0f &&
            weighted_rates[selected][last] == -1.0f && weighted_bases[selected][last] == -2.0f &&
            weighted_rates[7][last] == 7.0f && weighted_bases[7][last] == 9.0f,
            "all 200 weighted cells and no writes to the previous team");

    const auto actor = memory().allocate(sizeof(UNIT));
    auto& unit = data<UNIT>(actor.value);
    unit.type = mercenary;
    unit.hp = 125;
    require(AI_Match_Get_Unit_Strength(&unit, team) == 137, "stock strength truncation");
    unit.hp = 0;
    require(AI_Match_Get_Unit_Strength(&unit, team) == 1, "stock minimum strength");
    unit.type = saboteur;
    unit.hp = 100;
    require(AI_Match_Get_Unit_Strength(&unit, team) == 100, "stock HP-dependent rate plus basic strength");

    const auto count_before = mercenary->part_count;
    mercenary->part_count = 4;
    rates[0] = 17.0f;
    rejected = false;
    try { AI_Match_Init(); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && rates[0] == 17.0f, "invalid later unit must not partially replace base rows");
    mercenary->part_count = count_before;
    AI_Match_Team_Close(team);
    AI_Match_Close();
    slot = {};
    memory().release(actor);
    memory().release(profile);
    memory().release(team_ref);
    require(!data<int>(0x005EB7E4U), "AI remained cold");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    load_definitions(engine);
    check(engine);
    close_definitions();
    std::puts("PASS stock AI strength: real definitions, M01F weights, 200 slots, and checked records");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native AI match: %s\n", error.what());
    return 1;
}
