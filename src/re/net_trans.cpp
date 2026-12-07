#include "net_trans.h"
#include "net.h"
#include "net_session.h"

#include "debug.h"
#include "dk_globals.h"
#include "dk_imports.h"
#include "net_slot.h"
#include "net_zlib.h"
#include "tlog.h"

#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include "dk_platform_posix.h"
#endif

namespace dk {
namespace {

auto& receive_complete() noexcept { return transfer_state.receive_complete; }
auto& transfer_phase() noexcept { return transfer_state.phase; }
auto& transfer_abort() noexcept { return transfer_state.transfer_abort; }
auto& player_responses() noexcept { return transfer_state.player_responses; }
auto& transfer_required() noexcept { return transfer_state.transfer_required; }
auto& transfer_completed() noexcept { return transfer_state.transfer_completed; }
auto& receive_directory() noexcept { return transfer_state.receive_directory; }
auto& receive_response() noexcept { return transfer_state.receive_response; }
auto& abort_response() noexcept { return transfer_state.abort_response; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }

struct PackHeader {
    std::uint32_t file_count;
    std::uint32_t payload_size;
};
struct PackedFile {
    char filename[0x104];
    std::uint32_t size;
    std::uint32_t compressed_size;
};
static_assert(sizeof(PackHeader) == 8);
static_assert(sizeof(PackedFile) == 0x10C);

// File headers follow each compressed stream directly and may be unaligned.
[[maybe_unused]] std::uint32_t read_word(const std::uint8_t* bytes) {
    std::uint32_t value;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

[[maybe_unused]] void write_word(std::uint8_t* bytes, std::uint32_t value) {
    std::memcpy(bytes, &value, sizeof(value));
}


constexpr const char* source_file = original_data::str_006117A4;

template<class... Args>
void log(int line, std::uint32_t mask, const char* format, Args... args) {
    log_file() = source_file;
    log_line() = line;
    ::dk::tlog(mask, format, args...);
}

void assertion(int line, const char* expression) {
    ::dk::Debug_Assert(line, source_file, expression);
}

void check_slot(int slot, int line) {
    if (slot < 0 || slot >= 8) assertion(line, original_data::str_00610668);
}

[[maybe_unused]] void join_path(char* path, const char* directory, const char* filename) {
    std::strcpy(path, directory);
    std::strcat(path, original_data::str_00611A5C);
    std::strcat(path, filename);
}

bool take_flag(int& flag) {
    if (!flag) return false;
    flag = 0;
    return true;
}

} // namespace

void NET_TRANS_reset() {
    for (auto& response : player_responses()) response = 0;
    for (auto& status : net_transfer_slot_statuses()) status = {-1, 1};

    receive_complete() = 0;
    transfer_completed() = 0;
    transfer_required() = 0;
    transfer_abort() = 0;
    abort_response() = 0;
    receive_response() = 0;
    transfer_phase() = 0;
    net_transfer_progress() = 0;
    net_transfer_total_progress() = 0;
}

int NET_TRANS_take_required() {
    return take_flag(transfer_required());
}

int NET_TRANS_take_completed() {
    return take_flag(transfer_completed());
}

int NET_TRANS_take_received() {
    return take_flag(receive_complete());
}

int NET_TRANS_take_abort() {
    return take_flag(transfer_abort()) || take_flag(abort_response());
}

int NET_TRANS_take_receive_response() {
    return take_flag(receive_response());
}

int NET_TRANS_status_player(int slot) {
    check_slot(slot, 185);
    return net_transfer_slot_statuses()[slot].player_status;
}

int NET_TRANS_status_player_slot(int slot) {
    check_slot(slot, 196);
    return net_transfer_slot_statuses()[slot].slot_status;
}

int NET_TRANS_status_progress() {
    return net_transfer_progress();
}

int NET_TRANS_status_total_progress() {
    return net_transfer_total_progress();
}

void NET_TRANS_status_set_slot(int slot, int slot_status, int player_status) {
    check_slot(slot, 225);
    net_transfer_slot_statuses()[slot] = {slot_status, player_status};
}

void NET_TRANS_status_set_required() {
    log(237, 0x1000, original_data::str_006117D4);
    transfer_required() = 1;
}

void NET_TRANS_status_set_completed() {
    log(247, 0x1000, original_data::str_006117EC);
    transfer_completed() = 1;
}

void NET_TRANS_status_set_abort() {
    log(257, 0x1000, original_data::str_00611804);
    transfer_abort() = 1;
}

void NET_TRANS_handle_player_response(std::uint16_t player, int response) {
    const int slot = ::dk::NET_SLOT_id2slot(player);
    if (!::dk::NET_SLOT_valid(slot)) {
        log(292, 1, original_data::str_006118A0);
        return;
    }

    int transfer_slot = 0;
    while (transfer_slot < 8 && NET_TRANS_status_player_slot(transfer_slot) != slot) {
        ++transfer_slot;
    }
    if (transfer_slot == 8) {
        log(309, 2, original_data::str_0061187C);
        return;
    }

    switch (response) {
    case 0:
        log(316, 1, original_data::str_00611860);
        break;
    case 1:
        log(320, 0x1000, original_data::str_00611854);
        player_responses()[transfer_slot] = response;
        break;
    case 2:
        log(325, 0x1000, original_data::str_0061184C);
        player_responses()[transfer_slot] = response;
        break;
    case 3:
        if (NET_TRANS_status_player(transfer_slot) == 3) {
            log(338, 0x1000, original_data::str_00611828);
            abort_response() = 1;
        } else {
            log(343, 0x1000, original_data::str_00611818);
            receive_response() = 1;
        }
        break;
    case 4:
        log(330, 0x1000, original_data::str_00611838);
        player_responses()[transfer_slot] = response;
        break;
    }
}

void NET_TRANS_reset_player_response(int transfer_slot) {
    player_responses()[transfer_slot] = 0;
}

int NET_TRANS_get_player_response(int transfer_slot) {
    return player_responses()[transfer_slot];
}

int NET_TRANS_send(std::uint16_t player, const char* directory, const char* files) {
    const auto get_id = &::dk::NET_SESSION_console_get_ID;
    log(392, 0x8000, original_data::str_0061196C);
    log(393, 0x8000, original_data::str_00611964, player);
    log(394, 0x8000, original_data::str_00611958, directory);
    std::uint8_t data[1000000];
    std::uint32_t size = sizeof(data);
    if (!NET_TRANS_pack(directory, files, data, &size)) {
        log(400, 1, original_data::str_00611940);
        return 0;
    }

    log(406, 0x1000, original_data::str_0061191C, get_id(), size);
    const auto check_result = &::dk::NET_check_result;
    const auto id = get_id();
    const int set_result = anet::dpSetPlayerData(net_anet_context(), id, 0, data, size, 1);
    if (!check_result(set_result, original_data::str_0061190C, source_file, 408)) return 0;
    log(413, 0x1000, original_data::str_006118E0, get_id(), 0, player);
    const auto sender = get_id();
    const int send_result = anet::dpSendPlayerData(net_anet_context(), sender, 0, player);
    return check_result(send_result, original_data::str_006118CC, source_file, 415) != 0;
}

int NET_TRANS_set_recv_dir(const char* directory) {
    if (!directory) assertion(438, original_data::str_00611980);
    receive_complete() = 0;
    std::strcpy(receive_directory(), directory);
    return 1;
}

int NET_TRANS_recv_complete(std::uint16_t sender, const AnetPlayerData* data) {
    log(452, 0x8000, original_data::str_006119A8, sender);
    log(453, 0x8000, original_data::str_00611990, data->length, data->id, data->key);
    if (::dk::NET_SESSION_console_ishost()) {
        log(457, 0x8000, original_data::str_00611984);
        return 1;
    }
    return NET_TRANS_unpack(receive_directory(), data->data);
}

int NET_TRANS_pack(const char* directory, const char* files, void* data, std::uint32_t* size) {
#ifdef DARKREIGN_PORTMASTER
    (void)directory;
    (void)files;
    (void)data;
    (void)size;
    return 0;
#else
    if (!directory) assertion(474, original_data::str_00611980);
    if (!files) assertion(475, original_data::str_00611A90);
    if (!data) assertion(476, original_data::str_00611A88);
    if (!size) assertion(477, original_data::str_00611A7C);
    if (*size < sizeof(PackHeader)) {
        log(486, 1, original_data::str_00611A60);
        return 0;
    }

    auto* header = static_cast<std::uint8_t*>(data);
    auto* cursor = header + sizeof(PackHeader);
    *size -= sizeof(PackHeader);
    write_word(header + offsetof(PackHeader, file_count), 0);
    write_word(header + offsetof(PackHeader, payload_size), 0);
    while (*files) {
        if (*size < sizeof(PackedFile)) {
            log(511, 1, original_data::str_00611A60);
            return 0;
        }
        auto* entry = cursor;
        cursor += sizeof(PackedFile);
        *size -= sizeof(PackedFile);
        auto* payload_size = header + offsetof(PackHeader, payload_size);
        write_word(payload_size, read_word(payload_size) + sizeof(PackedFile));

        // The filename terminator is copied, but the fixed-width wire field
        // retains the existing bytes after it.
        const std::size_t name_size = std::strlen(files) + 1;
        std::memcpy(entry, files, name_size);
        files += name_size;
        const auto* filename = reinterpret_cast<const char*>(entry);
        char path[0x104];
        join_path(path, directory, filename);
        log(540, 0x8000, original_data::str_00611A4C, path);
        const HANDLE file = ::CreateFileA(path, GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            log(546, 1, original_data::str_00611A38);
            return 0;
        }
        const std::uint32_t length = ::GetFileSize(file, nullptr);
        void* contents = ::dk::Debug_ReleaseMalloc(length);
        DWORD bytes_read;
        if (!::ReadFile(file, contents, length, &bytes_read, nullptr)) {
            log(555, 1, original_data::str_00611A24);
            return 0;
        }
        std::uint32_t compressed = *size;
        if (zlib_compress(cursor, &compressed, static_cast<const std::uint8_t*>(contents), length) != 0) {
            log(564, 1, original_data::str_00611A08);
            return 0;
        }
        write_word(entry + offsetof(PackedFile, size), length);
        write_word(entry + offsetof(PackedFile, compressed_size), compressed);
        log(572, 0x8000, original_data::str_006119E8, filename, length, compressed);
        ::dk::Debug_ReleaseFree(&contents);
        ::CloseHandle(file);

        cursor += compressed;
        if (compressed > *size) {
            log(582, 1, original_data::str_00611A60);
            return 0;
        }
        *size -= compressed;
        auto* count = header + offsetof(PackHeader, file_count);
        write_word(count, read_word(count) + 1);
        write_word(payload_size, read_word(payload_size) + compressed);
    }
    const auto count = read_word(header + offsetof(PackHeader, file_count));
    const auto length = read_word(header + offsetof(PackHeader, payload_size));
    log(595, 0x8000, original_data::str_006119CC, count, length);
    *size = length + sizeof(PackHeader);
    return 1;
#endif
}

int NET_TRANS_unpack(const char* directory, void* data) {
#ifdef DARKREIGN_PORTMASTER
    (void)directory;
    (void)data;
    return 0;
#else
    if (!directory) assertion(608, original_data::str_00611980);
    if (!data) assertion(609, original_data::str_00611A88);

    auto* header = static_cast<std::uint8_t*>(data);
    auto* count_field = header + offsetof(PackHeader, file_count);
    std::uint32_t remaining = read_word(count_field);
    log(617, 0x8000, original_data::str_00611B04, remaining, read_word(header + offsetof(PackHeader, payload_size)));
    auto* cursor = header + sizeof(PackHeader);
    while (true) {
        remaining = read_word(count_field);
        write_word(count_field, remaining - 1);
        if (!remaining) break;

        const auto* entry = cursor;
        const auto* filename = reinterpret_cast<const char*>(entry);
        cursor += sizeof(PackedFile);
        log(626, 0x8000, original_data::str_00611AE4, filename,
            read_word(entry + offsetof(PackedFile, compressed_size)),
            read_word(entry + offsetof(PackedFile, size)));
        char path[0x104];
        join_path(path, directory, filename);
        const HANDLE file = ::CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            log(644, 1, original_data::str_00611AC8, path);
            return 0;
        }
        std::uint32_t size = read_word(entry + offsetof(PackedFile, size));
        void* contents = ::dk::Debug_ReleaseMalloc(size + 0x100);
        if (zlib_uncompress(static_cast<std::uint8_t*>(contents), &size, cursor,
                            read_word(entry + offsetof(PackedFile, compressed_size))) != 0) {
            log(654, 1, original_data::str_00611AAC);
            return 0;
        }
        DWORD bytes_written;
        if (!::WriteFile(file, contents, read_word(entry + offsetof(PackedFile, size)),
                          &bytes_written, nullptr)) {
            log(660, 1, original_data::str_00611A98);
            return 0;
        }
        ::dk::Debug_ReleaseFree(&contents);
        ::CloseHandle(file);
        cursor += read_word(entry + offsetof(PackedFile, compressed_size));
    }
    receive_complete() = 1;
    return 1;
#endif
}

} // namespace dk
