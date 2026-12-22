#include "audio/syncstr.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>
#ifdef _WIN32
#include <io.h>
#endif
#include "core/debug.h"

#include "core/crc32.h"
#include "core/dk_structs.h"
#include "core/timer.h"
#include "core/utils.h"

#include <algorithm>
#include <bit>
#include <cstdarg>
#include <cstring>
#ifdef _WIN32
#include <intrin.h>
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {
namespace {

int marked_storage{};
inline auto& marked() noexcept { return marked_storage; }
int next_entry_storage{};
inline auto& next_entry() noexcept { return next_entry_storage; }
std::uint32_t marked_crc_storage{};
inline auto& marked_crc() noexcept { return marked_crc_storage; }
int team_marks_storage[8]{};
bool departed_teams[8]{};
inline auto& team_marks() noexcept { return team_marks_storage; }
SYNCSTR_ENTRY entries_storage[12]{};
inline auto& entries() noexcept { return entries_storage; }
std::uint32_t crc_storage{};
inline auto& crc() noexcept { return crc_storage; }
int oldest_entry_storage{};
inline auto& oldest_entry() noexcept { return oldest_entry_storage; }
inline auto& source_line() noexcept { return ::dk::g_orders_sync_line; }
inline auto& source_file() noexcept { return ::dk::g_orders_sync_file; }
inline auto& number_cursor() noexcept { return sync_number_cursor; }

int advance(int index) {
    return index == 11 ? 0 : index + 1;
}

void reset_number_cursor() {
    number_cursor() = sync_numbers.digits + std::size(sync_numbers.digits) - 1;
}

} // namespace

void SyncStr_Init() {
    crc() = marked_crc() = UINT32_MAX;
    marked() = next_entry() = oldest_entry() = 0;
    std::ranges::fill(entries(), SYNCSTR_ENTRY{});
    std::ranges::fill(team_marks(), 0);
    std::ranges::fill(departed_teams, false);
    char filename[256];
    Utils_MakeFN(filename, ::dk::tactics_save_state.working_directory, original_data::str_005F68EC, original_data::str_005F68E8,
                 original_data::str_005F68DC, original_data::str_005F68D4);
    (::_unlink)(filename);
    reset_number_cursor();
}

void SyncStr_Add(const char* first, ...) {
    auto& entry = entries()[next_entry()];
    std::size_t length = 0;
    std::va_list args;
    va_start(args, first);
    do {
        const auto count = std::min(std::strlen(first), 126 - length);
        std::memcpy(entry.text + length, first, count);
        length += count;
        entry.text[length++] = ' ';
        first = va_arg(args, const char*);
    } while (first && length < 127);
    va_end(args);
    entry.text[length] = '\0';
    entry.file = source_file();
    entry.line = source_line();
    entry.cycles = Timer_GetCycles();
    entry.function = 0;
    crc() = CRC32_buff_cont(crc(), &entry.function, sizeof(entry.function));
    crc() = CRC32_buff_cont(crc(), entry.text, static_cast<std::uint32_t>(length));
    next_entry() = advance(next_entry());
    if (next_entry() == oldest_entry()) oldest_entry() = advance(oldest_entry());
    reset_number_cursor();
}

int SyncStr_Mark() {
    if (marked()) return 0;
    marked_crc() = crc();
    marked() = 1;
    std::ranges::fill(team_marks(), 0);
    return 1;
}

void SyncStr_UnMark(int team) {
    if (team >= 0 && team < 8) team_marks()[team] = 1;
    marked() = 0;
    for (unsigned i = 0; i < 8; ++i) {
        if (teams()[i].type == 1 && !departed_teams[i] && !team_marks()[i]) {
            marked() = 1;
            return;
        }
    }
}

void SyncStr_ForgetTeam(int team) {
    if (team < 0 || team >= 8) return;
    departed_teams[team] = true;
    if (marked()) SyncStr_UnMark(team);
}

void SyncStr_Dump(void* stream) {
    const auto print = &std::fprintf;
    const auto reverse = static_cast<const char*(*)(const char*, int)>(&std::strrchr);
    print(static_cast<std::FILE*>(stream), original_data::str_005F68F0, crc());
    for (auto i = oldest_entry(); i != next_entry(); i = advance(i)) {
        const auto& entry = entries()[i];
        const auto* name = reverse(entry.file, '\\') + 1;
        const auto* function = ::dk::Debug_FunctionNameGet(entry.function);
        print(static_cast<std::FILE*>(stream), original_data::str_005F6908, name, entry.line, entry.cycles, entry.text, entry.function, function);
    }
    print(static_cast<std::FILE*>(stream), original_data::str_005F6928);
}

std::uint32_t SyncStr_CRC() {
    return marked_crc();
}

char* SyncStr_Hex(int) {
    auto* result = number_cursor()++;
    *result = '\0';
    return result;
}

char* SyncStr_Dec(int value) {
    *number_cursor()-- = '\0';
    auto magnitude = value < 0 ? std::bit_cast<int>(0U - static_cast<unsigned>(value)) : value;
    do {
        *number_cursor()-- = static_cast<char>('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude);
    if (value < 0) *number_cursor()-- = '-';
    return number_cursor() + 1;
}

void SyncStr_CallStackDump() {
#ifdef _WIN32
    // /Oy- retains the x86 frame chain used by the original walker.
    constexpr std::uintptr_t kernel_boundary = 0x80000000U;
    const auto name = &::dk::Debug_FunctionNameGet;
    const auto filter = &::dk::MemoryAccessExceptionFilter;
    const auto* frame = static_cast<const std::uintptr_t*>(_AddressOfReturnAddress()) - 1;
    __try {
        for (;;) {
            const auto address = frame[1];
            if (address >= kernel_boundary) break;
            name(address);
            frame = reinterpret_cast<const std::uintptr_t*>(frame[0]);
        }
    } __except (filter(GetExceptionInformation())) {
    }
#else
    Debug_CallStackDump();
#endif
}

} // namespace dk
