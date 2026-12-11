#include "render/anim.h"
#include "render/expl.h"
#include "render/hlthexpl.h"
#include "io/packman.h"
#include "render/sprite.h"
#include "io/tfweapon.h"

#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using Word = portmaster::LegacyWord;
auto& arena() { return portmaster::EnginePlatform::current().memory(); }
Word word(Word va) { return portmaster::load_word(arena().resolve(va, 4)); }

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Digest {
    std::uint64_t value = 14695981039346656037ULL;
    void byte(std::uint8_t input) { value = (value ^ input) * 1099511628211ULL; }
    void number(Word input) {
        for (unsigned shift = 0; shift < 32; shift += 8) byte(static_cast<std::uint8_t>(input >> shift));
    }
    void name(const char* input, bool fold = false) {
        for (; *input; ++input) {
            const auto ch = static_cast<std::uint8_t>(*input);
            byte(fold && ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch);
        }
        byte(0);
    }
};

void retired(Word ref) {
    try { arena().resolve(ref, 1); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("Explosion allocation not retired");
}

void check_edition(bool expansion, int type_count, int entry_count, std::uint64_t expected) {
    Expl_Init();
    Anim_Init();
    *arena().get(portmaster::LegacyRef<int>{0x0074D704U}) = expansion;
    set_packman_edition(expansion);
    const auto* path = expansion ? "$GAME/deftxtex/ANIMATE.TXT" : "$GAME/deftxt/ANIMATE.TXT";
    require(Textfile_LoadAnimationFile(path, 0) && word(0x005D9D70U) == static_cast<Word>(type_count),
            "Stock ANIMATE explosion definitions did not load");
    auto* head = arena().get(portmaster::LegacyRef<EXPLOSION_TYPE>{word(0x005D9D6CU)});
    require(head && head == Expl_FindType("BRIDGE2_EXPLOSION"), "Case-insensitive explosion lookup");
    Digest digest;
    int types = 0, entries = 0;
    for (auto* type = head; type; type = type->next.get()) {
        require(types < type_count && type->index == type_count - 1 - types++, "Explosion type order");
        digest.name(type->name);
        digest.number(type->index);
        unsigned count = 0;
        for (auto* item = type->animations.get(); item; item = item->next.get())
            require(++count <= static_cast<unsigned>(entry_count), "Explosion animation cycle");
        digest.number(count);
        for (auto* item = type->animations.get(); item; item = item->next.get()) {
            ++entries;
            require(item->animation && item->animation->sprite, "Explosion does not reference a real sprite animation");
            digest.number(item->delay);
            digest.number(item->first_hotspot);
            digest.number(item->last_hotspot);
            digest.number(item->render_type);
            digest.name(item->animation->name, true);
        }
    }
    require(types == type_count && entries == entry_count && digest.value == expected, "Stock explosion fingerprint");
    const auto type_ref = arena().encode(head);
    const auto entry_ref = arena().encode(head->animations.get());
    const auto* anim = head->animations->animation.get();
    StoredData<HEALTH_EXPLOSION> stages{};
    require(Healthexpl_Add(&stages, 30, 1, head) &&
            Healthexpl_Add(&stages, 70, 0, head) &&
            Healthexpl_Add(&stages, 30, 0, head), "Add explosion health stages");
    const auto stage = arena().encode(stages.get());
    auto* crossing = Healthexpl_FindFirstCrossing(80, 30, stages.get());
    auto* next_crossing = Healthexpl_FindNextCrossing(80, 30, crossing);
    require(crossing && crossing->threshold == 70 && crossing->type.get() == head &&
            next_crossing && next_crossing->flags == 0 && next_crossing->next &&
            next_crossing->next->flags == 1, "Health explosion order or crossing changed");
    Healthexpl_FreeList(&stages);
    require(!stages && Expl_FindType("bridge2_explosion") == head, "Stage cleanup must preserve its borrowed type");
    retired(stage);
    Expl_FreeType(head);
    require(!head->animations && head == Expl_FindType("bridge2_explosion") &&
            head->index == type_count - 1 && Anim_FindType(anim->name) == anim, "Definition replacement lifecycle");
    retired(entry_ref);
    Expl_Init();
    require(word(0x005D9D6CU) == 0 && word(0x005D9D70U) == 0 && !Expl_FindType("bridge2_explosion"),
            "Explosion definition table survived reset");
    retired(type_ref);
    require(Anim_FindType(anim->name) == anim, "Explosion reset freed a borrowed animation");
    std::printf("%s: %d definitions, %d animations, %016llx\n", expansion ? "Expansion" : "Original",
                types, entries, static_cast<unsigned long long>(digest.value));
}

// Exercise the public definition services with the three commands from
// eorfgex0_explosion, using animation objects loaded by the production parser.
void check_lifecycle() {
    const auto* path = "$GAME/deftxt/ANIMATE.TXT";
    Textfile_LoadAnimationFile(path, 0);
    auto* first = Anim_FindType("eorfgex0_animation");
    auto* delayed = Anim_FindType("eorfgex1_animation");
    auto* light = Anim_FindType("lite1_animation");
    require(first && first->sprite && delayed && delayed->sprite && light && light->sprite,
            "Missing stock animations for explosion lifecycle");
    Expl_Init();
    auto* type = Expl_AddType("eorfgex0_explosion");
    require(type && Expl_FindType("EORFGEX0_EXPLOSION") == type && type->index == 0, "Explosion registration");
    require(Expl_AddAnimationToType(type, 0, 3, 3, first, 4) &&
            Expl_AddAnimationToType(type, 22, 3, 3, delayed, 4) &&
            Expl_AddAnimationToType(type, 0, 3, 3, light, 9), "Stock explosion animation registration");
    const auto* head = type->animations.get();
    require(head->animation.get() == light && head->render_type == 9 &&
            head->next->animation.get() == first && head->next->next->animation.get() == delayed &&
            head->next->next->delay == 22 && !head->next->next->next, "Explosion delay or equal-delay order changed");
    const auto entry_ref = arena().encode(head), type_ref = arena().encode(type);
    Expl_FreeType(type);
    require(!type->animations && Expl_FindType("eorfgex0_explosion") == type, "Explosion redefinition cleared the type slot");
    retired(entry_ref);
    Expl_Init();
    retired(type_ref);
    require(Anim_FindType("lite1_animation") == light && word(0x005D9D70U) == 0, "Reset retired borrowed animation");
    std::puts("PASS ARM explosion definition lifecycle using stock ANIMATE animations");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2 && (argc != 3 || std::string_view(argv[2]) != "--lifecycle")) return 2;
    portmaster::EnginePlatform platform(argv[1]);
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    require(PackMan_Init(), "PackMan initialization");
    Sprite_Init();
    struct Cleanup { ~Cleanup() { Expl_Init(); Anim_Init(); Sprite_Done(); PackMan_Done(); } } cleanup;
    auto* base = arena().get(portmaster::LegacyRef<int>{0x0074D6A8U});
    auto* expansion = arena().get(portmaster::LegacyRef<int>{0x0074D6ACU});
    require(PackMan_RegisterClass("sprites", base) && PackMan_RegisterClass("spritesEx", expansion), "Sprite classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    set_packman_edition(true);
    PackMan_AddConfig("$GAME", "PackmnEx.cfg");
    Sprite_SetPackClass(base, expansion);
    if (argc == 3) {
        set_packman_edition(false);
        check_lifecycle();
        return 0;
    }
    check_edition(false, 81, 187, 0xA5F8B1655AC2E57CULL);
    check_edition(true, 86, 197, 0x08E78FA08D696EA2ULL);
    std::puts("PASS stock explosion definitions and cleanup");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
