#pragma once

#include <cstdint>

struct _EXCEPTION_POINTERS;

namespace dk {

using DebugMain = int (*)(int argc, char** argv);
void Debug_Init();
void Debug_ExceptionHandler(DebugMain main, int argc, char** argv);
#ifdef _WIN32
void Debug_InstallUnhandledCrashLogger(void (*append_summary)(const char*));
#endif

void* Debug_ReleaseRealloc(void* address, std::uint32_t size);
void* Debug_ReleaseMalloc(std::uint32_t size);
void* Debug_ReleaseCalloc(std::uint32_t count, std::uint32_t size);
char* Debug_ReleaseStrdup(const char* text);
void Debug_ReleaseFree(void** address);
int MemoryAccessExceptionFilter(_EXCEPTION_POINTERS* exception);
std::uint32_t Debug_MemoryAllocated();
const char* Debug_FunctionNameGet(std::uintptr_t address);
void Debug_CallStackDump();
void Debug_ModuleDumpCurrentUsage();
void Debug_Done();
int Debug_HeapCheck();
void Debug_Assert(int line, const char* file, const char* expression);

} // namespace dk
