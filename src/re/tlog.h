#pragma once

#include <cstdint>
#include <cstdio>

namespace dk {

using TlogFile = std::FILE;

TlogFile* FOPEN(const char* filename, const char* mode);
int OPEN(const char* filename, int flags, ...);
void tlog(std::uint32_t mask, const char* format, ...);
std::uint32_t tlog_type_on(std::uint32_t mask);
int tlog_mono_on();
void tlog_resettime();
int tlog_initialised();
#ifdef _WIN32
void tlog_append_crash_summary(const char*);
#endif
void tlog_init(const char* directory);
void tlog_done();
void DiagnosticMonoClear();
void DiagnosticMonoDisplay(int slot, const char* label, ...);
void DiagnosticMonoPrint(int column, int row, const char* text);

} // namespace dk
