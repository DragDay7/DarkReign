#include "io/packman.h"
#include "render/sprite.h"
#include "sim/unitinit.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool passed, const char* reason) {
    if (!passed) throw std::runtime_error(reason);
}

template<class Action>
void check_out_of_range(Action action) {
    try { action(); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("invalid registry access accepted");
}

void check(EnginePlatform& platform) {
    auto& memory = platform.memory();
    auto* actor_state = memory.resolve(0x007275e8, 4);
    store_word(actor_state, 77);
    Units_ResetTypeRegistry();

    // Mapgrid and the scenario parser use these exact entry signatures.
    platform.bind(0x00473680, &Units_GetTypePtr);
    platform.bind(0x004736c0, &Units_UnitTypeCount);
    platform.bind(0x00473630, &Units_SymToTypePtr);
    auto count = platform.resolve_function<int (*)()>(0x004736c0);
    auto get = platform.resolve_function<UNIT_TYPE* (*)(int)>(0x00473680);
    auto lookup = platform.resolve_function<UNIT_TYPE* (*)(const char*)>(0x00473630);
    require(count() == 0 && !lookup("registry_probe"), "initial registry was not empty");
    check_out_of_range([&] { get(0); });
    check_out_of_range([&] { get(-1); });
    auto* first = Units_NewType();
    auto* second = Units_NewType();
    require(first && second && get(0) == first && get(1) == second && count() == 2 &&
            memory.encode(first) == unit_type_table_va && memory.encode(second) == unit_type_table_va + 0xfc8 &&
            first->index == 0 && second->index == 1, "wrong unit registry addresses, indices or stride");

    const auto* bytes = reinterpret_cast<const std::byte*>(first);
    require(first->map_level == 1 && first->defense == -1 && first->max_hp == 50 &&
            first->sight == 5 && first->side == 0 && first->part_count == 0 &&
            load_word(bytes + 0xf0) == 3 && load_word(bytes + 0x1a0) == 20 &&
            load_word(bytes + 0x1a4) == 200 && load_word(bytes + 0x1a8) == 0x00640064 &&
            load_word(bytes + 0xd3c) == UINT32_MAX && load_word(bytes + 0xf78) == UINT32_MAX,
            "legacy default fields differ");
    for (const int offset : {0xd58, 0xd80, 0xef8})
        require(load_word(bytes + offset) == UINT32_MAX && load_word(bytes + offset + 4) == UINT32_MAX &&
                load_word(bytes + offset + 8) == UINT32_MAX && !load_word(bytes + offset + 12),
                "sound record differs from Sound_ClearEffect");

    std::strcpy(first->name, "Registry_Probe");
    require(lookup("registry_probe") == first && Units_FindType("REGISTRY_PROBE") == first &&
            !lookup("not-in-registry") && !Units_IsValidType(first), "symbol lookup or incomplete definition");
    std::memset(second->name, 'Q', sizeof(second->name));
    bool rejected = false;
    try { lookup("not-in-registry"); }
    catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "unterminated registry symbol accepted");
    second->name[0] = '\0';
    store_word(memory.resolve(unit_type_count_va, 4), unit_type_capacity + 1);
    check_out_of_range([&] { count(); });
    store_word(memory.resolve(unit_type_count_va, 4), 2);

    auto* sprite = Sprite_Load("bfaarsp0.spr", 0, 0);
    require(sprite && Sprite_Frames(sprite) == 4, "real sprite required for retirement test");
    const auto sprite_ref = memory.encode(sprite);
    first->first_sprite = sprite;
    first->second_sprite = Sprite_Load("bfaarsp0.spr", 0, 0);
    second->first_sprite = Sprite_Load("bfaarsp0.spr", 0, 0);
    require(sprite->references == 3 && load_word(bytes + 0x94) == sprite_ref &&
            load_word(bytes + 0xa8) == sprite_ref, "three legacy fields must own real retained references");
    Units_FreeUnitType(first);
    require(!first->first_sprite && !first->second_sprite && sprite->references == 1 &&
            count() == 2 && lookup("registry_probe") == first, "overrides retire sprite refs but preserve the slot");
    first->flags = UINT32_MAX;
    first->damage_scale = 123;
    Units_InitType(first);
    require(first->flags == 0x2e004200 && first->damage_scale == 123 && !first->name[0],
            "legacy reinitialization masks flags and leaves unspecified fields intact");

    for (int index = 2; index < unit_type_capacity; ++index)
        require(Units_NewType()->index == index, "wrong registration index");
    require(!Units_NewType() && count() == unit_type_capacity, "exceeded the fixed unit type table");
    Units_ResetTypeRegistry();
    check_out_of_range([&] { memory.resolve(sprite_ref, sizeof(SPRITE)); });
    require(count() == 0 && !second->first_sprite && load_word(actor_state) == 77,
            "definition reset left references or touched actor state");
    require(Units_NewType() == first && first->index == 0 && first->flags == 0 && first->damage_scale == 0,
            "fresh allocation did not clear the reused definition slot");
    Units_ResetTypeRegistry();
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform platform(argv[1]);
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    require(PackMan_Init(), "Cannot initialize PackMan");
    Sprite_Init();
    struct Cleanup { ~Cleanup() { Units_ResetTypeRegistry(); Sprite_Done(); PackMan_Done(); } } cleanup;
    auto* primary = reinterpret_cast<int*>(va_to_addr(0x0074d6a8));
    auto* alternate = reinterpret_cast<int*>(va_to_addr(0x0074d6ac));
    require(PackMan_RegisterClass("sprites", primary) && PackMan_RegisterClass("spritesEx", alternate),
            "Cannot register real sprite classes");
    PackMan_AddConfig("$GAME", "PACKMAN.CFG");
    Sprite_SetPackClass(primary, alternate);
    check(platform);
    std::puts("PASS native unit type defaults, registry/lookup, bounds and stock sprite retirement");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
