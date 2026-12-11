#include "render/anim.h"
#include "sim/damage.h"
#include "render/effects.h"
#include "core/engine_math_state.h"
#include "render/expl.h"
#include "core/geom.h"
#include "core/id.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "io/packman.h"
#include "sim/parts.h"
#include "render/sortdisp.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "io/tfovl.h"
#include "io/tfunit.h"
#include "io/tfweapon.h"
#include "sim/unitinit.h"
#include "sim/weapon.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void check(portmaster::EnginePlatform& platform, bool expansion) {
    auto& memory = platform.memory();
    const auto word = [&](portmaster::LegacyWord address) { return portmaster::load_word(memory.resolve(address, 4)); };
    const auto retired = [&](portmaster::LegacyWord address) {
        try { memory.resolve(address, 1); }
        catch (const std::out_of_range&) { return true; }
        return false;
    };
    *memory.get(portmaster::LegacyRef<int>{0x0074D704U}) = expansion;
    set_packman_edition(expansion);
    if (expansion) require(MLString_Open("$GAME/local/MlstrnEx.cfg", 0, 0), "Expansion strings missing");
    Effects_Init();
    Damage_Init();
    Anim_Init();
    Expl_Init();
    Weapon_Init();
    MP_Teams_Init();
    Parts_Init();
    require(Textfile_LoadDamageFile(expansion ? "$GAME/deftxtex/DAMAGE.TXT" : "$GAME/deftxt/DAMAGE.TXT", 0) &&
            Textfile_LoadEffectTypes(expansion ? "$GAME/deftxtex/TRNEFF.TXT" : "$GAME/deftxt/TRNEFF.TXT", 0) &&
            Textfile_LoadAnimationFile(expansion ? "$GAME/deftxtex/ANIMATE.TXT" : "$GAME/deftxt/ANIMATE.TXT", 0) &&
            Textfile_LoadWeaponFile(expansion ? "$GAME/deftxtex/WEAPON.TXT" : "$GAME/deftxt/WEAPON.TXT", 0) &&
            Textfile_LoadUnitTypes(expansion ? "$GAME/deftxtex/UNITS.TXT" : "$GAME/deftxt/UNITS.TXT", 0),
            "Stock unit, sprite, and weapon rules did not load");
    auto* tank = Units_FindType("FGMediumTank");
    auto* rig = Units_FindType("FGConstructionCrew");
    require(tank && tank->part_count == 3 && rig && rig->part_count == 1, "Stock vehicle part counts changed");

    Sortdisp_Init();
    Id_Reset();
    constexpr int team = 2, colour = 6;
    Team_SetColour(team, colour);
    timer_cycles() = 123456;
    const auto reserve_owner = [&](UNIT_TYPE* type) {
        auto* owner = Units_AllocateActorStorage();
        *owner = Units_PreviewActorDefaults(type, team);
        owner->id = Id_New();
        owner->pixel_x = 96;
        owner->pixel_y = 144;
        return owner;
    };
    auto* owner = reserve_owner(tank);
    auto* builder = reserve_owner(rig);
    const auto owner_ref = memory.reference(owner);
    const auto team_head = word(0x007611A0U + 0x274U * team + 0xE0U);
    const auto team_count = word(0x007611A0U + 0x274U * team + 0x108U);
    std::array<PART*, 3> chain{};
    std::array<portmaster::LegacyRef<PART>, 3> refs{};
    std::array<portmaster::LegacyWord, 3> displays{};
    std::array<unsigned, 3> orientations{10, 80, 150};
    for (unsigned i = 0; i < chain.size(); ++i) {
        auto* definition = tank->part_types[i].get();
        auto* previous = i ? chain[i - 1] : nullptr;
        auto* part = chain[i] = Parts_New(definition, owner, previous, orientations[i], team);
        refs[i] = memory.reference(part);
        displays[i] = part->element.value;
        const auto* sprite = definition->sprite.get();
        const auto* element = memory.get(part->element);
        SPRITE_SECTION section{};
        const auto animation = definition->stop_animation == -1 ? definition->base_animation : definition->stop_animation;
        Sprite_SectionInfo(sprite, animation, &section);
        require(part->id == static_cast<int>(2 + i) && part->type.get() == definition && part->sprite.get() == sprite &&
                part->owner == owner_ref && part->previous == memory.reference(previous) && part->restored_display &&
                part->animation == animation && part->animation_mode == (definition->stop_animation != -1) &&
                part->frame_fixed == std::bit_cast<int>(static_cast<unsigned>(section.x) << 16) &&
                part->animation_rate == section.scale && part->explosion_health == 100 && !part->explosion &&
                !part->explosion_id && !part->mode && !part->order && !part->scan_countdown,
                "Part actor initial state differs from the stock definition");
        require(Sortdisp_GetSprite(element) == sprite && Sortdisp_GetTeam(element) == colour &&
                Sortdisp_GetLayer(element) == 2 && element->x == owner->pixel_x && element->y == owner->pixel_y &&
                Sortdisp_GetFrame(element) == std::clamp(section.x, 0, Sprite_Frames(sprite) - 1) &&
                Sortdisp_GetOrientation(element) == Geom_OrientationScale(orientations[i] << 16, Sprite_Rotations(sprite)),
                "Sortdisp did not receive the borrowed sprite, team remap, position, frame and pre-clamp angle");
        if (i) {
            require(previous->next == refs[i] && element->connected_previous == previous->element &&
                    memory.get(previous->element)->connected_next == part->element,
                    "Connected element or actor order changed");
            require(definition->weapon_count == 1 &&
                    definition->weapons[0].type.get() == Weapon_FindType(i == 1 ? "SkirmishGun1" : "SkirmishGun2") &&
                    definition->weapons[0].type->field_50 == 0 && part->ammo[0].remaining == 1 &&
                    part->ammo[0].ready_tick == 123456 && !part->ammo[1].remaining,
                    "Stock weapon identity, minimum ammo, or cooldown stamp changed");
        } else {
            require(!definition->weapon_count && !part->ammo[0].remaining && !part->ammo[0].ready_tick,
                    "Unarmed chassis acquired an ammo slot");
            owner->primary_part = part;
        }
    }
    require(chain[2]->angle == chain[1]->angle && chain[2]->relative_angle == 0 &&
            word(0x005E3C10U) == 3 && !word(0x005E3C0CU) &&
            word(0x007611A0U + 0x274U * team + 0xE0U) == team_head &&
            word(0x007611A0U + 0x274U * team + 0x108U) == team_count,
             "Part did not clamp its actor angle, or it wrongly published a unit");

    int expected_x = owner->pixel_x += 19, expected_y = owner->pixel_y += 11;
    for (auto* part : chain) {
        Parts_UpdateDisplayPos(part);
        const auto* element = memory.get(part->element);
        require(element->x == expected_x && element->y == expected_y,
                "Part movement did not follow its parent sprite joint");
        if (part == chain.back()) break;
        const auto* sprite = part->sprite.get();
        const auto frame = Parts_GetDisplayFrame(part), rotation = Parts_GetDisplayOrientation(part);
        SPRITE_HOTSPOT origin{}, joint{};
        Sprite_HotspotInfo(sprite, 0, frame, rotation, &origin);
        Sprite_HotspotInfo(sprite, 1, frame, rotation, &joint);
        expected_x += joint.x - origin.x;
        expected_y += joint.y - origin.y;
    }

    auto* current = owner->primary_part.get();
    for (unsigned i = 0; i < chain.size(); ++i) {
        require(current == chain[i], "Owner chain did not preserve definition order");
        auto* next = memory.get(current->next);
        Parts_Delete(current);
        require(current->id == -1 && !current->element && retired(displays[i]), "Part display or ID survived deletion");
        if (next) require(!memory.get(next->element)->connected_previous, "Deletion left a dangling display connection");
        current = next;
    }
    owner->primary_part = nullptr;
    require(!current && word(0x005E3C0CU) == refs.back().value, "Pool did not recycle into the original free list");
    auto* reused = Parts_New(rig->part_types[0], builder, nullptr, 0, team);
    require(reused == chain.back() && reused->id == 5 && reused->animation_mode == 1 &&
            reused->animation == rig->part_types[0]->stop_animation && !reused->ammo[0].remaining &&
            !reused->next && !reused->previous && word(0x005E3C10U) == 3,
            "Part reuse did not clear prior ownership/weapon state or select the stock stop animation");
    Parts_FlushAvailList();
    require(retired(refs[0].value) && retired(refs[1].value) && word(0x005E3C10U) == 1 &&
            memory.get(refs[2]) == reused, "Flush removed a live part or retained recycled slots");
    Parts_Delete(reused);
    Units_RecycleDetachedActor(owner);
    Units_RecycleDetachedActor(builder);
    Units_FlushAvailList();
    Units_ResetTypeRegistry();
    Parts_Close();
    require(retired(refs[2].value) && !word(0x005E3C10U) && !Parts_PartTypeCount(), "Parts close leaked actors or types");
    Sortdisp_FreeLists();
    MP_Teams_Delete();
    Weapon_Close();
    Expl_Init();
    Anim_Init();
    Damage_Close();
    Effects_Shutdown();
    Sound_ClearInitialisedEffects();
    std::printf("%s: stock Skirmish Tank and Construction Rig part actors verified\n", expansion ? "Expansion" : "Original");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    require(PackMan_Init(), "PackMan initialization failed");
    Sprite_Init();
    MLString_Init();
    require(Sound_Init(0, 0) && MLString_Open("$GAME/local/MLSTRING.CFG", 0, 1), "Sound or stock strings unavailable");
    auto& memory = platform.memory();
    const auto slot = [&](portmaster::LegacyWord va) { return memory.get(portmaster::LegacyRef<int>{va}); };
    auto* sprites = slot(0x0074D6A8U);
    auto* sprites_ex = slot(0x0074D6ACU);
    auto* sounds = slot(0x0074D6A0U);
    auto* sounds_ex = slot(0x0074D6A4U);
    require(PackMan_RegisterClass("sprites", sprites) && PackMan_RegisterClass("spritesEx", sprites_ex) &&
            PackMan_RegisterClass("sounds", sounds) && PackMan_RegisterClass("soundsEx", sounds_ex), "Pack classes unavailable");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    set_packman_edition(true);
    PackMan_AddConfig("$GAME", "PackmnEx.cfg");
    Sprite_SetPackClass(sprites, sprites_ex);
    Sound_SetPackClass(sounds, sounds_ex);
    Sound_SetMaxCache(1024 * 1024);
    platform.bind(0x00433030U, &Sound_InitEffect);
    check(platform, false);
    check(platform, true);
    Sound_Close();
    MLString_Shutdown();
    Sprite_Done();
    PackMan_Done();
    std::puts("PASS native stock part construction, Sortdisp ownership, and retirement");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
