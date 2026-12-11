#include "platform/video_blit.h"


#include <cstring>

namespace dk {
namespace {

template<int Bytes>
void remap(std::uint8_t* dest, const std::uint8_t* source, int rows, int columns,
           int source_pitch, int dest_pitch, const std::uint32_t* table) {
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < columns; ++x) {
            std::memcpy(dest + x * Bytes, &table[source[x]], Bytes);
        }
        source += source_pitch;
        dest += dest_pitch;
    }
}

} // namespace

void video_remap_1(std::uint8_t* dest, const std::uint8_t* source, int rows, int columns,
                           int source_pitch, int dest_pitch, const std::uint32_t* table) {
    remap<1>(dest, source, rows, columns, source_pitch, dest_pitch, table);
}

void video_remap_2(std::uint8_t* dest, const std::uint8_t* source, int rows, int columns,
                           int source_pitch, int dest_pitch, const std::uint32_t* table) {
    remap<2>(dest, source, rows, columns, source_pitch, dest_pitch, table);
}

void video_remap_3(std::uint8_t* dest, const std::uint8_t* source, int rows, int columns,
                           int source_pitch, int dest_pitch, const std::uint32_t* table) {
    remap<3>(dest, source, rows, columns, source_pitch, dest_pitch, table);
}

void video_remap_4(std::uint8_t* dest, const std::uint8_t* source, int rows, int columns,
                           int source_pitch, int dest_pitch, const std::uint32_t* table) {
    remap<4>(dest, source, rows, columns, source_pitch, dest_pitch, table);
}

} // namespace dk
