#pragma once

#include <cstddef>
#include <cstdint>

#ifdef _WIN32
struct _iobuf;
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

inline constexpr int ai_reserved_areas_save_tag = 0x91;
inline constexpr int ai_reservation_flags_save_tag = 0x9F;

struct CFILE;

const char* Save_Types(int type);
bool Save_ReadBlockList(CFILE* file);
void Save_DumpBlock(_iobuf* stream, const std::uint8_t* bytes, int length);
bool Save_WriteBlockList(CFILE* file);
void Save_Block_(int flags, void* address, int type, int length);
void Save_RegisterPointerArray(int flags, void* address, std::size_t capacity,
                               std::size_t used, unsigned target_tag);
void Save_RegisterString(char* text);
void Save_GetMain();
void Save_Reset();
void Save_LogCounts();
void Save_PreSave();
void Save_PostSave();
int Save_WriteMain(CFILE* file);
int Save_ReadMain(CFILE* file);
int Save_WriteHeader(CFILE* file, int shell_only);
int Save_ReadHeader(CFILE* file);
bool Save_WriteTacticsState(CFILE* file);
bool Save_ReadTacticsState(CFILE* file);
void Save_Init();
int Save_WriteGame(const char* filename, int shell_only);
// A header-only preflight returns 2 for a loadable gameplay save. Reading its
// body requires the matching mission and rules to have been initialized.
int Save_ReadGame(const char* filename, int read_body);
// Inspects either campaign without checking installed capability.
int Save_ReadShellInfo(const char* filename, void* output);
void Save_DebugOn(const char* filename);
int Save_IsGameType(const char* filename, int type);
int Save_IsGameTypeAnyCampaign(const char* filename, int type);
int Save_IsGameShellOnly(const char* filename);
int Save_IsGameExpansion(const char* filename);
std::uint32_t Save_SetReadGame(const char* filename);
// Read these getters only after successfully validating the selected save.
int Save_GameType();
bool Save_GameExpansion();
char* Save_ScenarioName();
int Save_LoadPending();
void Save_CancelLoad();
char* Save_GameName();

} // namespace dk
