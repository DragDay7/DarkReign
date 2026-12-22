#pragma once

#include <array>
#include <cstdint>

namespace pixel_filter_fixture {

constexpr int size = 12;
constexpr std::array<std::uint32_t, 4> palette{0xFF201004, 0xFFC08536, 0xFF386FA0, 0xFFA02261};
constexpr auto indices = [] {
    std::array<std::uint8_t, size * size> result{};
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            if (x + y < 9) result[y * size + x] = 0;
            else if (x > y + 2) result[y * size + x] = 1;
            else if (x + 2 < y) result[y * size + x] = 2;
            else result[y * size + x] = (x + y) % 4 < 2 ? 3 : 1;
        }
    }
    return result;
}();

constexpr auto argb = [] {
    std::array<std::uint32_t, size * size> result{};
    for (std::size_t i = 0; i < result.size(); ++i) result[i] = palette[indices[i]];
    return result;
}();

constexpr std::uint32_t nearest(int x, int y, int factor) {
    return argb[y / factor * size + x / factor] & 0xFFFFFFU;
}

// Interior reference pixels from the original CPU rules, away from clamped edges.
struct GoldenPixel { int x, y; std::uint32_t rgb; };
constexpr GoldenPixel golden[][3]{
    {{13, 4, 0x704A1D}, {11, 7, 0x904F34}, {7, 11, 0x6E494E}}, // 2xSaI
    {{14, 4, 0x704A1D}, {11, 8, 0xA83A56}, {11, 9, 0xB86C40}}, // 2xBRZ
};
constexpr GoldenPixel hq4x_golden[]{{29, 8, 0x704A1D}, {25, 13, 0x986729}, {20, 20, 0xA02261}};

// Readback fixtures: diagonal, solid, subthreshold gradient, and noisy edges.
constexpr std::uint32_t parity_pixel(int fixture, unsigned i, std::uint32_t random) {
    const unsigned x = i % size, y = i / size;
    switch (fixture) {
    case 0: return argb[i];
    case 1: return palette[2];
    case 2: return 0xFF000000U | ((80 + 3 * x + y) << 16) | ((90 + x + 2 * y) << 8) | (100 + 2 * x + y);
    default: return random | 0xFF000000U;
    }
}

// FNV-1a of every RGB byte in bottom-up 4x GLES readback, captured before
// changing the shaders. The gradient exercises HQ4x pattern-zero blends.
constexpr std::uint64_t gles_rgb_golden[][4]{
    {0x519d3d691f7fabd5, 0x0c0d8de5e1963e25, 0x1ef6846531fc0225, 0x6b8ce4b267e41d35}, // OFF
    {0xd92dc52daec28fb9, 0x0c0d8de5e1963e25, 0x9cbfa36919259489, 0x1073fa305a5075dd}, // 2xSaI
    {0xdf872d9085e8ae5d, 0x0c0d8de5e1963e25, 0x27f190e971f367dd, 0x4e24bf8f7e411f6d}, // 2xBRZ
    {0x96d3e07246fa84fe, 0x0c0d8de5e1963e25, 0x87d040d02bb49c20, 0x3b573176e6f10735}, // HQ4x
};
constexpr std::uint64_t hq4x_threshold_golden = 0x6ab05b2ab751e435;

} // namespace pixel_filter_fixture
