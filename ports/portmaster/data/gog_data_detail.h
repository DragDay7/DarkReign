#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace dk::portmaster::detail {

inline constexpr std::size_t gog_size = 3'852'288;
inline constexpr std::uint32_t preferred_base = 0x00400000U;

std::string sha256_hex(std::span<const std::byte> bytes);
void verify_gog_image(std::span<const std::byte> bytes);

// Internal bounds parser; the public reader always verifies the pinned hash first.
class Pe32 {
public:
    explicit Pe32(std::span<const std::byte> file);
    std::span<const std::byte> file_bytes(std::uint32_t va, std::uint32_t size) const;

private:
    struct Section {
        std::uint32_t rva;
        std::uint32_t virtual_size;
        std::uint32_t offset;
        std::uint32_t raw_size;
    };

    std::span<const std::byte> file_;
    std::vector<Section> sections_;
};

} // namespace dk::portmaster::detail
