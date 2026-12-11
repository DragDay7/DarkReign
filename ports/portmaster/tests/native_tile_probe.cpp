#include "io/packman.h"
#include "render/palstuff.h"
#include "world/tile.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace dk;
using Word = portmaster::LegacyWord;

constexpr Word textures = 0x007432F0U, blanks = 0x00742D60U, mixed = 0x00742920U;
constexpr Word blends = 0x00742E60U, masks = 0x007432E0U;
constexpr Word average_textures = 0x00743260U, average_masks = 0x00742D20U, average_weights = 0x00743AF0U;

auto& memory() { return portmaster::EnginePlatform::current().memory(); }

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Word reference(Word table, Word index) {
    return portmaster::load_word(memory().resolve(table + index * 4U, 4));
}

struct Hash {
    std::uint64_t value = 14695981039346656037ULL;

    void append(Word va, std::size_t size) {
        const auto* data = memory().resolve(va, size);
        require(data != nullptr, "Missing tile data");
        for (std::size_t i = 0; i < size; ++i)
            value = (value ^ std::to_integer<unsigned>(data[i])) * 1099511628211ULL;
    }

    void pixmap(Word table, unsigned index, std::size_t size) {
        const auto ref = reference(table, index);
        require(memory().allocation_size({ref}) == size, "Wrong tile allocation extent");
        append(ref, size);
    }
};

std::uint64_t base_hash() {
    Hash hash;
    for (unsigned texture = 0; texture < 16; ++texture) {
        for (unsigned variant = 0; variant < 8; ++variant) {
            const auto index = variant * 16 + texture;
            hash.append(average_textures + index, 1);
            hash.pixmap(textures, index, 576);
        }
    }
    for (unsigned frame = 0; frame < 8; ++frame)
        for (unsigned variant = 0; variant < 8; ++variant) hash.pixmap(blanks, variant * 8 + frame, 576);
    for (unsigned i = 0; i < 64; ++i) {
        hash.append(average_masks + i, 1);
        hash.pixmap(mixed, i, 576);
    }
    for (unsigned i = 0; i < 64; ++i) {
        hash.append(average_weights + i * 4, 4);
        hash.pixmap(blends, i, 2304);
    }
    for (unsigned i = 0; i < 4; ++i) hash.pixmap(masks, i, 576);
    hash.append(0x005C9B3CU, 8);
    return hash.value;
}

std::uint64_t mip_hash() {
    Hash hash;
    for (unsigned mip = 1; mip <= 3; ++mip) {
        const auto area = (24U >> mip) * (24U >> mip);
        for (unsigned texture = 0; texture < 16; ++texture)
            for (unsigned variant = 0; variant < 8; ++variant)
                hash.pixmap(textures, mip * 128 + variant * 16 + texture, area);
        for (unsigned i = 0; i < 64; ++i) hash.pixmap(mixed, mip * 64 + i, area);
        for (unsigned i = 0; i < 64; ++i) hash.pixmap(blends, mip * 64 + i, area * 4);
    }
    return hash.value;
}

void check_tile_copy(Word table, unsigned index, Word tile_id) {
    auto ref = memory().allocate(576);
    struct Release { portmaster::LegacyRef<void> ref; ~Release() { memory().release(ref); } } release{ref};
    auto* buffer = reinterpret_cast<std::uint8_t*>(memory().resolve(ref.value, 576));
    TILE_BITMAP result{buffer, 0, 24, 24};
    require(Tile_Pixmap(&result, 3, tile_id) == 4 &&
            std::memcmp(buffer, memory().resolve(reference(table, index), 576), 576) == 0,
            "Uniform tile copy differs from the stock indexed pixels");
}

void check_stock(const char* config, const char* terrain, const char* expected_dir, int delay, int animated,
                 std::uint64_t expected_base, std::uint64_t expected_mips) {
    char directory[260]{};
    require(PackMan_GetTerrainDir("dark", config, terrain, directory, sizeof(directory)) &&
            directory == std::string_view(expected_dir), "Stock configuration selected the wrong terrain directory");
    const auto path = std::string(directory) + '\\' + terrain;
    require(Palstuff_Init((path + ".pal").c_str()) && Tile_Init((path + ".til").c_str()), "Stock TILE init failed");
    require(Tile_AnimationDelay() == delay && Tile_AnimationsOnScreen() == animated, "Stock animation settings differ");
    const auto base = base_hash();
    const auto mips = mip_hash();
    require(base == expected_base && mips == expected_mips, "TILE base or mipmap fingerprint mismatch");
    check_tile_copy(textures, 3 * 16 + 1, (3U << 18) | 0x1111U);
    check_tile_copy(blanks, 3 * 8 + 6, (3U << 18) | (6U << 21));
    require(memory().encode(Tile_MaskPixmap(3)) == reference(masks, 3), "Editor mask reference differs");
    std::printf("%s: base=%016llx mips=%016llx delay=%d animated=%d\n", terrain,
                static_cast<unsigned long long>(base), static_cast<unsigned long long>(mips), delay, animated);
}

void check_released(Word ref) {
    try { memory().resolve(ref, 1); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("Old tile allocation is still live");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-tile-probe <private-gamedata-root>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_pack_io(platform);
    dk::install_packman_io(platform);
    dk::seed_packman_probe_paths();
    dk::PackMan_Init();
    struct Cleanup { ~Cleanup() { dk::Tile_Done(); dk::PackMan_Done(); } } cleanup;
    auto* pack_class = memory().get(dk::portmaster::LegacyRef<std::int32_t>{0x0074D6A8U});
    require(dk::PackMan_RegisterClass("sprites", pack_class), "Stock terrain PackMan class");
    dk::PalStuff_SetPackClass(pack_class);
    dk::Tile_SetPackClass(pack_class);
    require(!Tile_Init("dark\\graphics\\snow\\snow.til"), "Terrain loaded without a palette");
    check_stock("PACKMAN.CFG", "Snow", "dark\\graphics\\snow", 4, 32, 0x649D85ADE0303948ULL, 0xA68C436830557270ULL);
    const auto snow_base = reference(textures, 0);
    require(!Tile_Init("") && !Tile_Init("dark\\missing.til") && !Tile_Init("dark\\truncated.til") &&
            !Tile_Init("dark\\bad-weights.til") && reference(textures, 0) == snow_base &&
            base_hash() == 0x649D85ADE0303948ULL, "Invalid TILE reported success or changed the loaded terrain");
    check_stock("PackmnEx.cfg", "Alien", "dark\\graphics\\alien", 2, 20, 0x49782B7D2709E234ULL, 0x458860072F68E452ULL);
    check_released(snow_base);
    const auto alien_mip = reference(blends, 255);
    Tile_Done();
    check_released(alien_mip);
    require(!reference(textures, 511) && !reference(blanks, 63) && !reference(mixed, 255) &&
            !reference(blends, 255) && !reference(masks, 3), "Tile_Done left live pointer slots");
    std::puts("PASS native TILE engine state: stock Snow and Alien, validated mipmaps, reload and teardown");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
