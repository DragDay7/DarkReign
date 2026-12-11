#include "core/crc32.h"
#include "core/dk_globals.h"
#include <cstring>
#ifdef _WIN32
#include <io.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include "core/str.h"
#include "core/tlog.h"

#include "platform/dk_platform.h"
#include "core/genllist.h"
#include "io/pack.h"

#include "core/dk_data.h"
#include <cstdio>

namespace dk {
namespace {

constexpr std::uint32_t file_chunk_size = 0x10000U;
inline const char*& crc_log_source_file() noexcept { return ::dk::g_trace_file; }
inline std::uint32_t& crc_log_source_line() noexcept { return reinterpret_cast<std::uint32_t&>(::dk::g_trace_line); }

const auto& crc32_table() { return original_data::crc32_table; }

using CrtFile = std::FILE;

const char* native_string(const char* va) {
    return va;
}

std::uint32_t crc_step(std::uint32_t crc, std::uint8_t byte) {
    return (crc << 8) ^ crc32_table()[(crc >> 24) ^ byte];
}

std::uint32_t crc_forward(std::uint32_t crc, const void* buffer, std::uint32_t length) {
    auto* bytes = static_cast<const std::uint8_t*>(buffer);
    while (length != 0) {
        crc = crc_step(crc, *bytes++);
        --length;
    }
    return crc;
}

std::uint32_t crc_file_raw(std::uint32_t crc, const char* filename) {
    const auto read = &std::fread;
    const auto close = &std::fclose;
    CrtFile* file = nullptr;
    if (fopen_s(&file, filename, "rb") != 0) {
        return 0;
    }
    if (!file) {
        return 0;
    }

    void* buffer = dk_malloc(file_chunk_size);
    std::uint32_t total = 0;
    std::uint32_t count;
    do {
        count = static_cast<std::uint32_t>(read(buffer, 1U, file_chunk_size, file));
        total += count;
        crc = crc_forward(crc, buffer, count);
    } while (count == file_chunk_size);
    dk_free(&buffer);
    close(file);

    crc_log_source_file() = native_string(original_data::str_005C8DAC);
    crc_log_source_line() = 0xEAU;
    const auto tlog = &::dk::tlog;
    tlog(0x1000U, native_string(original_data::str_005C8DD0), ~crc, total, filename);
    return crc;
}

} // namespace

std::uint32_t CRC32_buff(const void* buffer, std::uint32_t length) {
    return ~crc_forward(0xFFFFFFFFU, buffer, length);
}

std::uint32_t CRC32_buff_rev(const void* buffer, std::uint32_t length) {
    const auto* bytes = static_cast<const std::uint8_t*>(buffer);
    std::uint32_t crc = 0xFFFFFFFFU;
    while (length != 0) {
        crc = crc_step(crc, bytes[--length]);
    }
    return ~crc;
}

std::uint32_t CRC32_file(const char* filename) {
    // The native loop complements FFFFFFFF before its first read.
    return crc_file_raw(0U, filename);
}

std::uint32_t CRC32_dir(const char* directory, const char* pattern) {
    return CRC32_dir_cont(0U, directory, pattern);
}

std::uint32_t CRC32_buff_cont(std::uint32_t crc, const void* buffer, std::uint32_t length) {
    return ~crc_forward(~crc, buffer, length);
}

std::uint32_t CRC32_file_cont(std::uint32_t crc, const char* filename) {
    return crc_file_raw(crc, filename);
}

std::uint32_t CRC32_dir_cont(std::uint32_t crc, const char* directory, const char* pattern) {
    const auto format = &std::sprintf;
    const auto find_first = &::_findfirst;
    const auto find_next = &::_findnext;
    const auto find_close = &::_findclose;
    const auto lowercase = &::_strlwr;
    const auto copy = &::dk::strmcpy;

    char filename[260]{};
    _finddata_t data{};
    format(filename, native_string(original_data::str_005C8DF8), directory, pattern);
    const auto search = find_first(filename, &data);
    if (search == -1) {
        return 0;
    }

    GLL* list = GLL_Create();
    do {
        if ((data.attrib & 0x10U) == 0) {
            auto* name = static_cast<char*>(dk_malloc(sizeof(data.name)));
            copy(name, data.name, sizeof(data.name));
            lowercase(name);
            GLL_OrderedInsert(list, name, &CRC32_strcmp);
        }
    } while (find_next(search, &data) == 0);
    find_close(search);

    // The first traversal formats each path but does not open or checksum it.
    GLL_First(list);
    while (list->position <= list->count && list->count != 0) {
        format(filename, native_string(original_data::str_005C8E00), directory, static_cast<const char*>(list->current->data));
        GLL_Next(list);
    }

    GLL_First(list);
    while (list->position <= list->count && list->count != 0) {
        format(filename, native_string(original_data::str_005C8E08), directory, static_cast<const char*>(list->current->data));
        // A failed open resets the seed to zero but does not end traversal.
        crc = crc_file_raw(crc, filename);
        GLL_Next(list);
    }

    GLL_Destroy(list, &CRC32_free);
    return crc;
}
void CRC32_free(void* data) {
    dk_free(&data);
}

int CRC32_strcmp(const void* left, const void* right) {
    auto* lhs = static_cast<const unsigned char*>(left);
    auto* rhs = static_cast<const unsigned char*>(right);
    for (;;) {
        const auto a = *lhs++;
        const auto b = *rhs++;
        if (a != b) {
            return a < b ? -1 : 1;
        }
        if (a == 0) {
            return 0;
        }
    }
}

} // namespace dk
