#include "core/str.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cctype>
#include <cctype>
#include <cstring>
#include "core/tlog.h"

#include "platform/dk_platform.h"

#include <cstdarg>
#ifdef _WIN32
#include <intrin.h>
#endif

namespace dk {
namespace {

using Size = std::uint32_t;
using SignedSize = std::int32_t;

inline const char*& str_log_file() noexcept { return ::dk::g_trace_file; }
inline std::uint32_t& str_log_line() noexcept { return reinterpret_cast<std::uint32_t&>(::dk::g_trace_line); }

const char* native_string(const char* va) {
    return va;
}

Size length(const char* text) {
    Size size = 0;
    while (text[size] != '\0') {
        ++size;
    }
    return size;
}

constexpr bool is_ascii_alphanumeric(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool native_space(const char* text) {
    return std::isspace(static_cast<unsigned char>(*text)) != 0;
}

char* address_at(char* base, Size offset) {
    return reinterpret_cast<char*>(reinterpret_cast<std::uintptr_t>(base) + offset);
}

void copy_forward(char* destination, const char* source, Size size) {
    // Native inline copies use forward REP MOVSD, then REP MOVSB.
#ifdef _WIN32
    __movsd(reinterpret_cast<unsigned long*>(destination), reinterpret_cast<const unsigned long*>(source),
            size / 4U);
    const auto dword_bytes = size & ~3U;
    __movsb(reinterpret_cast<unsigned char*>(destination + dword_bytes),
            reinterpret_cast<const unsigned char*>(source + dword_bytes), size & 3U);
#else
    Size offset = 0;
    for (; size - offset >= 4; offset += 4) {
        std::uint32_t word;
        std::memcpy(&word, source + offset, sizeof(word));
        std::memcpy(destination + offset, &word, sizeof(word));
    }
    for (; offset < size; ++offset) destination[offset] = source[offset];
#endif
}

void copy_string(char* destination, const char* source) {
    copy_forward(destination, source, length(source) + 1U);
}

void fill(char* destination, char value, Size size) {
#ifdef _WIN32
    const auto byte = static_cast<unsigned char>(value);
    const auto dword = static_cast<unsigned long>(byte) * 0x01010101UL;
    __stosd(reinterpret_cast<unsigned long*>(destination), dword, size / 4U);
    __stosb(reinterpret_cast<unsigned char*>(destination + (size & ~3U)), byte, size & 3U);
#else
    std::memset(destination, static_cast<unsigned char>(value), size);
#endif
}

void move_bytes(char* destination, const char* source, Size size) {
    std::memmove(destination, source, size);
}

void concat_log(const char* file, std::uint32_t line, const char* message) {
    str_log_file() = native_string(file);
    str_log_line() = line;
    ::dk::tlog(1, native_string(message));
}

void concat_impl(SignedSize capacity, char* destination, const char* source, va_list args,
                 bool replace) {
    const auto limit = static_cast<Size>(capacity) - 1U;
    Size used;
    if (replace) {
        *destination = *native_string(original_data::str_005F8470);
        used = 0;
    } else {
        used = length(destination);
    }
    Size iterations = 0;
    // Native unconditionally processes the explicit first source, then reads
    // cdecl pointer slots only after a successful non-truncating append.
    do {
        const auto total = used + length(source);
        if (static_cast<SignedSize>(total) > static_cast<SignedSize>(limit)) {
            std::strncat(destination, source, limit - used);
            if (replace) {
                *address_at(destination, limit) = '\0';
            }
            source = nullptr;
        } else {
            const auto size = length(source) + 1U;
            copy_forward(destination + length(destination), source, size);
            used = length(destination);
            source = va_arg(args, const char*);
        }
        if (++iterations > 100U) {
            if (replace) {
                concat_log(original_data::str_005F8474, 0x1AEU, original_data::str_005F8494);
            } else {
                concat_log(original_data::str_005F8424, 0x175U, original_data::str_005F8444);
            }
        }
    } while (source);
}

void left_trim(char* destination, const char* source) {
    while (*source != '\0' && native_space(source)) {
        ++source;
    }
    if (*source != '\0') {
        copy_string(destination, source);
    } else {
        *destination = '\0';
    }
}

void right_trim(char* destination) {
    auto remaining = static_cast<SignedSize>(length(destination));
    // The original checks the pre-decrement index, so it classifies byte -1
    // once when it reaches the beginning without finding a nonspace.
    while (remaining >= 0) {
        --remaining;
        auto* byte = address_at(destination, static_cast<Size>(remaining));
        if (!native_space(byte)) {
            byte[1] = '\0';
            return;
        }
    }
    *destination = '\0';
}

} // namespace

int alphanumeric(unsigned char character) {
    return is_ascii_alphanumeric(character);
}

void chrins(char* text, Size capacity, Size index, char character) {
    const auto size = length(text);
    if (size - 1U < index) {
        index = size;
    }
    auto* insertion = address_at(text, index);
    move_bytes(insertion + 1, insertion, capacity - index - 1U);
    *insertion = character;
    *address_at(text, capacity - 1U) = '\0';
}

void chrrep(char* text, Size capacity, Size index, char character) {
    auto position = capacity - 2U;
    if (position >= index) {
        position = index;
    }
    const auto size = length(text);
    auto* replacement = address_at(text, position);
    *replacement = character;
    if (size == position) {
        replacement[1] = '\0';
    }
}

Size nextword(const char* text, Size index) {
    const auto last = length(text) - 1U;
    const auto bounded = index > last ? last : index;
    auto character = static_cast<unsigned char>(text[index]);
    while (!is_ascii_alphanumeric(character)) {
        if (character == '\0') {
            return bounded - 1U;
        }
        character = static_cast<unsigned char>(text[++index]);
    }
    do {
        character = static_cast<unsigned char>(text[index]);
        if (character == '\0') {
            return index - 1U;
        }
        if (!is_ascii_alphanumeric(character)) {
            return index;
        }
        ++index;
    } while (true);
}

Size prevword(const char* text, Size index) {
    const auto last = length(text) - 1U;
    const auto bounded = index < last ? index : last;
    for (;;) {
        const auto character = static_cast<unsigned char>(text[index]);
        if (index == 0) {
            index = bounded;
            if (!is_ascii_alphanumeric(character)) {
                return index;
            }
            break;
        }
        if (is_ascii_alphanumeric(character)) {
            break;
        }
        --index;
    }
    while (is_ascii_alphanumeric(static_cast<unsigned char>(text[index])) && index != 0) {
        --index;
    }
    return index;
}

void strccpy(char* destination, const char* source, char stop, Size count) {
    while (count != 0 && *source != '\0' && *destination != stop) {
        *destination++ = *source++;
        --count;
    }
}

void strclr(char* text, Size capacity) {
    fill(text, ' ', capacity - 1U);
    *address_at(text, capacity - 1U) = '\0';
}

void strconcat(SignedSize capacity, char* destination, const char* first, ...) {
    va_list args;
    va_start(args, first);
    concat_impl(capacity, destination, first, args, false);
    va_end(args);
}

void strcpycat(SignedSize capacity, char* destination, const char* first, ...) {
    va_list args;
    va_start(args, first);
    concat_impl(capacity, destination, first, args, true);
    va_end(args);
}

void strins(char* text, Size capacity, Size index, const char* insertion) {
    if (*insertion == '\0') {
        return;
    }
    const auto used = length(text);
    if (used <= index) {
        const auto size = length(insertion) + 1U;
        copy_forward(text + length(text), insertion, size);
        return;
    }
    auto count = length(insertion);
    if (used + count >= capacity) {
        count = capacity - used - 1U;
    }
    const auto move = &std::memmove;
    move(address_at(text, index + count), text + index, used - index + 1U);
    move(text + index, insertion, count);
}

int str_is_blank(const char* text) {
    while (*text != '\0') {
        if (!native_space(text)) {
            return 0;
        }
        ++text;
    }
    return 1;
}

char* strlcpy(char* destination, const char* source, Size count) {
    std::strncpy(destination, source, count);
    destination[count] = '\0';
    return destination;
}

void strltrim(char* destination, const char* source) {
    left_trim(destination, source);
}

char* strmcat(char* destination, const char* source, Size capacity) {
    const auto used = length(destination);
    if (used + length(source) >= capacity) {
        auto* end = destination + used;
        std::strncpy(end, source, capacity - used);
        *address_at(destination, capacity - 1U) = '\0';
        return end;
    }
    const auto size = length(source) + 1U;
    copy_forward(destination + length(destination), source, size);
    return destination;
}

char* strmcpy(char* destination, const char* source, Size capacity) {
    std::strncpy(destination, source, capacity);
    *address_at(destination, capacity - 1U) = '\0';
    return destination;
}

void strpad(char* text, Size width, unsigned char side, char value) {
    const auto used = length(text);
    if (used > width) {
        return;
    }
    if (std::toupper(side) == 'L') {
        move_bytes(text + (width - used), text, used + 1U);
        fill(text, value, width - used);
    } else {
        fill(text + used, value, width - used);
        text[width] = '\0';
    }
}

void strrem(char* text, Size index, Size count) {
    const auto used = length(text);
    if (used > index) {
        move_bytes(text + index, address_at(text, count + index), used - count - index + 1U);
    }
}

void strrep(char* text, Size capacity, Size index, const char* replacement) {
    const auto used = length(text);
    auto count = length(replacement);
    if (used + count >= capacity) {
        count = capacity - used - 1U;
    }
    auto* at = used <= index ? text : address_at(text, index - 1U);
    std::strncat(at, replacement, count);
}

char* strright(char* text, SignedSize count, char* destination) {
    const auto used = length(text);
    if (static_cast<SignedSize>(used) < count) {
        count = static_cast<SignedSize>(used);
    }
    auto* suffix = address_at(text, used - static_cast<Size>(count));
    if (destination) {
        copy_string(destination, suffix);
    }
    return suffix;
}

char* strrlb(char* text) {
    const auto* suffix = text;
    while (*suffix == ' ') {
        ++suffix;
    }
    return static_cast<char*>(std::memmove(text, suffix, length(suffix) + 1U));
}

Size strrnl(char* text) {
    auto used = length(text);
    Size removed = 0;
    if (*text != '\0') {
        Size index = 0;
        do {
            if (text[index] == '\n') {
                move_bytes(text + index, text + index + 1U, used - index);
                --used;
                ++removed;
            }
        } while (text[++index] != '\0');
    }
    return removed;
}

void strrpad(char* destination, const char* source, SignedSize width) {
    copy_string(destination, source);
    const auto used = length(destination);
    const auto remaining = static_cast<Size>(width) - used;
    if (static_cast<SignedSize>(remaining) > 0) {
        fill(destination + used, ' ', remaining);
        destination[used + remaining] = '\0';
    }
}

void strrtrim(char* destination, const char* source) {
    copy_string(destination, source);
    right_trim(destination);
}

Size strscan(const char* text, unsigned char character, Size* occurrence) {
    const auto size = length(text);
    Size matches = 0;
    Size result = 0;
    for (Size i = 0; i < size; ++i) {
        if (std::tolower(character) == static_cast<unsigned char>(text[i]) ||
            std::toupper(character) == static_cast<unsigned char>(text[i])) {
            if (++matches == *occurrence) {
                result = i;
                break;
            }
        }
    }
    *occurrence = matches;
    return result;
}

void str_set_len(char* text, Size requested) {
    text[requested] = '\0';
    const auto used = length(text);
    if (requested >= used) {
        if (std::toupper('R') == 'L') {
            move_bytes(text + (requested - used), text, used + 1U);
            fill(text, ' ', requested - used);
        } else {
            fill(text + used, ' ', requested - used);
            text[requested] = '\0';
        }
    }
}

void strsqueeze(char* destination, const char* source) {
    bool in_whitespace = false;
    while (*source != '\0') {
        if (native_space(source)) {
            if (!in_whitespace) {
                *destination++ = ' ';
                in_whitespace = true;
            }
        } else {
            *destination++ = *source;
            in_whitespace = false;
        }
        ++source;
    }
    *destination = '\0';
}

void strtrim(char* destination, const char* source) {
    left_trim(destination, source);
    // The native right-trim body recopies from the original source pointer.
    copy_string(destination, source);
    right_trim(destination);
}

} // namespace dk
