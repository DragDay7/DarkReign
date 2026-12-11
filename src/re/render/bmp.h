#pragma once

#include "platform/dk_platform.h"

namespace dk {

unsigned BMP_Read(const char* filename, std::uint8_t** pixels, std::uint8_t** palette,
                             int* width, int* height, int* depth);
unsigned BMP_Write(const char* filename, const std::uint8_t* pixels, const std::uint8_t* palette,
                              int width, int height, int depth);

} // namespace dk
