#pragma once

#include "platform/dk_platform.h"

#ifdef _WIN32
struct _iobuf;
#endif

namespace dk {

struct CFILE {
    // Opaque legacy CRT stream; do not pass it to the executable's own CRT.
    _iobuf* stream;
    const char* filename;
    void* buffer;
    void* buffer_cursor;
    std::uint32_t buffer_size;
    std::int32_t text_mode;
};


std::int32_t Cfile_flush(CFILE* file);
CFILE* Cfile_Construct();
void Cfile_Destruct(CFILE* file);
std::int32_t Cfile_Open(CFILE* file, const char* filename);
std::int32_t Cfile_Close(CFILE* file);
std::int32_t Cfile_Create(CFILE* file, const char* filename, std::int32_t text_mode);
std::uint32_t Cfile_Put(CFILE* file, const void* buffer, std::int32_t size);
std::uint32_t Cfile_Putc(CFILE* file, std::uint8_t value);
std::uint32_t Cfile_Putw(CFILE* file, std::uint16_t value);
std::uint32_t Cfile_Puti(CFILE* file, std::uint32_t value);
std::int32_t Cfile_PutCR(CFILE* file);
std::int32_t Cfile_Puts(CFILE* file, const char* format, ...);
std::uint32_t Cfile_Get(CFILE* file, void* buffer, std::int32_t size);
std::uint8_t Cfile_Getc(CFILE* file);
std::uint16_t Cfile_Getw(CFILE* file);
std::uint32_t Cfile_Geti(CFILE* file);
std::int32_t Cfile_Seek(CFILE* file, std::int32_t offset);
std::uint32_t Cfile_PutBlock(CFILE* file, const void* buffer, std::int32_t size);
std::int32_t Cfile_GetBlock(CFILE* file, void* buffer, std::int32_t capacity);

} // namespace dk
