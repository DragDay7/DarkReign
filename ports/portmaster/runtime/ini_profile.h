#pragma once

#include <cstdint>
#include <string_view>

namespace dk::portmaster {
// Read-only Win32 profile projection used by the translated pack/config code.
std::uint32_t profile_string(const char* section, const char* key, const char* fallback,
                             char* output, std::uint32_t capacity, const char* path);
std::uint32_t profile_value(std::string_view data, const char* section, const char* key,
                            const char* fallback, char* output, std::uint32_t capacity);
}
