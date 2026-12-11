#include "tactics_setup.h"

#include "audio/codemsg.h"
#include "audio/gamemsg.h"
#include "io/tfgen.h"

#include <stdexcept>

namespace dk {
void Tactics_LoadScenarioMessageDefinitions() {
    if (GameMsg_HasDefinitions()) throw std::logic_error("Close existing game-message definitions before loading");
    if (!GameMsg_Init()) throw std::runtime_error("Cannot reserve the stock game-message voice");
    try {
        GameMsg_LoadDefinitionFiles();
        CodeMsg_SetMessages();
    } catch (...) {
        GameMsg_Close();
        throw;
    }
}

void Tactics_SetupScenarioDefinitions(void (*progress)(const char*)) {
    Tactics_LoadScenarioMessageDefinitions();
    try {
        Tactics_LoadScenarioEffectDefinitions(progress);
        Tactics_LoadScenarioAnimationDefinitions(progress);
        Tactics_LoadScenarioDamageDefinitions(progress);
        Tactics_LoadScenarioWeaponDefinitions(progress);
        Tactics_LoadScenarioUnitDefinitions(progress);
        Tactics_LoadScenarioOverlayDefinitions(progress);
        Tactics_LoadScenarioBuildingDefinitions(progress);
        if (progress) progress(reinterpret_cast<const char*>(va_to_addr(0x005C67CCU)));
        Tactics_DoTextFile(reinterpret_cast<const char*>(va_to_addr(0x0074D79AU)), 0, &Textfile_LoadGeneral);
    } catch (...) {
        Tactics_CloseScenarioDefinitions();
        throw;
    }
}
} // namespace dk
