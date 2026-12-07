#pragma once

#include <cstdint>

// strrnl and strrtrim use the complete prologues, nine bytes before the matched
// interior labels 004AB1C9 and 004AB299.

namespace dk {

int alphanumeric(unsigned char character);
void chrins(char* text, std::uint32_t capacity, std::uint32_t index, char character);
void chrrep(char* text, std::uint32_t capacity, std::uint32_t index, char character);
std::uint32_t nextword(const char* text, std::uint32_t index);
std::uint32_t prevword(const char* text, std::uint32_t index);
void strccpy(char* destination, const char* source, char stop, std::uint32_t count);
void strclr(char* text, std::uint32_t capacity);
void strconcat(std::int32_t capacity, char* destination, const char* first, ...);
void strcpycat(std::int32_t capacity, char* destination, const char* first, ...);
void strins(char* text, std::uint32_t capacity, std::uint32_t index, const char* insertion);
int str_is_blank(const char* text);
char* strlcpy(char* destination, const char* source, std::uint32_t count);
void strltrim(char* destination, const char* source);
char* strmcat(char* destination, const char* source, std::uint32_t capacity);
char* strmcpy(char* destination, const char* source, std::uint32_t capacity);
void strpad(char* text, std::uint32_t width, unsigned char side, char fill);
void strrem(char* text, std::uint32_t index, std::uint32_t count);
void strrep(char* text, std::uint32_t capacity, std::uint32_t index, const char* replacement);
char* strright(char* text, std::int32_t count, char* destination);
char* strrlb(char* text);
std::uint32_t strrnl(char* text);
void strrpad(char* destination, const char* source, std::int32_t width);
void strrtrim(char* destination, const char* source);
std::uint32_t strscan(const char* text, unsigned char character, std::uint32_t* occurrence);
void str_set_len(char* text, std::uint32_t length);
void strsqueeze(char* destination, const char* source);
void strtrim(char* destination, const char* source);

} // namespace dk
