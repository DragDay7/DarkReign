#include "audio/codemsg.h"
#include "audio/gamemsg.h"
#include "core/mlstring.h"
#include "io/packman.h"
#include "audio/sound.h"
#include "tactics_setup.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace {

using namespace dk;

template<class T>
T& cell(std::uintptr_t address) { return *reinterpret_cast<T*>(va_to_addr(address)); }

void require(bool condition, const char* detail) {
    if (!condition) throw std::runtime_error(detail);
}

std::size_t count_messages() {
    std::size_t count = 0;
    for (GAME_MSG* msg = cell<StoredData<GAME_MSG>>(0x005E1BE8U); msg; msg = msg->next)
        require(++count <= 116, "message list has excess records or a cycle");
    return count;
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-game-message-probe <gamedata>\n", stderr);
        return 2;
    }
    portmaster::EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init() != 0, "initialize PackMan");
    auto& classes = cell<std::int32_t[2]>(0x0074D6A0U);
    require(PackMan_RegisterClass("sounds", &classes[0]) && PackMan_RegisterClass("soundsEx", &classes[1]),
            "register the two stock sound classes");
    require(PackMan_AddPackFile("dark\\sndfx", "sounds.ftg", &classes[0]) &&
            PackMan_AddPackFile("dark\\sndfx", "soundsex.ftg", &classes[1]), "load the stock sound packs");
    require(Sound_Init(0, 0) != 0, "initialize sound definitions without opening playback");
    Sound_SetPackClass(&classes[0], &classes[1]);
    Sound_SetMaxCache(1024 * 1024);
    MLString_Init();
    require(MLString_Open("$GAME\\local\\MLSTRING.CFG", 0, 1) != nullptr, "load base localization");

    auto& local = cell<char[0x104]>(0x0074DEF0U);
    auto& scenario_root = cell<char[0x104]>(0x0074E1FCU);
    std::strcpy(local, "$GAME\\local");
    std::strcpy(scenario_root, "$GAME\\scenario");
    portmaster::set_scenario_directory(0);
    portmaster::set_scenario_name("M01F");
    auto& expansion = cell<int>(0x0074D704U);
    expansion = 0;
    require(GameMsg_Init() != 0, "initialize stock message service");
    CodeMsg_Init();
    GameMsg_LoadDefinitionFiles();
    CodeMsg_SetMessages();
    auto& slots = cell<StoredData<GAME_MSG>[99]>(0x007182D0U);
    require(count_messages() == 105, "base stock message count");
    require(slots[0].get() == GameMsg_SymToData("MSG_WATERLAUNCH") && !slots[97] && !slots[98],
            "original code slots and absent Expansion messages");
    auto* base = GameMsg_SymToData("MSG_SEISMICDETECT");
    require(base && base->queue_sounds && base->sounds && base->sounds->effect.asset &&
            base->sounds->effect.volume == 80 && base->blip && base->blip->color == (10 << 10 | 31) &&
            base->blip->life == 150 && base->blip->speed == 200 && base->blip->repeats == 2,
            "stock effect reference and circle definition");
    const auto base_word = engine.memory().encode(base);
    std::strcpy(local, "$GAME\\no-probe-messages");
    bool missing = false;
    try {
        GameMsg_LoadDefinitionFiles();
    } catch (const std::runtime_error& error) {
        missing = std::string_view(error.what()).starts_with("Missing game message definitions:");
    }
    require(missing && GameMsg_SymToData("MSG_SEISMICDETECT") == base && slots[0] && count_messages() == 105,
            "missing required definition fails and preserves the old registry");

    std::strcpy(local, "$GAME\\empty-probe-messages");
    bool empty = false;
    try {
        GameMsg_LoadDefinitionFiles();
    } catch (const std::runtime_error& error) {
        empty = std::string_view(error.what()).starts_with("Empty game message definitions:");
    }
    require(empty && GameMsg_SymToData("MSG_SEISMICDETECT") == base && slots[0] && count_messages() == 105,
            "comment-only required definition fails and preserves the old registry");

    std::strcpy(local, "$GAME\\local");
    require(MLString_Open("$GAME\\local\\MlstrnEx.cfg", 0, 0) != nullptr, "load Expansion localization");
    expansion = 1;
    portmaster::set_scenario_name("SH1");
    GameMsg_LoadDefinitionFiles();
    require(!slots[0], "replacement clears prior code registrations");
    CodeMsg_SetMessages();
    require(count_messages() == 116 && std::all_of(std::begin(slots), std::end(slots), [](const auto& ref) {
        return static_cast<bool>(ref);
    }), "Expansion and scenario definitions, with all 99 stock code registrations");
    const auto* flag = GameMsg_SymToData("MSG_FLAGMAP");
    const auto* scenario = GameMsg_SymToData("MSG_GOD");
    require(flag && slots[98].get() == flag && flag->blip && flag->blip->color == (31 << 10 | 20 << 5) &&
            flag->blip->repeats == 1 && scenario &&
            std::string_view(scenario->text) == "To Ensure Peace, You Must Prepare For War.",
            "correct Expansion circle defaults and stock SH1 localized message");
    try {
        engine.memory().resolve(base_word, sizeof(GAME_MSG));
        throw std::runtime_error("old message allocation still live");
    } catch (const std::out_of_range&) {
    }

    GameMsg_Close();
    require(!slots[98] && count_messages() == 0 && !cell<StoredData<BlipForm>>(0x005DB274U),
            "teardown clears message, blip, and code references");
    MLString_Shutdown();
    Sound_Close();
    PackMan_Done();
    std::puts("PASS stock native game messages: 105 Original, 116 Expansion/SH1, checked records and 99 code slots");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native game messages: %s\n", error.what());
    return 1;
}
