#include "audio_backend.h"
#include "io/packman.h"
#include "audio/sound.h"

#include <cstdio>
#include <filesystem>
#include <stdexcept>

namespace {
using namespace dk;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

auto asset_ref(const SOUND_EFFECT& effect) { return portmaster::load_word(&effect.asset); }

bool has_archive_descriptor(const std::filesystem::path& ending) {
    for (const auto& descriptor : std::filesystem::directory_iterator("/proc/self/fd")) {
        std::error_code error;
        const auto path = std::filesystem::read_symlink(descriptor.path(), error).generic_string();
        if (!error && path.ends_with(ending.generic_string())) return true;
    }
    return false;
}
}

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform engine(argv[1]);
    install_pack_io(engine);
    install_packman_io(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "PackMan initialization");
    struct ClosePacks { ~ClosePacks() { PackMan_Done(); } } close_packs;
    auto* classes = engine.memory().get(portmaster::LegacyRef<std::int32_t[2]>{0x0074D6A0U});
    auto* base = &(*classes)[0];
    auto* alternate = &(*classes)[1];
    require(PackMan_RegisterClass("sounds", base) && PackMan_RegisterClass("soundsEx", alternate), "Stock sound classes");
    require(PackMan_AddPackFile("dark\\shell", "sounds.ftg", base) &&
            PackMan_AddPackFile("dark\\sndfx", "sounds.ftg", base) &&
            PackMan_AddPackFile("dark\\sndfx", "soundsex.ftg", alternate), "Stock shell and game archives");
    portmaster::audio::set_asset_root(argv[1]);
    require(Sound_Init(1, 0) && Sound_DigitalOn(), portmaster::audio::last_error());
    struct CloseAudio { ~CloseAudio() { Sound_Close(); } } close_audio;
    Sound_SetPackClass(base, alternate);
    RESERVED_VOICE speech{};
    require(Sound_GetReserved(&speech) && speech.index == 7, "Reserved speech voice");
    struct ReleaseVoice {
        RESERVED_VOICE& voice;
        bool active{true};
        ~ReleaseVoice() { if (active) Sound_ReleaseReserved(&voice); }
    } release{speech};

    SOUND_EFFECT bridge{}, click{}, laugh{};
    Sound_InitEffect(&bridge, "bridge.wav", 80);
    Sound_InitEffect(&click, "gxclkoc0.wav", 100);
    Sound_InitEffect(&laugh, "crazylaf.wav", 90);
    require(Sound_QueueReserved(&speech, &bridge) && speech.queued == 1, "Queue cold stock shell speech");
    require(Sound_Effect(&click, 1), "Warm stock click before reload");
    const auto speech_asset = asset_ref(bridge);
    const auto laugh_asset = asset_ref(laugh);
    const auto click_asset = asset_ref(click);
    Sound_SetDigitalVolume(42);

    // Same retirement used by Tactics_LoadPackConfigFiles, but deliberately
    // omit the shell archive and first test retained audio before re-adding Ex.
    require(PackMan_ClearClassPacks(base) && PackMan_ClearClassPacks(alternate) &&
            PackMan_AddPackFile("dark\\sndfx", "sounds.ftg", base), "Reload sound classes");
    PackManFastFile found{};
    require(!PackMan_FastFindInClass("bridge.wav", base, &found) &&
            !PackMan_FastFindInClass("crazylaf.wav", alternate, &found), "Old source still available via PackMan");
    require(asset_ref(bridge) == speech_asset && asset_ref(laugh) == laugh_asset &&
            asset_ref(click) == click_asset && speech.queued == 1 && Sound_GetDigitalVolume() == 42,
            "Pack reload reset retained sound state");
    require(Sound_UpdateReserved(&speech) && speech.queued == 0 &&
            portmaster::audio::voice_playing(speech.index), "Cold shell speech did not play after pack retirement");
    require(Sound_Effect(&laugh, 2), "Cold expansion effect did not play after pack retirement");

    require(PackMan_AddPackFile("dark\\sndfx", "soundsex.ftg", alternate), "Reload expansion class");
    SOUND_EFFECT reused{};
    Sound_InitEffect(&reused, "CRAZYlaf.wav", 62);
    require(asset_ref(reused) == laugh_asset && reused.volume == 62 && reused.id != laugh.id,
             "Reload lost case-insensitive asset identity or per-effect fields");
    require(has_archive_descriptor("/dark/shell/SOUNDS.FTG"), "Retired shell archive is not retained");
    Sound_ReleaseReserved(&speech);
    release.active = false;
    Sound_ClearSfxKnowledge();
    require(!has_archive_descriptor("/dark/shell/SOUNDS.FTG") &&
            PackMan_FastFindInClass("crazylaf.wav", alternate, &found),
            "SFX teardown retained the shell archive or closed active PackMan archives");
    std::puts("PASS stock cold shell speech and expansion effect after PackMan class reload");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
