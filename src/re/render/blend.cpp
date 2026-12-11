#include "render/blend.h"
#include "core/dk_globals.h"


#include <algorithm>

namespace dk {
namespace {

inline auto& shade_color() noexcept { return ::dk::shade_palette_storage; }
auto& shade_rows() noexcept { return phong_scratch.rows; }
auto& shade_deltas() noexcept { return phong_scratch.deltas; }

std::uint32_t shade_delta(std::uint32_t difference) {
    // The original lookup wraps the word index at 30 bits.
    const auto delta = std::bit_cast<std::int32_t>(difference << 2) / 4;
    if (delta >= -4096 && delta < 4096) return phong_division(delta);
    // Preserve the neighboring lookup values used by the byte-edge renderer.
    if (delta < -4096) {
        const auto word = delta + 4096 + static_cast<int>(std::size(phong_tables.shades) / 4);
        if (word < 0) return 0;
        const auto* shades = phong_tables.shades + word * 4;
        return shades[0] | (std::uint32_t{shades[1]} << 8) |
               (std::uint32_t{shades[2]} << 16) | (std::uint32_t{shades[3]} << 24);
    }
    auto word = static_cast<unsigned>(delta - 4096);
    if (word == 0) return static_cast<std::uint32_t>(shade_rows());
    --word;
    if (word < std::size(phong_scratch.deltas)) return shade_deltas()[word];
    word -= std::size(phong_scratch.deltas);
    return word < std::size(phong_scratch.tile_row_steps) ? phong_scratch.tile_row_steps[word] : 0;
}

std::uint32_t weighted_color(std::uint32_t index) {
    return palette_blend_weights[index];
}

std::uint8_t palette_index(std::uint32_t sum) {
    const auto index = ((sum >> 5U) & 0x7C1FU) + ((sum & 0xF8000000U) >> 22U);
    return rgb555_palette_indices[index];
}

template<int Scale>
void blend(std::uint8_t* dest, const std::uint8_t* weights, const std::uint8_t* a,
           const std::uint8_t* b, const std::uint8_t* c, const std::uint8_t* d) {
    constexpr int side = 24 / Scale;
    constexpr int area = side * side;
    for (int i = 0; i < area; ++i) {
        dest[i] = palette_index(weighted_color(a[i] | (weights[i] << 8U)) +
                                weighted_color(b[i] | (weights[area + i] << 8U)) +
                                weighted_color(c[i] | (weights[2 * area + i] << 8U)) +
                                weighted_color(d[i] | (weights[3 * area + i] << 8U)));
    }
    if constexpr (Scale > 1) {
        // The original expands the packed result in place, from bottom right.
        for (int y = side - 1; y >= 0; --y) {
            for (int x = side - 1; x >= 0; --x) {
                const auto color = dest[y * side + x];
                for (int dy = Scale - 1; dy >= 0; --dy) {
                    std::fill_n(dest + (y * Scale + dy) * 24 + x * Scale, Scale, color);
                }
            }
        }
    }
}

} // namespace

void Blend_BlendTile4(std::uint8_t* out, const std::uint8_t* weights, const std::uint8_t* a,
                             const std::uint8_t* b, const std::uint8_t* c, const std::uint8_t* d) {
    blend<1>(out, weights, a, b, c, d);
}

void Blend_BlendTile4Mipmap1(std::uint8_t* out, const std::uint8_t* weights, const std::uint8_t* a,
                                    const std::uint8_t* b, const std::uint8_t* c, const std::uint8_t* d) {
    blend<2>(out, weights, a, b, c, d);
}

void Blend_BlendTile4Mipmap2(std::uint8_t* out, const std::uint8_t* weights, const std::uint8_t* a,
                                    const std::uint8_t* b, const std::uint8_t* c, const std::uint8_t* d) {
    blend<4>(out, weights, a, b, c, d);
}

void Blend_BlendTile4Mipmap3(std::uint8_t* out, const std::uint8_t* weights, const std::uint8_t* a,
                                    const std::uint8_t* b, const std::uint8_t* c, const std::uint8_t* d) {
    blend<8>(out, weights, a, b, c, d);
}

std::uint32_t Blend_AvgColor(const std::uint8_t* weights, std::uint32_t a, std::uint32_t b,
                                    std::uint32_t c, std::uint32_t d) {
    const auto weight = [weights](std::uint32_t color, int i) {
        return weighted_color((color & ~0xFF00U) | (static_cast<unsigned>(weights[i]) << 8U));
    };
    return palette_index(weight(a, 0) + weight(b, 1) + weight(c, 2) + weight(d, 3));
}

void Blend_PhongShade(const std::uint8_t* edges, std::uint8_t* pixels) {
    shade_rows() = 24;
    const auto first = static_cast<unsigned>(edges[0] | (edges[1] << 8));
    if (first == static_cast<unsigned>(edges[2] | (edges[3] << 8)) &&
        first == static_cast<unsigned>(edges[4] | (edges[5] << 8)) &&
        first == static_cast<unsigned>(edges[6] | (edges[7] << 8))) {
        const auto shade = phong_shade(first);
        if (shade != 32) {
            for (int i = 0; i < 576; ++i) pixels[i] = shade_color()[(shade << 8) | pixels[i]];
        }
        return;
    }
    auto* delta = shade_deltas();
    delta[0] = shade_delta(static_cast<unsigned>(edges[6] - edges[0]) << 5);
    delta[1] = shade_delta(static_cast<unsigned>(edges[7] - edges[1]) << 5);
    delta[2] = shade_delta(static_cast<unsigned>(edges[4] - edges[2]) << 5);
    delta[3] = shade_delta(static_cast<unsigned>(edges[5] - edges[3]) << 5);
    std::uint32_t left_u = edges[0] << 5;
    std::uint32_t left_v = edges[1] << 5;
    std::uint32_t right_u = edges[2] << 5;
    std::uint32_t right_v = edges[3] << 5;
    for (; shade_rows(); --shade_rows()) {
        const auto du = shade_delta(right_u - left_u);
        const auto dv = shade_delta(right_v - left_v);
        auto packed_fraction = (left_u << 27) + ((left_v << 3) & 0xFFFFFFU);
        auto index = ((left_u >> 5) & ~0xFF00U) | (packed_fraction & 0xFF00U);
        const auto step = (du << 27) + ((dv & 0x7FFFFU) << 3);
        const auto integer_step = static_cast<std::uint32_t>(static_cast<std::int32_t>(du) >> 5);
        for (int col = 0; col < 24; ++col, ++pixels) {
            const auto shade = phong_shade(index);
            const auto previous = packed_fraction;
            packed_fraction += step;
            index += integer_step + (packed_fraction < previous);
            index = (index & ~0xFF00U) | (packed_fraction & 0xFF00U);
            *pixels = shade_color()[(shade << 8) | *pixels];
        }
        left_u += delta[0];
        left_v += delta[1];
        right_u += delta[2];
        right_v += delta[3];
    }
}

} // namespace dk
