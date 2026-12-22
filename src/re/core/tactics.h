#pragma once

#include <cstdint>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

struct TACTICS_TIMER;
struct TACTICS_ADDRESS_NODE;
using TacticsTextLoader = int (*)(const char*, int);
using TacticsProgress = void (*)(const char*);

void Tactics_SetScenarioDir(int index);
void Progress_Open(int steps, int x, int y, const char* name);
void Progress_Close();
void Progress_Update(const char* message);
void Game_SyncAcquire();
int Tactics_GetCDState();
int Tactics_CDOk();
void Tactics_EnforceCD();
void Tactics_AddToString(char* dest, const char* source);
void Tactics_GetCDMessage();
int Tactics_CheckExpansionCredentials(HWND window);
int Tactics_IsSkipping();
void Tactics_EnableSkipping(unsigned enabled);
void Tactics_ClearPackClasses();
void Tactics_LoadAddonMLDefs();
void Tactics_LoadPackConfigFiles();
void Tactics_ParseCommandLine();
void Tactics_InitBaseSystem();
void Tactics_CloseBaseSystem();
void Tactics_SetGameType();
void Tactics_SelectCampaignRules(bool expansion);
bool Tactics_ExpansionInstalled();
bool Tactics_ExpansionEditionSelected();
void Tactics_SelectEdition(bool expansion);
bool Tactics_NetworkExpansionRules();
void Tactics_InitCommonGameSystems();
void Tactics_CloseCommonGameSystems();
void Tactics_InitGameSpecifics();
void Tactics_CloseGameSpecifics();
void Tactics_RefreshBeforeMenu();
void Tactics_MainGameLoop();
LRESULT CALLBACK Tactics_WndProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
int Tactics_ProcessWinMessages();
bool Tactics_WindowCloseRequested() noexcept;
int Tactics_GetCmd(const char* command, const char* key, int* number, char* value, unsigned capacity);
int WINAPI Tactics_WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show);
void Tactics_ScreenUpdate();
int Tactics_Main(int argc, char** argv);
void Tactics_DoTextFile(const char* filename, int apply_patches, TacticsTextLoader load);
void Tactics_SetScenarioName(const char* scenario);
void Tactics_SetTerrainName(const char* terrain);
void Tactics_SetupScenario(TacticsProgress update);
void Tactics_PostScenarioLoadProcessing();
void Tactics_InitAIControl();
void Tactics_CloseTeamData();
void Tactics_CheckWinCond();
void Tactics_GamePlay();
void Tactics_UpdateGameMsg();
void Tactics_UpdateDisplay();
void Tactics_Act();
std::uint8_t Tactics_IsTime(TACTICS_TIMER* timing, int level);
void Tactics_TimingReset(std::uint8_t reset_network);
void Tactics_ChangeMiniMapStatus(int team, int delta);
void Tactics_ProcessSurrender();
inline constexpr int default_game_speed = 30;
void Tactics_SetGameSpeed(int speed);
TACTICS_ADDRESS_NODE* Tactics_NewAddressNode();
void Tactics_RemoveAddressBookEntry(TACTICS_ADDRESS_NODE* entry, TACTICS_ADDRESS_NODE** head);
void Tactics_DeleteAddressBookEntry(TACTICS_ADDRESS_NODE** head, const char* name, const char* address);
void Tactics_AddAddressBookEntry(TACTICS_ADDRESS_NODE** head, const char* name, const char* address);
void Tactics_FreeAddressBook(TACTICS_ADDRESS_NODE** head);
void Tactics_NetGameStarting();
void Tactics_NetGameEnding();
void Tactics_CheckForDuplicates();

} // namespace dk
