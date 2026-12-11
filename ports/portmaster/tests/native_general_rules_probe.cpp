#include "io/packman.h"
#include "sim/team_tactical_defaults.h"
#include "io/tfgen.h"
#include "io/tfparse.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr std::array<std::uintptr_t, 10> rules{
    0x00717928U, 0x00717938U, 0x00717930U, 0x00717934U, 0x00717924U, 0x005D961CU, 0x005D9620U,
    0x0074F298U, 0x0074F29CU, 0x0074F2B0U,
};
constexpr std::array stock{15, 0, 15, 0, 100, 3, 6, 33, 66, 40};

struct Edition {
    bool expansion;
    const char* config;
    const char* rules_path;
    const char* scenario;
    const char* terrain;
    const char* terrain_dir;
    int tech_level;
    const char* sound;
    std::uint32_t sound_size;
    const char* sprite;
    std::uint32_t sprite_size;
};
constexpr Edition base{false, "PACKMAN.CFG", "dark\\deftxt\\GENERAL.TXT",
    "dark\\scenario\\FIXED\\M01F\\M01F.SCN", "Snow", "dark\\graphics\\snow", 0,
    "gxCLKoc0.wav", 600, "aoclf000.spr", 3192};
constexpr Edition expansion{true, "PackmnEx.cfg", "dark\\deftxtex\\GENERAL.TXT",
    "dark\\scenario\\FIXED\\FGX1\\FGX1.scn", "Alien", "dark\\graphics\\alien", 60,
    "cRaZyLAF.WAV", 32812, "b0desmn0.spr", 730};

void check_edition(const Edition& edition) {
    PackMan_Init();
    struct Cleanup { ~Cleanup() { Textfile_ClearPackClass(); PackMan_Done(); } } cleanup;
    std::int32_t base_sprite{}, base_sound{}, expansion_sprite{}, expansion_sound{};
    require(PackMan_RegisterClass("sprites", &base_sprite) && PackMan_RegisterClass("sounds", &base_sound) &&
            PackMan_RegisterClass("spritesEx", &expansion_sprite) && PackMan_RegisterClass("soundsEx", &expansion_sound),
            "Stock PackMan classes");
    set_packman_edition(edition.expansion);
    PackMan_AddConfig("dark", edition.config);
    const auto& selected_sound = edition.expansion ? expansion_sound : base_sound;
    const auto& inactive_sound = edition.expansion ? base_sound : expansion_sound;
    PackManFastFile found{};
    require(PackMan_FastFindInClass(edition.sound, &selected_sound, &found) && found.size == edition.sound_size &&
            !PackMan_FastFindInClass(edition.sound, &inactive_sound, &found),
            "Stock configuration did not populate only the selected sound class");
    const auto& selected_sprite = edition.expansion ? expansion_sprite : base_sprite;
    const auto& inactive_sprite = edition.expansion ? base_sprite : expansion_sprite;
    require(PackMan_FastFindInClass(edition.sprite, &selected_sprite, &found) && found.size == edition.sprite_size &&
            !PackMan_FastFindInClass(edition.sprite, &inactive_sprite, &found),
            "Stock configuration did not populate only the selected sprite class");

    char path[260]{};
    require(std::string_view(PackMan_MakeFullPath("dark", "$DEFTXT\\GENERAL.TXT", path, sizeof(path))) ==
                edition.rules_path, "Wrong edition definition root");
    // Force each edition to prove that it writes the live fields, independent
    // of the previous load and the retail image's original default values.
    for (const auto va : rules) std::memset(reinterpret_cast<void*>(va_to_addr(va)), 0x7E, 4);
    for (int team = 0; team < tactical_team_count; ++team)
        Team_StoreTacticalDefaults(team, 2, 2, 2);
    require(Textfile_LoadGeneral(path, 0) == 1, "Stock GENERAL interpretation failed");
    for (std::size_t i = 0; i < rules.size(); ++i)
        require(portmaster::load_word(reinterpret_cast<const void*>(va_to_addr(rules[i]))) ==
                    static_cast<std::uint32_t>(stock[i]), "GENERAL did not update an engine rule slot");
    for (int team = 0; team < tactical_team_count; ++team) {
        const std::byte* bytes = Team_TacticalDefaultsSlot(team);
        require(portmaster::load_word(bytes) == 1 && portmaster::load_word(bytes + 4) == 0 &&
                portmaster::load_word(bytes + 8) == 0, "GENERAL did not update actual TEAM defaults");
    }

    using Parser = std::unique_ptr<TextfileParser, decltype(&Textfile_Close)>;
    const Parser scenario(Textfile_Open(edition.scenario, 0), Textfile_Close);
    int version{}, tech{};
    char terrain[64]{}, resolved[260]{};
    require(scenario && Textfile_GetInt1Function(scenario.get(), "SetVersion", &version) && version == 2 &&
            Textfile_GetStr1Function(scenario.get(), "SetDefaultTerrain", terrain, sizeof(terrain)) &&
            Textfile_GetInt1Function(scenario.get(), "SetTechLevel", &tech) &&
            terrain == std::string_view(edition.terrain) && tech == edition.tech_level &&
            PackMan_GetTerrainDir("dark", edition.config, terrain, resolved, sizeof(resolved)) &&
            resolved == std::string_view(edition.terrain_dir), "Stock scenario terrain/tech and edition config");
    std::printf("%s: GENERAL applied; terrain=%s (%s), tech=%d, selected pack member=%s (%u bytes)\n",
                edition.expansion ? "Expansion" : "Original Game", terrain, resolved,
                tech, edition.sound, edition.sound_size);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-general-rules-probe <private-gamedata-root>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_pack_io(platform);
    dk::install_packman_io(platform);
    dk::seed_packman_probe_paths();
    check_edition(base);
    check_edition(expansion);
    require(!Textfile_LoadGeneral("dark\\deftxtex\\no-such-rules.txt", 0), "Missing rules reported success");
    std::puts("PASS native GENERAL: both stock rule loads update engine state; edition packs and scenario settings differ");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
