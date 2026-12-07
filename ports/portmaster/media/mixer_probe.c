#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_mixer.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void SDLCALL observe_mix(void *context, Uint8 *stream, int length)
{
    SDL_atomic_t *non_silent = context;
    for (int i = 0; i < length; ++i) {
        if (stream[i] != 0) { /* The device was opened in signed 16-bit PCM. */
            SDL_AtomicAdd(non_silent, 1);
            return;
        }
    }
}

static int play(const char *path)
{
    Mix_Music *music = Mix_LoadMUS(path);
    if (!music) {
        fprintf(stderr, "%s: Mix_LoadMUS: %s\n", path, Mix_GetError());
        return 0;
    }
    if (Mix_GetMusicType(music) != MUS_OGG) {
        fprintf(stderr, "%s: SDL2_mixer did not identify Ogg Vorbis\n", path);
        Mix_FreeMusic(music);
        return 0;
    }
    SDL_atomic_t non_silent;
    SDL_AtomicSet(&non_silent, 0);
    Mix_SetPostMix(observe_mix, &non_silent);
    int playing = 0;
    int rendered = 0;
    if (Mix_PlayMusic(music, 0) == 0) {
        const Uint32 start = SDL_GetTicks();
        do {
            SDL_Delay(25);
            playing = Mix_PlayingMusic();
            rendered = SDL_AtomicGet(&non_silent);
        } while (playing && SDL_GetTicks() - start < 4000 &&
                 (SDL_GetTicks() - start < 1500 || rendered < 2));
    } else {
        fprintf(stderr, "%s: Mix_PlayMusic: %s\n", path, Mix_GetError());
    }
    Mix_HaltMusic();
    Mix_SetPostMix(NULL, NULL);
    Mix_FreeMusic(music);
    if (!playing || rendered < 2 || Mix_PlayingMusic()) {
        fprintf(stderr, "%s: expected ongoing Vorbis playback with nonzero PCM and a clean stop "
                        "(playing=%d non_silent_callbacks=%d)\n", path, playing, rendered);
        return 0;
    }
    printf("Ogg Vorbis: %s (non_silent_callbacks=%d, halted)\n", path, rendered);
    return 1;
}

static uint32_t le32(const Uint8 *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int play_wave(const char *path)
{
    SDL_RWops *file = SDL_RWFromFile(path, "rb");
    if (!file) {
        fprintf(stderr, "%s: open WAVE: %s\n", path, SDL_GetError());
        return 0;
    }
    const Sint64 size = SDL_RWsize(file);
    if (size < 12 || size > 1024 * 1024) {
        fprintf(stderr, "%s: WAVE input must be 12 bytes to 1 MiB\n", path);
        SDL_RWclose(file);
        return 0;
    }
    Uint8 *bytes = SDL_malloc((size_t)size);
    const int complete = bytes && SDL_RWread(file, bytes, 1, (size_t)size) == (size_t)size;
    SDL_RWclose(file);
    const uint32_t riff = complete ? le32(bytes + 4) : 0;
    const uint32_t available = (uint32_t)size - 8;
    /* Some stock FTG extents include the final RIFF word-alignment byte. */
    if (!complete || memcmp(bytes, "RIFF", 4) || memcmp(bytes + 8, "WAVE", 4) || riff < 4 ||
        (riff != available && !((riff & 1) && riff == available - 1 && bytes[size - 1] == 0))) {
        fprintf(stderr, "%s: incomplete or invalid RIFF WAVE input\n", path);
        SDL_free(bytes);
        return 0;
    }
    SDL_RWops *input = SDL_RWFromConstMem(bytes, (int)size);
    Mix_Chunk *sound = input ? Mix_LoadWAV_RW(input, 1) : NULL;
    SDL_free(bytes);
    if (!sound || !sound->alen) {
        fprintf(stderr, "%s: Mix_LoadWAV_RW: %s\n", path, Mix_GetError());
        if (sound) {
            Mix_FreeChunk(sound);
        }
        return 0;
    }

    SDL_atomic_t non_silent;
    SDL_AtomicSet(&non_silent, 0);
    Mix_SetPostMix(observe_mix, &non_silent);
    const int channel = Mix_PlayChannel(0, sound, 0);
    if (channel == 0) {
        const Uint32 start = SDL_GetTicks();
        do {
            SDL_Delay(10);
        } while (!SDL_AtomicGet(&non_silent) && Mix_Playing(0) && SDL_GetTicks() - start < 1500);
        Mix_HaltChannel(0);
    } else {
        fprintf(stderr, "%s: Mix_PlayChannel: %s\n", path, Mix_GetError());
    }
    Mix_SetPostMix(NULL, NULL);
    const int rendered = SDL_AtomicGet(&non_silent);
    const Uint32 mixed_bytes = sound->alen;
    Mix_FreeChunk(sound);
    if (channel != 0 || !rendered || Mix_Playing(0)) {
        fprintf(stderr, "%s: no nonzero PCM from a stopped WAVE channel\n", path);
        return 0;
    }
    printf("PCM WAVE: %s (mixer_bytes=%u non_silent_callbacks=%d, halted)\n",
           path, mixed_bytes, rendered);
    return 1;
}

int main(int argc, char **argv)
{
    const int wav = argc > 1 && strcmp(argv[1], "--wav") == 0;
    const int first = wav ? 2 : 1;
    if (argc <= first) {
        fprintf(stderr, "Usage: %s FILE.ogg [FILE.ogg ...] | --wav FILE.wav [FILE.wav ...]\n", argv[0]);
        return EXIT_FAILURE;
    }
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init audio: %s\n", SDL_GetError());
        return EXIT_FAILURE;
    }
    const char *driver = SDL_GetCurrentAudioDriver();
    if (!driver || strcmp(driver, "disk") == 0) {
        fputs("No usable SDL audio driver (disk recording is not allowed by this probe)\n", stderr);
        SDL_Quit();
        return EXIT_FAILURE;
    }
    int result = EXIT_FAILURE;
    if (!wav && (Mix_Init(MIX_INIT_OGG) & MIX_INIT_OGG) != MIX_INIT_OGG) {
        fprintf(stderr, "Mix_Init Ogg Vorbis: %s\n", Mix_GetError());
        goto quit_mixer;
    }
    if (Mix_OpenAudioDevice(44100, AUDIO_S16SYS, 2, 1024, NULL, 0) != 0) {
        fprintf(stderr, "Mix_OpenAudioDevice: %s\n", Mix_GetError());
        goto quit_mixer;
    }
    int rate = 0, channels = 0;
    Uint16 format = 0;
    if (!Mix_QuerySpec(&rate, &format, &channels) ||
        rate != 44100 || format != AUDIO_S16SYS || channels != 2) {
        fputs("SDL2_mixer did not open the requested signed 16-bit stereo device\n", stderr);
        goto close_audio;
    }
    SDL_version sdl;
    SDL_GetVersion(&sdl);
    const SDL_version *mixer = Mix_Linked_Version();
    printf("SDL %u.%u.%u SDL2_mixer %u.%u.%u driver=%s rate=%d format=0x%x channels=%d%s\n",
           sdl.major, sdl.minor, sdl.patch, mixer->major, mixer->minor, mixer->patch,
           driver, rate, format, channels, strcmp(driver, "dummy") == 0 ?
           " (decoder only; no audio device output)" : "");
    result = EXIT_SUCCESS;
    for (int i = first; i < argc; ++i) {
        if (!(wav ? play_wave(argv[i]) : play(argv[i]))) {
            result = EXIT_FAILURE;
        }
    }

close_audio:
    Mix_CloseAudio();
quit_mixer:
    Mix_Quit();
    SDL_Quit();
    return result;
}
