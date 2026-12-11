#include "core/debug.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#endif

#include "platform/dk_platform.h"
#include "core/error.h"
#include "core/tlog.h"

#ifdef _WIN32
#include <Windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <io.h>
#endif
#include <malloc.h>
#ifdef _WIN32
#include <mmsystem.h>
#endif

namespace dk {


namespace {

struct FunctionName {
    FunctionName* next;
    std::uintptr_t address;
    char* name;
};

using ExitAction = DebugExitAction;
using AllocationStats = DebugAllocationStats;
using AllocationSymbol = DebugAllocationSymbol;
using AllocationModule = DebugAllocationModule;


auto& allocation_modules() noexcept { return debug_allocation_modules; }
std::uint32_t guarded_bytes_storage{};
inline auto& guarded_bytes() noexcept { return guarded_bytes_storage; }
int symbols_ready_storage{};
inline auto& symbols_ready() noexcept { return symbols_ready_storage; }
#ifdef _WIN32
bool dbghelp_initialized_storage{};
inline auto& dbghelp_initialized() noexcept { return dbghelp_initialized_storage; }
#endif
FunctionName* function_names_storage{};
inline auto& function_names() noexcept { return function_names_storage; }
auto& exit_actions() noexcept { return debug_exit_actions; }
inline const char*& allocation_log_file() noexcept { return ::dk::g_trace_file; }
inline int& allocation_log_line() noexcept { return ::dk::g_trace_line; }
auto& allocation_mode() noexcept { return debug_allocation_mode; }


void allocation_log_at(const char* file, int line) {
    allocation_log_file() = file;
    allocation_log_line() = line;
}

// 00426D10: in-order symbol traversal, then the owning module.
template<class Dump>
void dump_symbols(const AllocationSymbol* symbol, Dump dump) {
    for (; symbol; symbol = symbol->right) {
        dump_symbols(symbol->left, dump);
        dump(symbol->name, *symbol->stats);
    }
}

template<class Dump>
void dump_allocation_modules(Dump dump) {
    for (auto* module = allocation_modules(); module; module = module->next) {
        dump_symbols(module->symbols, dump);
        dump(module->name, *module->stats);
    }
}

[[noreturn]] void allocation_failed() {
    Error_ReportAt(__FILE__, __LINE__, 3, "Memory allocation error");
}

#ifdef _WIN32
inline auto& working_path() noexcept { return ::dk::tactics_save_state.working_directory; }
inline auto& log_started_ms() noexcept { return ::dk::g_log_started_ms; }

bool exception_log_path(char (&path)[MAX_PATH]) {
    const auto length = std::strlen(working_path());
    const bool needs_separator = length && working_path()[length - 1] != '\\' && working_path()[length - 1] != '/';
    const int written = std::snprintf(path, sizeof(path), "%s%sexception.log", working_path(), needs_separator ? "\\" : "");
    return written >= 0 && written < MAX_PATH;
}

void insert_map_symbol(const char* name, std::uintptr_t address) {
    using Undecorate = DWORD (WINAPI*)(const char*, char*, DWORD, DWORD);
    const auto undecorate = &::UnDecorateSymbolName;
    char decoded[2000]{};
    if (*name == '?' && undecorate && undecorate(name, decoded, sizeof(decoded) - 1, 0)) name = decoded;
    auto* entry = static_cast<FunctionName*>(Debug_ReleaseMalloc(sizeof(FunctionName)));
    entry->address = address;
    entry->name = Debug_ReleaseStrdup(name);
    auto** link = &function_names();
    while (*link && (*link)->address > address) link = &(*link)->next;
    entry->next = *link;
    *link = entry;
}

void load_map_symbols(const char* path) {
    function_names() = nullptr;
    std::FILE* file{};
    if (fopen_s(&file, path, "rt") != 0) return;

    char line[2000]{};
    char heading[8]{};
    while (std::fgets(line, sizeof(line), file)) {
        if (sscanf_s(line, "%7s", heading, static_cast<unsigned>(sizeof(heading))) == 1 &&
            std::strcmp(heading, "Address") == 0) break;
    }
    // The native parser consumes the separator line before public symbols.
    std::fgets(line, sizeof(line), file);
    while (std::fgets(line, sizeof(line), file)) {
        if (line[0] != ' ' || line[1] != '0' || line[5] != ':') continue;
        unsigned segment{}, offset{};
        unsigned long long address{};
        char symbol[2000]{};
        if (sscanf_s(line, "%x:%x %1999s %llx", &segment, &offset, symbol,
                     static_cast<unsigned>(sizeof(symbol)), &address) == 4 && address <= UINTPTR_MAX)
            insert_map_symbol(symbol, static_cast<std::uintptr_t>(address));
    }
    std::fclose(file);
    symbols_ready() = 1;
}

void ensure_dbghelp_symbols() {
    if (dbghelp_initialized()) return;
    char search_path[MAX_PATH * 2]{};
    char exe_path[MAX_PATH]{};
    const auto len = GetModuleFileNameA(nullptr, exe_path, sizeof(exe_path));
    if (len > 0 && len < sizeof(exe_path)) {
        if (auto* slash = std::strrchr(exe_path, '\\')) *slash = '\0';
        std::snprintf(search_path, sizeof(search_path), "%s;.", exe_path);
    }
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    dbghelp_initialized() = SymInitialize(GetCurrentProcess(), search_path[0] ? search_path : nullptr, TRUE) != FALSE;
}

const char* exception_code_name(DWORD code) noexcept {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "EXCEPTION_ACCESS_VIOLATION";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
    case EXCEPTION_BREAKPOINT: return "EXCEPTION_BREAKPOINT";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "EXCEPTION_DATATYPE_MISALIGNMENT";
    case EXCEPTION_FLT_DENORMAL_OPERAND: return "EXCEPTION_FLT_DENORMAL_OPERAND";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
    case EXCEPTION_FLT_INVALID_OPERATION: return "EXCEPTION_FLT_INVALID_OPERATION";
    case EXCEPTION_FLT_OVERFLOW: return "EXCEPTION_FLT_OVERFLOW";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "EXCEPTION_ILLEGAL_INSTRUCTION";
    case EXCEPTION_IN_PAGE_ERROR: return "EXCEPTION_IN_PAGE_ERROR";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "EXCEPTION_INT_DIVIDE_BY_ZERO";
    case EXCEPTION_INT_OVERFLOW: return "EXCEPTION_INT_OVERFLOW";
    case EXCEPTION_PRIV_INSTRUCTION: return "EXCEPTION_PRIV_INSTRUCTION";
    case EXCEPTION_STACK_OVERFLOW: return "EXCEPTION_STACK_OVERFLOW";
    default: return "UNKNOWN_EXCEPTION";
    }
}

const char* access_mode_name(ULONG_PTR mode) noexcept {
    switch (mode) {
    case 0: return "READ";
    case 1: return "WRITE";
    case 8: return "EXECUTE";
    default: return "UNKNOWN";
    }
}

const char* base_filename(const char* path) noexcept {
    if (!path) return "";
    const char* slash = std::strrchr(path, '\\');
    const char* fwd = std::strrchr(path, '/');
    const char* sep = (slash && fwd) ? (slash > fwd ? slash : fwd) : (slash ? slash : fwd);
    return sep ? sep + 1 : path;
}

void format_stack_frame(std::uintptr_t address, char* out, std::size_t out_size) {
    ensure_dbghelp_symbols();

    char module_buf[MAX_PATH]{};
    const char* module_name = "<unknown>";
    std::uintptr_t rva = address;
    HMODULE mod{};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(address), &mod) && mod) {
        if (GetModuleFileNameA(mod, module_buf, sizeof(module_buf)) > 0) {
            module_name = base_filename(module_buf);
        }
        rva = address - reinterpret_cast<std::uintptr_t>(mod);
    }

    char sym_storage[sizeof(SYMBOL_INFO) + MAX_SYM_NAME]{};
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(sym_storage);
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = MAX_SYM_NAME;
    DWORD64 displacement = 0;

    const bool has_sym = dbghelp_initialized() &&
                         SymFromAddr(GetCurrentProcess(), static_cast<DWORD64>(address), &displacement, sym) != FALSE;

    IMAGEHLP_LINE64 line_info{};
    line_info.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
    DWORD line_disp = 0;
    const bool has_line = dbghelp_initialized() &&
                          SymGetLineFromAddr64(GetCurrentProcess(), static_cast<DWORD64>(address), &line_disp, &line_info) != FALSE;

    if (has_sym && has_line) {
        std::snprintf(out, out_size, "%s+0x%llX  %s+0x%llX  [%s:%lu]",
                      module_name, static_cast<unsigned long long>(rva),
                      sym->Name, static_cast<unsigned long long>(displacement),
                      base_filename(line_info.FileName), static_cast<unsigned long>(line_info.LineNumber));
    } else if (has_sym) {
        std::snprintf(out, out_size, "%s+0x%llX  %s+0x%llX",
                      module_name, static_cast<unsigned long long>(rva),
                      sym->Name, static_cast<unsigned long long>(displacement));
    } else {
        const char* map_name = Debug_FunctionNameGet(address);
        if (map_name && std::strcmp(map_name, "(unknown)") != 0) {
            std::snprintf(out, out_size, "%s+0x%llX  %s",
                          module_name, static_cast<unsigned long long>(rva), map_name);
        } else {
            std::snprintf(out, out_size, "%s+0x%llX",
                          module_name, static_cast<unsigned long long>(rva));
        }
    }
}

void write_exception_stack(std::FILE* log, CONTEXT cpu) {
    ensure_dbghelp_symbols();
    STACKFRAME64 frame{};
#if defined(_M_X64)
    constexpr DWORD machine = IMAGE_FILE_MACHINE_AMD64;
    frame.AddrPC.Offset = cpu.Rip;
    frame.AddrFrame.Offset = cpu.Rbp;
    frame.AddrStack.Offset = cpu.Rsp;
#elif defined(_M_ARM64)
    constexpr DWORD machine = IMAGE_FILE_MACHINE_ARM64;
    frame.AddrPC.Offset = cpu.Pc;
    frame.AddrFrame.Offset = cpu.Fp;
    frame.AddrStack.Offset = cpu.Sp;
#else
    constexpr DWORD machine = IMAGE_FILE_MACHINE_I386;
    frame.AddrPC.Offset = cpu.Eip;
    frame.AddrFrame.Offset = cpu.Ebp;
    frame.AddrStack.Offset = cpu.Esp;
#endif
    frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
    std::fprintf(log, "\nCall Stack:\n");
    for (unsigned depth = 0; depth < 64; ++depth) {
        if (!StackWalk64(machine, GetCurrentProcess(), GetCurrentThread(), &frame, &cpu, nullptr,
                         SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
        if (!frame.AddrPC.Offset) break;
        const auto address = static_cast<std::uintptr_t>(frame.AddrPC.Offset);
        char desc[512]{};
        format_stack_frame(address, desc, sizeof(desc));
        std::fprintf(log, "  #%02u  0x%016llX  %s\n", depth, static_cast<unsigned long long>(address), desc);
    }
}

bool standalone_crash_logger = false;
volatile LONG reporting_crash = 0;
void (*append_crash_summary)(const char*) = nullptr;

void crash_write(HANDLE file, const char* text) {
    DWORD written{};
    WriteFile(file, text, static_cast<DWORD>(std::strlen(text)), &written, nullptr);
}

void write_crash_frames(HANDLE file, const EXCEPTION_POINTERS& exception) {
    char desc[512]{}, line[640]{};
    format_stack_frame(reinterpret_cast<std::uintptr_t>(exception.ExceptionRecord->ExceptionAddress),
        desc, sizeof(desc));
    std::snprintf(line, sizeof(line), "Fault symbol: %s\r\nCall stack:\r\n", desc);
    crash_write(file, line);

    CONTEXT cpu = *exception.ContextRecord;
    STACKFRAME64 frame{};
#if defined(_M_X64)
    constexpr DWORD machine = IMAGE_FILE_MACHINE_AMD64;
    frame.AddrPC.Offset = cpu.Rip;
    frame.AddrFrame.Offset = cpu.Rbp;
    frame.AddrStack.Offset = cpu.Rsp;
#elif defined(_M_ARM64)
    constexpr DWORD machine = IMAGE_FILE_MACHINE_ARM64;
    frame.AddrPC.Offset = cpu.Pc;
    frame.AddrFrame.Offset = cpu.Fp;
    frame.AddrStack.Offset = cpu.Sp;
#else
    constexpr DWORD machine = IMAGE_FILE_MACHINE_I386;
    frame.AddrPC.Offset = cpu.Eip;
    frame.AddrFrame.Offset = cpu.Ebp;
    frame.AddrStack.Offset = cpu.Esp;
#endif
    frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
    unsigned depth = 0;
    for (; depth < 32; ++depth) {
        const auto address = static_cast<std::uintptr_t>(frame.AddrPC.Offset);
        const auto stack = frame.AddrStack.Offset;
        if (!address) break;
        format_stack_frame(address, desc, sizeof(desc));
        std::snprintf(line, sizeof(line), "  #%02u %p %s\r\n", depth,
            reinterpret_cast<void*>(address), desc);
        crash_write(file, line);
        if (!StackWalk64(machine, GetCurrentProcess(), GetCurrentThread(), &frame, &cpu, nullptr,
                SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
            (frame.AddrPC.Offset == address && frame.AddrStack.Offset == stack)) break;
    }
    if (depth != 0) return;

    crash_write(file, "Reporter stack (exception context could not be unwound):\r\n");
    void* frames[16]{};
    const auto count = CaptureStackBackTrace(1, static_cast<DWORD>(std::size(frames)), frames, nullptr);
    for (unsigned i = 0; i < count; ++i) {
        format_stack_frame(reinterpret_cast<std::uintptr_t>(frames[i]), desc, sizeof(desc));
        std::snprintf(line, sizeof(line), "  #%02u %p %s\r\n", i, frames[i], desc);
        crash_write(file, line);
    }
}

LONG WINAPI unhandled_crash(EXCEPTION_POINTERS* exception) {
    if (!exception || !exception->ExceptionRecord ||
        InterlockedCompareExchange(&reporting_crash, 1, 0) != 0) return EXCEPTION_EXECUTE_HANDLER;

    const auto& fault = *exception->ExceptionRecord;
    const auto address = reinterpret_cast<std::uintptr_t>(fault.ExceptionAddress);
    MEMORY_BASIC_INFORMATION memory{};
    char module[MAX_PATH]{};
    auto rva = address;
    if (VirtualQuery(fault.ExceptionAddress, &memory, sizeof(memory)) && memory.Type == MEM_IMAGE) {
        GetModuleFileNameA(static_cast<HMODULE>(memory.AllocationBase), module, sizeof(module));
        module[std::size(module) - 1] = '\0';
        rva -= reinterpret_cast<std::uintptr_t>(memory.AllocationBase);
    }
    char summary[512]{};
    std::snprintf(summary, sizeof(summary), "Unhandled exception %s (0x%08lX) at %p (%s+0x%llX)\r\n",
        exception_code_name(fault.ExceptionCode), fault.ExceptionCode, fault.ExceptionAddress,
        *module ? base_filename(module) : "<unknown>", static_cast<unsigned long long>(rva));

    const auto file = CreateFileW(L"crash.log", FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        crash_write(file, summary);
        FlushFileBuffers(file);
    }
    if (append_crash_summary) append_crash_summary(summary);
    if (file != INVALID_HANDLE_VALUE) {
        // The raw report is already durable if symbol loading or unwinding fails.
        __try {
            if (exception->ContextRecord) write_crash_frames(file, *exception);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            crash_write(file, "Symbolization failed; see exception location above.\r\n");
        }
        FlushFileBuffers(file);
        CloseHandle(file);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

LONG exception_policy(EXCEPTION_POINTERS* exception) {
    const auto& fault = *exception->ExceptionRecord;
    if (fault.ExceptionCode == 0xE0000002U) return EXCEPTION_CONTINUE_EXECUTION;
    if (standalone_crash_logger) return EXCEPTION_CONTINUE_SEARCH;

    char path[MAX_PATH]{};
    if (exception_log_path(path)) {
        std::FILE* log{};
        if (fopen_s(&log, path, "wt") == 0) {
            const auto& cpu = *exception->ContextRecord;
            char exe_path[MAX_PATH]{};
            GetModuleFileNameA(nullptr, exe_path, sizeof(exe_path));
            const auto fault_addr = reinterpret_cast<std::uintptr_t>(fault.ExceptionAddress);
            char fault_desc[512]{};
            format_stack_frame(fault_addr, fault_desc, sizeof(fault_desc));

            std::fprintf(log,
                "TACTICS ENGINE : Crash Report\n"
                "==============================\n"
                "Exception : %s (0x%08lX)\n"
                "Location  : 0x%016llX  %s\n",
                exception_code_name(fault.ExceptionCode),
                static_cast<unsigned long>(fault.ExceptionCode),
                static_cast<unsigned long long>(fault_addr),
                fault_desc);
            if ((fault.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || fault.ExceptionCode == EXCEPTION_IN_PAGE_ERROR) &&
                fault.NumberParameters >= 2) {
                std::fprintf(log, "Access    : %s at address 0x%016llX\n",
                             access_mode_name(fault.ExceptionInformation[0]),
                             static_cast<unsigned long long>(fault.ExceptionInformation[1]));
            }
            std::fprintf(log,
                "Elapsed   : %lu ms\n"
                "Executable: %s\n"
                "WorkDir   : %s\n"
                "CmdLine   : %s\n"
                "State     : video_state=%d  scenario=%s\n",
                static_cast<unsigned long>(timeGetTime() - log_started_ms()),
                exe_path[0] ? exe_path : "(unknown)",
                working_path()[0] ? working_path() : "(unknown)",
                GetCommandLineA() ? GetCommandLineA() : "",
                ::dk::g_video_state,
                ::dk::scenario_paths.name[0] ? ::dk::scenario_paths.name : "(none)");
#if defined(_M_X64)
            std::fprintf(log,
                "\nRegisters (x64):\n"
                "  RIP=%016llX  RSP=%016llX  RBP=%016llX  EFL=%08lX\n"
                "  RAX=%016llX  RBX=%016llX  RCX=%016llX  RDX=%016llX\n"
                "  RSI=%016llX  RDI=%016llX  R8 =%016llX  R9 =%016llX\n"
                "  R10=%016llX  R11=%016llX  R12=%016llX  R13=%016llX\n"
                "  R14=%016llX  R15=%016llX\n",
                static_cast<unsigned long long>(cpu.Rip), static_cast<unsigned long long>(cpu.Rsp),
                static_cast<unsigned long long>(cpu.Rbp), static_cast<unsigned long>(cpu.EFlags),
                static_cast<unsigned long long>(cpu.Rax), static_cast<unsigned long long>(cpu.Rbx),
                static_cast<unsigned long long>(cpu.Rcx), static_cast<unsigned long long>(cpu.Rdx),
                static_cast<unsigned long long>(cpu.Rsi), static_cast<unsigned long long>(cpu.Rdi),
                static_cast<unsigned long long>(cpu.R8),  static_cast<unsigned long long>(cpu.R9),
                static_cast<unsigned long long>(cpu.R10), static_cast<unsigned long long>(cpu.R11),
                static_cast<unsigned long long>(cpu.R12), static_cast<unsigned long long>(cpu.R13),
                static_cast<unsigned long long>(cpu.R14), static_cast<unsigned long long>(cpu.R15));
#endif
            write_exception_stack(log, cpu);
            if (std::fclose(log) == 0) Error_RegStr("Log file written : [exception.log]");
        }
    }
    Error_ReportAt(__FILE__, 0x163, 4, "Exception");
}
#endif

} // namespace

#ifdef _WIN32
void Debug_InstallUnhandledCrashLogger(void (*append_summary)(const char*)) {
    ULONG reserve = 64 * 1024;
    SetThreadStackGuarantee(&reserve);
    append_crash_summary = append_summary;
    standalone_crash_logger = true;
    SetUnhandledExceptionFilter(unhandled_crash);
}
#endif

void Debug_Init() {
#ifdef _WIN32
    char executable[1024]{};
    const auto length = GetModuleFileNameA(nullptr, executable, sizeof(executable));
    char log[MAX_PATH]{};
    if (exception_log_path(log)) _unlink(log);
    if (length < 3 || length >= sizeof(executable)) return;
    std::memcpy(executable + length - 3, "MAP", 3);
    load_map_symbols(executable);
#endif
}

void Debug_ExceptionHandler(DebugMain main, int argc, char** argv) {
#ifdef _WIN32
    __try {
        main(argc, argv);
    } __except (exception_policy(GetExceptionInformation())) {
        // The filter either resumes the special exception or terminates.
    }
#else
    main(argc, argv);
#endif
}

void* Debug_ReleaseRealloc(void* address, std::uint32_t size) {
    auto* result = std::realloc(address, size);
    if (!result) allocation_failed();
    return result;
}

void* Debug_ReleaseMalloc(std::uint32_t size) {
    auto* result = std::malloc(size);
    if (!result) allocation_failed();
    return result;
}

void* Debug_ReleaseCalloc(std::uint32_t count, std::uint32_t size) {
    auto* result = std::calloc(count, size);
    if (!result) allocation_failed();
    return result;
}

char* Debug_ReleaseStrdup(const char* value) {
    auto* result = _strdup(value);
    if (!result) allocation_failed();
    return result;
}

void Debug_ReleaseFree(void** address) {
    std::free(*address);
    *address = nullptr;
}

int MemoryAccessExceptionFilter(_EXCEPTION_POINTERS* exception) {
#ifdef _WIN32
    const auto code = exception->ExceptionRecord->ExceptionCode;
    return code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_STACK_OVERFLOW;
#else
    (void)exception;
    return 0;
#endif
}

std::uint32_t Debug_MemoryAllocated() {
    return guarded_bytes();
}

const char* Debug_FunctionNameGet(std::uintptr_t address) {
    const auto* unknown = "(unknown)";
    if (symbols_ready()) {
        for (auto* entry = function_names(); entry; entry = entry->next)
            if (entry->address <= address) return entry->name;
    }
    return unknown;
}

void Debug_CallStackDump() {
#ifdef _WIN32
    void* frames[32]{};
    const auto count = CaptureStackBackTrace(1, 32, frames, nullptr);
    for (unsigned i = 0; i < count; ++i) {
        const auto address = reinterpret_cast<std::uintptr_t>(frames[i]);
        char desc[512]{};
        format_stack_frame(address, desc, sizeof(desc));
        allocation_log_file() = nullptr;
        allocation_log_line() = 0;
        tlog(1, "#%02u 0x%016llX  %s", i, static_cast<unsigned long long>(address), desc);
    }
#endif
}

void Debug_ModuleDumpCurrentUsage() {
    if (allocation_mode() < 2) return;
    allocation_log_at(original_data::str_005D0294, 0x4A5);
    tlog(4, original_data::str_005D02D4, original_data::str_005D02B8);
    allocation_log_at(original_data::str_005D02D8, 0x4A6);
    tlog(4, original_data::str_005D02FC);
    dump_allocation_modules([](const char* name, const AllocationStats& stats) {
        if (!stats.current_count) return;
        allocation_log_at(original_data::str_005D0260, 0x49A);
        tlog(4, original_data::str_005D0284, name, std::bit_cast<int>(stats.current_count),
             static_cast<int>((stats.current_bytes + 0x200U) >> 10U));
    });
}

void Debug_Done() {
    for (auto* action = exit_actions(); action;) {
        auto* next = action->next;
        action->callback();
        void* allocation = action;
        Debug_ReleaseFree(&allocation);
        action = next;
    }
    exit_actions() = nullptr;
    if (allocation_mode() >= 2) {
        allocation_log_at(original_data::str_005D01BC, 0x47C);
        tlog(4, original_data::str_005D020C, original_data::str_005D01E0);
        allocation_log_at(original_data::str_005D0210, 0x47D);
        tlog(4, original_data::str_005D0234);
        dump_allocation_modules([](const char* name, const AllocationStats& stats) {
            allocation_log_at(original_data::str_005D0180, 0x472);
            tlog(4, original_data::str_005D01A4, name, std::bit_cast<int>(stats.peak_count),
                 static_cast<int>((stats.peak_bytes + 0x200U) >> 10U), std::bit_cast<int>(stats.total_count),
                 static_cast<int>((stats.total_bytes + 0x200U) >> 10U));
        });
    }
#ifdef _WIN32
    if (dbghelp_initialized()) {
        SymCleanup(GetCurrentProcess());
        dbghelp_initialized() = false;
    }
#endif
    symbols_ready() = 0;
    for (auto* entry = function_names(); entry;) {
        auto* next = entry->next;
        void* name = entry->name;
        void* allocation = entry;
        Debug_ReleaseFree(&name);
        Debug_ReleaseFree(&allocation);
        entry = next;
    }
    function_names() = nullptr;
}

int Debug_HeapCheck() {
#ifdef _WIN32
    const auto status = _heapchk();
    return status == _HEAPOK || status == _HEAPEMPTY;
#else
    return 1; // POSIX exposes no CRT heap walk for this diagnostic.
#endif
}

void Debug_Assert(int line, const char* file, const char* expression) {
    Error_ReportAt(file, line, 4, "ASSERT (%s)", expression);
}

} // namespace dk
