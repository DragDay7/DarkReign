#include "world/fog.h"
#include "core/line.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "world/pathsrch.h"
#include "world/pathsrch_records.h"

#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
using Word = portmaster::LegacyWord;
auto& memory() { return portmaster::EnginePlatform::current().memory(); }
Word word(Word va) { return portmaster::load_word(memory().resolve(va, 4)); }

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void require_released(Word ref) {
    try { memory().resolve(ref, 1); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("Mapgrid allocation survived teardown");
}

struct ArenaRecord {
    explicit ArenaRecord(std::size_t size) : ref(memory().allocate(size)) {}
    ~ArenaRecord() { memory().release(ref); }
    void set(unsigned offset, Word value) {
        portmaster::store_word(memory().resolve(memory().offset(ref.value, offset), 4), value);
    }
    portmaster::LegacyRef<void> ref;
};

void check_region() {
    // Isolate the documented BUILDING link and footprint fields. The
    // fixture does not install unit-type services or pretend to load definitions.
    ArenaRecord type(0x2CC), footprint(12), pixels(4), entity(0x174);
    type.set(8, footprint.ref.value);
    type.set(0x224, (2U << 16) | (1U << 20));
    footprint.set(4, 2);
    footprint.set(8, pixels.ref.value);
    pixels.set(0, 31U | (5U << 16));
    entity.set(0, type.ref.value);
    entity.set(0x50, 2);
    entity.set(0x70, 15);
    entity.set(0x74, 15);
    auto* building = reinterpret_cast<BUILDING*>(memory().resolve(entity.ref.value, 1));
    Mapgrid_PutBuilding(building, 15, 15);
    struct Visit { BUILDING* expected; int calls{}; } visit{building};
    const MapgridBuildingVisitor visitor = +[](BUILDING* candidate, void* context) {
        auto& result = *static_cast<Visit*>(context);
        require(result.expected == candidate, "Tile region visited an unrelated building");
        ++result.calls;
    };
    Mapgrid_IterateBuildingsInTileRect(visitor, &visit, 15, 15, 16, 16);
    require(visit.calls == 0, "Empty footprint pixel reported as a building");
    Mapgrid_IterateBuildingsInTileRect(visitor, &visit, 16, 15, 17, 16);
    require(visit.calls == 1, "Occupied footprint across a mapgrid boundary was not visited");
    Mapgrid_RemoveBuilding(building, 15, 15);
    Mapgrid_IterateBuildingsInTileRect(visitor, &visit, 15, 15, 17, 16);
    require(visit.calls == 1, "Removed building was still visited");
}

void check_stock(const char* map, int width, int height) {
    Map_LoadTerrainLayer(map);
    struct Cleanup { ~Cleanup() { Fog_Done(); Mapgrid_Done(); Pathsrch_CloseCells(); Line_Closedown(); } } cleanup;
    Pathsrch_Reset();
    const auto path_rows = word(0x0074F4E8U);
    const auto path_marks = word(0x0074F4ECU);
    const auto path_data = word(path_rows);
    require(memory().allocation_size({path_rows}) == height * 4U &&
            memory().allocation_size({path_marks}) == static_cast<unsigned>(height) &&
            memory().allocation_size({path_data}) == width * height * sizeof(PATH_CELL),
            "Incorrect search-grid allocation");
    for (int y = 0; y < height; ++y)
        require(word(path_rows + y * 4U) == path_data + y * width * sizeof(PATH_CELL),
                "Incorrect search-grid row stride");
    auto* marks = reinterpret_cast<std::uint8_t*>(memory().resolve(path_marks, height));
    auto* path_cell = reinterpret_cast<PATH_CELL*>(memory().resolve(path_data, sizeof(PATH_CELL)));
    require(marks[0] == 1 && marks[height - 1] == height && path_cell->stamp == 0, "Search-grid seed state");
    marks[0] = 255;
    path_cell->stamp = 8;
    Pathsrch_AdvanceRowMarks();
    require(marks[0] == 1 && marks[1] == 3 && path_cell->stamp == 0, "Search-grid stamp wrap");
    Pathsrch_Reset();
    require_released(path_rows);
    require_released(path_data);
    require_released(path_marks);
    Map_ForceRedrawNextDisplay();
    require(!Map_ReadyToDraw() && word(0x00619200U) == 0x80808080U, "Map tile-cache invalidation");
    Map_ScrollTo(0, 0);
    Map_ScrollBy(17, 29);
    int tile_x, tile_y;
    Map_MouseViewConvert(7, 51, &tile_x, &tile_y, 24, 24, 1);
    require(tile_x == 1 && tile_y == 2, "Camera offset and mouse-to-world coordinates diverged");
    Map_ScrollBy(10000, 10000);
    require(word(0x005D3DF0U) == static_cast<unsigned>(width * 24 - 448) &&
            word(0x005D3DF4U) == static_cast<unsigned>(height * 24 - 448), "Stock camera bounds");
    Map_ScrollBy(-10000, -10000);
    require(!word(0x005D3DF0U) && !word(0x005D3DF4U), "Camera lower bounds");
    Mapgrid_InitRows();
    const auto gx = static_cast<Word>((width + 15) / 16), gy = static_cast<Word>((height + 15) / 16);
    const auto rows = word(0x005CE46CU), cells = word(rows);
    require(word(0x005CE470U) == gx && word(0x005CE474U) == gy &&
            memory().allocation_size({rows}) == gy * 4 &&
            memory().allocation_size({cells}) == gx * gy * sizeof(MAPGRID_CELL), "Invalid mapgrid allocation");
    for (Word y = 0; y < gy; ++y) {
        require(word(rows + y * 4) == cells + y * gx * sizeof(MAPGRID_CELL), "Mapgrid row stride changed");
    }
    check_region();

    const auto fog_init = orig_fn<decltype(&Fog_Init)>(0x00419C70U);
    fog_init(3, "dark\\graphics\\fogtile.fog", 1, 1);
    require(!Fog_Visible(0, 0, 0) && word(0x007427D0U), "Full Fog_Init did not load real fog state");
    int x = -1, y = -1;
    for (Word cell = 0; cell < gx * gy; ++cell) {
        require(Mapgrid_GetNextFogChangedGrid(&x, &y, 7) && x == static_cast<int>(cell % gx) &&
                y == static_cast<int>(cell / gx), "Fog notification did not mark the entire grid in scan order");
    }
    require(!Mapgrid_GetNextFogChangedGrid(&x, &y, 7) && !Mapgrid_GetNextFogChangedGrid(&x, &y, 8),
            "Fog cursor repeated entries or widened the eight-bit mask");
    Mapgrid_ChangeFog(-3, 16, 16, 32, 0x80);
    require(Mapgrid_GetNextFogChangedGrid(&x, &y, 7) && x == 0 && y == 1 &&
            !Mapgrid_GetNextFogChangedGrid(&x, &y, 7), "Fog rectangle clipping");
    Fog_Done();
    Mapgrid_Done();
    require(!word(0x005CE46CU) && !Mapgrid_GetNextFogChangedGrid(&x, &y, 7), "Retired grid still queryable");
    require_released(rows);
    require_released(cells);
    std::printf("%s: %ux%u grid, stock fog notification and retirement verified\n", map, gx, gy);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-mapgrid-probe <private-gamedata-root>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::install_mapgrid_bindings(platform);
    dk::install_fog_bindings(platform);
    check_stock("dark\\scenario\\FIXED\\M01F\\M01F.map", 60, 60);
    check_stock("dark\\scenario\\FIXED\\FGX1\\FGX1.map", 120, 120);
    std::puts("PASS native camera coordinates, path-grid reset, Mapgrid rows, region queries, Fog_Init and retirement");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
