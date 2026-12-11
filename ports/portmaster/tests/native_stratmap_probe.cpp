#include "core/line.h"
#include "world/map.h"
#include "world/stratmap.h"

#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool result, const char* detail) {
    if (!result) throw std::runtime_error(detail);
}

template<class Error, class Action>
void rejects(Action action, const char* detail) {
    try { action(); }
    catch (const Error&) { return; }
    throw std::runtime_error(detail);
}

void check(EnginePlatform& engine, unsigned columns, unsigned rows) {
    auto& memory = engine.memory();
    const auto make = engine.find_function<decltype(&Strategy_Map_New)>(0x004256F0U);
    const auto destroy = engine.find_function<decltype(&Strategy_Map_Delete)>(0x00425750U);
    require(make && destroy, "Missing strategy-map ABI");
    auto* map = make(columns, rows, 8);
    const auto map_word = memory.encode(map);
    require(memory.allocation_size({map_word}) == 0x38 && map->field_0x24 == rows &&
                map->field_0x28 == columns && map->field_0x2C == 8 &&
                !map->field_0x30 && !map->field_0x34,
            "Strategy-map fields or allocation width differ from stock");
    for (auto& team : map->teams) require(!load_word(&team), "New strategy map published an AI team");

    auto* grid = Strategy_Map_NewPartitionGrid(map);
    const auto grid_word = memory.encode(grid);
    require(memory.allocation_size({grid_word}) == rows * 4, "Partition table has non-stock stride");
    std::vector<LegacyWord> grid_rows;
    for (unsigned y = 0; y < rows; ++y) {
        const auto word = load_word(&grid[y]);
        require(word && memory.allocation_size({word}) == columns * 4, "Wrong row allocation width");
        grid_rows.push_back(word);
        for (unsigned x = 0; x < columns; ++x)
            require(!load_word(&Strategy_Map_PartitionCell(map, grid, y, x)), "Partition cell not zeroed");
    }
    const auto borrowed = memory.allocate(4);
    auto& first = Strategy_Map_PartitionCell(map, grid, 0, 0);
    auto& last = Strategy_Map_PartitionCell(map, grid, rows - 1, columns - 1);
    store_word(&first, borrowed.value);
    store_word(&last, borrowed.value);
    rejects<std::out_of_range>([&] { Strategy_Map_PartitionCell(map, grid, rows, 0); }, "Out-of-bounds row resolved");
    rejects<std::out_of_range>([&] { Strategy_Map_PartitionCell(map, grid, 0, columns); }, "Out-of-bounds column resolved");
    store_word(&grid[rows - 1], grid_rows[0]);
    rejects<std::logic_error>([&] { Strategy_Map_ClearPartitionGrid(map, grid); }, "Cleared aliased row table");
    rejects<std::logic_error>([&] { Strategy_Map_DeletePartitionGrid(map, grid); }, "Released aliased row table");
    require(load_word(&first) == borrowed.value && load_word(&last) == borrowed.value,
            "Malformed table changed live rows before rejection");
    store_word(&grid[rows - 1], grid_rows.back());
    Strategy_Map_ClearPartitionGrid(map, grid);
    require(!load_word(&first) && !load_word(&last), "Partition clear left populated cells");
    store_word(&last, borrowed.value);
    Strategy_Map_DeletePartitionGrid(map, grid);
    require(memory.allocation_size(borrowed) == 4, "Grid incorrectly freed a cell payload");
    memory.release(borrowed);
    grid_rows.push_back(grid_word);
    destroy(map);
    grid_rows.push_back(map_word);
    for (const auto word : grid_rows)
        rejects<std::out_of_range>([&] { memory.resolve(word, 1); }, "Strategy allocation survived retirement");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x004256F0U, &Strategy_Map_New);
    engine.bind(0x00425750U, &Strategy_Map_Delete);
    rejects<std::out_of_range>([] { Strategy_Map_New(0, 8, 8); }, "Accepted empty dimensions");
    rejects<std::out_of_range>([] { Strategy_Map_New(8, 8, 0); }, "Accepted zero scale");
    rejects<std::out_of_range>([] { Strategy_Map_New(UINT32_MAX, UINT32_MAX, 8); }, "Accepted overflowing grid size");
    check(engine, 4, 3); // Detect width/height transposition regardless of stock square maps.

    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\M01F\\M01F.map");
    require(map_width() == 60 && map_height() == 60, "Wrong stock M01F dimensions");
    check(engine, (map_width() + 7) / 8, (map_height() + 7) / 8);
    Line_Closedown();
    Map_LoadTerrainLayer("dark\\scenario\\FIXED\\FGX1\\FGX1.map");
    require(map_width() == 120 && map_height() == 120, "Wrong stock FGX1 dimensions");
    check(engine, (map_width() + 7) / 8, (map_height() + 7) / 8);
    Line_Closedown();

    std::puts("PASS strategy map: M01F 60x60 -> 8x8, FGX1 120x120 -> 15x15; checked grid ownership");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
