#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

namespace dk {

#pragma pack(push, 1)
struct SHELL_CHUNK_INDEX {
    char name[12];
    std::uint32_t type;
    std::uint32_t reserved;
    std::uint32_t offset;
    std::uint32_t packed_size;
    std::uint32_t size;
};
#pragma pack(pop)
static_assert(sizeof(SHELL_CHUNK_INDEX) == 0x20);
static_assert(offsetof(SHELL_CHUNK_INDEX, type) == 0xC);
static_assert(offsetof(SHELL_CHUNK_INDEX, offset) == 0x14);
static_assert(offsetof(SHELL_CHUNK_INDEX, packed_size) == 0x18);
static_assert(offsetof(SHELL_CHUNK_INDEX, size) == 0x1C);

namespace shell_chunk {

inline constexpr std::size_t index_header = 12, chunk_header = 8;
inline constexpr std::size_t max_index = 256 * 1024, max_data = 16 * 1024 * 1024;
inline constexpr std::size_t max_unpacked = 1024 * 1024;
inline constexpr std::uint32_t index_type = 0x2e524c49; // on disk: ILR.

// Shared Win32/ARM files are little-endian; decode without typed unaligned reads.
inline std::uint32_t word(const std::uint8_t* at) noexcept {
    return std::uint32_t(at[0]) | std::uint32_t(at[1]) << 8 |
           std::uint32_t(at[2]) << 16 | std::uint32_t(at[3]) << 24;
}

inline std::string_view name(const SHELL_CHUNK_INDEX& record) noexcept {
    const auto* end = static_cast<const char*>(std::memchr(record.name, 0, sizeof(record.name)));
    return {record.name, end ? static_cast<std::size_t>(end - record.name) : sizeof(record.name)};
}

inline bool parse_index(std::span<const std::uint8_t> bytes, std::size_t data_extent,
                        std::vector<SHELL_CHUNK_INDEX>& result) {
    if (bytes.size() < index_header || bytes.size() > max_index ||
        data_extent == 0 || data_extent > max_data || word(bytes.data()) != index_type ||
        word(bytes.data() + 4) != bytes.size()) return false;
    const auto count = word(bytes.data() + 8);
    if (!count || (bytes.size() - index_header) % sizeof(SHELL_CHUNK_INDEX) ||
        count != (bytes.size() - index_header) / sizeof(SHELL_CHUNK_INDEX)) return false;
    std::vector<SHELL_CHUNK_INDEX> records(count);
    for (std::size_t i = 0; i < records.size(); ++i) {
        auto& record = records[i];
        const auto* at = bytes.data() + index_header + i * sizeof(record);
        std::memcpy(record.name, at, sizeof(record.name));
        record.type = word(at + 12);
        record.reserved = word(at + 16);
        record.offset = word(at + 20);
        record.packed_size = word(at + 24);
        record.size = word(at + 28);
        if (name(record).empty() || !record.type || record.size < chunk_header ||
            record.size > max_unpacked || !record.packed_size || record.offset > data_extent ||
            record.packed_size > data_extent - record.offset) return false;
    }
    result.swap(records);
    return true;
}

// The stock LZIII token is a negative 12-bit offset and 3-18 copy bytes.
// Copy bytewise so overlapping runs behave like the original.
inline int decompress(std::span<const std::uint8_t> source,
                      std::span<std::uint8_t> destination) noexcept {
    if (source.empty() || destination.empty() || destination.size() > max_unpacked) return -1;
    std::size_t in = 0, out = 0;
    unsigned control = 1;
    while (in < source.size()) {
        if (control == 1) {
            control = source[in++] | 0x100U;
            if (in == source.size()) return -1;
        }
        if (control & 1U) {
            if (out == destination.size()) return -1;
            destination[out++] = source[in++];
        } else {
            if (source.size() - in < 2) return -1;
            const unsigned low = source[in++], high = source[in++];
            const auto distance = 4096U - ((high & 15U) << 8U | low);
            const auto count = 3U + (high >> 4U);
            if (distance > out || count > destination.size() - out) return -1;
            for (unsigned n = 0; n < count; ++n, ++out) destination[out] = destination[out - distance];
        }
        control >>= 1U;
    }
    return static_cast<int>(out);
}

// Validate the entire container even if its first child matches; reject a
// truncated or zero-length subsequent record rather than publish partial data.
inline bool children(std::span<const std::uint8_t> bytes, std::uint32_t type,
                     const std::uint8_t*& found) noexcept {
    found = nullptr;
    if (bytes.size() < chunk_header || bytes.size() > max_unpacked ||
        word(bytes.data() + 4) != bytes.size()) return false;
    const std::uint8_t* match = nullptr;
    for (std::size_t at = chunk_header; at < bytes.size();) {
        if (bytes.size() - at < chunk_header) return false;
        const auto* entry = bytes.data() + at;
        const auto size = word(entry + 4);
        if (size < chunk_header || size > bytes.size() - at) return false;
        if (!match && word(entry) == type) match = entry;
        at += size;
    }
    found = match;
    return true;
}

} // namespace shell_chunk
} // namespace dk
