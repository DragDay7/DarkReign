#include "world/fog.h"
#include "core/line.h"
#include "world/map.h"

#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
using Word = portmaster::LegacyWord;

auto& memory() { return portmaster::EnginePlatform::current().memory(); }

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Word word(Word va) { return portmaster::load_word(memory().resolve(va, 4)); }

void require_released(Word ref) {
    try { memory().resolve(ref, 1); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("Fog teardown retained arena allocation");
}

void check_map(const char* map) {
    Map_LoadTerrainLayer(map);
    struct CloseRows {
        ~CloseRows() { Fog_Done(); Line_Closedown(); }
    } cleanup;
    const auto width = map_width(), height = map_height();
    const auto width_bytes = static_cast<Word>(width) * 2;
    const auto row = Line_GetElement(width - 1, height - 1, __FILE__, __LINE__);
    require(ALTITUDE(width - 1, height - 1) == (row->height_word & 31) && ALTITUDE(width, height) == 0,
            "Fog altitude is not sourced from the freshly loaded Line rows");
    constexpr Word descriptor = 0x007427D0U;
    constexpr Word low = 0x007425C0U, high = 0x007425E4U;
    constexpr const char* fog_path = "dark\\graphics\\fogtile.fog";
    for (int shroud = 0; shroud < 2; ++shroud) {
        for (int fog = 0; fog < 2; ++fog) {
            Fog_InitTerrainState(fog_path, shroud, fog);
            const auto data = word(descriptor);
            require(data && word(0x005CD90CU) == 1 && memory().allocation_size({data}) == 5476 &&
                    word(descriptor + 4) == data + 48 && word(descriptor + 80 * 4) == data + 5476 - 48,
                    "Stock fog tile descriptor or offsets differ");
            std::uint64_t hash = 14695981039346656037ULL;
            const auto* payload = memory().resolve(data, 5476);
            for (unsigned i = 0; i < 5476; ++i)
                hash = (hash ^ std::to_integer<unsigned>(payload[i])) * 1099511628211ULL;
            require(hash == 0xDF4E6105FDBBD813ULL, "Stock FOGT payload differs");
            const unsigned initial = (shroud ? 0 : 0x8000) + !fog;
            for (auto map_base : {low, high}) {
                for (unsigned team = 0; team < 9; ++team) {
                    const auto rows = word(map_base + team * 4);
                    const auto first = word(rows);
                    require(memory().allocation_size({rows}) == static_cast<unsigned>(height) * 4 &&
                            memory().allocation_size({first}) == width_bytes * height + 2,
                            "Wrong fog row or cell allocation extent");
                    for (int y = 0; y < height; ++y) {
                        const auto start = word(rows + y * 4);
                        require(start == first + y * width_bytes, "Fog row does not reference its contiguous cell plane");
                        const auto* cells = memory().get(portmaster::LegacyRef<std::uint16_t>{start});
                        for (int x = 0; x < width; ++x) require(cells[x] == initial, "Wrong initial fog cell");
                    }
                }
            }
            require(Fog_Seen(0, 0, 8) == (shroud ? 0 : 0x8000) &&
                    Fog_Visible(0, 0, 8) == (!shroud && !fog) &&
                    Fog_HiVisible(width - 1, height - 1, 8) == (!shroud && !fog) &&
                    !Fog_Visible(width, height, 0), "Fog visibility semantics differ");
            const auto* slopes = memory().get(portmaster::LegacyRef<std::int32_t[67][20]>{0x00615AC0U});
            require((*slopes)[0][0] == INT32_MIN && (*slopes)[0][19] == -113825 &&
                    (*slopes)[66][19] == 113825, "Fog fixed-point slopes differ");
            const auto rows = word(low);
            const auto cells = word(rows);
            Fog_Done();
            require(!word(low) && !word(high + 8 * 4) && !word(descriptor), "Fog teardown left live slots");
            require_released(data);
            require_released(rows);
            require_released(cells);
        }
    }
    bool refused = false;
    try { Fog_InitTerrainState("dark\\graphics\\truncated-fog.fog", 1, 1); }
    catch (const std::runtime_error&) { refused = true; }
    require(refused && !word(low) && !word(high) && !word(descriptor), "Invalid descriptor left partial fog state");
    std::printf("%s: %dx%d, stock FOGT and all four visibility modes verified\n", map, width, height);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-fog-probe <private-gamedata-root>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_fog_bindings(platform);
    check_map("dark\\scenario\\FIXED\\M01F\\M01F.map");
    check_map("dark\\scenario\\FIXED\\FGX1\\FGX1.map");
    std::puts("PASS native FOGT and terrain state (without Mapgrid notification)");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
