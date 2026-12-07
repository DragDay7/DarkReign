#pragma once

#include <cstdint>

#include <cstddef>

namespace dk::portmaster {
class EnginePlatform;
void make_game_path(char* output, std::size_t capacity, const char* root, const char* part1,
                    const char* part2, const char* part3, const char* suffix);
void seed_tactics_paths();
void set_scenario_directory(int index);
void set_scenario_name(const char* scenario);
void set_game_speed(int value);
void verify_installed_editions();
void install_scenario_asset_bindings(EnginePlatform&);
} // namespace dk::portmaster

namespace dk {
bool Tactics_ExpansionInstalled();
bool Tactics_ExpansionEditionSelected();
void Tactics_SelectEdition(bool expansion);
void Tactics_SelectCampaignRules(bool expansion);
void Tactics_ApplyScenarioEdition(bool expansion);
// Prepare a fresh world after selecting its human player. Side -1 uses the SCN.
void Tactics_PrepareScenarioTeams(int human, int side);
int Tactics_CDOk();
void Tactics_SetScenarioDir(int index);
void Tactics_SetScenarioName(const char* scenario);
void Tactics_SetGameSpeed(int value);
void Tactics_SetTerrainName(const char* name);
void Tactics_LoadPackConfigFiles();
using TacticsTextLoader = int (*)(const char*, int);
void Tactics_DoTextFile(const char* name, int apply_patches, TacticsTextLoader load);
void Tactics_LoadScenarioEffectDefinitions(void (*progress)(const char*));
void Tactics_LoadScenarioAnimationDefinitions(void (*progress)(const char*));
void Tactics_PostScenarioLoadProcessing();
void Tactics_TimingReset(std::uint8_t reset_network);
void Tactics_LoadScenarioDamageDefinitions(void (*progress)(const char*));
void Tactics_LoadScenarioWeaponDefinitions(void (*progress)(const char*));
void Tactics_CloseScenarioUnitDefinitions();
void Tactics_LoadScenarioUnitDefinitions(void (*progress)(const char*));
void Tactics_LoadScenarioOverlayDefinitions(void (*progress)(const char*));
void Tactics_CloseScenarioBuildingDefinitions();
void Tactics_LoadScenarioBuildingDefinitions(void (*progress)(const char*));
void Tactics_SetupScenarioDefinitions(void (*progress)(const char*));
void Tactics_CloseScenarioDefinitions();
void Tactics_LoadScenarioMessageDefinitions();
} // namespace dk
