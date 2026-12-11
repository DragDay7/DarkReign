#include "render/blend.h"
#include "core/line.h"
#include "world/map.h"
#include "world/map_animation_record.h"
#include "io/packman.h"
#include "render/palstuff.h"
#include "world/terrain.h"
#include "world/tile.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {
using namespace dk;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

auto& memory() { return portmaster::EnginePlatform::current().memory(); }

using ShadeBytes = std::array<std::uint8_t, 576>;

struct Hash {
    std::uint64_t value = 14695981039346656037ULL;
    void byte(std::uint8_t byte) { value = (value ^ byte) * 1099511628211ULL; }
};

std::uint64_t fingerprint(const ShadeBytes& data) {
    Hash hash;
    for (auto byte : data) hash.byte(byte);
    return hash.value;
}

MAPCELL& cell(int x, int y) { return *Line_GetElement(x, y, __FILE__, __LINE__); }

// Independent check of the production map query against the loaded rows.
std::uint32_t tile_id(int x, int y) {
    const auto right = std::min(x + 1, map_width() - 1);
    const auto bottom = std::min(y + 1, map_height() - 1);
    const auto own = cell(x, y).tile_variants;
    return ((own & 0xFF0U) << 12U) | (own & 15U) | ((cell(right, y).tile_variants & 15U) << 4U) |
           ((cell(right, bottom).tile_variants & 15U) << 8U) | ((cell(x, bottom).tile_variants & 15U) << 12U);
}

std::uint64_t map_shades() {
    Hash hash;
    for (int y = 0; y < map_height(); ++y) {
        for (int x = 0; x < map_width(); ++x) {
            const auto& tile = cell(x, y);
            hash.byte(static_cast<std::uint8_t>(tile.terrain_flags));
            hash.byte(static_cast<std::uint8_t>(tile.terrain_flags >> 8U));
            hash.byte(tile.shade_flags);
        }
    }
    return hash.value;
}

void check_animation_order() {
    const auto count = std::clamp(Tile_AnimationsOnScreen(), 0, 80);
    const auto cursor = *memory().get(portmaster::LegacyRef<int>{0x005D3E30U});
    require(cursor >= 0 && cursor < 400, "Stock animation cursor");
    Map_InitViewAnimation();
    const auto& order = *memory().get(portmaster::LegacyRef<int[400]>{0x00619C28U});
    const auto& slots = *memory().get(portmaster::LegacyRef<int[400]>{0x006195E8U});
    const auto& entries = *memory().get(portmaster::LegacyRef<MAP_ANIMATION[80]>{0x00618F80U});
    std::array<bool, 400> seen{};
    for (const auto index : order) {
        require(index >= 0 && index < 400 && !seen[index], "Map animation order is not a permutation");
        seen[index] = true;
    }
    require(order[0] == 1 && order[399] == 0 && !Map_ReadyToDraw() &&
            std::ranges::count_if(slots, [](int slot) { return slot >= 0; }) == count,
            "Stock animation map initialization");
    for (int i = 0; i < count; ++i) {
        const auto& entry = entries[i];
        require(entry.tile == order[(cursor + i) % 400] && slots[entry.tile] == i && entry.frame == 0,
                "Stock animation slot or initial frame");
    }
    Map_TurnAnimationsOff();
    require(std::ranges::all_of(slots, [](int slot) { return slot == -1; }), "Animation teardown left live slots");
}

struct TerrainFixture {
    const char* name;
    const char* config;
    const char* map;
    int x, y;
    std::uint64_t base_pixels;
    std::uint64_t shaded_pixels;
    std::uint64_t authored_shades;
    std::uint64_t rebuilt_shades;
};

void check(const TerrainFixture& fixture) {
    char root[260]{};
    require(PackMan_GetTerrainDir("dark", fixture.config, fixture.name, root, sizeof(root)), "Stock terrain directory");
    const auto path = std::string(root) + '\\' + fixture.name;
    require(Palstuff_Init((path + ".pal").c_str()) && Tile_Init((path + ".til").c_str()), "Stock palette and tiles");
    const auto layer = Map_LoadTerrainLayer(fixture.map);
    struct CloseRows { ~CloseRows() { Line_Closedown(); } } rows;
    check_animation_order();
    require(layer.version == 0x300U && !layer.recompute_shades, "Stock MAP must have authored shade data");
    const auto original = map_shades();
    require(original == fixture.authored_shades, "Stock authored shade fingerprint differs");
    const auto terrain_init = orig_fn<decltype(&Terrain_Init)>(0x0040CAA0U);
    const auto tighten = orig_fn<decltype(&Terrain_Tighten)>(0x0040B9E0U);
    terrain_init(map_width(), map_height());
    tighten();
    unsigned peak = 0;
    for (int y = 0; y < map_height(); ++y) {
        for (int x = 0; x < map_width(); ++x) {
            peak = std::max(peak, (cell(x, y).height_word >> 10U) & 31U);
        }
    }
    require(*memory().get(portmaster::LegacyRef<std::uint8_t>{0x00614210U}) == peak && map_shades() == original,
            "Altitude tree differs from stock heights or initialization rewrote authored shade");
    VECTOR3 point{};
    Terrain_SurfacePosition(&point, fixture.x, fixture.y, 0.0F, 0.0F);
    require(point.x == fixture.x && point.y == fixture.y &&
            point.z == ((cell(fixture.x, fixture.y).height_word >> 10U) & 31U) * 0.5F,
            "Stock terrain corner height");

    const auto ref = memory().allocate(sizeof(ShadeBytes));
    struct Release { portmaster::LegacyRef<void> ref; ~Release() { memory().release(ref); } } release{ref};
    auto& pixels = *memory().get(portmaster::LegacyRef<ShadeBytes>{ref.value});
    TILE_BITMAP bitmap{pixels.data(), 0, 24, 24};
    const auto id = Map_TileId(fixture.x, fixture.y);
    require(id == tile_id(fixture.x, fixture.y) && id == Map_SeenTileId(fixture.x, fixture.y) &&
            Map_TileId(-1, 0) == 0 && Map_SeenTileId(map_width(), 0) == 0,
            "Actual, seen and out-of-bounds tile queries");
    const auto edge_x = map_width() - 1;
    const auto edge_y = map_height() - 1;
    require(Map_TileId(edge_x, edge_y) == tile_id(edge_x, edge_y), "Clamped map corner");
    auto& corner = cell(edge_x, edge_y);
    const auto seen = corner.seen_tile_variants;
    corner.seen_tile_variants ^= 1U;
    require((Map_SeenTileId(edge_x, edge_y) ^ Map_TileId(edge_x, edge_y)) == 0x1111U,
            "Seen corner must not read the live tile variant");
    corner.seen_tile_variants = seen;
    require(Tile_Pixmap(&bitmap, 0, id) == 0 && fingerprint(pixels) == fixture.base_pixels,
            "Stock mixed tile before shading differs");
    const auto unshaded = pixels;
    const auto shade = orig_fn<decltype(&Terrain_ShadeTile)>(0x0040A620U);
    shade(fixture.x, fixture.y, pixels.data());
    const auto authored_pixels = fingerprint(pixels);
    require(authored_pixels == fixture.shaded_pixels && pixels != unshaded, "Stock shaded tile fingerprint differs");
    pixels = unshaded;
    shade(fixture.x, fixture.y, pixels.data());
    require(fingerprint(pixels) == authored_pixels, "Stock shade changed between draws");

    const auto recompute = orig_fn<decltype(&Terrain_AltitudeChanged)>(0x0040BB70U);
    int x, y, width, height;
    recompute(0, 0, map_width(), map_height(), &x, &y, &width, &height);
    const auto rebuilt = map_shades();
    require(x == 0 && y == 0 && width == map_width() && height == map_height() &&
            rebuilt == fixture.rebuilt_shades && rebuilt != original,
            "Recompute did not update the full map shade layer");
    recompute(0, 0, map_width(), map_height(), nullptr, nullptr, nullptr, nullptr);
    require(map_shades() == rebuilt, "Recomputed shade is not deterministic");
    pixels = unshaded;
    shade(fixture.x, fixture.y, pixels.data());
    std::printf("%s: peak=%u, stock shade=%016llx, rebuilt shade=%016llx, authored/rebuilt pixels=%016llx/%016llx\n",
                fixture.name, peak, static_cast<unsigned long long>(original), static_cast<unsigned long long>(rebuilt),
                static_cast<unsigned long long>(authored_pixels), static_cast<unsigned long long>(fingerprint(pixels)));
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-terrain-probe <private-gamedata-root>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_pack_io(platform);
    dk::install_packman_io(platform);
    dk::seed_packman_probe_paths();
    dk::install_blend_bindings(platform);
    dk::install_terrain_bindings(platform);
    dk::PackMan_Init();
    struct Cleanup { ~Cleanup() { dk::Tile_Done(); dk::PackMan_Done(); } } cleanup;
    auto* pack_class = memory().get(dk::portmaster::LegacyRef<std::int32_t>{0x0074D6A8U});
    require(dk::PackMan_RegisterClass("sprites", pack_class), "Stock terrain PackMan class");
    dk::PalStuff_SetPackClass(pack_class);
    dk::Tile_SetPackClass(pack_class);
    check({"Snow", "PACKMAN.CFG", "dark\\scenario\\FIXED\\M01F\\M01F.map", 2, 0, 0x7C2DCAB829B12782ULL,
           0xC063C38241BF0884ULL, 0x971E6F7A252F3370ULL, 0xE5210474045806F7ULL});
    check({"Alien", "PackmnEx.cfg", "dark\\scenario\\FIXED\\FGX1\\FGX1.map", 93, 0, 0x1BE0C99C403C40FAULL,
           0x1B0642E8DB9FAB06ULL, 0x37591EA533A7FC2CULL, 0xCFA5741B1A9E87A8ULL});
    std::puts("PASS native terrain: stock animation setup, altitude, mixed tile shading and full shade recompute");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
