#include "core/dk_pe32_loader.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <fstream>
#include <span>

namespace dk::original_data {
namespace {

using Bytes = std::span<const std::uint8_t>;
constexpr std::size_t packed_size = 1798928;
constexpr std::size_t overlay = 0x3400;
constexpr auto packed_hash = "b85498ce12fdddd80f0ee7473630e8afd5e5d14682273f49a7d5490cea72acef";
constexpr std::size_t gog_size = 3852288;
constexpr auto gog_hash = "0a4cb66129108d625a54eaba641210090dc842162816ea935ea7e37da3c50361";
constexpr std::size_t gog_image_base = 0x00401000;
constexpr std::size_t gog_raw_start = 0x400;
constexpr std::size_t gog_raw_end = 0x3A9600;

constexpr struct Section {
    std::uint32_t index, va;
    std::size_t size;
    const char* hash;
} sections[]{
    {0, 0x00401000, 0x1B0200, "48cda468fc2a38f3ed4a2e2e3455ceb486895c72e1e8aa94667d448060a51c55"},
    {1, 0x005B2000, 0xF600, "d8a23c18083c9ba7724eb4681c27a904b975b02a2e4a32ea0f49505e9fd41bab"},
    {2, 0x005C2000, 0x51200, "a488b676cde97b46ee69997bdde140ab04a7eccd6dd3c2001be4efa8fe472dc4"},
    {4, 0x0076A000, 0x4EC00, "2ff85a6afac7682edb32d5145f9214c3b7514e6a26974ddce93ff42fcbc55a96"},
};

constexpr std::array<std::uint32_t, 64> sha_rounds{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

std::string Sha256(Bytes data) {
    std::array<std::uint32_t, 8> state{
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };
    const std::uint64_t bit_count = data.size() * 8ULL;
    const std::size_t padded_length = (data.size() + 72) & ~std::size_t{63};
    for (std::size_t block = 0; block < padded_length; block += 64) {
        std::array<std::uint32_t, 64> words{};
        for (std::size_t i = 0; i < 64; ++i) {
            const auto offset = block + i;
            std::uint8_t byte{};
            if (offset < data.size()) byte = data[offset];
            else if (offset == data.size()) byte = 0x80;
            else if (offset >= padded_length - 8) {
                byte = static_cast<std::uint8_t>(bit_count >> ((padded_length - offset - 1) * 8));
            }
            words[i / 4] = (words[i / 4] << 8) | byte;
        }
        for (std::size_t i = 16; i < words.size(); ++i) {
            const auto x = words[i - 15], y = words[i - 2];
            const auto s0 = std::rotr(x, 7) ^ std::rotr(x, 18) ^ (x >> 3);
            const auto s1 = std::rotr(y, 17) ^ std::rotr(y, 19) ^ (y >> 10);
            words[i] = words[i - 16] + s0 + words[i - 7] + s1;
        }
        auto [a, b, c, d, e, f, g, h] = state;
        for (std::size_t i = 0; i < words.size(); ++i) {
            const auto s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
            const auto majority = (a & b) ^ (a & c) ^ (b & c);
            const auto s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
            const auto choose = (e & f) ^ (~e & g);
            const auto sum = h + s1 + choose + sha_rounds[i] + words[i];
            h = g; g = f; f = e; e = d + sum;
            d = c; c = b; b = a; a = sum + s0 + majority;
        }
        const std::array next{a, b, c, d, e, f, g, h};
        for (std::size_t i = 0; i < state.size(); ++i) state[i] += next[i];
    }
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (auto word : state) {
        for (int shift = 28; shift >= 0; shift -= 4) result += digits[(word >> shift) & 15];
    }
    return result;
}

std::uint32_t ReadWord(Bytes data, std::size_t offset) {
    std::uint32_t value{};
    for (unsigned i = 0; i < 4; ++i) value |= std::uint32_t{data[offset + i]} << (i * 8);
    return value;
}

bool Decode(Bytes data, std::size_t& offset, std::size_t decoded_size,
            std::vector<std::uint8_t>& decoded) {
    if (offset > data.size() || data.size() - offset < 5 ||
        ReadWord(data, offset) != decoded_size) return false;
    const auto count = data[offset + 4];
    std::size_t cursor = (offset + 5) * 8;
    const auto bits = [&](unsigned width, unsigned& result) {
        if (cursor + width > data.size() * 8) return false;
        const auto byte = cursor / 8;
        const auto shift = cursor % 8;
        unsigned value = data[byte];
        if (shift + width > 8) value |= unsigned{data[byte + 1]} << 8;
        result = (value >> shift) & ((1U << width) - 1);
        cursor += width;
        return true;
    };
    if (count == 0) {
        unsigned value{};
        if (!bits(8, value)) return false;
        decoded.assign(decoded_size, static_cast<std::uint8_t>(value));
    } else {
        std::array<unsigned, 510> children{};
        for (unsigned i = 0; i < 2U * count; ++i) {
            if (!bits(9, children[i]) || children[i] >= 256 + i / 2) return false;
        }
        decoded.resize(decoded_size);
        for (auto& value : decoded) {
            unsigned node = count - 1;
            while (true) {
                unsigned side{};
                if (!bits(1, side)) return false;
                const auto child = children[node * 2 + side];
                if (child < 256) {
                    value = static_cast<std::uint8_t>(child);
                    break;
                }
                node = child - 256;
            }
        }
    }
    offset = (cursor + 31) / 32 * 4;
    return offset <= data.size();
}

} // namespace

bool Pe32Image::Load(const char* path, std::string& error) {
    sections_ = {};
    error.clear();
    const auto fail = [&](const char* reason) {
        error = std::string(reason) + ": " + path;
        return false;
    };
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) return fail("Cannot open the pinned Future of War executable");
    const auto size = input.tellg();
    const bool gog = size == static_cast<std::streamoff>(gog_size);
    if (!gog && size != static_cast<std::streamoff>(packed_size)) {
        return fail("Wrong executable size; copy dkreign.exe from an unmodified English GOG install");
    }
    std::vector<std::uint8_t> data(gog ? gog_size : packed_size);
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(data.data()), data.size())) {
        return fail("Cannot read the Future of War executable");
    }
    if (Sha256(data) != (gog ? gog_hash : packed_hash)) return fail("Executable SHA-256 mismatch");

    decltype(sections_) loaded;
    if (gog) {
        // GOG stores the data ranges in one raw section with a zero-filled virtual tail.
        // The first legacy range contains x86 code and is not read by the native engine.
        for (std::size_t i = 1; i < loaded.size(); ++i) {
            const auto offset = gog_raw_start + sections[i].va - gog_image_base;
            const auto bytes = std::min(sections[i].size, gog_raw_end - offset);
            loaded[i].resize(sections[i].size);
            std::memcpy(loaded[i].data(), data.data() + offset, bytes);
            if (Sha256(loaded[i]) != sections[i].hash) return fail("GOG data section SHA-256 mismatch");
        }
        sections_ = std::move(loaded);
        return true;
    }

    if (ReadWord(data, overlay) != 0x04181996 || ReadWord(data, overlay + 4) != 4 ||
        ReadWord(data, overlay + 8) != 0xD8B30 || ReadWord(data, overlay + 12) != 0x103A0) {
        return fail("Unexpected packed overlay header");
    }

    auto cursor = overlay + 48;
    for (std::size_t i = 0; i < loaded.size(); ++i) {
        if (ReadWord(data, overlay + 16 + 8 * i) != sections[i].index) {
            return fail("Unexpected packed section order");
        }
        if (!Decode(data, cursor, sections[i].size, loaded[i])) {
            return fail("Invalid packed Huffman section");
        }
        if (Sha256(loaded[i]) != sections[i].hash) return fail("Decoded section SHA-256 mismatch");
    }
    std::vector<std::uint8_t> fixups;
    if (!Decode(data, cursor, 0x103A0, fixups) || cursor != data.size()) {
        return fail("Invalid trailing fixup stream");
    }
    sections_ = std::move(loaded);
    return true;
}

bool Pe32Image::ReadBytes(std::uint32_t va, void* dst, std::size_t len) const {
    for (std::size_t i = 0; i < sections_.size(); ++i) {
        if (va < sections[i].va) continue;
        const auto offset = va - sections[i].va;
        const auto& section = sections_[i];
        if (offset >= section.size() || len > section.size() - offset) continue;
        if (len) std::memcpy(dst, section.data() + offset, len);
        return true;
    }
    return false;
}

std::string_view Pe32Image::ReadCString(std::uint32_t va) const {
    for (std::size_t i = 1; i < sections_.size(); ++i) {
        if (va < sections[i].va) continue;
        const auto offset = va - sections[i].va;
        const auto& section = sections_[i];
        if (offset >= section.size()) continue;
        const auto* begin = reinterpret_cast<const char*>(section.data() + offset);
        const auto* end = static_cast<const char*>(std::memchr(begin, '\0', section.size() - offset));
        if (end) return {begin, static_cast<std::size_t>(end - begin)};
        break;
    }
    return {};
}

} // namespace dk::original_data
