#include "net/net_zlib.h"


#define Z_PREFIX
#include "third_party/zlib-1.0.4/zlib.h"

namespace dk {

int zlib_compress(std::uint8_t* destination, std::uint32_t* destination_size,
                          const std::uint8_t* source, std::uint32_t source_size) {
    z_uLong size = *destination_size;
    const int result = ::z_compress(destination, &size, source, source_size);
    *destination_size = static_cast<std::uint32_t>(size);
    return result;
}

int zlib_uncompress(std::uint8_t* destination, std::uint32_t* destination_size,
                            const std::uint8_t* source, std::uint32_t source_size) {
    z_uLong size = *destination_size;
    const int result = ::z_uncompress(destination, &size, source, source_size);
    *destination_size = static_cast<std::uint32_t>(size);
    return result;
}

} // namespace dk
