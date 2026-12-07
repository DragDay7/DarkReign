#pragma once

#include <bit>
#include <cstdint>

namespace dk::saveptr_storage {

template<class PageRef, class FieldRef, class AllocatePage, class Resolve>
void append(PageRef& head, PageRef& tail, std::uint32_t& page_count, std::uint32_t& byte_count,
            std::int32_t& field_count, FieldRef field, AllocatePage allocate, Resolve resolve) {
    constexpr auto capacity = 256;
    const auto index = static_cast<std::uint32_t>(field_count) % capacity;
    if (!index) {
        const auto page = allocate();
        const auto storage = resolve(page);
        storage->next = {};
        if (tail) resolve(tail)->next = page;
        else head = page;
        tail = page;
        ++page_count;
        byte_count += static_cast<std::uint32_t>(sizeof(*storage));
    }
    resolve(tail)->fields[index] = field;
    field_count = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(field_count) + 1U);
}

} // namespace dk::saveptr_storage
