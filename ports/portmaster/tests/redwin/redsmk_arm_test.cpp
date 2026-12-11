#include "ui/shell_redsmk.h"

#include "audio_backend.h"
#include "render/backbuf.h"
#include "sim/event.h"
#include "render/graph.h"
#include "platform/key.h"
#include "ui/shell_chunks.h"
#include "ui/shell_redwin.h"
#include "audio/sound.h"
#include "render/video.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace dk::portmaster {
// The fixture tests the real asset and arena services without reading a PE.
StartupImage::StartupImage(const std::filesystem::path&)
    : storage_(data_end - data_begin), addresses_(data_begin, storage_) {}
} // namespace dk::portmaster

namespace {

using namespace dk;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr int width = 640, height = 480;
constexpr RedwinWord anim = 0x414E494DU, dialog = 0x44545354U;
constexpr unsigned loop = 0x80000U;
TILE_BITMAP back{};
std::array<std::uint8_t, width * height> direct{};
std::array<std::uint8_t, 4 * 256> palette{};
bool sound_enabled, fullscreen, pcm_seen;
bool pointer_skip;
unsigned indexed_frames, direct_frames, reset_before, reset_after;
Clock::time_point skip_at = Clock::time_point::max();

void check(bool result, const char* detail) {
    if (result) return;
    std::fprintf(stderr, "REDSMK fixture: %s\n", detail);
    std::abort();
}

bool pump_movie(void*, int wait) {
    check(redsmkPlaybackActive(), "movie pump only while playback owns input");
    check(wait >= 0 && wait <= 5, "movie wait keeps the input pump responsive");
    pcm_seen |= portmaster::audio::movie_audio_pending();
    if ((pointer_skip && indexed_frames == 1) || Clock::now() >= skip_at) {
        if (pointer_skip) {
            check(Mouse_NativeButton(PortMouseButton::left, true, 20, 20, 1000, 0) &&
                  Mouse_NativeButton(PortMouseButton::left, false, 20, 20, 1001, 0), "queue a native movie skip tap");
            pointer_skip = false;
        } else {
            check(redsmkRequestSkip(), "controller skip consumed by movie");
        }
    }
    if (wait) std::this_thread::sleep_for(std::chrono::milliseconds(wait));
    return true;
}

void reset_movie_input(void*, bool after) {
    check(redsmkPlaybackActive(), "input is still gated during playback reset");
    if (after) ++reset_after;
    else ++reset_before;
    Mouse_ResetButtons();
    Key_Clear();
    Event_ResetEvents();
}

RedwinPortSurface surface(void*) { return {back.pixels, width, width, height}; }
void present(void*) { Graph_PageUpdate(); }
void clear(void*) { Graph_ScreenClear(); }
bool unused_shell_pump(void*) { std::abort(); }
void unused_blit(void*, const RedwinPortClip*, int, int, RedwinPortBitmap, int, int, int, int, bool) { std::abort(); }
void unused_box(void*, const RedwinPortClip*, int, int, int, int, int, bool) { std::abort(); }
int unused_width(void*, const char*, int) { std::abort(); }
int unused_height(void*, int) { std::abort(); }
void unused_text(void*, int, int, const char*, int, const RedwinPortClip*) { std::abort(); }

std::uint64_t frame_hash() {
    const auto* data = back.pixels.get();
    std::uint64_t value = 14695981039346656037ULL;
    for (int i = 0; i < width * height; ++i) value = (value ^ data[i]) * 1099511628211ULL;
    return value;
}

} // namespace

namespace dk {

void* chunkLoad(const char*, std::uint32_t, void*) { return nullptr; }
const void* chunkFind(const void*, std::uint32_t) { return nullptr; }
void chunkEnumDirectory(ShellDirectoryCallback, const char*, void*, int) { std::abort(); }

TILE_BITMAP* Backbuf_GetBackbuffer() { return &back; }
void Graph_ScreenClear() { std::memset(back.pixels.get(), 0, width * height); direct.fill(0); }
void Graph_PageUpdate() { ++indexed_frames; }
bool Video_UsesFullscreenMovieMode() noexcept { return fullscreen; }
int Video_OffScreenXSize() { return width; }
int Video_OffScreenYSize() { return height; }
int Video_OffScreenPitch() { return width; }
std::string Video_LastPresentationError() { return {}; }
int Video_SetPalette(const void* entries, int first, int count) {
    check(first == 0 && count == 256, "full indexed palette updates");
    std::memcpy(palette.data(), entries, palette.size());
    return 0;
}
void Video_StagePalette(const VideoPaletteEntry* entries) { Video_SetPalette(entries, 0, 256); }
void Video_Direct(VideoDirectDraw draw, void* context) {
    draw(direct.data(), width, height, context);
    ++direct_frames;
}
std::uint64_t Video_PresentedFrames() { return indexed_frames + direct_frames; }
void Video_DirectMovieFrame(VideoDirectDraw draw, void* context, const VideoPaletteEntry* entries) {
    if (entries) Video_StagePalette(entries);
    Video_Direct(draw, context);
}
void Graph_PageUpdateMovie(const VideoPaletteEntry* entries) {
    if (entries) Video_StagePalette(entries);
    Graph_PageUpdate();
}
std::uint8_t Sound_DigitalOn() { return sound_enabled; }

} // namespace dk

int main() {
    portmaster::EnginePlatform engine(".");
    void* screen = dk_malloc(width * height);
    check(screen != nullptr, "fixture surface allocation");
    back = {static_cast<std::uint8_t*>(screen), 1, width, height};
    Mouse_Init();
    Key_Clear();
    const RedwinPortServices redwin_services{nullptr, unused_shell_pump, surface, present, clear,
        unused_blit, unused_box, unused_width, unused_height, unused_text};
    redwinSetPortServices(&redwin_services);
    check(redsmkSetPortMasterServices({nullptr, pump_movie, reset_movie_input}), "register sole pump");
    redwinStartup();
    check(redsmkStartup() == 0 && redwinClassInit(dialog, redwinProcDefault, 0) == 0, "register actual widget");
    auto* parent = redwinInit(dialog, nullptr, 0, 0, 0, width, height, 0, 0, 0, 0);
    char caption[] = "brief_f.smk";
    const int child_word = redsmkInitFile(parent, loop, 0, 0, caption);
    check(child_word != 0, "stack filename opens the stock widget case-insensitively");
    auto* child = static_cast<REDWIN_WINDOW*>(redwinDataPointer(static_cast<RedSmkWord>(child_word), sizeof(REDWIN_WINDOW)));
    check(child == parent->children && child->width == width && child->height == height, "checked native child word");
    std::fill_n(caption, sizeof caption - 1, 'Z');
    check(redwinInit(anim, parent, 0, 0, 0, 0, 0, 0xFFFFFFF0, 0, 0, 0) == nullptr,
          "reject invalid filename word");
    void* short_path = dk_malloc(1);
    *static_cast<char*>(short_path) = 'X';
    check(redwinInit(anim, parent, 0, 0, 0, 0, 0, redwinDataWord(short_path), 0, 0, 0) == nullptr,
          "reject unterminated arena filename");
    dk_free(&short_path);
    redwinSendMsg(child, 16, 0, 0, 0, 0);
    const auto first = frame_hash();
    std::this_thread::sleep_for(210ms);
    redwinSendMsg(child, 3, 0, 0, 0, 0);
    redwinSendMsg(child, 16, 0, 0, 0, 0);
    check(frame_hash() != first, "actual widget indexed frame advances");
    for (unsigned i = 0; i < 8; ++i) {
        std::this_thread::sleep_for(200ms);
        redwinSendMsg(child, 3, 0, 0, 0, 0);
    }
    check(parent->children == child, "looping stock widget survives natural end");
    redwinSendMsg(parent, 2, 0, 0, 0, 0);

    indexed_frames = 0;
    redsmkPlayMovie("BRIEF_F.SMK", 0, 0);
    check(indexed_frames == 8 && reset_before == 1 && reset_after == 1 &&
          !redsmkPlaybackActive() && !redsmkRequestSkip(), "stock indexed movie plays to natural end");

    indexed_frames = 0;
    pointer_skip = true;
    redsmkPlayMovie("BRIEF_F.SMK", 0, 0);
    PortMouseEvent pending{};
    check(indexed_frames == 1 && reset_before == 2 && reset_after == 2 &&
          !Mouse_PeekBufferedEvent(&pending) && !Event_NativeHead(), "native skip tap does not leak to shell");
    pointer_skip = false;

    portmaster::audio::set_asset_root(".");
    check(portmaster::audio::open(false), portmaster::audio::last_error());
    sound_enabled = fullscreen = true;
    skip_at = Clock::now() + 1800ms;
    check(redsmkPlayIntro("HELLO.SMK") == 1 && direct_frames > 15 && pcm_seen &&
          !portmaster::audio::movie_audio_pending() && reset_before == 3 && reset_after == 3,
          "stock intro presents and queues PCM before skip, then releases ownership");
    check(std::all_of(direct.begin(), direct.end(), [](auto pixel) { return pixel == 0; }) &&
          std::all_of(palette.begin(), palette.end(), [](auto value) { return value == 0; }),
          "intro leaves no old pixels or movie palette in the shell");
    std::printf("PASS native REDSMK: BRIEF_F 8 frames and looping widget; HELLO skipped at %u frames; SDL_mixer=%s\n",
                direct_frames, portmaster::audio::driver_name());
    portmaster::audio::close();
    redsmkShutdown();
    redwinShutdown();
    dk_free(&screen);
}
