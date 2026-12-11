#include "ai/ai.h"
#include "core/engine_math_state.h"
#include "audio/syncstr.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

std::uint32_t sync_crc(std::string_view message) {
    // Initial marked CRC is all ones. Its raw complement starts at zero;
    // the four zero bytes of the function word leave it unchanged.
    std::uint32_t raw = 0;
    for (const unsigned char byte : message) {
        raw ^= std::uint32_t(byte) << 24;
        for (int bit = 0; bit < 8; ++bit)
            raw = (raw << 1) ^ ((raw & 0x80000000U) ? 0x04c11db7U : 0U);
    }
    return ~raw;
}

void syncstr(LegacyAddressSpace& memory, const std::filesystem::path& root) {
    constexpr LegacyWord entries = 0x0070db10;
    constexpr LegacyWord source = 0x007182c4;
    const auto dump = root.parent_path() / "listdump.log";
    const auto asset_dump = root / "listdump.log";
    std::ofstream(dump) << "stale log";
    std::ofstream(asset_dump) << "untouched staged data";
    require(std::filesystem::is_regular_file(dump) && std::filesystem::is_regular_file(asset_dump),
            "fixture log paths");
    SyncStr_Init();
    require(!std::filesystem::exists(dump) && std::filesystem::is_regular_file(asset_dump),
            "remove only the stale log at the writable port root");
    SyncStr_Init(); // Missing log is normal.
    require(SyncStr_CRC() == UINT32_MAX &&
            load_word(memory.resolve(entries + 11 * 0x90 + 0x10, 4)) == 0, "reset ring and CRC");

    auto* source_name = dk_strdup("engine\\orders.cpp");
    require(source_name != nullptr, "fixture source name");
    store_word(memory.resolve(source, 4), memory.encode(source_name));
    store_word(memory.resolve(0x007182c0, 4), 123);
    timer_cycles() = 765;
    const auto* first = SyncStr_Dec(-42);
    const auto* second = SyncStr_Dec(81);
    require(!std::strcmp(first, "-42") && !std::strcmp(second, "81") && !*SyncStr_Hex(0x1f),
            "temporary decimal arguments and legacy empty hex argument");
    SyncStr_Add("probe", first, second, static_cast<const char*>(nullptr));
    auto* record = memory.resolve(entries, 0x90);
    require(load_word(record) == memory.encode(source_name) && load_word(record + 4) == 123 &&
            load_word(record + 8) == 765 && load_word(record + 12) == 0 &&
            !std::strcmp(reinterpret_cast<const char*>(record + 0x10), "probe -42 81 "),
            "legacy ring entry offsets and contents");
    for (const auto team : {0, 2}) store_word(memory.resolve(0x007611a0 + team * 0x274, 4), 1);
    require(SyncStr_Mark() && SyncStr_CRC() == sync_crc("probe -42 81 ") && !SyncStr_Mark(),
            "marked CRC matches independent CRC");
    SyncStr_UnMark(0);
    require(!SyncStr_Mark(), "remain marked until all active teams acknowledge");
    SyncStr_UnMark(2);
    require(SyncStr_Mark(), "allow next mark after last active team acknowledges");

    std::unique_ptr<std::FILE, decltype(&std::fclose)> stream(std::tmpfile(), &std::fclose);
    require(bool(stream), "temporary dump stream");
    SyncStr_Dump(stream.get());
    std::rewind(stream.get());
    char output[512]{};
    require(std::fread(output, 1, sizeof(output) - 1, stream.get()) > 0 &&
            std::strstr(output, "orders.cpp") && std::strstr(output, "probe -42 81 "),
            "native diagnostic dump contains actual ring entry");

    std::filesystem::create_directory(dump);
    bool rejected = false;
    try { SyncStr_Init(); }
    catch (const std::system_error&) { rejected = true; }
    require(rejected && std::filesystem::is_directory(dump) && SyncStr_CRC() == sync_crc("probe -42 81 "),
            "persistent cleanup failure is not reported as successful reset");
    std::filesystem::remove(dump);
    SyncStr_Init();
    store_word(memory.resolve(source, 4), 0);
    void* allocation = source_name;
    dk_free(&allocation);
}

void fsm(LegacyAddressSpace& memory) {
    constexpr LegacyWord first_choice = 0x0070cae0;
    auto* table = memory.resolve(first_choice, 9 * 0x10);
    std::memset(table, 0x5a, 9 * 0x10);
    AI_FSMInit();
    require(load_word(memory.resolve(0x005eb7fc, 4)) == 1, "FSM initialized flag");
    for (int i = 0; i < 9 * 0x10; i += 4) require(!load_word(table + i), "FSM init clears nine legacy rows");

    AI_FSMAdd(8, 2, "attack.fsm");
    AI_FSMVariationSet(8, 2);
    auto* last = table + 8 * 0x10;
    const auto first = load_word(last + 8);
    require(first && load_word(last + 12) == 2 && AI_FSMVariationGet(8) == 2 &&
            std::strcmp(AI_FSMGetSetVariationName(8), "attack.fsm") == 0, "installed FSM name and variation");
    AI_FSMAdd(8, 2, AI_FSMGetName(8, 2));
    require(load_word(last + 8) != first && std::strcmp(AI_FSMGetName(8, 2), "attack.fsm") == 0,
            "replacing a slot with its own string does not read freed data");
    AI_FSMNew();
    require(!AI_FSMGetSetVariationName(8) && !AI_FSMGetName(8, 2) && !load_word(last + 12), "FSM new clears selection");
    AI_FSMAdd(0, 0, "defend.fsm");
    const auto active = load_word(table);
    AI_FSMClose();
    require(!load_word(table), "FSM close clears owned name reference");
    for (const auto address : {first, active}) {
        bool retired = false;
        try { memory.resolve(address, 1); }
        catch (const std::out_of_range&) { retired = true; }
        require(retired, "old FSM allocation retired");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        const std::filesystem::path root(argv[1]);
        EnginePlatform platform(root);
        syncstr(platform.memory(), root);
        fsm(platform.memory());
        std::puts("PASS real SyncStr and AI FSM base bootstrap");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
