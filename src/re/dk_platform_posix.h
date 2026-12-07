#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <string.h>
#include <strings.h>
#include <vector>

#define WINAPI
#define CALLBACK

struct tagRECT { std::int32_t left, top, right, bottom; };
using RECT = tagRECT;
struct tagPOINT { std::int32_t x, y; };
using POINT = tagPOINT;
struct tagPALETTEENTRY { std::uint8_t peRed, peGreen, peBlue, peFlags; };
using PALETTEENTRY = tagPALETTEENTRY;
struct HWND__;
struct HINSTANCE__;
using HWND = HWND__*;
using HINSTANCE = HINSTANCE__*;
using DWORD = std::uint32_t;
using UINT = unsigned int;
using BOOL = int;
using HANDLE = void*;
using HRESULT = std::int32_t;
using WPARAM = std::uintptr_t;
using LPARAM = std::intptr_t;
using LRESULT = std::intptr_t;
using LPDWORD = DWORD*;
using LPSTR = char*;
using LPCSTR = const char*;
inline constexpr int MAX_PATH = 260;
inline constexpr BOOL FALSE = 0, TRUE = 1;
inline constexpr HRESULT S_OK = 0;
inline constexpr HRESULT E_FAIL = static_cast<HRESULT>(0x80004005U);
inline constexpr HRESULT E_INVALIDARG = static_cast<HRESULT>(0x80070057U);
inline constexpr HRESULT E_OUTOFMEMORY = static_cast<HRESULT>(0x8007000EU);
inline constexpr UINT MB_OK = 0;
inline constexpr UINT MB_ICONERROR = 0x10;
inline constexpr UINT MB_ICONINFORMATION = 0x40;

using _iobuf = std::FILE;

inline int _stricmp(const char* lhs, const char* rhs) { return strcasecmp(lhs, rhs); }
inline int _strnicmp(const char* lhs, const char* rhs, std::size_t count) {
    return strncasecmp(lhs, rhs, count);
}
inline char* _strdup(const char* value) { return strdup(value); }

std::uint32_t dk_ticks_ms() noexcept;
void dk_sleep_ms(std::uint32_t milliseconds) noexcept;
inline DWORD timeGetTime() noexcept { return dk_ticks_ms(); }
inline void Sleep(DWORD milliseconds) noexcept { dk_sleep_ms(milliseconds); }
[[noreturn]] void dk_integer_divide_fault() noexcept;
std::vector<std::string> dk_find_files(const char* dir, const char* pattern);

struct _finddata_t {
    unsigned attrib{};
    char name[MAX_PATH]{};
};
inline constexpr unsigned _A_SUBDIR = 0x10;
std::intptr_t _findfirst(const char* pattern, _finddata_t* data);
int _findnext(std::intptr_t handle, _finddata_t* data);
int _findclose(std::intptr_t handle);
int _access(const char* path, int mode);
int _unlink(const char* path);
int _mkdir(const char* path);
int _rmdir(const char* path);
int _read(int fd, void* data, unsigned size);
int _write(int fd, const void* data, unsigned size);
int _close(int fd);
int _fileno(std::FILE* file);
int _dup(int fd);
std::FILE* _fdopen(int fd, const char* mode);
int* _errno() noexcept;
char* _strlwr(char* value);
char* _strupr(char* value);
int _strlwr_s(char* value, std::size_t capacity);
int _isctype(int value, int mask);
char* _itoa(int value, char* output, int base);
char* strtok_s(char* text, const char* delimiters, char** state);
int strcpy_s(char* dest, std::size_t size, const char* source);
template<std::size_t Size>
int strcpy_s(char (&dest)[Size], const char* source) { return strcpy_s(dest, Size, source); }

using __time32_t = std::int32_t;
__time32_t _time32(__time32_t* output);
__time32_t _mktime32(std::tm* value);
std::tm* _localtime32(const __time32_t* value);
const char* _ctime32(const __time32_t* value);
int fopen_s(std::FILE** file, const char* path, const char* mode);
void OutputDebugStringA(const char* message);
DWORD GetEnvironmentVariableA(const char* name, char* output, DWORD size);
DWORD GetLastError() noexcept;
inline int lstrcmpiA(const char* lhs, const char* rhs) { return _stricmp(lhs, rhs); }
int MessageBoxA(HWND window, const char* message, const char* title, UINT flags);
inline constexpr DWORD FILE_ATTRIBUTE_DIRECTORY = 0x10;
inline constexpr DWORD FILE_ATTRIBUTE_NORMAL = 0x80;
inline constexpr DWORD INVALID_FILE_ATTRIBUTES = 0xffffffffU;
DWORD GetFileAttributesA(const char* path);
struct LARGE_INTEGER { DWORD LowPart; };
BOOL QueryPerformanceCounter(LARGE_INTEGER* result);
BOOL QueryPerformanceFrequency(LARGE_INTEGER* result);
inline constexpr DWORD WAIT_OBJECT_0 = 0;
inline constexpr DWORD WAIT_TIMEOUT = 258;
inline constexpr DWORD INFINITE = 0xffffffffU;
HANDLE dk_create_auto_reset_event();
void dk_close_event(HANDLE event);
DWORD WaitForSingleObject(HANDLE event, DWORD milliseconds);
BOOL SetEvent(HANDLE event);
HANDLE dk_create_thread(DWORD (*start)(void*), void* argument);
void dk_join_thread(HANDLE thread);

DWORD GetPrivateProfileStringA(const char* section, const char* key, const char* fallback,
                               char* output, DWORD size, const char* filename);
UINT GetPrivateProfileIntA(const char* section, const char* key, int fallback, const char* filename);
BOOL WritePrivateProfileStringA(const char* section, const char* key, const char* value,
                                const char* filename);

namespace dk::posix {

void ConfigureRoots(const char* gamedata_dir, const char* conf_dir, const char* save_dir);
std::string ResolveAssetPath(const char* rel_path, bool for_write);
std::FILE* OpenAsset(const char* path, const char* mode);
bool SeedUserConfig();
bool InstallCrashHandler() noexcept;

} // namespace dk::posix
