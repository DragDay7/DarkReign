#include "render/effects.h"
#include "core/genllist.h"
#include "io/packman.h"
#include "io/tfovl.h"

#include <bit>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
using namespace dk;
using Word = portmaster::LegacyWord;
auto& arena() { return portmaster::EnginePlatform::current().memory(); }

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Hash {
    std::uint64_t value = 14695981039346656037ULL;
    void add(const void* data, std::size_t size) {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        for (std::size_t i = 0; i < size; ++i) value = (value ^ bytes[i]) * 1099511628211ULL;
    }
};

GLL* list(Word address) {
    const auto ref = portmaster::load_word(arena().resolve(address, 4));
    return arena().get(portmaster::LegacyRef<GLL>{ref});
}

void check_released(Word ref) {
    try { arena().resolve(ref, 1); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("Effect allocation remained live after shutdown");
}

void check_edition(bool expansion, int overlays, std::uint64_t fingerprint) {
    set_packman_edition(expansion);
    Effects_Init();
    struct Cleanup { ~Cleanup() { Effects_Shutdown(); } } cleanup;
    char terrain[260]{}, overlay[260]{};
    PackMan_MakeFullPath("dark", "$DEFTXT\\TRNEFF.TXT", terrain, sizeof(terrain));
    PackMan_MakeFullPath("dark", "$DEFTXT\\OVLEFF.TXT", overlay, sizeof(overlay));
    require(Textfile_LoadEffectTypes(terrain, 0) && Textfile_LoadOvlEffects(overlay, 0), "Stock effect parsing failed");
    const auto& types = *arena().get(portmaster::LegacyRef<EFFECT_TYPE[16]>{0x0074BBE0U});
    require(portmaster::load_word(arena().resolve(0x00747984U, 4)) == 10 &&
            Effects_FindSymbol("wHeEl") == &types[0] && Effects_FindSymbol("Fixed") == &types[9],
            "Effect names or order differ");
    Hash type_hash;
    for (int i = 0; i < 10; ++i) {
        require(types[i].index == i, "Effect index differs");
        type_hash.add(types[i].name, std::strlen(types[i].name) + 1);
        type_hash.add(types[i].passable, sizeof(types[i].passable));
        type_hash.add(types[i].relative_speed, sizeof(types[i].relative_speed));
        type_hash.add(&types[i].minimum_passable, 2);
    }
    require(type_hash.value == 0x95FF73E8A0D93B59ULL, "Stock TRNEFF fingerprint differs");
    unsigned strength = 0;
    require(Effects_GetTerrainOffense(0, 7, &strength) == 250 && strength == 10 &&
            Effects_GetEffectOffense(0, &strength) == -1 && strength == 0, "Terrain offense differs");
    require(portmaster::load_word(arena().resolve(0x00747BD0U, 4)) == 0x4E6E6B28U &&
            std::bit_cast<float>(portmaster::load_word(arena().resolve(0x00747BD4U, 4))) == 6400.0F,
            "Inverse speed table differs");

    auto* rules = list(0x0074BBD0U);
    require(rules && rules->count == overlays, "Overlay definition count differs");
    Hash overlay_hash;
    GLL_First(rules);
    for (int i = 0; i < overlays; ++i, GLL_Next(rules)) {
        const auto* effect = static_cast<const OVERLAY_EFFECT*>(GLL_Get(rules));
        const auto* name = static_cast<const char*>(effect->name.get());
        overlay_hash.add(name, std::strlen(name) + 1);
        overlay_hash.add(&effect->width, 4);
        const auto size = effect->width * effect->height * 2;
        require(arena().allocation_size({arena().encode(effect->cells.get())}) == static_cast<unsigned>(size),
                "Overlay footprint allocation width differs");
        overlay_hash.add(effect->cells.get(), size);
    }
    require(overlay_hash.value == fingerprint, "Stock OVLEFF order or cell data differ");
    auto* sample = Effects_FindOvlEffect("NOCBS1L0.SPR");
    require(sample && sample->width == 4 && sample->height == 4 &&
            !!Effects_FindOvlEffect("n0hal1l0.spr") == expansion, "Stock overlay replacement or edition differs");
    auto* building = Effects_AddBuildEffects(sample);
    require(building->width == 6 && building->height == 6 && building->bits &&
            arena().allocation_size({arena().encode(building->bits.get())}) == 6, "Derived build effect layout differs");
    const Word retired[]{arena().encode(sample), arena().encode(sample->cells.get()), arena().encode(sample->name.get()),
                         arena().encode(rules), arena().encode(building), arena().encode(building->bits.get())};
    Effects_Shutdown();
    require(!list(0x0074BBD0U) && !list(0x00747988U) && !Effects_FindSymbol("Wheel"), "Shutdown left active effects");
    for (const auto address : retired) check_released(address);
    std::printf("%s: 10 terrain effects, %d overlay effects, overlay fingerprint %016llx\n",
                expansion ? "Expansion" : "Original Game", overlays, static_cast<unsigned long long>(fingerprint));
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_pack_io(platform);
    dk::install_packman_io(platform);
    dk::seed_packman_probe_paths();
    check_edition(false, 124, 0x10824013BA81E582ULL);
    check_edition(true, 131, 0xB2EC00A354FE9F1EULL);
    std::puts("PASS stock TRNEFF/OVLEFF effects, replacement order, and arena cleanup");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
