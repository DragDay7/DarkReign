#include "render/blend.h"
#include "core/line.h"
#include "world/map.h"
#include "io/packman.h"
#include "render/palstuff.h"
#include "world/tile.h"

#include <array>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {
using namespace dk;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

auto& memory() { return portmaster::EnginePlatform::current().memory(); }

struct MixedTile {
    int x, y;
    std::uint32_t id;
    std::uint32_t average;
    std::array<std::uint64_t, 4> fingerprints;
};

// These IDs and output fingerprints are from the stock MAP corners and
// the matching TILE/PALS data, with each mip expanded to 24x24 pixels.
constexpr MixedTile snow_tiles[]{
    {2, 0, 0x101211U, 212, {0x7C2DCAB829B12782ULL, 0x31A01500B5C9F485ULL, 0x9F624A21E76BD2A5ULL, 0x25C4E67D76207025ULL}},
    {6, 17, 0x001066U, 201, {0xC67E7A6A5010156CULL, 0xF6E6C8EBAD5575ADULL, 0x0F700B1019914925ULL, 0x4BA49585F6DB8D65ULL}},
};
constexpr MixedTile alien_tiles[]{
    {30, 0, 0x001211U, 227, {0xBF6A24814E705CECULL, 0x05DAD4D4FF8A9C8DULL, 0x3CA6C00A09D0C6F5ULL, 0x68B8B4351944DBE5ULL}},
    {93, 0, 0x0C1101U, 56, {0x1BE0C99C403C40FAULL, 0x889353728E650D85ULL, 0x5ADAA7C7EFA48C45ULL, 0xD88361AB007F46E5ULL}},
};

std::uint64_t fingerprint(const std::uint8_t* pixels) {
    std::uint64_t value = 14695981039346656037ULL;
    for (int i = 0; i < 576; ++i) value = (value ^ pixels[i]) * 1099511628211ULL;
    return value;
}

std::uint32_t stock_tile_id(int x, int y) {
    // The native map stage has rows, but no full Map_TileId entry point yet.
    const auto at = [](int x, int y) { return Line_GetElement(x, y, __FILE__, __LINE__)->tile_variants; };
    return ((at(x, y) & 0xFF0U) << 12) | (at(x, y) & 15U) | ((at(x + 1, y) & 15U) << 4) |
           ((at(x + 1, y + 1) & 15U) << 8) | ((at(x, y + 1) & 15U) << 12);
}

void check_phong() {
    std::array<std::uint8_t, 576> pixels;
    constexpr std::uint8_t color = 212;
    const auto* shades = memory().get(portmaster::LegacyRef<std::uint8_t[65][256]>{0x0076C000U});
    const auto shade_at = [&](int u) {
        // With v=64 the Phong formula is exactly 32 - (u - 64) * 0.55.
        return (*shades)[static_cast<int>(32.0 - (u - 64) * 0.55)][color];
    };
    const auto shade = orig_fn<decltype(&Blend_PhongShade)>(0x004D81E3U);
    pixels.fill(color);
    const std::uint8_t flat[]{48, 64, 48, 64, 48, 64, 48, 64};
    shade(flat, pixels.data());
    for (auto result : pixels) require(result == shade_at(48), "Uniform Phong shade mismatch");
    pixels.fill(color);
    const std::uint8_t slope[]{80, 64, 80, 64, 48, 64, 48, 64};
    shade(slope, pixels.data());
    for (int y = 0; y < 24; ++y) {
        const auto expected = shade_at((80 * 32 + ((48 - 80) * 32 / 24) * y) / 32);
        for (int x = 0; x < 24; ++x) require(pixels[24 * y + x] == expected, "Interpolated Phong shade mismatch");
    }
}

void check_stock(const char* config, const char* terrain, const char* map_path, const MixedTile (&tiles)[2]) {
    char directory[260]{};
    require(PackMan_GetTerrainDir("dark", config, terrain, directory, sizeof(directory)), "Stock terrain directory");
    const auto path = std::string(directory) + '\\' + terrain;
    require(Palstuff_Init((path + ".pal").c_str()) && Tile_Init((path + ".til").c_str()), "Stock palette and tiles");
    require(Map_LoadTerrainLayer(map_path).version == 0x300U, "Stock MAP terrain version");
    struct CloseRows { ~CloseRows() { Line_Closedown(); } } rows;
    const auto ref = memory().allocate(576);
    struct ReleaseBitmap { portmaster::LegacyRef<void> ref; ~ReleaseBitmap() { memory().release(ref); } } release{ref};
    auto* pixels = reinterpret_cast<std::uint8_t*>(memory().resolve(ref.value, 576));
    TILE_BITMAP bitmap{pixels, 0, 24, 24};
    for (const auto& tile : tiles) {
        const auto id = stock_tile_id(tile.x, tile.y);
        require(id == tile.id && Tile_AvgColor(id) == tile.average, "Stock mixed tile ID or average color mismatch");
        for (unsigned mip = 0; mip < tile.fingerprints.size(); ++mip) {
            require(Tile_Pixmap(&bitmap, mip, id) == mip && fingerprint(pixels) == tile.fingerprints[mip],
                    "Stock mixed tile fingerprint mismatch");
        }
        std::printf("%s (%d,%d): tile=%06x, average=%u, four mip fingerprints match\n",
                    terrain, tile.x, tile.y, id, tile.average);
    }
    check_phong();
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-blend-probe <private-gamedata-root>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_pack_io(platform);
    dk::install_packman_io(platform);
    dk::seed_packman_probe_paths();
    dk::install_blend_bindings(platform);
    dk::PackMan_Init();
    struct Cleanup { ~Cleanup() { dk::Tile_Done(); dk::PackMan_Done(); } } cleanup;
    auto* pack_class = memory().get(dk::portmaster::LegacyRef<std::int32_t>{0x0074D6A8U});
    require(dk::PackMan_RegisterClass("sprites", pack_class), "Stock terrain PackMan class");
    dk::PalStuff_SetPackClass(pack_class);
    dk::Tile_SetPackClass(pack_class);
    check_stock("PACKMAN.CFG", "Snow", "dark\\scenario\\FIXED\\M01F\\M01F.map", snow_tiles);
    check_stock("PackmnEx.cfg", "Alien", "dark\\scenario\\FIXED\\FGX1\\FGX1.map", alien_tiles);
    bool refused = false;
    try {
        const std::uint8_t illegal_weights[]{64, 0, 0, 0};
        orig_fn<decltype(&Blend_AvgColor)>(0x004D817AU)(illegal_weights, 0, 0, 0, 0);
    } catch (const std::out_of_range&) {
        refused = true;
    }
    require(refused, "Weighted palette read crossed its table boundary");
    std::puts("PASS native Blend: stock mixed terrain pixels, average color, and Phong shade");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
