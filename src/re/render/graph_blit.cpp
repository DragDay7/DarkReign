#include "render/graph_blit.h"
#include "core/dk_globals.h"
#include "core/dk_structs.h"

#include <algorithm>
#include <cstring>

namespace dk {
namespace {

inline auto& effect_palette() noexcept { return ::dk::shade_palette_storage; }

std::uint8_t shift_pixel(const std::uint8_t* map, const std::uint8_t* scratch) {
    const auto offset = map[0] | (map[1] << 8);
    return effect_palette()[scratch[offset] | (map[2] << 8)];
}

template<class Draw>
void blit(const std::uint8_t* source, std::uint8_t* dest, int source_skip,
          int dest_skip, int width, int height, const Draw& draw) {
    if (width <= 0 || height <= 0) return;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) draw(source[x], dest[x]);
        source += width + source_skip;
        dest += width + dest_skip;
    }
}

const std::uint8_t* page_table(const std::uint8_t* colors) {
    // Both xlate routines replace the low byte of the base register.
    return reinterpret_cast<const std::uint8_t*>(reinterpret_cast<std::uintptr_t>(colors) & ~std::uintptr_t{255});
}

enum class SpriteEncoding { pixels, shadow, light };

template<SpriteEncoding Encoding, class Pixel, class Draw>
void sprite_runs(Pixel* dest, int pitch, const std::uint8_t* source, int source_width,
                 int x, int y, int width, int height, const Draw& draw) {
    for (int row = -y; row < height; ++row) {
        int col = 0;
        while (col < source_width) {
            auto count = *source++;
            if constexpr (Encoding != SpriteEncoding::light) {
                col += count;
                if (col >= source_width) break;
                count = *source++;
            }
            const bool remap = Encoding == SpriteEncoding::pixels && (count & 0x80);
            if constexpr (Encoding == SpriteEncoding::pixels) count &= 0x7F;
            std::uint8_t light = 0;
            if constexpr (Encoding == SpriteEncoding::light) light = *source++;
            if (row >= 0 && (Encoding != SpriteEncoding::light || light)) {
                const int start = std::max(col, x);
                const int end = std::min(col + count, x + width);
                for (int i = start; i < end; ++i) {
                    const auto color = Encoding == SpriteEncoding::pixels ? source[i - col] : light;
                    draw(color, remap, dest[row * pitch + i - x], row);
                }
            }
            if constexpr (Encoding == SpriteEncoding::pixels) source += count;
            col += count;
        }
    }
}

template<int XStep, int YStep, bool XMajor, bool AdvanceFirst>
void circle_octant(std::uint8_t* row, int pitch, const std::uint8_t* steps,
                    int x, int y, int stop_x, int stop_y, int clip_x, int clip_y, int color) {
    const auto advance = [&] {
        const int step = *steps++;
        x += XStep * (XMajor ? 1 : step);
        const int dy = YStep * (XMajor ? (step != 0) : 1);
        y += dy;
        row += dy * pitch;
    };
    const auto inside_stop = [&] {
        return (XStep > 0 ? x <= stop_x : x >= stop_x) && (YStep > 0 ? y <= stop_y : y >= stop_y);
    };
    if constexpr (AdvanceFirst) advance();
    while (inside_stop() && ((XStep > 0 ? x < clip_x : x >= clip_x) ||
                             (YStep > 0 ? y < clip_y : y >= clip_y))) advance();
    while (inside_stop()) {
        row[x] = static_cast<std::uint8_t>(color);
        advance();
    }
}

} // namespace

void graph_bmpfill(std::uint8_t* dest, int skip, int width, int height, int color) {
    if (width < 0) return;
    for (int y = 0; y < height; ++y) {
        std::memset(dest, color, static_cast<unsigned>(width));
        dest += width + skip;
    }
}

void graph_bmpcopy(const std::uint8_t* source, std::uint8_t* dest, int source_skip,
                           int dest_skip, int width, int height) {
    if (width <= 0 || height <= 0) return;
    for (int y = 0; y < height; ++y) {
        int x = 0;
        if (width > 4) {
            const auto head = static_cast<int>((0U - reinterpret_cast<std::uintptr_t>(dest)) & 3U);
            for (; x < head; ++x) dest[x] = source[x];
            for (; x + 4 <= width; x += 4) {
                std::uint32_t word;
                std::memcpy(&word, source + x, 4);
                std::memcpy(dest + x, &word, 4);
            }
        }
        for (; x < width; ++x) dest[x] = source[x];
        source += width + source_skip;
        dest += width + dest_skip;
    }
}

void graph_bmpcopyxlate(const std::uint8_t* source, std::uint8_t* dest, int source_skip,
                                int dest_skip, int width, int height, const std::uint8_t* colors) {
    const auto* table = page_table(colors);
    blit(source, dest, source_skip, dest_skip, width, height,
         [table](auto in, auto& out) { out = table[in]; });
}

void graph_bmpoverlay(const std::uint8_t* source, std::uint8_t* dest, int source_skip,
                              int dest_skip, int width, int height) {
    blit(source, dest, source_skip, dest_skip, width, height,
         [](auto in, auto& out) { if (in) out = in; });
}

void graph_bmpoverlayxlate(std::uint8_t* dest, const std::uint8_t* source, int width,
                                   int height, int dest_skip, int source_skip, const std::uint8_t* colors) {
    const auto* table = page_table(colors);
    blit(source, dest, source_skip, dest_skip, width, height,
         [table](auto in, auto& out) { if (in) out = table[in]; });
}

void graph_bmphline(std::uint8_t* dest, int width, int color) {
    if (width > 0) std::memset(dest, color, static_cast<unsigned>(width));
}

void graph_bmpvline(std::uint8_t* dest, int pitch, int height, int color) {
    for (int y = 0; y < height; ++y) dest[y * pitch] = static_cast<std::uint8_t>(color);
}

void graph_bmpoverlayfog(std::uint8_t* dest, int pitch, int x, int y, int width,
                                 int height, const std::uint8_t* fog, int fog_pitch, const std::uint8_t* colors) {
    dest += y * pitch + x;
    const auto* table = page_table(colors);
    for (int row = 0; row < height; ++row, dest += pitch, fog += fog_pitch) {
        for (int col = 0; col < width; ++col) {
            const auto flag = fog[2 * col + 1];
            if (!(flag & 0x80)) dest[col] = 0;
            else if (!(flag & 0x7F) && !fog[2 * col]) dest[col] = table[dest[col]];
        }
    }
}

void graph_drawfogbuffer(std::uint8_t* dest, const std::uint8_t* fog, int skip, int width,
                                 int height, int dest_skip, int fog_pitch, int parity) {
    for (int row = 0; row < height; ++row, dest += width + dest_skip, fog += fog_pitch, ++parity) {
        const auto* run = fog;
        int start = -skip;
        while (start < width) {
            const auto value = *run++;
            const auto end = start + (value & 0x3F);
            const auto left = std::max(start, 0);
            const auto right = std::min(end, width);
            if (right > left) {
                if ((value & 0xC0) == 0x80) std::memset(dest + left, 0, right - left);
                else if ((value & 0xC0) == 0x40) {
                    int column = left;
                    if (((static_cast<unsigned>(left) + static_cast<unsigned>(parity)) & 1U) == 0) ++column;
                    for (; column < right; column += 2) dest[column] = 0;
                }
            }
            start = end;
        }
    }
}

void graph_bmpradarremap(const std::uint8_t* source, std::uint8_t* dest, int width, int height,
                                 int source_skip, int dest_skip, const std::uint8_t* colors) {
    blit(source, dest, source_skip, dest_skip, width, height, [colors](auto in, auto& out) {
        out = palette_remaps[(colors[in] << 8) | out];
    });
}

void graph_bmprlefog(std::uint8_t* dest, int dest_skip, int parity, const std::uint16_t* runs) {
    int column = 0;
    for (;;) {
        const auto run = *runs++;
        const int count = run & 0x3FFF;
        switch (run >> 14) {
        case 0:
            dest += count;
            column += count;
            break;
        case 1: {
            const int first = (static_cast<unsigned>(column) + static_cast<unsigned>(parity)) & 1U;
            for (int i = first; i < count; i += 2) dest[i] = 0;
            dest += count;
            column += count;
            break;
        }
        case 2:
            std::memset(dest, 0, count);
            dest += count;
            column += count;
            break;
        case 3:
            ++parity;
            if (*runs >= 0xC000) return;
            dest += dest_skip;
            column = 0;
            break;
        }
    }
}

void graph_screenmovearea(GRAPH_SCREEN_MOVE* move) {
    for (; move->rows; --move->rows) {
        if (!move->fog_delay && move->fog_rows) {
            move->fog += move->fog_step;
            --move->fog_rows;
        }
        if (!move->source_delay && move->source_rows) {
            auto* dest = move->dest + move->dest_offset;
            for (int x = 0; x < move->columns; ++x) {
                if (move->source[x]) dest[x] = move->source[x];
            }
            move->secondary_source += move->secondary_source_step;
            move->source += move->source_step;
            --move->source_rows;
        }
        move->secondary_dest += move->dest_step;
        move->dest += move->dest_step;
        if (move->source_delay) --move->source_delay;
        if (move->fog_delay) --move->fog_delay;
    }
}

void graph_bmprlesprite(std::uint8_t* dest, int pitch, const std::uint8_t* source, int source_width,
                               int x, int y, int width, int height, const std::uint8_t* colors) {
    const auto* table = page_table(colors);
    sprite_runs<SpriteEncoding::pixels>(dest, pitch, source, source_width, x, y, width, height,
        [table](auto color, bool remap, auto& out, int) { out = remap ? table[color] : color; });
}

void graph_stamp_sprite(std::uint8_t* dest, int pitch, const std::uint8_t* source, int source_width,
                        int x, int y, int width, int height, std::uint8_t value) {
    sprite_runs<SpriteEncoding::pixels>(dest, pitch, source, source_width, x, y, width, height,
        [value](auto, bool, auto& out, int) { out = value; });
}

void graph_bmprlespritefullremap(std::uint8_t* dest, int pitch, const std::uint8_t* source,
                                       int source_width, int x, int y, int width, int height,
                                       const std::uint8_t* colors) {
    const auto* table = page_table(colors);
    sprite_runs<SpriteEncoding::pixels>(dest, pitch, source, source_width, x, y, width, height,
        [table](auto color, bool, auto& out, int) { out = table[color]; });
}

void graph_bmprlespritetranslucentlo(std::uint8_t* dest, int pitch, const std::uint8_t* source,
                                           int source_width, int x, int y, int width, int height,
                                           const std::uint8_t* colors, const std::uint8_t* blend) {
    const auto* table = page_table(colors);
    sprite_runs<SpriteEncoding::pixels>(dest, pitch, source, source_width, x, y, width, height,
        [table, blend](auto color, bool remap, auto& out, int) {
            out = blend[(out << 8) | (remap ? table[color] : color)];
        });
}

void graph_bmprlespritetranslucenthi(std::uint8_t* dest, int pitch, const std::uint8_t* source,
                                           int source_width, int x, int y, int width, int height,
                                           const std::uint8_t* colors, const std::uint8_t* blend) {
    const auto* table = page_table(colors);
    sprite_runs<SpriteEncoding::pixels>(dest, pitch, source, source_width, x, y, width, height,
        [table, blend](auto color, bool remap, auto& out, int) {
            out = blend[((remap ? table[color] : color) << 8) | out];
        });
}

void graph_bmprlespriteshadow(std::uint8_t* dest, int pitch, const std::uint8_t* source,
                                     int source_width, int x, int y, int width, int height,
                                     const std::uint8_t* colors) {
    const auto* table = page_table(colors);
    sprite_runs<SpriteEncoding::pixels>(dest, pitch, source, source_width, x, y, width, height,
        [table](auto, bool, auto& out, int) { out = table[out]; });
}

void graph_bmprlespriteremapstipple(std::uint8_t* dest, int pitch, const std::uint8_t* source,
                                          int source_width, int x, int y, int width, int height,
                                          const std::uint8_t* colors, int stipple, int parity) {
    const auto* table = page_table(colors);
    sprite_runs<SpriteEncoding::pixels>(dest, pitch, source, source_width, x, y, width, height,
        [table, stipple, parity](auto color, bool remap, auto& out, int row) {
            out = ((reinterpret_cast<std::uintptr_t>(&out) + parity + row) & 1U)
                ? (remap ? table[color] : color) : static_cast<std::uint8_t>(stipple);
        });
}

void graph_bmpshdspriteshadow(std::uint8_t* dest, int pitch, const std::uint8_t* source,
                                     int source_width, int x, int y, int width, int height,
                                     const std::uint8_t* colors) {
    const auto* table = page_table(colors);
    sprite_runs<SpriteEncoding::shadow>(dest, pitch, source, source_width, x, y, width, height,
        [table](auto, bool, auto& out, int) { out = table[out]; });
}

void graph_decode_foliage_rle(std::uint16_t* dest, const std::uint8_t* source, int width, int height, bool shadow) {
    const auto store = [shadow](auto color, bool remap, auto& out, int) {
        out = shadow ? 0x100U : color ? static_cast<std::uint16_t>(color | (remap ? 0x200 : 0)) : 0U;
    };
    if (shadow) sprite_runs<SpriteEncoding::shadow>(dest, width, source, width, 0, 0, width, height, store);
    else sprite_runs<SpriteEncoding::pixels>(dest, width, source, width, 0, 0, width, height, store);
}

void graph_bmplgtsprite(std::uint8_t* dest, int pitch, const std::uint8_t* source, int source_width,
                                int x, int y, int width, int height, const std::uint8_t* colors) {
    sprite_runs<SpriteEncoding::light>(dest, pitch, source, source_width, x, y, width, height,
        [colors](auto light, bool, auto& out, int) { out = colors[(light << 8) | out]; });
}

void blitshift(std::uint8_t* screen, const std::uint8_t* map, std::uint8_t* scratch,
                       int x, int y, int side) {
    blitshift_pitched(screen, map, scratch, x, y, side, 640);
}

void blitshift_pitched(std::uint8_t* screen, const std::uint8_t* map, std::uint8_t* scratch,
                              int x, int y, int side, int pitch) {
    auto* dest = screen + y * pitch + x;
    // The native snapshot copies only whole DWORDs, and the draw emits pairs.
    const auto copied = side & ~3;
    for (int row = 0; row < side; ++row) {
        std::memcpy(scratch + row * copied, dest + row * (pitch - side + copied), copied);
    }
    const auto drawn = side & ~1;
    for (int row = 0; row < side; ++row) {
        for (int col = 0; col < drawn; ++col, map += 4) dest[col] = shift_pixel(map, scratch);
        dest += pitch - side + drawn;
    }
}

void blitshiftclip(std::uint8_t* screen, const std::uint8_t* map, std::uint8_t* scratch,
                           int x, int y, int side, int left, int top, int right, int bottom) {
    blitshiftclip_pitched(screen, map, scratch, x, y, side, left, top, right, bottom, 640);
}

void blitshiftclip_pitched(std::uint8_t* screen, const std::uint8_t* map, std::uint8_t* scratch,
                                  int x, int y, int side, int left, int top, int right, int bottom, int pitch) {
    const auto clip_x = std::max(x, left);
    const auto clip_y = std::max(y, top);
    const auto width = std::min(x + side, right) - clip_x;
    const auto height = std::min(y + side, bottom) - clip_y;
    if (width <= 0 || height <= 0) return;
    const auto start = (clip_y - y) * side + clip_x - x;
    auto* dest = screen + clip_y * pitch + clip_x;
    for (int row = 0; row < height; ++row) {
        std::memcpy(scratch + start + row * side, dest + row * pitch, width);
    }
    map += start * 4;
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) dest[col] = shift_pixel(map + col * 4, scratch);
        dest += pitch;
        map += side * 4;
    }
}

void graph_circleoctant0(std::uint8_t* row, int pitch, const std::uint8_t* steps,
                                int x, int top, int right, int y, int left, int, int,
                                int bottom, int color) {
    circle_octant<1, -1, true, true>(row, pitch, steps, x, y, right, top, left, bottom, color);
}

void graph_circleoctant1(std::uint8_t* row, int pitch, const std::uint8_t* steps,
                                int x, int y, int stop_x, int stop_y, int left, int top, int, int, int color) {
    circle_octant<1, 1, true, true>(row, pitch, steps, x, y, stop_x, stop_y, left, top, color);
}

void graph_circleoctant2(std::uint8_t* row, int pitch, const std::uint8_t* steps,
                                int stop_x, int stop_y, int x, int y, int, int, int right, int bottom, int color) {
    circle_octant<-1, -1, true, false>(row, pitch, steps, x, y, stop_x, stop_y, right, bottom, color);
}

void graph_circleoctant3(std::uint8_t* row, int pitch, const std::uint8_t* steps,
                                int stop_x, int y, int x, int stop_y, int, int top, int right, int, int color) {
    circle_octant<-1, 1, true, false>(row, pitch, steps, x, y, stop_x, stop_y, right, top, color);
}

void graph_circleoctant4(std::uint8_t* row, int pitch, const std::uint8_t* steps,
                                int stop_x, int y, int x, int stop_y, int, int top, int right, int, int color) {
    circle_octant<-1, 1, false, true>(row, pitch, steps, x, y, stop_x, stop_y, right, top, color);
}

void graph_circleoctant5(std::uint8_t* row, int pitch, const std::uint8_t* steps,
                                int stop_x, int stop_y, int x, int y, int, int, int right, int bottom, int color) {
    circle_octant<-1, -1, false, false>(row, pitch, steps, x, y, stop_x, stop_y, right, bottom, color);
}

void graph_circleoctant6(std::uint8_t* row, int pitch, const std::uint8_t* steps,
                                int x, int y, int stop_x, int stop_y, int left, int top, int, int, int color) {
    circle_octant<1, 1, false, true>(row, pitch, steps, x, y, stop_x, stop_y, left, top, color);
}

void graph_circleoctant7(std::uint8_t* row, int pitch, const std::uint8_t* steps,
                                int x, int stop_y, int stop_x, int y, int left, int, int, int bottom, int color) {
    circle_octant<1, -1, false, false>(row, pitch, steps, x, y, stop_x, stop_y, left, bottom, color);
}

void VORTEX_apply(std::uint8_t* dest, const std::uint8_t* source, std::uint32_t u,
                          std::uint32_t v, std::uint32_t du, std::uint32_t dv,
                          int top, int bottom, int left, int right) {
    VORTEX_apply_pitched(dest, source, u, v, du, dv, top, bottom, left, right, 640);
}

void VORTEX_apply_pitched(std::uint8_t* dest, const std::uint8_t* source, std::uint32_t u,
                                 std::uint32_t v, std::uint32_t du, std::uint32_t dv,
                                 int top, int bottom, int left, int right, int pitch) {
    u += du * static_cast<unsigned>(left);
    v += dv * static_cast<unsigned>(left);
    for (int y = top; y < bottom; ++y, dest += pitch, u -= dv, v += du) {
        auto sample_u = u;
        auto sample_v = v;
        for (int x = left; x < right; ++x, sample_u += du, sample_v += dv) {
            const auto column = sample_u >> 16;
            const auto row = sample_v >> 16;
            if (column < 256 && row < 256) {
                dest[x] = effect_palette()[dest[x] | (source[row * 256 + column] << 8)];
            }
        }
    }
}

} // namespace dk
