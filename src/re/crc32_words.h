#pragma once

#include <cstdint>

namespace dk::crc32_words {

template<class Lookup>
std::uint32_t step(std::uint32_t crc, std::uint8_t byte, Lookup lookup) {
    return (crc << 8) ^ lookup((crc >> 24) ^ byte);
}

template<class Lookup>
std::uint32_t forward(std::uint32_t crc, const void* buffer, std::uint32_t length, Lookup lookup) {
    auto* bytes = static_cast<const std::uint8_t*>(buffer);
    while (length) {
        crc = step(crc, *bytes++, lookup);
        --length;
    }
    return crc;
}

} // namespace dk::crc32_words
