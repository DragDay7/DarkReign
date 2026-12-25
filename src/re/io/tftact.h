#pragma once

#include "platform/dk_platform.h"

#include <array>

namespace dk {

namespace sdl_video { struct DisplaySettings; }

struct CampaignProgress {
    static constexpr int first_mission = 204;
    static constexpr int base_final_mission = 216;
    static constexpr int expansion_final_mission = 210;
    static constexpr int base_win_mask = (1 << (base_final_mission - first_mission + 1)) - 1;
    static constexpr int expansion_mission_count = expansion_final_mission - first_mission + 1;

    int mission_unlocked = first_mission;
    // In shell order: base win bits, expansion count, base win bits, expansion count.
    std::array<std::uint16_t, 4> completion{};

    bool operator==(const CampaignProgress&) const = default;
};

std::int32_t Textfile_ParseINI(const char* filename);
CampaignProgress Textfile_LoadCampaignProgress();
bool Textfile_SaveCampaignProgress(const CampaignProgress& progress);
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
