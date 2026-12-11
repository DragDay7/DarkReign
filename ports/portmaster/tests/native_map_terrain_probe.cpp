#include "core/line.h"
#include "world/map.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

namespace {
using namespace dk;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct CloseRows {
    ~CloseRows() { Line_Closedown(); }
};

using Stream = std::unique_ptr<std::FILE, portmaster::CloseFile>;

Stream fixture(std::span<const std::uint8_t> bytes) {
    Stream stream(std::tmpfile());
    require(stream && std::fwrite(bytes.data(), 1, bytes.size(), stream.get()) == bytes.size(),
            "Cannot stage test MAP");
    std::rewind(stream.get());
    return stream;
}

std::vector<std::uint8_t> header(std::uint32_t version, std::uint32_t width, std::uint32_t height) {
    std::vector<std::uint8_t> bytes(16);
    portmaster::store_word(bytes.data(), 0x5F50414DU);
    portmaster::store_word(bytes.data() + 4, version);
    portmaster::store_word(bytes.data() + 8, width);
    portmaster::store_word(bytes.data() + 12, height);
    return bytes;
}

void reject(std::span<const std::uint8_t> bytes) {
    const auto previous_width = map_width();
    const auto previous_height = map_height();
    auto stream = fixture(bytes);
    bool rejected = false;
    try {
        Map_ReadTerrainLayer(*stream);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    const CloseRows rows;
    require(rejected && !line_initialized() && map_width() == previous_width && map_height() == previous_height,
            "Invalid MAP altered live Line state");
}

void check_formats() {
    for (const auto version : {0x200U, 0x210U}) {
        auto bytes = header(version, 1, 1);
        bytes.insert(bytes.end(), {0xED, 0xD3, 0xB7, 0x9A, 0xE3, 0x58, 0xAF, 0xEE});
        auto stream = fixture(bytes);
        const auto layer = Map_ReadTerrainLayer(*stream);
        const CloseRows rows;
        const auto& cell = *Line_GetElement(0, 0, __FILE__, __LINE__);
        require(layer.version == version && layer.recompute_shades && map_width() == 1 && map_height() == 1 &&
                cell.tile_variants == (version == 0x200U ? 0x7D5U : 0xB7DU) &&
                cell.seen_tile_variants == cell.tile_variants && cell.height_word == 0xFE3 &&
                !cell.terrain_flags && !cell.shade_flags && cell.effect_run == 0xFE &&
                std::fgetc(stream.get()) == 0xEE, "Legacy MAP conversion or payload extent");
    }

    auto bytes = header(0x300U, 2, 1);
    bytes.insert(bytes.end(), {1, 0, 0, 0, 0xFA, 0xBC, 0xFF, 0x34, 0x12, 0xDE, 0, 0, 0, 0, 0, 0, 0xEF});
    {
        auto stream = fixture(bytes);
        const auto layer = Map_ReadTerrainLayer(*stream);
        const CloseRows rows;
        const auto& cell = *Line_GetElement(0, 0, __FILE__, __LINE__);
        const auto& second = *Line_GetElement(1, 0, __FILE__, __LINE__);
        require(layer.recompute_shades && cell.tile_variants == 0xCFA && cell.seen_tile_variants == 0xCFA &&
                cell.height_word == 0x7FFF && cell.terrain_flags == 0x1234 && cell.shade_flags == 0xDE &&
                cell.effect_run == 0xFE && second.effect_run == 0xFF && std::fgetc(stream.get()) == 0xEF,
                "Modern MAP conversion, effect run or payload extent");
        bool refused = false;
        try {
            Map_ReadTerrainLayer(*stream);
        } catch (const std::logic_error&) {
            refused = true;
        }
        require(refused && std::ftell(stream.get()) == 33 && map_width() == 2 && map_height() == 1,
                "Terrain load consumed input or replaced live rows");
    }
    bytes.resize(bytes.size() - 2);
    reject(bytes);
    reject(header(0x300U, 1, 1)); // No shade mode.
    reject(header(0x300U, 0, 1));
    reject(header(0x300U, 1, 501));
    reject(header(0x300U, 0xFFFFFFFFU, 0xFFFFFFFFU));
    reject(header(0x220U, 1, 1));
    reject(std::array<std::uint8_t, 4>{0, 0, 0, 0});
}

std::uint64_t fingerprint() {
    std::uint64_t hash = 14695981039346656037ULL;
    const auto add_byte = [&](std::uint8_t byte) { hash = (hash ^ byte) * 1099511628211ULL; };
    const auto add_half = [&](std::uint16_t half) {
        add_byte(static_cast<std::uint8_t>(half));
        add_byte(static_cast<std::uint8_t>(half >> 8));
    };
    for (int y = 0; y < map_height(); ++y) {
        for (int x = 0; x < map_width(); ++x) {
            const auto& cell = *Line_GetElement(x, y, __FILE__, __LINE__);
            add_half(cell.tile_variants);
            add_half(cell.seen_tile_variants);
            add_half(cell.terrain_flags);
            add_byte(cell.shade_flags);
            add_byte(cell.effect_run);
            add_half(cell.height_word);
        }
    }
    return hash;
}

void check_stock(const char* path, int width, int height, std::uint64_t expected) {
    const auto layer = Map_LoadTerrainLayer(path);
    const CloseRows rows;
    require(layer.version == 0x300U && !layer.recompute_shades && map_width() == width && map_height() == height,
            "Stock MAP dimensions, version or shade mode");
    const auto actual = fingerprint();
    std::printf("%s: %dx%d, %016llx\n", path, width, height, static_cast<unsigned long long>(actual));
    require(actual == expected, "Stock MAP terrain fingerprint mismatch");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-map-terrain-probe <private-gamedata-root>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    check_formats();
    check_stock("dark\\scenario\\FIXED\\M01F\\M01F.map", 60, 60, 0x9adb92dc965be923ULL);
    check_stock("dark\\scenario\\FIXED\\FGX1\\FGX1.map", 120, 120, 0x8271ba266debcbe4ULL);
    check_stock("dark\\scenario\\MULTI\\2bah\\2bah.map", 100, 100, 0xa9fa74b6709d6c99ULL);
    std::puts("PASS native MAP terrain: all three stock fingerprints and layer boundaries");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
