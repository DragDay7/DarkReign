#pragma once

namespace dk {

void Error_CriticalShutdown();
int Error_RegStr(const char* format, ...);
[[noreturn]] void _error(int severity, const char* format, ...);
[[noreturn]] void Error_ReportAt(const char* file, int line, int severity, const char* format, ...);

} // namespace dk
