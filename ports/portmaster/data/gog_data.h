#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace dk::portmaster {

enum class RangeKind { table, string, span };

struct DataRange {
    RangeKind kind;
    std::uint32_t va;
    std::uint32_t size;
    std::string_view name; // Nonempty for named tables only.
};

// Audited preferred-base ranges: tables, then startup constants in Windows
// overwrite order (strings, then spans). VAs are values, not host pointers.
std::span<const DataRange> gog_inventory() noexcept;

class GogData {
public:
    // Throws std::runtime_error with install instructions on invalid input.
    // Reads English GOG dkreign.exe as a file; never loads it as a program.
    static GogData load(const std::filesystem::path& exe);

    // Read-only, unrelocated bytes in file byte order. Invalid index or unknown
    // table name returns an empty span. Views borrow from this object.
    std::span<const std::byte> bytes(std::size_t range_index) const noexcept;
    std::span<const std::byte> table(std::string_view name) const noexcept;

private:
    GogData() = default;
    std::vector<std::byte> bytes_;
};

} // namespace dk::portmaster
