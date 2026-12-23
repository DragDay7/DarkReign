#include "re_test_original_data.h"

#include "core/debug.h"
#include "core/dk_data.h"
#include "core/dk_globals.h"
#include "core/genllist.h"
#include "core/error.h"
#include "net/net_session.h"
#include "core/tlog.h"

#include <array>
#include <bit>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }

struct LogEntry {
    int line;
    char message[64];
};
std::array<LogEntry, 8> allocation_log{};
std::size_t allocation_log_count;
bool exit_action_called;

void record_exit_action() { exit_action_called = true; }

bool check_allocation_report() {
    using namespace dk;
    const DebugAllocationStats empty{};
    const DebugAllocationStats stats{0, 2, 1536, 3, 2048, 4, 3584};
    const DebugAllocationModule second{"second", &stats, nullptr, nullptr};
    const DebugAllocationSymbol filtered{"filtered", &empty, nullptr, nullptr};
    const DebugAllocationSymbol right{"right", &stats, nullptr, &filtered};
    const DebugAllocationSymbol left{"left", &stats, nullptr, nullptr};
    const DebugAllocationSymbol root{"root", &stats, &left, &right};
    const DebugAllocationModule module{"module", &stats, &root, &second};

    const auto saved_mode = debug_allocation_mode;
    const auto* saved_modules = debug_allocation_modules;
    debug_allocation_modules = &module;
    debug_allocation_mode = 1;
    dk::Debug_ModuleDumpCurrentUsage();
    const bool quiet = allocation_log_count == 0;
    debug_allocation_mode = 2;
    dk::Debug_ModuleDumpCurrentUsage();

    constexpr LogEntry expected[]{
        {0x4A5, "      Module CAlocs  CSize"},
        {0x4A6, "--------------------------"},
        {0x49A, "        left      2      2k"},
        {0x49A, "        root      2      2k"},
        {0x49A, "       right      2      2k"},
        {0x49A, "      module      2      2k"},
        {0x49A, "      second      2      2k"},
    };
    const auto matches = [](const auto& rows) {
        if (allocation_log_count != std::size(rows)) return false;
        for (std::size_t i = 0; i < allocation_log_count; ++i) {
            if (allocation_log[i].line != rows[i].line ||
                std::strcmp(allocation_log[i].message, rows[i].message)) return false;
        }
        return true;
    };
    const bool current_ok = quiet && matches(expected);

    auto* action = static_cast<DebugExitAction*>(dk::Debug_ReleaseMalloc(sizeof(DebugExitAction)));
    *action = {nullptr, &record_exit_action};
    auto& action_head = debug_exit_actions;
    action_head = action;
    allocation_log_count = 0;
    dk::Debug_Done();
    constexpr LogEntry shutdown[]{
        {0x47C, "      Module SAlocs  SSize  TAlocs   TSize"},
        {0x47D, "------------------------------------------"},
        {0x472, "        left      3      2k      4      4k"},
        {0x472, "        root      3      2k      4      4k"},
        {0x472, "       right      3      2k      4      4k"},
        {0x472, "    filtered      0      0k      0      0k"},
        {0x472, "      module      3      2k      4      4k"},
        {0x472, "      second      3      2k      4      4k"},
    };
    debug_allocation_mode = saved_mode;
    debug_allocation_modules = saved_modules;
    return current_ok && exit_action_called && !action_head && matches(shutdown);
}

struct ListAssertion {
    int line;
    const char* file;
    const char* expression;
};

bool check_list_assertion() {
    auto* list = dk::GLL_Create();
    if (!list) return false;
    list->position = -1;
    try {
        dk::GLL_Destroy(list, nullptr);
    } catch (const ListAssertion& hit) {
        list->position = 0;
        dk::GLL_Destroy(list, nullptr);
        return hit.line == 73 &&
               hit.expression == dk::original_data::str_005E4E74 &&
               hit.file == dk::original_data::str_005E4E88 &&
               std::strcmp(hit.expression, "GLL_Invariant(gll)") == 0 &&
               std::strcmp(hit.file, R"(D:\Dev\Projects\DarkReign\Genllist.c)") == 0;
    }
    return false;
}

} // namespace

[[noreturn]] void dk::Error_ReportAt(const char* file, int line, int severity, const char* format, ...) {
    if (severity != 4 || std::strcmp(format, "ASSERT (%s)") != 0) std::abort();
    std::va_list args;
    va_start(args, format);
    const auto* expression = va_arg(args, const char*);
    va_end(args);
    throw ListAssertion{line, file, expression};
}
int dk::Error_RegStr(const char*, ...) { std::abort(); }

void dk::tlog(std::uint32_t mask, const char* format, ...) {
    if (mask != 4 || allocation_log_count == allocation_log.size() ||
        std::strcmp(log_file(), R"(D:\Dev\Projects\DarkReign\Debug.c)")) std::abort();
    if (log_line() == 0x47C && !exit_action_called) std::abort();
    auto& entry = allocation_log[allocation_log_count++];
    entry.line = log_line();
    std::va_list args;
    va_start(args, format);
    const auto written = vsprintf_s(entry.message, sizeof(entry.message), format, args);
    va_end(args);
    if (written < 0) std::abort();
}

int main(int argc, char** argv) {
    if (argc > 2 || !LoadTestOriginalData(argc == 2 ? argv[1] : DARKREIGN_TEST_ORIGINAL_EXE)) return 1;
    const auto& cosines = dk::geom_cosines();
    if (cosines.size() != 1024 || std::bit_cast<std::uint32_t>(cosines[0]) != 0x3F800000U ||
        std::bit_cast<std::uint32_t>(cosines[512]) != 0xBF800000U) {
        std::fputs("Standalone cosine table mismatch\n", stderr);
        return 1;
    }
    if (dk::original_data::crc32_table[0] != 0 || dk::original_data::crc32_table[1] != 0x04C11DB7U) {
        std::fputs("Standalone CRC table mismatch\n", stderr);
        return 1;
    }
    auto& shell = dk::shell_progress;
    const auto* raw = reinterpret_cast<const std::byte*>(&shell);
    if (reinterpret_cast<const std::byte*>(&shell.teams[0].scores[0]) != raw + 0x7C ||
        reinterpret_cast<const std::byte*>(&shell.teams[1].scores[0]) != raw + 0xE4) {
        std::fputs("Shell team scores are not at the expected record offsets\n", stderr);
        return 1;
    }
    using namespace dk::original_data;
    const auto& keys = igi_key_names;
    if (std::strcmp(keys[0], "MLS_IGI_SAVE_OUTDATE") || std::strcmp(keys[57], "IGI_EVNT_DISKFULL") ||
        keys[0] != str_005C933C ||
        std::strcmp(str_005C975C,
                    R"(D:\Dev\Projects\DarkReign\Igiinit.c)") ||
        std::strcmp(str_005C9780, "team %d in pos %d")) {
        std::fputs("Standalone IGI localization or log strings do not match the pinned data\n", stderr);
        return 1;
    }
    if (!check_list_assertion()) {
        std::fputs("Standalone list assertion does not match the pinned call\n", stderr);
        return 1;
    }
    if (!check_allocation_report()) {
        std::fputs("Standalone allocation report does not match the pinned traversal\n", stderr);
        return 1;
    }
    if (igi_bitmap_records.front().name != str_005D08F8 ||
        igi_bitmap_records.back().name != str_005D0A78 ||
        save_types.back().name != str_005EE9FC ||
        std::strcmp(save_types.back().name, "SETFLAG") ||
        dk::igi_transfer_length != -1) {
        std::fputs("Standalone IGI and save defaults do not match the pinned data\n", stderr);
        return 1;
    }
    constexpr std::array waypoint_tokens{
        "Move", "Fire", "Reverse", "Loop", "Stop", "Forward", "Reversed",
    };
    constexpr std::array waypoint_strings{
        str_005F6954, str_005F695C, str_005F6964, str_005F696C, str_005F6974, str_005F697C, str_005F6984,
    };
    const std::array waypoint_entries{
        waypoint_actions[0], waypoint_actions[1], waypoint_directions[0], waypoint_directions[1],
        waypoint_directions[2], trail_directions[0], trail_directions[1],
    };
    for (std::size_t i = 0; i < waypoint_tokens.size(); ++i) {
        const auto* token = waypoint_entries[i];
        if (token != waypoint_strings[i] ||
            std::strcmp(token, waypoint_tokens[i])) {
            std::fputs("Standalone waypoint token is not rebased in parser/writer order\n", stderr);
            return 1;
        }
    }
    if (waypoint_directions[3] != nullptr) {
        std::fputs("Standalone waypoint padding was modified\n", stderr);
        return 1;
    }
    const auto& scratch_tile = dk::map_scratch_bitmap;
    const auto& draw_costs = dk::original_data::map_draw_costs;
    if (scratch_tile.pixels != dk::map_scratch_pixels ||
        scratch_tile.flags != 1 || scratch_tile.width != 24 || scratch_tile.height != 24 ||
        draw_costs[0] != 128 || draw_costs[4] != 1) {
        std::fputs("Standalone map scratch descriptor does not match the pinned data\n", stderr);
        return 1;
    }
    constexpr std::array<std::int32_t, 16> parent_offsets{
        0, -1, 1, -1, 1, 0, 1, 1, 0, 1, -1, 1, -1, 0, -1, -1,
    };
    if (std::memcmp(dk::path_parent_steps.data(), parent_offsets.data(), sizeof(parent_offsets)) != 0 ||
        dk::path_min_cost != UINT32_MAX || dk::path_min_score != UINT32_MAX) {
        std::fputs("Standalone path search defaults do not match the pinned data\n", stderr);
        return 1;
    }
    constexpr std::array<std::uint8_t, 16> empty_slot{
        0, 0, 0x40, 8, 0, 2, 2, 2, 2, 2, 2, 2, 2, 0xFF, 0, 0,
    };
    const auto* slot = &dk::net_empty_slot;
    const auto rules = std::bit_cast<std::array<std::uint32_t, 31>>(net_initial_rules);
    const auto* rules_name = reinterpret_cast<const char*>(net_initial_rules.data() + sizeof(rules[0]));
    if (std::memcmp(slot, empty_slot.data(), sizeof(empty_slot)) != 0 ||
        std::memcmp(&dk::net_current_session, net_initial_rules.data(), net_initial_rules.size()) != 0 ||
        rules[0] != 0x1F3 || std::strcmp(rules_name, "default") ||
        rules[5] != 15000 || rules[6] != 100 ||
        std::strcmp(str_0060261C, "MM_IA.BMP")) {
        std::fputs("Standalone Instant Action defaults do not match the pinned data\n", stderr);
        return 1;
    }
    std::puts("PASS standalone data and aliases");
    return 0;
}
