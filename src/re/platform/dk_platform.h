#pragma once

#include <cstddef>
#include <cstdint>

#ifndef _WIN32
#include "platform/dk_platform_posix.h"
#else
std::uint32_t dk_ticks_ms() noexcept;
void dk_sleep_ms(std::uint32_t milliseconds) noexcept;
#endif

namespace dk {

void standalone_startup_stage(const char* stage);

#define DK_ASSERT_SIZE(Type, Expected) \
    static_assert(sizeof(Type) == (Expected), "Native sizeof mismatch for " #Type)
#define DK_ASSERT_OFFSET(Type, Member, Expected) \
    static_assert(offsetof(Type, Member) == (Expected), "Native offsetof mismatch for " #Type "::" #Member)

void* dk_malloc(std::size_t size) noexcept;
void* dk_calloc(std::size_t count, std::size_t size) noexcept;
void* dk_realloc(void* ptr, std::size_t size) noexcept;
void dk_free(void** ptr) noexcept;
char* dk_strdup(const char* s) noexcept;

} // namespace dk
