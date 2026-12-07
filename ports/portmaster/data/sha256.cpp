#include "gog_data_detail.h"

#include <algorithm>
#include <array>
#include <bit>

namespace dk::portmaster::detail {
namespace {

// SHA-256 compression constants and operations from FIPS PUB 180-4.
constexpr std::array<std::uint32_t, 64> constants{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

using State = std::array<std::uint32_t, 8>;

void compress(State& hash, std::span<const std::byte, 64> block) {
    using std::rotr;
    std::array<std::uint32_t, 64> w;
    for (std::size_t i = 0; i < 16; ++i) {
        const auto word = block.subspan(i * 4, 4);
        w[i] = (std::to_integer<std::uint32_t>(word[0]) << 24) |
               (std::to_integer<std::uint32_t>(word[1]) << 16) |
               (std::to_integer<std::uint32_t>(word[2]) << 8) |
                std::to_integer<std::uint32_t>(word[3]);
    }
    for (std::size_t i = 16; i < w.size(); ++i) {
        const auto x = w[i - 15];
        const auto y = w[i - 2];
        const auto s0 = rotr(x, 7) ^ rotr(x, 18) ^ (x >> 3);
        const auto s1 = rotr(y, 17) ^ rotr(y, 19) ^ (y >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    auto [a, b, c, d, e, f, g, h] = hash;
    for (std::size_t i = 0; i < w.size(); ++i) {
        const auto s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const auto choose = (e & f) ^ (~e & g);
        const auto t1 = h + s1 + choose + constants[i] + w[i];
        const auto s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const auto majority = (a & b) ^ (a & c) ^ (b & c);
        const auto t2 = s0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    const State words{a, b, c, d, e, f, g, h};
    for (std::size_t i = 0; i < hash.size(); ++i) {
        hash[i] += words[i];
    }
}

} // namespace

std::string sha256_hex(std::span<const std::byte> bytes) {
    State hash{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
               0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const auto bit_count = std::uint64_t{bytes.size()} * 8;
    while (bytes.size() >= 64) {
        compress(hash, bytes.first<64>());
        bytes = bytes.subspan(64);
    }
    std::array<std::byte, 64> tail{};
    std::copy(bytes.begin(), bytes.end(), tail.begin());
    tail[bytes.size()] = std::byte{0x80};
    if (bytes.size() >= 56) {
        compress(hash, tail);
        tail.fill(std::byte{});
    }
    for (std::size_t i = 0; i < 8; ++i) {
        tail[63 - i] = static_cast<std::byte>((bit_count >> (8 * i)) & 0xFF);
    }
    compress(hash, tail);
    std::string hex;
    hex.reserve(64);
    for (const auto word : hash) {
        for (int shift = 28; shift >= 0; shift -= 4) {
            hex += "0123456789abcdef"[(word >> shift) & 0xF];
        }
    }
    return hex;
}

} // namespace dk::portmaster::detail
