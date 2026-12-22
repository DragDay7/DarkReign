#include "core/dk_data.h"
#include "platform/sdl_video_options.h"
#include "render/video.h"

#include <SDL.h>
#define SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#include <SDL_opengles2.h>
#undef SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {

using namespace dk;

struct Point { int x, y; };

struct Readback {
    decltype(&glReadPixels) read{};
    decltype(&glGetError) error{};
    decltype(&glGetIntegerv) integer{};
    decltype(&glGetTexParameteriv) tex_parameter{};
    std::array<Point, 4> points{};
    std::array<std::uint32_t, 4> pixels{};
    unsigned sequence{};
    GLenum error_code{};
    GLint alignment{}, min_filter{}, mag_filter{};
} frame;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void expect(unsigned sequence, const std::array<std::uint32_t, 4>& colors, GLint alignment, GLint filter) {
    require(frame.sequence > sequence, "No new frame presented");
    require(frame.error_code == GL_NO_ERROR && frame.error() == GL_NO_ERROR, "Unexpected GLES error");
    require(frame.alignment == alignment, "Wrong unpack alignment for the active presenter");
    require(frame.min_filter == filter && frame.mag_filter == filter, "Wrong filtering for the active presenter");
    for (std::size_t i = 0; i < colors.size(); ++i) {
        if (frame.pixels[i] != (colors[i] & 0xFFFFFFU)) {
            std::fprintf(stderr, "Pixel (%d,%d) was #%06x, expected #%06x\n", frame.points[i].x,
                         frame.points[i].y, frame.pixels[i], colors[i] & 0xFFFFFFU);
            throw std::runtime_error("Exact RGB readback mismatch");
        }
    }
}

void solid_index(std::uint8_t index) {
    Video_Direct([](void* pixels, int pitch, int height, void* context) {
        std::fill_n(static_cast<std::uint8_t*>(pixels), static_cast<std::size_t>(pitch) * height,
                    *static_cast<const std::uint8_t*>(context));
    }, &index);
}

const void* primary_address() {
    const void* address = nullptr;
    Video_Direct([](void* pixels, int, int, void* context) {
        *static_cast<const void**>(context) = pixels;
    }, &address);
    return address;
}

void test_indexed(HWND__* window) {
    constexpr int width = 642, height = 480;
    require(Video_ResizeFrame(width, height), "Cannot resize the indexed frame");
    require(Video_OffScreenPitch() == width, "Expected unpadded 642-byte indexed pitch");

    // At 1:1 scale, the first two samples are only two pixels from the left
    // edge. Padding each source row to four bytes would shift them into the
    // next horizontal band well before row 100.
    frame.points = {{{2, 100}, {215, 100}, {2, 380}, {215, 380}}};
    std::array<PALETTEENTRY, 256> palette{};
    palette[0] = {35, 57, 91, 0};
    palette[1] = {175, 89, 15, 0};
    palette[127] = {21, 107, 219, 0};
    palette[255] = {81, 163, 63, 0};
    const auto pack = [&](int index, int brightness) {
        const auto& c = palette[index];
        return Video_PackPaletteEntry(c.peRed, c.peGreen, c.peBlue, brightness);
    };
    const auto expected = [&](bool reverse, int brightness) {
        return reverse ? std::array{pack(255, brightness), pack(127, brightness), pack(1, brightness), pack(0, brightness)}
                       : std::array{pack(0, brightness), pack(1, brightness), pack(127, brightness), pack(255, brightness)};
    };
    const auto flip = [&](bool reverse) {
        constexpr std::array<std::uint8_t, 4> indices{0, 1, 127, 255};
        require(Video_LockOffScreen() == 0, "Offscreen lock failed");
        auto* pixels = Video_OffScreenPtr();
        for (int y = 0; y < height; ++y) {
            const int band = y >= height / 2 ? 2 : 0;
            auto* row = pixels + y * width;
            std::fill_n(row, 160, indices[reverse ? 3 - band : band]);
            std::fill_n(row + 160, 160, indices[reverse ? 2 - band : band + 1]);
            std::fill_n(row + 320, width - 320, indices[reverse ? 3 - band : band]);
        }
        require(Video_UnlockOffScreen() == 0 && Video_BlitOffScreen() == 0, "Offscreen blit failed");
        const auto seq = frame.sequence;
        require(Video_FlipPages() == 0, "Indexed flip failed");
        expect(seq, expected(reverse, 5), 1, GL_NEAREST);
    };

    require(Video_SetPalette(palette.data(), 0, 256) == 0, "Initial palette setup failed");
    const auto original = primary_address();
    flip(false);
    const auto front = primary_address();
    require(front && front != original, "First flip did not exchange buffer storage");
    flip(true);
    require(primary_address() == original, "Second flip did not restore original buffer storage");

    palette[127] = {191, 83, 29, 0};
    auto seq = frame.sequence;
    require(Video_SetPalette(palette.data(), 127, 1) == 0, "Palette update failed");
    expect(seq, expected(true, 5), 1, GL_NEAREST);
    seq = frame.sequence;
    Video_Set_Brightness_Level(3);
    expect(seq, expected(true, 3), 1, GL_NEAREST);

    require(Video_ResizeFrame(640, 480), "Cannot resize for indexed movie scaling");
    Video_DirectOffScreen([](void* pixels, int pitch, int rows, void*) {
        std::fill_n(static_cast<std::uint8_t*>(pixels), static_cast<std::size_t>(pitch) * rows, 127);
    }, nullptr);
    seq = frame.sequence;
    require(Video_x2() == 0, "Indexed movie scale failed");
    const auto movie_color = pack(127, 3);
    expect(seq, {movie_color, movie_color, movie_color, movie_color}, 1, GL_NEAREST);

    auto config = sdl_video::GetConfig();
    config.linear_filter = true;
    sdl_video::SetConfig(config);
    require(Video_Initialize(window, width, height, 8, 1) == 0, "Linear fallback initialization failed");
    seq = frame.sequence;
    solid_index(127);
    expect(seq, {movie_color, movie_color, movie_color, movie_color}, 4, GL_LINEAR);

    config.linear_filter = false;
    sdl_video::SetConfig(config);
    Video_Change_BitDepth(16);
    require(Video_OffScreenPitch() == 1280 && !Video_StartupPresentFailed(), "16-bit mode switch failed");
    seq = frame.sequence;
    Video_Direct([](void* pixels, int pitch, int rows, void*) {
        std::fill_n(static_cast<std::uint16_t*>(pixels), static_cast<std::size_t>(pitch / 2) * rows, 0x5D62);
    }, nullptr);
    expect(seq, {0x5AAE10, 0x5AAE10, 0x5AAE10, 0x5AAE10}, 4, GL_NEAREST);

    Video_Change_BitDepth(8);
    require(Video_OffScreenPitch() == 640 && !Video_StartupPresentFailed(), "8-bit mode switch failed");
    seq = frame.sequence;
    solid_index(127);
    expect(seq, {movie_color, movie_color, movie_color, movie_color}, 1, GL_NEAREST);
}

void test_index_only_scaling() {
    const std::array<std::uint8_t, 6> source{1, 127, 0, 255, 0, 1};
    std::array<std::uint8_t, 4> indexed{};
    Video_ScaleIndexedRectToArgb(nullptr, indexed.data(), source.data(), 3,
                                 0, 0, 2, 2, 0, 0, 1, 2, 2, 2, nullptr);
    require(indexed == std::array<std::uint8_t, 4>{1, 1, 255, 255}, "Index-only scaling result differs");
}

} // namespace

namespace dk {
void standalone_startup_stage(const char* stage) { std::puts(stage); }
}

// The back buffer is undefined after swap; read it immediately before the real SDL call.
extern "C" void SDL_GL_SwapWindow(SDL_Window* window) {
    static const auto swap = reinterpret_cast<decltype(&SDL_GL_SwapWindow)>(dlsym(RTLD_NEXT, "SDL_GL_SwapWindow"));
    if (!swap) {
        SDL_SetError("Cannot resolve SDL_GL_SwapWindow for readback");
        return;
    }
    if (frame.read) {
        int w{}, h{};
        SDL_GL_GetDrawableSize(window, &w, &h);
        for (std::size_t i = 0; i < frame.points.size(); ++i) {
            const auto [x, y] = frame.points[i];
            std::array<std::uint8_t, 4> rgba{};
            frame.read(x, h - 1 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            frame.pixels[i] = (std::uint32_t{rgba[0]} << 16) | (std::uint32_t{rgba[1]} << 8) | rgba[2];
        }
        frame.integer(GL_UNPACK_ALIGNMENT, &frame.alignment);
        frame.tex_parameter(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &frame.min_filter);
        frame.tex_parameter(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &frame.mag_filter);
        frame.error_code = frame.error();
        ++frame.sequence;
    }
    swap(window);
}

int main(int argc, char** argv) {
    struct Cleanup {
        ~Cleanup() { Video_DestroyWindow(); SDL_Quit(); }
    } cleanup;
    try {
        require(argc == 2, "Expected the game data executable path");
        std::string error;
        if (!original_data::LoadFromExecutable(argv[1], error)) throw std::runtime_error(error);
        test_index_only_scaling();
        auto* window = Video_CreateWindow(nullptr, nullptr, "Indexed GLES readback", 0);
        require(window, "Cannot create a GLES window");
        auto* sdl_window = reinterpret_cast<SDL_Window*>(window);
        SDL_SetWindowSize(sdl_window, 642, 480);
        int w{}, h{};
        SDL_GL_GetDrawableSize(sdl_window, &w, &h);
        require(w == 642 && h == 480, "Expected a 642x480 drawable for 1:1 readback");
        frame.read = reinterpret_cast<decltype(frame.read)>(SDL_GL_GetProcAddress("glReadPixels"));
        frame.error = reinterpret_cast<decltype(frame.error)>(SDL_GL_GetProcAddress("glGetError"));
        frame.integer = reinterpret_cast<decltype(frame.integer)>(SDL_GL_GetProcAddress("glGetIntegerv"));
        frame.tex_parameter = reinterpret_cast<decltype(frame.tex_parameter)>(SDL_GL_GetProcAddress("glGetTexParameteriv"));
        require(frame.read && frame.error && frame.integer && frame.tex_parameter, "Missing GLES readback entry points");
        require(Video_Initialize(window, 640, 480, 8, 1) == 0, "Cannot initialize video");
        test_indexed(window);
        std::puts("PASS indexed GLES readback, palette/brightness, page flip, scaling and fallbacks");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
