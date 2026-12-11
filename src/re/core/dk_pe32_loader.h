#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dk::original_data {

class Pe32Image {
public:
    bool Load(const char* path, std::string& error);
    bool ReadBytes(std::uint32_t va, void* dst, std::size_t len) const;
    std::string_view ReadCString(std::uint32_t va) const;

private:
    std::array<std::vector<std::uint8_t>, 4> sections_;
};

} // namespace dk::original_data
