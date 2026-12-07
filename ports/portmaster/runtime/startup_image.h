#pragma once

#include "legacy_address.h"

#include <filesystem>
#include <vector>

namespace dk::portmaster {

// Data-only startup image, independent of the Windows embedded tables.
// Runtime-synthesized globals/bindings are not part of the audited PE copy.
class StartupImage {
public:
    explicit StartupImage(const std::filesystem::path& gog_executable);
    LegacyAddressSpace& addresses() { return addresses_; }
    std::uint32_t crc32(const void* buffer, std::uint32_t length) const;

    static constexpr LegacyWord data_begin = 0x004D8000;
    static constexpr LegacyWord data_end = 0x007DF000;

private:
    std::vector<std::byte> storage_;
    LegacyAddressSpace addresses_;
};

} // namespace dk::portmaster
