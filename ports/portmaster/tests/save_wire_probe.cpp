#include "save/save.h"
#include "io/cfile.h"
#include "core/crc32.h"
#include "save/saveblk.h"
#include "save/saveget.h"
#include "save/saveptr.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;
using File = std::unique_ptr<CFILE, decltype(&Cfile_Destruct)>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Record {
    void* data;
    Record(unsigned size) : data(dk_calloc(1, size)) { require(data != nullptr, "fixture allocation"); }
    ~Record() { dk_free(&data); }
    std::byte* at(std::size_t offset) { return static_cast<std::byte*>(data) + offset; }
};

std::vector<char> read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

std::uint32_t scalar(const std::vector<char>& bytes, unsigned offset) {
    require(offset <= bytes.size() && bytes.size() - offset >= 4, "fixture scalar outside file");
    return load_word(bytes.data() + offset);
}

std::uint32_t independent_crc(const char* data, std::size_t size) {
    std::uint32_t crc = UINT32_MAX;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= static_cast<std::uint32_t>(static_cast<unsigned char>(data[i])) << 24;
        for (int bit = 0; bit < 8; ++bit) crc = (crc << 1) ^ ((crc & 0x80000000u) ? 0x04c11db7u : 0u);
    }
    return ~crc;
}

void write_fixture(const char* name, const std::vector<char>& data) {
    File file(Cfile_Construct(), &Cfile_Destruct);
    require(Cfile_Create(file.get(), name, 0) == 1 &&
        Cfile_Put(file.get(), data.data(), static_cast<int>(data.size())) == data.size() &&
        Cfile_Close(file.get()) == 1, "fixture transaction");
}

void headers(LegacyAddressSpace& memory, const std::filesystem::path& directory) {
    auto* shell = memory.resolve(0x0060c220u, 0x3b8);
    std::memset(shell, 0, 0x3b8);
    store_word(shell + 0x0c, 0xec);
    shell[0x10] = std::byte{1};
    std::memcpy(memory.resolve(0x0074e718u, 16), "M01F\0", 5);
    store_word(memory.resolve(0x0074d6fcu, 4), 1);
    store_word(memory.resolve(0x00618b7du, 4), 0);

    require(Save_WriteGame("save\\Progress.sav", 1) == 1, "write progress through real Save_WriteGame");
    auto data = read_file(directory / "progress.sav");
    require(data.size() == 0x3dc && scalar(data, 0) == 0x3d4 &&
        scalar(data, 4) == 0x00070003 && scalar(data, 8) == 1 &&
        scalar(data, 12) == 0 && !std::memcmp(data.data() + 16, "M01F\0", 5) &&
        scalar(data, 44) == 0xeb && scalar(data, 0x3d8) == independent_crc(data.data() + 4, 0x3d4),
        "legacy shell header size, tags, scenario and independent CRC");
    shell[0x20] = std::byte{5};
    require(Save_WriteGame("SAVE/PROGRESS.SAV", 1) == 0 &&
        read_file(directory / "progress.sav") == data, "casefold overwrite refusal");
    std::array<unsigned char, 0x3b8> info{};
    require(Save_ReadShellInfo("save/progress.sav", info.data()) == 0 &&
        std::memcmp(info.data(), data.data() + 0x20, info.size()) == 0 &&
        Save_IsGameShellOnly("progress.sav") == 1 && Save_IsGameTypeAnyCampaign("progress.sav", 0) == 1 &&
        std::strcmp(Save_ScenarioName(), "M01F") == 0, "read real shell header");
    require(Save_ReadGame("progress.sav", 0) == 3, "gameplay header path rejects shell-only progress");
    data.back() ^= 1;
    write_fixture("corrupt.sav", data);
    require(Save_ReadShellInfo("corrupt.sav", info.data()) == 1, "reject bad header CRC");
    store_word(data.data() + 8, 0); // Gameplay header, not a gameplay body.
    data[0x30] = 0;
    store_word(data.data() + 0x3d8, independent_crc(data.data() + 4, 0x3d4));
    write_fixture("header-only.sav", data);
    require(Save_ReadGame("header-only.sav", 0) == 2 && Save_ReadGame("header-only.sav", 1) == 3 &&
        shell[0x20] == std::byte{5}, "gameplay header inspection is not a gameplay restore");
    require(Save_WriteGame("world.sav", 0) == 0 && !std::filesystem::exists(directory / "world.sav"),
        "unavailable gameplay save does not publish");
}

void block_list(LegacyAddressSpace& memory, const std::filesystem::path& directory) {
    Record root(4), trail(8), first(24), second(24);
    const auto ref = [&](const Record& record) { return memory.encode(record.data); };
    store_word(root.at(0), ref(trail));
    store_word(trail.at(0), ref(first));
    store_word(trail.at(4), ref(second));
    store_word(first.at(0), 0xdeadbeef);
    store_word(first.at(0x10), ref(second));
    store_word(second.at(0x14), ref(first));

    Save_Reset();
    SaveBlock_Init();
    SavePtr_Init();
    Save_Block_(1, root.data, 1, 4);
    Save_Ptr_(root.data, trail.data, 1);
    Save_GetTrail(trail.data);
    require(SaveBlock_Count() == 4 && SaveBlock_Globals() == 1, "real collector recorded four blocks");
    SaveBlock_AssignIds();
    require(Save_PI() == 1, "relocate registered fields");
    {
        File file(Cfile_Construct(), &Cfile_Destruct);
        require(Cfile_Create(file.get(), "blocks.sav", 0) == 1, "open block transaction");
        Save_WriteBlockList(file.get());
        require(Cfile_Close(file.get()) == 1, "publish block-list fixture");
    }
    SavePtr_Relocate(false);
    SavePtr_Shutdown();
    SaveBlock_Shutdown();
    require(load_word(root.at(0)) == ref(trail) && load_word(first.at(0x10)) == ref(second), "retail fields restored");

    auto data = read_file(directory / "blocks.sav");
    require(data.size() == 132 && scalar(data, 0) == 1 && scalar(data, 4) == 0x5a5a5a5a &&
        (scalar(data, 8) & 0x3fffffff) == 0x10100004 && scalar(data, 24) == 3 &&
        (scalar(data, 32) & 0x3fffffff) == 0x01f00008 &&
        (scalar(data, 44) & 0xfff00000) == 0xf2600000 &&
        scalar(data, 40) == independent_crc(data.data() + 44, 8), "legacy block layout and independent CRC");
    store_word(data.data() + 44, 0xf2600abc);
    store_word(data.data() + 40, independent_crc(data.data() + 44, 8));
    write_fixture("bad-target.sav", data);
    auto wrong_type = data;
    store_word(wrong_type.data() + 44, scalar(wrong_type, 36));
    store_word(wrong_type.data() + 40, independent_crc(wrong_type.data() + 44, 8));
    write_fixture("wrong-type.sav", wrong_type);

    Record live_root(4);
    store_word(live_root.at(0), 0xaabbccdd);
    SaveBlock_Init();
    SavePtr_Init();
    save_mode() = 4;
    Save_Block_(1, live_root.data, 1, 4);
    save_mode() = 0;
    const auto read = [&](const char* filename, bool reject) {
        File file(Cfile_Construct(), &Cfile_Destruct);
        require(Cfile_Open(file.get(), filename) == 1, "open block read");
        if (reject) {
            bool rejected = false;
            try { Save_ReadBlockList(file.get()); }
            catch (const std::runtime_error&) { rejected = true; }
            require(rejected && load_word(live_root.at(0)) == 0xaabbccdd && SaveBlock_Count() == 1 &&
                    SaveBlock_IndexEmpty(),
                "bad relocation rejected without publishing a global");
        } else {
            Save_ReadBlockList(file.get());
            const auto* loaded_trail = memory.resolve(load_word(live_root.at(0)), 8);
            const auto* loaded_first = memory.resolve(load_word(loaded_trail), 24);
            const auto* loaded_second = memory.resolve(load_word(loaded_trail + 4), 24);
            require(memory.encode(loaded_trail) != ref(trail) && load_word(loaded_first) == 0xdeadbeef &&
                memory.resolve(load_word(loaded_first + 0x10), 24) == loaded_second &&
                memory.resolve(load_word(loaded_second + 0x14), 24) == loaded_first,
                "actual Save_GetPtrs restored two waypoints onto fresh allocations");
            SaveBlock_Discard();
        }
    };
    read("bad-target.sav", true);
    read("wrong-type.sav", true);
    read("blocks.sav", false);
    SavePtr_Shutdown();
    SaveBlock_Shutdown();
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        const auto root = std::filesystem::path(argv[1]);
        EnginePlatform platform(root);
        const auto saves = root.parent_path() / "save";
        require(!std::filesystem::exists(saves), "fixture requires a fresh isolated directory");
        headers(platform.memory(), saves);
        block_list(platform.memory(), saves);
        std::puts("PASS shell-progress transaction and TRAIL/WAYPOINT block-list wire round trip");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
