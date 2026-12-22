#pragma once

#include "platform/dk_platform.h"

namespace dk {

void SyncStr_Init();
void SyncStr_Add(const char* first, ...);
int SyncStr_Mark();
void SyncStr_UnMark(int team);
void SyncStr_ForgetTeam(int team);
void SyncStr_Dump(void* stream);
std::uint32_t SyncStr_CRC();
char* SyncStr_Hex(int value);
char* SyncStr_Dec(int value);
void SyncStr_CallStackDump();

} // namespace dk
