#pragma once

#include <cstdint>

// The map-correlated 0043E9EE is two bytes before the aligned function entry.

#ifdef _WIN32
struct _iobuf;
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

std::int32_t convert_datetime_to_str(std::int32_t timestamp, char* output);
std::int32_t convert_date_month(char* output, const char* input);
void convert_long_to_binary_string(std::uint32_t value, char* output);
std::int32_t convert_str_to_datetime(const char* input, std::int32_t* timestamp);
char* create_fullname(const char* name, const char* base, const char* middle);
std::int32_t datestr(std::int32_t day, std::int32_t month, std::int32_t year,
                               char* output, std::int32_t include_weekday);
void error_log(const char* format, ...);
void util_fatal_error(const char* message, std::int32_t code);
char* fgets_rm_nl(char* output, std::int32_t size, _iobuf* stream);
std::int32_t file_exists(const char* path);
char* find_on_path(const char* name);
std::int32_t form_fullname(const char* name, const char* path, char* output,
                                     std::uint32_t capacity);
std::int32_t fputs_add_nl(const char* text, _iobuf* stream);
std::int32_t get_parm(std::int32_t argc, const char* const* argv, const char* name,
                                char* output, std::uint32_t capacity);
std::int32_t get_system_date_time(char* output);
std::int32_t get_system_time(char* output);
std::uint32_t getfilename(const char* path, char* output);
void getpath(const char* filename, char* output);
std::int32_t ini_file_get_entry_int(const char* filename, const char* section,
                                              const char* key, std::int32_t* output);
std::int32_t ini_file_get_entry_long(const char* filename, const char* section,
                                               const char* key, std::int32_t* output);
std::int32_t ini_file_get_entry_string(const char* filename, const char* section,
                                                 const char* key, char* output, std::uint32_t capacity);
std::int32_t ini_file_get_entry_ulong(const char* filename, const char* section,
                                                const char* key, std::uint32_t* output);
std::int32_t ini_file_get_section(_iobuf* stream, const char* section, std::int32_t* end);
void Utils_MakeFN(char* output, const char* root, const char* part1, const char* part2,
                             const char* part3, const char* suffix);
std::uint32_t noext(char* filename);
void pardir(char* path);
void shell_sort_ulong(std::uint32_t* values, std::int32_t count);
void time_str(char* output);
std::int32_t timestr(std::int32_t hour, std::int32_t minute, char* output,
                               std::int32_t oclock);
std::uint32_t wildcards(const char* text);
std::uint32_t Utils_GetPathFileName(char* output, const char* path);
char* Utils_StripOffFileNamePath(char* output, const char* path);
void Utils_ChangeExtension(char* path, const char* extension);
std::int32_t Utils_UnlinkBranch(const char* root);
std::int32_t Utils_CopyFile(const char* source, const char* destination);
std::int32_t Utils_CopyBranch(const char* source, const char* destination);
std::int32_t Utils_ChangeName(const char* path, const char* source, const char* destination,
                                        const char* suffix);

} // namespace dk
