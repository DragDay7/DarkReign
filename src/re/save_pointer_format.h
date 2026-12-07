#pragma once

#include <cstdint>

namespace dk::save_pointer_format {

constexpr std::uint32_t index_mask = 0x000FFFFFU;
constexpr std::uint32_t type_mask = 0x0FF00000U;
constexpr std::uint32_t tag = 0xF0000000U;

constexpr bool tagged(std::uint32_t word) { return (word & tag) == tag; }
constexpr std::uint32_t index(std::uint32_t word) { return word & index_mask; }
constexpr bool same_type(std::uint32_t a, std::uint32_t b) { return !((a ^ b) & type_mask); }

constexpr std::uint32_t make_id(std::uint32_t descriptor, std::uint32_t block_index) {
    return (descriptor & type_mask) | index(block_index) | tag;
}

template<class Pointer, class Block, class Link>
void walk_waypoints(void* node, Pointer pointer, Block block, Link link) {
    for (; node; node = link(node, 0x10)) {
        pointer(node, 0x10, 0x26);
        pointer(node, 0x14, 0x26);
        block(node, 0x26, 0x18);
    }
}

template<class Pointer, class Block, class Link>
void walk_trail(void* trail, Pointer pointer, Block block, Link link) {
    pointer(trail, 0, 0x26);
    pointer(trail, 4, 0x26);
    block(trail, 0x1F, 8);
    walk_waypoints(link(trail, 0), pointer, block, link);
}

} // namespace dk::save_pointer_format
