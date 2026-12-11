#include "render/overlay_type_records.h"
#include "io/packman.h"
#include "sim/parts.h"
#include "sim/scenario_team_fields.h"
#include "world/seemap.h"
#include "render/sortdisp.h"
#include "render/sprite.h"
#include "sim/team.h"
#include "render/trail.h"
#include "sim/unitinit.h"
#include "sim/unitmove.h"
#include "sim/unitmove_morph_records.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

template<class T>
auto snapshot(const T& record) {
    std::array<std::byte, sizeof(T)> saved{};
    std::memcpy(saved.data(), &record, saved.size());
    return saved;
}

template<class Action>
void refuses(Action action, std::string_view expected) {
    try { action(); }
    catch (const std::logic_error& error) {
        require(error.what() == expected, "Wrong morph preflight refusal");
        return;
    }
    throw std::runtime_error("Morph accepted an unavailable service or invalid input");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    engine.bind(0x00441B50U, &Units_DoMorphUnit);
    engine.bind(0x00441C60U, &Units_DoMorphOverlay);
    const auto morph_unit = engine.find_function<void (*)(UNIT*, UNIT_TYPE*, int)>(0x00441B50U);
    const auto morph_overlay = engine.find_function<void (*)(UNIT*, OVERLAY_TYPE*)>(0x00441C60U);
    require(morph_unit && morph_overlay, "Wrong morph entry signatures");
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    auto* pack = memory.get(LegacyRef<int>{0x0074D6A8U});
    require(PackMan_Init() && PackMan_RegisterClass("sprites", pack) &&
                PackMan_AddPackFile("$GAME\\graphics", "sprites.ftg", pack), "Stock sprite archive unavailable");
    Sprite_Init();
    Sprite_SetPackClass(pack, pack);
    Team_SetDefaults();
    Trail_Init();
    Seemap_Init();
    Sortdisp_Init();

    auto* source = Units_NewType();
    auto* target = Units_NewType();
    auto* source_part = Parts_NewPartType();
    auto* target_part = Parts_NewPartType();
    require(source && target && source_part && target_part, "Cannot allocate morph definitions");
    source_part->sprite = Sprite_Load("ucfcnst0.spr", 0, 0);
    target_part->sprite = Sprite_Load("bfgdtsp0.spr", 0, 0);
    auto* art = Sprite_Load("nfhqt1l0.spr", 0, 0);
    require(source_part->sprite && target_part->sprite && art, "Missing stock morph fixture sprites");
    source_part->base_animation = 0;
    source_part->stop_animation = -1;
    source->part_count = target->part_count = 2;
    source->part_types[0] = source->part_types[1] = source_part;
    target->part_types[0] = target->part_types[1] = target_part;
    const auto overlay_ref = memory.allocate(sizeof(OVERLAY_TYPE));
    auto* overlay = memory.get(LegacyRef<OVERLAY_TYPE>{overlay_ref.value});
    overlay->sprite = art;
    auto* unit = Units_New(source, 0, -1);
    auto* first = unit->primary_part.get();
    require(first != nullptr, "Missing primary fixture part");
    auto* second = memory.get(first->next);
    require(second != nullptr, "Missing secondary fixture part");
    auto* first_element = memory.get(first->element);
    auto* second_element = memory.get(second->element);
    require(first_element && second_element, "Stock art did not produce real part displays");
    const auto before_unit = snapshot(*unit);
    const auto before_first = snapshot(*first), before_second = snapshot(*second);
    const auto before_first_element = snapshot(*first_element), before_second_element = snapshot(*second_element);

    constexpr auto missing = "Missing native morph service: Parts_SetDisplayInfo";
    refuses([&] { Units_PreflightMorphUnit(unit, target, 1); }, missing);
    refuses([&] { Units_PreflightMorphOverlay(unit, overlay); }, missing);
    refuses([&] { morph_unit(unit, target, 1); }, missing);
    refuses([&] { morph_overlay(unit, overlay); }, missing);
    target->part_count = 1;
    refuses([&] { morph_unit(unit, target, 1); }, "Morph unit part counts differ");
    target->part_count = 2;
    overlay->sprite = nullptr;
    refuses([&] { morph_overlay(unit, overlay); }, "Invalid morph sprite geometry");
    overlay->sprite = art;
    const auto previous = second->previous;
    second->previous = {};
    refuses([&] { morph_overlay(unit, overlay); }, "Invalid unit morph part chain");
    second->previous = previous;
    require(before_unit == snapshot(*unit) && before_first == snapshot(*first) && before_second == snapshot(*second) &&
                before_first_element == snapshot(*first_element) && before_second_element == snapshot(*second_element),
            "Morph refusal changed the unit, part, or display state");

    engine.bind(0x00467CA0U, &Parts_SetDisplayInfo);
    const auto display = engine.find_function<void (*)(PART*, const void*)>(0x00467CA0U);
    require(display != nullptr, "Missing real part display service");
    UnitMorphDisplayInfo invalid{};
    refuses([&] { display(first, &invalid); }, "Invalid replacement part sprite");
    require(before_first == snapshot(*first) && before_first_element == snapshot(*first_element),
            "Invalid display words mutated state");
    auto* replacement = target_part->sprite.get();
    const auto replacement_refs = replacement->references, overlay_refs = art->references;
    const UnitMorphDisplayInfo stop_section{target_part->sprite, -1, 0, 2};
    first->animation = 0;
    first->frame_fixed = 0x12345;
    display(first, &stop_section);
    SPRITE_SECTION section{};
    Sprite_SectionInfo(replacement, 0, &section);
    require(first->sprite.get() == replacement && Sortdisp_GetSprite(first_element) == replacement &&
                first->animation == 0 && first->animation_mode == 1 && first->frame_fixed == 0x12345 &&
                first->animation_rate == (section.scale & ~0xFF) && first->firing_animation == 2 &&
                !first->restored_display && first->type.get() == source_part,
            "Replacing display words did not preserve stock same-stop animation semantics");

    target_part->base_animation = 0;
    target_part->stop_animation = -1;
    target_part->firing_animation = 1;
    ScenarioTeamFields::get<0x114>(1) = 0x29;
    unit->visibility[3] = 1;
    Team_ForceRelation(0, 4, 4);
    Team_ForceRelation(4, 0, 4);
    Units_PreflightMorphUnit(unit, target, 1);
    morph_unit(unit, target, 1);
    const auto* unit_bytes = reinterpret_cast<const std::byte*>(unit);
    require(load_word(unit_bytes + UnitMorphFields::state) == 2 &&
                load_word(unit_bytes + UnitMorphFields::team) == 1 &&
                unit->initial_team_by_view[0] == 0 && unit->initial_team_by_view[2] == 1 &&
                unit->initial_team_by_view[3] == 0 && unit->initial_team_by_view[4] == 0 && unit->type.get() == source,
            "Unit morph did not preserve owner, ally and visibility semantics");
    for (auto* part : {first, second}) {
        int position[2]{};
        Parts_GetDisplayPos(part, position);
        const auto* element = memory.get(part->element);
        require(part->type.get() == source_part && part->sprite.get() == replacement &&
                    Sortdisp_GetSprite(element) == replacement && (element->flags & 0x3FU) == 0x29U &&
                    part->animation_mode == 0 && part->animation == 0 && part->firing_animation == 1 &&
                    part->frame_fixed == (section.x << 16) &&
                    element->x == position[0] && element->y == position[1],
                "Unit morph did not update stock part sprite, animation, geometry and remap");
    }
    Units_PreflightMorphOverlay(unit, overlay);
    morph_overlay(unit, overlay);
    require(load_word(unit_bytes + UnitMorphFields::state) == 3 &&
                load_word(unit_bytes + UnitMorphFields::team) == 1 &&
                first->sprite.get() == art && Sortdisp_GetSprite(first_element) == art &&
                first->base_animation == -1 && first->stop_animation == -1 && first->firing_animation == -1 &&
                first->animation == -1 && first->animation_mode == 0 && !first->frame_fixed &&
                first->animation_rate == 0x10000 && (first_element->flags & 0x01000000U) &&
                !(second_element->flags & 0x01000000U) && replacement->references == replacement_refs &&
                art->references == overlay_refs && memory.get(first->next) == second,
            "Overlay morph did not preserve sprite ownership or hide the secondary part");

    Units_RetireOffMapActor(unit);
    Units_FlushAvailList();
    Parts_FlushAvailList();
    Trail_Close();
    Sortdisp_FreeLists();
    Units_ResetTypeRegistry();
    Parts_ResetTypeRegistry();
    memory.release(overlay_ref);
    Sprite_Free(art);
    Sprite_Done();
    PackMan_Done();
    std::puts("PASS stock morph display: sprite and animation words, team disguise, overlay visibility and ownership");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
