#include "legacy_address.h"

#include <iterator>

namespace dk::portmaster {

LegacyWord load_word(const void* bytes) noexcept {
    const auto* input = static_cast<const unsigned char*>(bytes);
    return static_cast<LegacyWord>(input[0]) | static_cast<LegacyWord>(input[1]) << 8 |
           static_cast<LegacyWord>(input[2]) << 16 | static_cast<LegacyWord>(input[3]) << 24;
}

void store_word(void* bytes, LegacyWord word) noexcept {
    auto* output = static_cast<unsigned char*>(bytes);
    for (unsigned i = 0; i < legacy_word_bytes; ++i)
        output[i] = static_cast<unsigned char>(word >> (8 * i));
}

LegacyAddressSpace::LegacyAddressSpace(LegacyWord image_begin, std::span<std::byte> image)
    : image_begin_(image_begin), image_(image) {
    if (image_begin == 0 || image_begin >= heap_begin || image.empty() ||
        image.size() > heap_begin - image_begin)
        throw std::invalid_argument("Invalid data image range");
}

LegacyRef<void> LegacyAddressSpace::allocate(std::size_t bytes) {
    constexpr auto alignment = alignof(std::max_align_t);
    if (!bytes || bytes > save_tag - next_ || save_tag - next_ - bytes < alignment)
        throw std::bad_alloc();
    const auto following = next_ + static_cast<LegacyWord>((bytes / alignment + 1) * alignment);
    auto storage = std::make_unique<std::byte[]>(bytes);
    const auto host = reinterpret_cast<std::uintptr_t>(storage.get());
    const auto first = next_;
    blocks_.emplace(first, Block{std::move(storage), bytes});
    try {
        by_host_.emplace(host, first);
    } catch (...) {
        blocks_.erase(first);
        throw;
    }
    next_ = following;
    return {first};
}

std::size_t LegacyAddressSpace::allocation_size(LegacyRef<void> allocation) const {
    return blocks_.at(allocation.value).size;
}

void LegacyAddressSpace::release(LegacyRef<void> allocation) {
    if (!allocation) return;
    const auto entry = blocks_.find(allocation.value);
    if (entry == blocks_.end()) throw std::invalid_argument("Not a live allocation base");
    by_host_.erase(reinterpret_cast<std::uintptr_t>(entry->second.data.get()));
    blocks_.erase(entry);
}

LegacyWord LegacyAddressSpace::encode(const void* host) const {
    if (!host) return 0;
    const auto value = reinterpret_cast<std::uintptr_t>(host);
    const auto image = reinterpret_cast<std::uintptr_t>(image_.data());
    if (value >= image && value - image < image_.size())
        return image_begin_ + static_cast<LegacyWord>(value - image);
    const auto upper = by_host_.upper_bound(value);
    if (upper != by_host_.begin()) {
        const auto [base, address] = *std::prev(upper);
        if (value - base < blocks_.at(address).size)
            return address + static_cast<LegacyWord>(value - base);
    }
    throw std::out_of_range("Host pointer is not in a registered engine allocation");
}

LegacyAddressSpace::View LegacyAddressSpace::find(LegacyWord address) const {
    if (address >= image_begin_ && address - image_begin_ < image_.size())
        return {image_begin_, image_};
    const auto upper = blocks_.upper_bound(address);
    if (upper != blocks_.begin()) {
        const auto& [base, block] = *std::prev(upper);
        if (address - base < block.size) return {base, {block.data.get(), block.size}};
    }
    throw std::out_of_range("Legacy reference does not resolve to live data");
}

std::byte* LegacyAddressSpace::resolve(LegacyWord address, std::size_t bytes) const {
    if (!address) return nullptr;
    const auto view = find(address);
    const auto index = address - view.start;
    if (bytes > view.bytes.size() - index) throw std::out_of_range("Legacy access crosses allocation");
    return view.bytes.data() + index;
}

LegacyWord LegacyAddressSpace::offset(LegacyWord address, std::ptrdiff_t delta) const {
    const auto view = find(address);
    const auto index = address - view.start;
    if (delta < -static_cast<std::ptrdiff_t>(index) ||
        delta >= static_cast<std::ptrdiff_t>(view.bytes.size() - index))
        throw std::out_of_range("Legacy reference arithmetic crosses allocation");
    return static_cast<LegacyWord>(static_cast<std::ptrdiff_t>(address) + delta);
}

} // namespace dk::portmaster
