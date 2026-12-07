#pragma once

#include <cstdint>

namespace dk {

std::uint32_t CRC32_buff(const void* buffer, std::uint32_t length);
std::uint32_t CRC32_buff_rev(const void* buffer, std::uint32_t length);
std::uint32_t CRC32_file(const char* filename);
std::uint32_t CRC32_buff_cont(std::uint32_t crc, const void* buffer, std::uint32_t length);
std::uint32_t CRC32_file_cont(std::uint32_t crc, const char* filename);
// Directory traversal depends on the original executable's GLL routines.
std::uint32_t CRC32_dir(const char* directory, const char* pattern);
std::uint32_t CRC32_dir_cont(std::uint32_t crc, const char* directory, const char* pattern);
void CRC32_free(void* data);
int CRC32_strcmp(const void* left, const void* right);

} // namespace dk
