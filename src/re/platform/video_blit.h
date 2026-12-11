#pragma once

#include "platform/dk_platform.h"

namespace dk {

void video_remap_1(std::uint8_t* dest, const std::uint8_t* source, int rows, int columns,
                           int source_pitch, int dest_pitch, const std::uint32_t* table);
void video_remap_2(std::uint8_t* dest, const std::uint8_t* source, int rows, int columns,
                           int source_pitch, int dest_pitch, const std::uint32_t* table);
void video_remap_3(std::uint8_t* dest, const std::uint8_t* source, int rows, int columns,
                           int source_pitch, int dest_pitch, const std::uint32_t* table);
void video_remap_4(std::uint8_t* dest, const std::uint8_t* source, int rows, int columns,
                           int source_pitch, int dest_pitch, const std::uint32_t* table);

} // namespace dk
