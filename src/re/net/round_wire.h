#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace dk::round_wire {

inline constexpr std::uint16_t tag = 0x4F52;
inline constexpr std::size_t tag_offset = 0, round_offset = 2, payload_offset = 6;
inline constexpr std::size_t count = 0, cycle = 4, hash = 8, orders = 16;
inline constexpr std::size_t header = payload_offset + orders;
inline constexpr std::size_t capacity = 220, max_packet = header + capacity;
inline constexpr int packing_budget = 219, order_header = 3;
inline constexpr std::uint8_t selection = 1, takeover = 0x3C;
static_assert(max_packet <= 244 && std::endian::native == std::endian::little);

template<class T>
T Read(const std::uint8_t* bytes) noexcept {
    T value;
    std::memcpy(&value, bytes, sizeof(T));
    return value;
}

template<class T>
void Write(std::uint8_t* bytes, T value) noexcept {
    std::memcpy(bytes, &value, sizeof(T));
}

const char* OrdersError(std::span<const std::uint8_t> bytes, int sender_team = -1, bool host = false);
const char* Error(std::span<const std::uint8_t> packet, int sender_team = -1, bool host = false);
bool Validate(std::span<const std::uint8_t> packet);

} // namespace dk::round_wire
