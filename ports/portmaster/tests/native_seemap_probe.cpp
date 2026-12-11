#include "world/seemap.h"

#include <array>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

template<class Error, class Action>
void reject(Action action, const char* reason) {
    try { action(); }
    catch (const Error&) { return; }
    throw std::runtime_error(reason);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    const auto word = [&](LegacyWord va) { return load_word(memory.resolve(va, 4)); };
    constexpr auto next = 0x0061B828U, count = 0x0061B82CU, head = 0x0061B830U;
    Seemap_Init();
    std::array<SEEMAP, 5> maps{};
    for (auto& map : maps) {
        map.teams = map.x = map.y = map.radius = 9;
        require(Seemap_Get(&map) == &map && !map.teams && !map.x && !map.y && !map.radius,
                "actor state initialization");
    }
    auto* first = maps[0].slots[0].map.get();
    auto* second = maps[4].slots[0].map.get();
    const auto first_word = memory.encode(first), second_word = memory.encode(second);
    require(first != second && first->id == 0 && second->id == 1 && first->used == 255 &&
            second->used == 3 && first->next.get() == second && second->previous.get() == first &&
            word(count) == 2 && word(next) == 2 && word(head) == second_word, "stock list and capacity");
    for (unsigned slot = 0; slot < 8; ++slot)
        require(maps[slot / 2].slots[slot % 2].map.get() == first &&
                maps[slot / 2].slots[slot % 2].mask == 1U << slot,
                "stock packed bit order");
    reject<std::logic_error>(Seemap_Init, "reset orphaned live maps");
    auto bad = maps[1];
    bad.slots[1].mask = 0;
    reject<std::invalid_argument>([&] { Seemap_Unget(&bad); }, "invalid second slot accepted");
    require(first->used == 255, "failed retirement changed first slot");

    auto* cells = Seemap_Bytemap(first);
    cells[0] = cells[39 * 39 - 1] = 255;
    Seemap_Unget(&maps[1]);
    require(!maps[1].slots[0].map && !maps[1].slots[1].map && first->used == 243 &&
            word(head) == first_word && first->previous.get() == second,
            "retired partial map moves to the head");
    reject<std::invalid_argument>([&] { Seemap_Unget(&maps[1]); }, "double retirement accepted");
    Seemap_Get(&maps[1]);
    require(maps[1].slots[0].mask == 4 && maps[1].slots[1].mask == 8 &&
            cells[0] == 243 && cells[39 * 39 - 1] == 243 && first->used == 255,
            "reusing bits clears only the recycled planes");
    Seemap_Unget(&maps[4]);
    require(!first->previous && word(count) == 1 && word(head) == first_word,
            "release an empty non-head map");
    reject<std::out_of_range>([&] { memory.resolve(second_word, 1); }, "second map remains live");
    for (unsigned i = 0; i < 4; ++i) Seemap_Unget(&maps[i]);
    require(!word(head) && !word(count) && word(next) == 2, "release the last map");
    reject<std::out_of_range>([&] { memory.resolve(first_word, 1); }, "first map remains live");
    Seemap_Init();
    require(!word(next), "stock ID reset");
    std::puts("PASS Seemap: stock layout, packed planes, reuse, validation and retirement");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native Seemap: %s\n", error.what());
    return 1;
}
