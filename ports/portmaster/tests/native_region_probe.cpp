#include "core/id.h"
#include "io/packman.h"
#include "world/region.h"
#include "io/tfendcnd.h"
#include "io/tfparse.h"

#include <array>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* detail) {
    if (!valid) throw std::runtime_error(detail);
}

void check(EnginePlatform& engine, const char* file, const auto& expected, int next_id) {
    const auto parse = engine.find_function<int (*)(TextfileParser*, int)>(0x00498F40U);
    require(parse != nullptr, "Missing typed region parser");
    Id_Reset();
    const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> source(Textfile_Open(file, 0), Textfile_Close);
    require(source != nullptr, "Cannot open stock scenario");
    char token[256]{};
    unsigned count = 0;
    while (Textfile_NextToken(source.get(), token, sizeof(token))) {
        if (std::string_view(token) != "DefineRegion") continue;
        require(parse(source.get(), 1) && ++count <= expected.size(), "Stock region directive failed");
    }
    require(count == expected.size() && Id_New() == next_id, "Stock region count or numeric ID claim differs");
    std::vector<LegacyWord> addresses;
    auto* item = Region_Iterate(1);
    for (const auto& fields : expected) {
        const auto [id, x, y, right, bottom] = fields;
        require(item && item->id == static_cast<unsigned>(id) && !item->type && item->x == x && item->y == y &&
                item->right_or_radius == right && item->bottom == bottom, "Stock region order or bounds differ");
        addresses.push_back(engine.memory().encode(item));
        require(Region_IsTileXYInRegion(item, x / 24, y / 24) &&
                Region_IsTileXYInRegion(item, right / 24, bottom / 24) &&
                !Region_IsTileXYInRegion(item, right / 24 + 1, bottom / 24), "Stock tile boundary differs");
        item = Region_Iterate(0);
    }
    require(!item, "Stock region iteration returned extra entries");
    const auto [first_id, left, top, right, bottom] = expected.front();
    auto* first = Region_FindRegionID(first_id);
    require(first && Region_FindRegionAt(left, top) == first && Region_FindRegionAt(right, bottom) == first,
            "Inclusive stock pixel boundary differs");
    auto* duplicate = Region_Add(first);
    require(Region_FindRegionID(first_id) == first, "First stock match lost precedence");
    Region_Delete(first);
    require(Region_FindRegionID(first_id) == duplicate, "Removal did not expose the later duplicate");
    addresses.push_back(engine.memory().encode(duplicate));
    std::vector<std::uint32_t> visit;
    const auto stop = [](REGION* region, void* context) {
        static_cast<std::vector<std::uint32_t>*>(context)->push_back(region->id);
        return 17;
    };
    require(Region_ApplyToAll(stop, &visit) == 17 && visit.size() == 1 &&
            visit.front() == static_cast<unsigned>(expected[1][0]), "Visitor order or stop result differs");
    Region_Free();
    for (const auto ref : addresses) {
        bool retired = false;
        try { engine.memory().resolve(ref, sizeof(REGION)); } catch (const std::out_of_range&) { retired = true; }
        require(retired, "Region payload survived retirement");
    }
    require(!Region_Iterate(1) && !Region_FindRegionID(first_id), "Region_Free retained entries");
    std::printf("PASS %s: %u stock rectangles, order, IDs and inclusive boundaries\n", file, count);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "Cannot initialize PackMan");
    Region_Init();
    engine.bind(0x00498F40U, &Textfile_ParseDefineRegion);
    constexpr std::array<std::array<int, 5>, 3> m01f{{
        {1241, 296, 1077, 496, 1235}, {1242, 159, 569, 286, 682}, {1243, 179, 915, 302, 1008},
    }};
    constexpr std::array<std::array<int, 5>, 7> fgx1{{
        {1493, 2003, 1939, 2349, 2355}, {1494, 14, 1842, 739, 2880}, {1495, 700, 963, 930, 1222},
        {1497, 2336, 893, 2556, 1138}, {1498, 1604, 258, 1809, 481}, {3281, 22, 28, 525, 475},
        {3282, 2332, 2354, 2847, 2858},
    }};
    check(engine, "dark/scenario/FIXED/M01F/M01F.scn", m01f, 1244);
    check(engine, "dark/scenario/FIXED/FGX1/FGX1.scn", fgx1, 3283);
    const auto list = load_word(engine.memory().resolve(0x00730334U, 4));
    const REGION circle{999, 1, 240, 240, 48, 0, {}};
    auto* placed = Region_Add(&circle);
    require(Region_FindRegionAt(288, 240) == placed && !Region_FindRegionAt(289, 240) &&
            Region_IsTileXYInRegion(placed, 12, 12) && !Region_IsTileXYInRegion(placed, 13, 10),
            "Legacy circle truncation or edge differs");
    Region_Shutdown();
    Region_Shutdown();
    bool released = false;
    try { engine.memory().resolve(list, 1); } catch (const std::out_of_range&) { released = true; }
    require(released && !load_word(engine.memory().resolve(0x00730334U, 4)), "Registry survived shutdown");
    PackMan_Done();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
