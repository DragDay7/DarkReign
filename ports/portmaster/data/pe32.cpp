#include "gog_data_detail.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace dk::portmaster::detail {
namespace {

[[noreturn]] void invalid(const char* reason) {
    throw std::runtime_error(std::string("invalid PE32: ") + reason);
}

bool fits(std::uint64_t start, std::uint64_t size, std::uint64_t limit) {
    return start <= limit && size <= limit - start;
}

std::uint32_t little_endian(std::span<const std::byte> bytes, std::size_t offset, std::size_t size) {
    if (!fits(offset, size, bytes.size())) {
        invalid("truncated header");
    }
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < size; ++i) {
        value |= std::to_integer<std::uint32_t>(bytes[offset + i]) << (8 * i);
    }
    return value;
}

bool overlaps(std::uint32_t a, std::uint32_t a_size, std::uint32_t b, std::uint32_t b_size) {
    return a_size != 0 && b_size != 0 &&
           a < std::uint64_t{b} + b_size && b < std::uint64_t{a} + a_size;
}

} // namespace

Pe32::Pe32(std::span<const std::byte> file) : file_(file) {
    const auto u16 = [&](std::size_t offset) { return little_endian(file, offset, 2); };
    const auto u32 = [&](std::size_t offset) { return little_endian(file, offset, 4); };
    if (u16(0) != 0x5A4D) {
        invalid("missing DOS signature");
    }
    const std::size_t pe = u32(0x3C);
    // Ensure subsequent additions are safe even for a malformed 32-bit offset.
    if (pe < 64 || !fits(pe, 24, file.size()) || u32(pe) != 0x00004550) {
        invalid("missing or out-of-bounds PE signature");
    }
    const auto flags = u16(pe + 22);
    if (u16(pe + 4) != 0x014C || !(flags & 0x0002) || (flags & 0x2000)) {
        invalid("expected an i386 executable");
    }
    const auto count = u16(pe + 6);
    const auto optional_size = u16(pe + 20);
    const auto optional = pe + 24;
    constexpr std::size_t fixed_optional_size = 96;
    constexpr std::size_t section_header_size = 40;
    if (optional_size < fixed_optional_size || !fits(optional, optional_size, file.size()) ||
        u16(optional) != 0x010B) {
        invalid("missing, truncated, or non-PE32 optional header");
    }
    if (u32(optional + 28) != preferred_base) {
        invalid("unexpected preferred image base");
    }
    if (u32(optional + 92) > (optional_size - fixed_optional_size) / 8) {
        invalid("truncated optional data directories");
    }
    const auto image_size = u32(optional + 56);
    const auto headers_size = u32(optional + 60);
    const auto section_table = optional + optional_size;
    if (count == 0 || count > 96 || headers_size > file.size() || headers_size > image_size ||
        !fits(preferred_base, image_size, std::uint64_t{1} << 32) ||
        !fits(section_table, count * section_header_size, headers_size)) {
        invalid("invalid image size or section table bounds");
    }
    sections_.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto entry = section_table + i * section_header_size;
        const Section section{u32(entry + 12), u32(entry + 8), u32(entry + 20), u32(entry + 16)};
        const auto extent = std::max(section.virtual_size, section.raw_size);
        if (section.rva < headers_size || !fits(section.rva, extent, image_size) ||
            (section.raw_size != 0 && (section.offset < headers_size ||
                                      !fits(section.offset, section.raw_size, file.size())))) {
            invalid("section outside its image or file bounds");
        }
        for (const auto& prior : sections_) {
            if (overlaps(section.rva, extent, prior.rva, std::max(prior.virtual_size, prior.raw_size)) ||
                overlaps(section.offset, section.raw_size, prior.offset, prior.raw_size)) {
                invalid("overlapping sections");
            }
        }
        sections_.push_back(section);
    }
}

std::span<const std::byte> Pe32::file_bytes(std::uint32_t va, std::uint32_t size) const {
    if (va >= preferred_base && size != 0) {
        const auto rva = va - preferred_base;
        for (const auto& section : sections_) {
            if (rva >= section.rva) {
                const auto delta = rva - section.rva;
                if (fits(delta, size, std::min(section.virtual_size, section.raw_size))) {
                    return file_.subspan(static_cast<std::size_t>(section.offset) + delta, size);
                }
            }
        }
    }
    invalid("audited range is not fully file-backed in one section");
}

} // namespace dk::portmaster::detail
