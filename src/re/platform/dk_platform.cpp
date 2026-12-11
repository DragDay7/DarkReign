#include "platform/dk_platform.h"

#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>

std::uint32_t dk_ticks_ms() noexcept { return timeGetTime(); }
void dk_sleep_ms(std::uint32_t milliseconds) noexcept { Sleep(milliseconds); }
#endif

namespace dk {

void* dk_malloc(std::size_t size) noexcept { return std::malloc(size); }
void* dk_calloc(std::size_t count, std::size_t size) noexcept { return std::calloc(count, size); }
void* dk_realloc(void* ptr, std::size_t size) noexcept { return std::realloc(ptr, size); }
void dk_free(void** ptr) noexcept {
    std::free(*ptr);
    *ptr = nullptr;
}
char* dk_strdup(const char* s) noexcept { return _strdup(s); }

} // namespace dk
