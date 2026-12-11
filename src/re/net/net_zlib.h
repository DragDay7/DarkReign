#pragma once

#include "platform/dk_platform.h"

namespace dk {

int zlib_compress(std::uint8_t* destination, std::uint32_t* destination_size,
                          const std::uint8_t* source, std::uint32_t source_size);
int zlib_uncompress(std::uint8_t* destination, std::uint32_t* destination_size,
                            const std::uint8_t* source, std::uint32_t source_size);

} // namespace dk
