#include "io/packman.h"
#include "render/palstuff.h"

#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace dk;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

auto& memory() { return portmaster::EnginePlatform::current().memory(); }

struct Hash {
    std::uint64_t value = 14695981039346656037ULL;

    void append(portmaster::LegacyWord va, std::size_t size) {
        const auto* bytes = memory().resolve(va, size);
        for (std::size_t i = 0; i < size; ++i)
            value = (value ^ std::to_integer<unsigned>(bytes[i])) * 1099511628211ULL;
    }
};

std::uint64_t palette_hash() {
    Hash hash;
    for (const auto va : {0x007A8440U, 0x007A8544U, 0x007A8668U, 0x007A8100U, 0x007A8204U, 0x007A8328U})
        hash.append(va, 0x100);
    hash.append(0x00790100U, 0x8000);
    hash.append(0x00798100U, 0x10000);
    require(portmaster::load_word(memory().resolve(0x005C2E7CU, 4)) == 0x0076C000U,
            "Shade pointer is not a four-byte reference to the existing engine table");
    hash.append(0x0076C000U, 0x4100);
    hash.append(0x00770100U, 0x10000);
    hash.append(0x00780100U, 0x10000);
    return hash.value;
}

std::uint64_t filters_hash() {
    Hash hash;
    hash.append(0x0076A800U, 17 * 256);
    return hash.value;
}

void verify_tables(std::uint64_t palette, std::uint64_t filters) {
    require(palette_hash() == palette && filters_hash() == filters, "Palette or derived filter fingerprint mismatch");
    Hash phong;
    for (std::uint32_t y = 0; y < 128; ++y) phong.append(0x007A8780U + y * 256, 128);
    require(phong.value == 0xBC315156C913CD61ULL, "Phong shade fingerprint mismatch");
    const auto* divisions = memory().get(portmaster::LegacyRef<std::int32_t[8192]>{0x007B0780U});
    for (int i = -4096; i < 4096; ++i) require((*divisions)[i + 4096] == i / 24, "Invalid Phong division table");
    const auto* radar = memory().get(portmaster::LegacyRef<std::uint8_t[520]>{0x00760F90U});
    for (int i = 0; i < 520; ++i) {
        const int expected = i < 256 ? 17 : i < 264 ? 17 + i - 256 : i == 264 ? 21 : 19;
        require((*radar)[i] == expected, "Invalid radar color table");
    }
}

void check_stock(const char* config, const char* terrain, const char* expected_root,
                 std::uint64_t palette, std::uint64_t filters) {
    char root[260]{};
    require(PackMan_GetTerrainDir("dark", config, terrain, root, sizeof(root)) && root == std::string_view(expected_root),
            "Stock terrain config did not resolve the palette directory");
    const std::string path = std::string(root) + '\\' + terrain + ".pal";
    require(Palstuff_IsValid(path.c_str()) && Palstuff_Init(path.c_str()), "Stock terrain palette failed");
    verify_tables(palette, filters);
    std::printf("%s: palette=%016llx filters=%016llx\n", terrain,
                static_cast<unsigned long long>(palette), static_cast<unsigned long long>(filters));
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-palstuff-probe <private-gamedata-root>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_pack_io(platform);
    dk::install_packman_io(platform);
    dk::seed_packman_probe_paths();
    dk::PackMan_Init();
    struct ClosePackMan { ~ClosePackMan() { dk::PackMan_Done(); } } close;
    auto* class_id = memory().get(dk::portmaster::LegacyRef<std::int32_t>{0x0074D6A8U});
    require(dk::PackMan_RegisterClass("sprites", class_id), "Cannot register palette PackMan class");
    dk::PalStuff_SetPackClass(class_id);
    constexpr auto snow = 0x7D20843602053E37ULL;
    constexpr auto snow_filters = 0x24BDA893BFC78E86ULL;
    check_stock("PACKMAN.CFG", "Snow", "dark\\graphics\\snow", snow, snow_filters);
    check_stock("PackmnEx.cfg", "Alien", "dark\\graphics\\alien", 0x19943662332EB5C0ULL, 0xF4067309812F5CF2ULL);
    require(PackMan_AddPackFile("dark", "palette-probe.ftg", class_id) &&
            !Palstuff_IsValid("dark\\PackedSnow.pal") &&
            Palstuff_Init("dark\\PackedSnow.pal"), "PackMan member did not load the stock Snow payload");
    verify_tables(snow, snow_filters);
    require(!Palstuff_Init("dark\\missing.pal") && !Palstuff_Init("dark\\bad-signature.pal") &&
            !Palstuff_Init("dark\\bad-version.pal") && !Palstuff_Init("dark\\truncated.pal") &&
            !Palstuff_Init("dark\\bad-rgb.pal"), "Unavailable or invalid palette reported success");
    verify_tables(snow, snow_filters);
    std::puts("PASS native Palstuff: stock loose and packed payloads, computed tables, and rejected input");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
