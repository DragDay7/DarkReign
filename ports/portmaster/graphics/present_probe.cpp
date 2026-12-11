#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_opengl.h>
#include <dlfcn.h>

#include "platform/video_gl.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace dk::video_gl;

constexpr int frame_w = 640;
constexpr int frame_h = 480;

void require(bool condition, const std::string& message) {
    if (!condition) {
        // Report before unwinding: a provider can fault while SDL unloads it.
        std::fprintf(stderr, "FAIL: %s\n", message.c_str());
        throw std::runtime_error(message);
    }
}

void geometry_tests() {
    const auto square = FitViewport(frame_w, frame_h, 720, 720);
    require(square.x == 0 && square.y == 90 && square.w == 720 && square.h == 540, "square viewport");
    const auto native = FitViewport(frame_w, frame_h, 640, 480);
    require(native.x == 0 && native.y == 0 && native.w == 640 && native.h == 480, "native viewport");
    const auto hit = [&](int x, int y) {
        return ClientToLogical(square, x, y, frame_w, frame_h, 720, 720, 720, 720);
    };
    require(!hit(100, 89) && !hit(100, 630) && !hit(-1, 90) && !hit(720, 629), "bar/outside hit");
    const auto first = hit(0, 90);
    const auto last = hit(719, 629);
    require(first && first->x == 0 && first->y == 0, "first drawable pixel");
    require(last && last->x == 639 && last->y == 479, "last drawable pixel");
    const auto client = LogicalToClient(square, 320, 240, frame_w, frame_h, 720, 720, 360, 360);
    const auto hidpi = ClientToLogical(square, client.x, client.y, frame_w, frame_h, 720, 720, 360, 360);
    require(client.x == 180 && client.y == 180 && hidpi && hidpi->x == 321 && hidpi->y == 241,
            "2x drawable-to-client pixel-center mapping");
    require(!ClientToLogical(square, 180, 44, frame_w, frame_h, 720, 720, 360, 360) &&
            !ClientToLogical(square, 180, 315, frame_w, frame_h, 720, 720, 360, 360),
            "2x client bar hit");
}

struct Video {
    Video() {
        SDL_SetMainReady();
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            throw std::runtime_error(std::string("SDL_Init (video): ") + SDL_GetError());
        }
    }
    ~Video() { SDL_Quit(); }
};

struct Window {
    SDL_Window* handle;
    ~Window() { if (handle) SDL_DestroyWindow(handle); }
};

struct Context : Presenter {
    ~Context() { Close(); }
};

struct Readback {
    decltype(&::glReadPixels) read = reinterpret_cast<decltype(read)>(SDL_GL_GetProcAddress("glReadPixels"));
    decltype(&::glGetError) error = reinterpret_cast<decltype(error)>(SDL_GL_GetProcAddress("glGetError"));

    void pixel(int x, int top_y, int drawable_h, unsigned expected) const {
        std::array<GLubyte, 4> rgba{};
        read(x, drawable_h - 1 - top_y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        const auto code = error();
        const auto rgb = (unsigned{rgba[0]} << 16) | (unsigned{rgba[1]} << 8) | rgba[2];
        if (code != GL_NO_ERROR || rgb != expected) {
            char message[128];
            std::snprintf(message, sizeof(message), "pixel (%d,%d): expected #%06X, got #%06X (GL error 0x%04X)",
                          x, top_y, expected, rgb, static_cast<unsigned>(code));
            throw std::runtime_error(message);
        }
    }
};

void bind_selector_wrapper() {
    // Reproduce the PortMaster reference's guarded SDL library settings in
    // this standalone probe. Do not alter SDL's video backend or the GL4ES
    // renderer configuration, and do nothing when the selector chose native GL.
    const auto wrapper = std::filesystem::current_path() / "gl4es.aarch64";
    const char* search_path = SDL_getenv("LD_LIBRARY_PATH");
    const std::string paths = ":" + std::string(search_path ? search_path : "") + ":";
    if (paths.find(":" + wrapper.string() + ":") == std::string::npos) return;
    const auto gl = wrapper / "libGL.so.1", egl = wrapper / "libEGL.so.1";
    require(std::filesystem::is_regular_file(gl) && std::filesystem::is_regular_file(egl),
            "selected GL4ES directory is missing the GL/EGL wrapper pair");
    require(SDL_setenv("SDL_VIDEO_GL_DRIVER", gl.c_str(), 0) == 0 &&
            SDL_setenv("SDL_VIDEO_EGL_DRIVER", egl.c_str(), 0) == 0,
            "could not set SDL's GL4ES wrapper library paths");
    std::printf("PortMaster selected wrapper %s\n", wrapper.c_str());
}

void readback_tests() {
    const Video sdl;
    SDL_version version{};
    SDL_GetVersion(&version);
    std::printf("SDL %u.%u.%u video=%s\n", version.major, version.minor, version.patch, SDL_GetCurrentVideoDriver());
    std::string error, info;
    const Window window{Presenter::CreateGlWindow("Dark Reign PortMaster readback", frame_w, frame_h,
        SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_ALLOW_HIGHDPI, error)};
    require(window.handle != nullptr, error);
    Context presenter;
    require(presenter.Open(window.handle, info, error), error);
    std::puts(info.c_str());
    Dl_info resolved{};
    const auto* get_string = SDL_GL_GetProcAddress("glGetString");
    std::printf("SDL glGetString resolves to %s\n",
                get_string && dladdr(get_string, &resolved) && resolved.dli_fname ? resolved.dli_fname : "(unknown)");
    const Readback readback;
    require(readback.read && readback.error, "SDL GL readback functions are unavailable");
    require(presenter.AllocateFrame(frame_w, frame_h, false, error), error);

    std::vector<std::uint8_t> indexed(frame_w * frame_h);
    const auto paint = [&](int marker_x) {
        for (int y = 0; y < frame_h; ++y) {
            for (int x = 0; x < frame_w; ++x) {
                indexed[y * frame_w + x] = (x >= marker_x && x < marker_x + 20 && y >= 100 && y < 120)
                    ? 4 : static_cast<std::uint8_t>((x >= frame_w / 2) + 2 * (y >= frame_h / 2));
            }
        }
    };
    std::array<std::uint32_t, 5> palette{0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFFFFF00, 0xFFFFFFFF};
    std::vector<std::uint32_t> argb(indexed.size());
    for (int frame = 0; frame < 2; ++frame) {
        if (frame == 1) palette[0] = 0xFF1279A5;
        const int marker = frame == 0 ? 100 : 200;
        paint(marker);
        for (std::size_t i = 0; i < argb.size(); ++i) argb[i] = palette[indexed[i]];
        int w{}, h{}, client_w{}, client_h{};
        SDL_GL_GetDrawableSize(window.handle, &w, &h);
        SDL_GetWindowSize(window.handle, &client_w, &client_h);
        const auto view = FitViewport(frame_w, frame_h, w, h);
        std::printf("frame=%d drawable=%dx%d client=%dx%d viewport=%d,%d %dx%d\n",
                    frame, w, h, client_w, client_h, view.x, view.y, view.w, view.h);
        require(view.w >= 320 && view.h >= 240, "drawable too small for readback");
        require(presenter.Draw(argb.data(), view, h, &error), error);
        const int right = view.x + view.w - 1, bottom = view.y + view.h - 1;
        const int mid_x = view.x + view.w / 2, mid_y = view.y + view.h / 2;
        readback.pixel(view.x, view.y, h, palette[0] & 0xFFFFFF);
        readback.pixel(right, view.y, h, 0x00FF00);
        readback.pixel(view.x, bottom, h, 0x0000FF);
        readback.pixel(right, bottom, h, 0xFFFF00);
        readback.pixel(mid_x - 1, view.y, h, palette[0] & 0xFFFFFF);
        readback.pixel(mid_x, view.y, h, 0x00FF00);
        if (view.x > 0) readback.pixel(view.x - 1, mid_y, h, 0);
        if (right + 1 < w) readback.pixel(right + 1, mid_y, h, 0);
        if (view.y > 0) readback.pixel(mid_x, view.y - 1, h, 0);
        if (bottom + 1 < h) readback.pixel(mid_x, bottom + 1, h, 0);
        const auto marker_pixel = [&](int source_x, unsigned color) {
            readback.pixel(view.x + source_x * view.w / frame_w,
                           view.y + 110 * view.h / frame_h, h, color);
        };
        marker_pixel(marker + 10, 0xFFFFFF);
        if (frame == 1) marker_pixel(110, palette[0] & 0xFFFFFF);
        require(presenter.Swap(&error), error);
        std::printf("PASS frame %d backbuffer readback and swap\n", frame);
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        std::setvbuf(stdout, nullptr, _IOLBF, 0);
        geometry_tests();
        if (argc == 2 && std::string_view(argv[1]) == "--geometry-only") {
            std::puts("PASS presenter geometry");
        } else if (argc == 2 && std::string_view(argv[1]) == "--bind-selector-wrapper") {
            bind_selector_wrapper();
            readback_tests();
        } else if (argc == 1) {
            readback_tests();
        } else {
            throw std::runtime_error("usage: darkreign-present-probe [--geometry-only|--bind-selector-wrapper]");
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
