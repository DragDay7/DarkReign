#pragma once

#include "platform/dk_platform.h"

namespace dk {

namespace sdl_video { struct DisplaySettings; }

std::int32_t Textfile_ParseINI(const char* filename);
std::int32_t CFG_GetString(const char* section, const char* key, const char* fallback,
                                      char* output, std::uint32_t capacity);
std::int32_t CFG_GetInt(const char* section, const char* key, std::int32_t fallback,
                                   std::int32_t minimum, std::int32_t maximum);
void Tactics_InitialiseTINFO();
void CFG_ParseEngineSetup();
void CFG_ParseLoggingVerbosity();
void CFG_ParseMultiSerial();
void CFG_ParseMultiModem();
std::int32_t Textfile_SaveUserSettings();
bool Textfile_SaveGameplaySettings();
bool Textfile_SaveAudioSettings();
bool Textfile_LoadDisplaySettings(sdl_video::DisplaySettings& settings);
bool Textfile_SaveDisplaySettings(const sdl_video::DisplaySettings& settings);
std::int32_t Textfile_ModifyPlayerName(const char* name);
std::int32_t Textfile_ModifyActiveNetServer(const char* server);
std::int32_t Textfile_ClearActiveNetServerScan();
std::int32_t Textfile_SetActiveNetServerScan();
std::int32_t Textfile_ModifySerialSettings(const char* port, std::int32_t baud);
std::int32_t Textfile_ModifyModemSettings(const char* port, const char* initialization,
                                                    std::int32_t tone);
void Textfile_ReadPhoneBook();
void Textfile_ReadAddressBook();
void Textfile_WritePhoneBook();
void Textfile_WriteAddressBook();

} // namespace dk
