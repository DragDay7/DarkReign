#include "save/saveget.h"
#include "save/saveblk.h"
#include "save/saveptr.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>

namespace dk {
namespace {
std::vector<std::pair<void*, int>> visited_fields;
}

// Exercise the production walkers and SaveBlock/SavePtr registries, isolating
// only their save.cpp entry glue from the still unported complete save unit.
void __fastcall Save_Ptr_(void* field, const void*, int type) {
    visited_fields.emplace_back(field, type);
    SavePtr_Add(&field);
}
void __fastcall Save_Block_(int flags, void* address, int type, int length) {
    if (flags || !address || length <= 0) throw std::runtime_error("unexpected probe block");
    auto* block = SaveBlock_NodeNew();
    block->address = address;
    block->descriptor = ((unsigned(type) & 0xff) << 20) | (unsigned(length) & 0xfffff);
    SaveBlock_NodeAdd(block);
}
} // namespace dk

namespace {
using namespace dk;
using namespace dk::portmaster;

void expect(bool value, const char* what) {
    if (!value) throw std::runtime_error(what);
}

struct Registries {
    Registries() {
        SaveBlock_Init();
        reset_fields();
    }
    ~Registries() {
        SavePtr_Shutdown();
        SaveBlock_Shutdown();
    }
    static void reset_fields() {
        SavePtr_Shutdown();
        SavePtr_Init();
        visited_fields.clear();
    }
};

struct Record {
    LegacyAddressSpace& memory;
    LegacyRef<void> allocation;
    std::byte* data;

    Record(LegacyAddressSpace& space, std::size_t size)
        : memory(space), allocation(space.allocate(size)), data(space.resolve(allocation.value, size)) {}
    ~Record() { memory.release(allocation); }
    std::uint32_t word(unsigned offset) const { return load_word(data + offset); }
    void word(unsigned offset, std::uint32_t value) { store_word(data + offset, value); }
};

void check_strides(LegacyAddressSpace& memory) {
    Record record(memory, 0x38);
    Save_GetPtrstrategy_map(record.data);
    expect(visited_fields.size() == 9, "strategy-map field count");
    for (int i = 0; i < 9; ++i)
        expect(visited_fields[i] == std::pair<void*, int>{record.data + 4 * i, 0x89}, "strategy-map offset or type");
    Registries::reset_fields();

    Record ids(memory, 8000);
    save_mode() = 0; // tagged load fields must register without resolving any tag.
    ids.word(0, 0xf2000007);
    Save_GetPtrPATHSRCHUNITQ(ids.data);
    expect(visited_fields.size() == 1000 && ids.word(0) == 0xf2000007, "load registers all UNIT_IDs without decoding");
    for (int i = 0; i < 1000; ++i)
        expect(visited_fields[i] == std::pair<void*, int>{ids.data + 8 * i, 0x20}, "UNIT_ID stride or type");
    Registries::reset_fields();
    Record short_slot(memory, 3);
    bool refused = false;
    try { Save_GetPtrTRAIL(short_slot.data); }
    catch (const std::out_of_range&) { refused = true; }
    expect(refused && visited_fields.empty(), "short pointer slot");
}

void check_ids(LegacyAddressSpace& memory) {
    Record ids(memory, 20), unit(memory, 0x2e8);
    unit.word(4, 23);
    ids.word(0, unit.allocation.value);
    ids.word(4, 23);
    ids.word(8, unit.allocation.value);
    ids.word(12, 99);
    ids.word(16, 0x76543210);
    save_mode() = 2;
    Save_GetPtrUNITID(ids.data);
    Save_GetPtrUNITID(ids.data + 8);
    expect(ids.word(0) == unit.allocation.value && ids.word(4) == 23 && !ids.word(8) &&
           ids.word(12) == UINT32_MAX && ids.word(16) == 0x76543210, "UNIT_ID validity and adjacent fields");
    ids.word(0, UINT32_MAX);
    ids.word(4, 19);
    Save_GetPtrBUILDID(ids.data);
    expect(ids.word(0) == UINT32_MAX && ids.word(4) == 19, "BUILD_ID minus-one sentinel");
    save_mode() = 0;
}

void check_trail(LegacyAddressSpace& memory) {
    Record trail(memory, 12), a(memory, 24), b(memory, 24);
    trail.word(0, a.allocation.value);
    trail.word(4, b.allocation.value);
    trail.word(8, 0x12345678); // adjacent bytes are not part of TRAIL.
    a.word(0, 0x11112222);
    a.word(0x10, b.allocation.value);
    b.word(0x0c, 0x33334444);
    b.word(0x14, a.allocation.value);

    b.word(0x10, a.allocation.value);
    bool refused = false;
    try { Save_GetTrail(trail.data); }
    catch (const std::runtime_error&) { refused = true; }
    expect(refused && visited_fields.empty() && !SaveBlock_Count(), "cyclic trail refused before publication");
    b.word(0x10, 0);
    Save_GetTrail(trail.data);
    expect(SaveBlock_Count() == 3, "TRAIL and two WAYPOINT blocks");
    const std::vector<std::pair<void*, int>> expected{
        {trail.data, 0x26}, {trail.data + 4, 0x26}, {a.data + 0x10, 0x26}, {a.data + 0x14, 0x26},
        {b.data + 0x10, 0x26}, {b.data + 0x14, 0x26},
    };
    expect(visited_fields == expected, "TRAIL/WAYPOINT field order and types");
    auto* first = SaveBlock_First();
    auto* node_a = SaveBlock_Next();
    auto* node_b = SaveBlock_Next();
    // The two high bits are the live tree's colour, not type/length.
    expect((first->descriptor & 0x3fffffff) == 0x01f00008 &&
           (node_a->descriptor & 0x3fffffff) == 0x02600018 &&
           (node_b->descriptor & 0x3fffffff) == 0x02600018 && !SaveBlock_Next(), "legacy block descriptors");
    SaveBlock_AssignIds();
    const auto id_a = node_a->id, id_b = node_b->id;
    SavePtr_Relocate(true);
    expect(trail.word(0) == id_a && trail.word(4) == id_b && trail.word(8) == 0x12345678 &&
           a.word(0x10) == id_b && a.word(0x14) == 0xf0000000 &&
           b.word(0x10) == 0xf0000000 && b.word(0x14) == id_a, "encoded tagged TRAIL/WAYPOINT words");
    expect((id_a & 0xfff00000) == 0xf2600000 && (id_b & 0xfff00000) == 0xf2600000 &&
           id_a != id_b && a.word(0) == 0x11112222 && b.word(0x0c) == 0x33334444, "legacy type and payload retained");

    Record fresh_trail(memory, 8), fresh_a(memory, 24), fresh_b(memory, 24);
    std::memcpy(fresh_trail.data, trail.data, 8);
    std::memcpy(fresh_a.data, a.data, 24);
    std::memcpy(fresh_b.data, b.data, 24);
    SavePtr_Shutdown();
    SaveBlock_Shutdown();
    SaveBlock_Init();
    SavePtr_Init();
    visited_fields.clear();
    auto* declared_a = SaveBlock_NodeNew();
    declared_a->address = fresh_a.data;
    declared_a->descriptor = 0x02600018;
    declared_a->id = id_a;
    SaveBlock_NodeAddId(declared_a);
    auto* declared_b = SaveBlock_NodeNew();
    declared_b->address = fresh_b.data;
    declared_b->descriptor = 0x02600018;
    declared_b->id = id_b;
    SaveBlock_NodeAddId(declared_b);
    Save_GetPtrTRAIL(fresh_trail.data);
    Save_GetPtrWAYPOINT(fresh_a.data);
    Save_GetPtrWAYPOINT(fresh_b.data);
    SavePtr_Relocate(false);
    expect(fresh_trail.word(0) == fresh_a.allocation.value && fresh_trail.word(4) == fresh_b.allocation.value &&
           fresh_a.word(0x10) == fresh_b.allocation.value && fresh_a.word(0x14) == 0 &&
           fresh_b.word(0x10) == 0 && fresh_b.word(0x14) == fresh_a.allocation.value, "decode onto fresh allocations");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        EnginePlatform platform(argv[1]);
        {
            Registries registries;
            check_strides(platform.memory());
            check_ids(platform.memory());
        }
        {
            Registries registries;
            check_trail(platform.memory());
        }
        std::puts("PASS saveget: legacy field strides, ID handling, cyclic refusal, TRAIL/WAYPOINT relocation");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
