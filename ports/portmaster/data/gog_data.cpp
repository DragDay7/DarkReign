#include "gog_data.h"

#include "gog_data_detail.h"

#include <array>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace dk::portmaster::detail {

void verify_gog_image(std::span<const std::byte> bytes) {
    constexpr auto expected = "0a4cb66129108d625a54eaba641210090dc842162816ea935ea7e37da3c50361";
    if (bytes.size() < gog_size) {
        throw std::runtime_error("truncated or wrong-version executable (expected 3,852,288 bytes)");
    }
    if (bytes.size() > gog_size) {
        throw std::runtime_error("wrong-size executable (expected 3,852,288 bytes)");
    }
    if (sha256_hex(bytes) != expected) {
        throw std::runtime_error(std::string("unsupported executable (SHA-256 mismatch; expected ") +
                                 expected + ")");
    }
}

} // namespace dk::portmaster::detail

namespace dk::portmaster {
namespace {

constexpr DataRange inventory[]{
#include "gog_inventory.inc"
};

constexpr auto offsets = [] {
    std::array<std::size_t, std::size(inventory) + 1> result{};
    for (std::size_t i = 0; i < std::size(inventory); ++i) {
        result[i + 1] = result[i] + inventory[i].size;
    }
    return result;
}();

std::vector<std::byte> read_input(const std::filesystem::path& exe) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(exe, ec)) {
        throw std::runtime_error("missing or unreadable file");
    }
    std::ifstream input(exe, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot open file for reading");
    }
    // Bound memory use and test for trailing bytes from the same open stream.
    std::vector<std::byte> file(detail::gog_size + 1);
    input.read(reinterpret_cast<char*>(file.data()), static_cast<std::streamsize>(file.size()));
    if (input.bad() || (input.fail() && !input.eof())) {
        throw std::runtime_error("cannot read file");
    }
    file.resize(static_cast<std::size_t>(input.gcount()));
    return file;
}

} // namespace

std::span<const DataRange> gog_inventory() noexcept {
    return inventory;
}

GogData GogData::load(const std::filesystem::path& exe) {
    try {
        const auto file = read_input(exe);
        detail::verify_gog_image(file);
        const detail::Pe32 pe(file);

        GogData result;
        result.bytes_.reserve(offsets.back());
        // The GOG PE combines code and data in .text. The audited range list,
        // not the section name or flags, is the allowlist for retained bytes.
        for (const auto& range : inventory) {
            const auto source = pe.file_bytes(range.va, range.size);
            result.bytes_.insert(result.bytes_.end(), source.begin(), source.end());
        }
        return result;
    } catch (const std::runtime_error& error) {
        throw std::runtime_error("Dark Reign data: " + exe.string() + ": " + error.what() +
                                 ". Copy dkreign.exe from your English GOG installation of Dark Reign"
                                 " + Rise of the Shadowhand to darkreign/gamedata/dkreign.exe.");
    }
}

std::span<const std::byte> GogData::bytes(std::size_t range_index) const noexcept {
    if (range_index >= std::size(inventory) || bytes_.size() != offsets.back()) {
        return {};
    }
    return std::span{bytes_}.subspan(offsets[range_index], inventory[range_index].size);
}

std::span<const std::byte> GogData::table(std::string_view name) const noexcept {
    for (std::size_t i = 0; i < std::size(inventory) && inventory[i].kind == RangeKind::table; ++i) {
        if (inventory[i].name == name) {
            return bytes(i);
        }
    }
    return {};
}

} // namespace dk::portmaster
