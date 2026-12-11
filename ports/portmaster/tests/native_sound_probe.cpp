#include "audio_backend.h"
#include "io/packman.h"
#include "audio/sound.h"

#include <SDL.h>

#include <cstdio>
#include <stdexcept>

namespace {
void expect(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("usage: native-sound-probe <gamedata>\n", stderr);
        return 2;
    }
    try {
        dk::portmaster::EnginePlatform engine(argv[1]);
        auto& audio = dk::portmaster::EnginePlatform::current();
        dk::install_pack_io(audio);
        dk::install_packman_io(audio);
        dk::seed_packman_probe_paths();
        dk::PackMan_Init();
        // Tactics owns these class IDs inside the original image.
        auto* classes = reinterpret_cast<std::int32_t*>(dk::va_to_addr(0x0074D6A0U));
        expect(dk::PackMan_RegisterClass("sounds", &classes[0]) &&
               dk::PackMan_RegisterClass("soundsEx", &classes[1]), "Sound pack class initialization");
        expect(dk::PackMan_AddPackFile("dark\\sndfx", "sounds.ftg", &classes[0]) &&
               dk::PackMan_AddPackFile("dark\\sndfx", "soundsex.ftg", &classes[1]), "Stock sound packs");
        dk::portmaster::audio::set_asset_root(argv[1]);
        expect(dk::Sound_Init(1, 1) != 0 && dk::Sound_DigitalOn() && dk::Sound_RedbookOn(),
               dk::portmaster::audio::last_error());
        dk::Sound_SetPackClass(&classes[0], &classes[1]);
        dk::RESERVED_VOICE speech{};
        expect(dk::Sound_GetReserved(&speech) && speech.index == 7, "Native reserved voice policy");
        dk::SOUND_EFFECT click{}, expansion{}, missing{};
        dk::Sound_InitEffect(&click, "gxclkoc0.wav", 100);
        dk::Sound_InitEffect(&expansion, "crazylaf.wav", 80);
        dk::Sound_InitEffect(&missing, "missing-probe-sample.wav", 80);
        expect(!dk::Sound_QueueReserved(&speech, &missing) && speech.queued == 0,
               "A permanently unavailable sample must not block queued speech");
        expect(dk::Sound_QueueReserved(&speech, &expansion) && speech.queued == 1, "Native speech queue append");
        expect(dk::Sound_Effect(&click, 1) && dk::Sound_UpdateReserved(&speech) && speech.queued == 0,
               "Native effect and queued speech dispatch");
        expect(dk::portmaster::audio::voice_playing(speech.index), "Reserved speech channel is not playing");
        expect(dk::Sound_PlayCD(2) != 0 && dk::portmaster::audio::music_playing(), "Native numbered Ogg track");
        dk::Sound_SetDigitalVolume(0);
        expect(dk::Sound_GetDigitalVolume() == 0 && dk::portmaster::audio::music_playing(),
               "Effects mute damaged independent music");
        dk::Sound_ReleaseReserved(&speech);
        dk::Sound_Close();
        dk::PackMan_Done();
        std::puts("Native Sound voice, cache, speech queue and Ogg music: PASS");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
