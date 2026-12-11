#include "audio/gamemsg.h"
#include "audio_backend.h"
#include "core/mlstring.h"
#include "io/packman.h"
#include "audio/sound.h"
#include "io/textfile.h"
#include "io/tfparse.h"
#include "core/timer.h"

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

bool refuses(const auto& action, std::string_view service) {
    try { action(); }
    catch (const std::logic_error& error) { return std::string_view(error.what()).find(service) != std::string_view::npos; }
    return false;
}
}

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform platform(argv[1]);
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    require(PackMan_Init(), "PackMan initialization failed");
    auto* pack = platform.memory().get(portmaster::LegacyRef<int>{0x0074D6A0U});
    require(PackMan_RegisterClass("sounds", pack) && PackMan_AddPackFile("dark\\sndfx", "sounds.ftg", pack),
            "Stock sound pack unavailable");
    portmaster::audio::set_asset_root(argv[1]);
    require(Sound_Init(1, 0) && Sound_DigitalOn(), portmaster::audio::last_error());
    Sound_SetPackClass(pack, pack);
    Sound_SetMaxCache(1024 * 1024);
    MLString_Init();
    require(MLString_Open("$GAME\\local\\MLSTRING.CFG", 0, 1), "Stock localization unavailable");
    {
        const std::unique_ptr<TextfileParser, decltype(&Textfile_Close)> parser(
            Textfile_Open("$GAME\\local\\GAMEMSG.TXT", 0), Textfile_Close);
        require(parser && GameMsg_ParseCommandFile(parser.get()), "Stock message rules unavailable");
    }
    platform.bind(0x004639C0U, &GameMsg_TriggerStdXY);
    const auto trigger = orig_fn<int (*)(GAME_MSG*, int, int)>(0x004639C0U);
    auto* speech = GameMsg_SymToData("MSG_PRIMSEL");
    auto* queued = GameMsg_SymToData("MSG_SEISMICDETECT");
    auto* limit = GameMsg_SymToData("MSG_ALLYATTACK");
    auto* quiet = GameMsg_SymToData("MSG_ATTACKED");
    auto* hud = GameMsg_SymToData("MSG_NEEDUNIT");
    auto* positional = GameMsg_SymToData("MSG_SFXPOWERDOWN");
    auto* effect = GameMsg_SymToData("MSG_SFXNEGINDICATOR");
    auto* empty = GameMsg_SymToData("MSG_SFXBUTTONCLICK");
    require(speech && speech->text[0] && !speech->force_string && queued && queued->queue_sounds && queued->blip &&
            limit && limit->type == 1 && quiet && quiet->type == 2 && hud && hud->text[0] &&
            positional && positional->sounds && positional->sound_type == 2 &&
            effect && effect->sounds && effect->sound_type == 1 && empty && !empty->sounds,
            "Stock message properties changed");
    require(!trigger(nullptr, 5, 7) &&
            refuses([&] { trigger(speech, 5, 7); }, "reserved voice") && !speech->last_trigger,
            "Null or missing voice handling changed state");
    require(GameMsg_Init(), "Cannot reserve the stock message voice");
    auto& voice = *platform.memory().get(portmaster::LegacyRef<RESERVED_VOICE>{0x006356D0U});
    require(refuses([&] { GameMsg_PreflightTriggerStdXY(hud, 5, 7); }, "Display_GameMessage") &&
            refuses([&] { trigger(hud, 5, 7); }, "Display_GameMessage") && !hud->last_trigger &&
            refuses([&] { trigger(queued, 5, 7); }, "Blip_NewInstance") && !queued->last_trigger && !voice.queued &&
            refuses([&] { trigger(positional, 0, 0); }, "IGI_PlayEffectAtLocation") && !positional->last_trigger,
            "Unsupported output mutated cooldown or queued audio");
    require(!trigger(positional, -1, 7) && !trigger(positional, 5, -1) && !trigger(empty, 5, 7),
            "Missing coordinates or empty output incorrectly triggered");
    GameMsg_SetForceString(speech, 1);
    require(refuses([&] { trigger(speech, 5, 7); }, "Display_GameMessage") &&
            !speech->last_trigger && !portmaster::audio::voice_playing(voice.index),
            "Forced HUD text did not preflight ahead of stock speech");
    GameMsg_SetForceString(speech, 0);
    const auto now = Timer_get_ms();
    limit->last_trigger = quiet->last_trigger = now - 100U;
    require(!trigger(limit, 5, 7) && limit->last_trigger == now - 100U &&
            !trigger(quiet, 5, 7) && quiet->last_trigger - now < 1000U,
            "Stock limit and quiet cooldowns did not differ on suppression");
    require(trigger(speech, 5, 7) && portmaster::audio::voice_playing(voice.index) && !voice.queued,
            "Conditional text was not suppressed or direct stock speech did not play");
    require(trigger(queued, 0, 7) && voice.queued == 1 &&
            voice.head.get() != queued->sounds.get() && voice.head->effect.id == queued->sounds->effect.id,
            "Coordinate-zero blip or reserved speech queue ownership changed");
    require(trigger(effect, 5, 7), "Stock normal sound effect did not trigger");
    bool playing_effect = false;
    for (int i = 0; i < portmaster::audio::voice_count; ++i)
        if (i != voice.index && portmaster::audio::voice_playing(i)) playing_effect = true;
    require(playing_effect, "Stock normal effect did not reach a non-reserved voice");
    GameMsg_Close();
    require(!voice.head && !voice.tail && voice.index == -1, "Message close retained its copied speech nodes");
    MLString_Shutdown();
    Sound_Close();
    PackMan_Done();
    std::puts("PASS stock game-message cooldowns, audio ownership, coordinates and unsupported-output preflight");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
