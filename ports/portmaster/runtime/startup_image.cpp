#include "startup_image.h"

#include "core/crc32_words.h"
#include "gog_data.h"

#include <algorithm>

namespace dk::portmaster {

StartupImage::StartupImage(const std::filesystem::path& gog_executable)
    : storage_(data_end - data_begin), addresses_(data_begin, storage_) {
    const auto data = GogData::load(gog_executable);
    const auto inventory = gog_inventory();
    for (std::size_t i = 0; i < inventory.size(); ++i) {
        const auto& range = inventory[i];
        const auto source = data.bytes(i);
        if (source.size() != range.size) throw std::logic_error("Incomplete audited startup data");
        std::copy(source.begin(), source.end(), addresses_.resolve(range.va, range.size));
    }
}

std::uint32_t StartupImage::crc32(const void* buffer, std::uint32_t length) const {
    const auto* table = addresses_.resolve(0x005C89A8U, 256 * legacy_word_bytes);
    return ~crc32_words::forward(0xFFFFFFFFU, buffer, length, [table](std::uint32_t index) {
        return load_word(table + index * legacy_word_bytes);
    });
}

} // namespace dk::portmaster
