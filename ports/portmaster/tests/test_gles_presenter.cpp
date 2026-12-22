#include "sim/gameplay_layout.h"
#include "platform/video_gl.h"

#include <SDL.h>

#include <array>
#include <iostream>
#include <string_view>

namespace {

namespace gl = dk::video_gl;

struct Attempts {
    std::array<int, 3> color{};
    std::array<std::array<int, 3>, 2> window_colors{};
    Uint32 flags{};
    int window_count{}, context_count{}, destroyed{};
    bool fail_window{}, fail_context{}, fail_both{};
    bool es_profile{};
    int major{}, minor{-1};
};

Attempts attempts;
int window_storage, context_storage;

bool Check(bool condition, std::string_view message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}

bool CheckFallback(bool fail_window, bool fail_context, bool fail_both) {
    attempts = {};
    attempts.fail_window = fail_window;
    attempts.fail_context = fail_context;
    attempts.fail_both = fail_both;
    std::string error;
    const auto* window = gl::Presenter::CreateGlWindow("fixture", 640, 480, SDL_WINDOW_FULLSCREEN_DESKTOP, error);
    const auto two = fail_window || fail_context || fail_both;
    bool ok = Check((window != nullptr) == !fail_both, "Unexpected window result");
    ok &= Check(attempts.window_count == (two ? 2 : 1), "Incorrect number of RGB attempts");
    ok &= Check(attempts.window_colors[0] == std::array{8, 8, 8}, "RGB888 must be attempted first");
    if (two) ok &= Check(attempts.window_colors[1] == std::array{5, 6, 5}, "Expected RGB565 retry");
    if (fail_context) ok &= Check(attempts.destroyed == 1, "Failed context window not destroyed");
    ok &= Check(attempts.context_count == (fail_context ? 2 : fail_both ? 0 : 1),
                "Unexpected number of context attempts");
    ok &= Check(attempts.es_profile && attempts.major == 2 && attempts.minor == 0,
                "Expected GLES 2.0 context attributes");
    ok &= Check((attempts.flags & SDL_WINDOW_OPENGL) != 0 &&
                (attempts.flags & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP,
                "Expected OpenGL fullscreen desktop window flags");
    ok &= Check(fail_both ? error.find("RGB565") != std::string::npos : error.empty(),
                "Unexpected fallback diagnostic");
    return ok;
}

bool CheckGeometry() {
    const auto classic = gl::FitViewport(640, 480, 640, 480);
    const auto square = gl::FitViewport(640, 480, 720, 720);
    const auto native = gl::FitViewport(720, 720, 720, 720);
    const auto layout = dk::ComputeGameplayLayout(720, 720);
    bool ok = Check(classic.x == 0 && classic.y == 0 && classic.w == 640 && classic.h == 480,
                    "Classic menu viewport differs");
    ok &= Check(square.x == 0 && square.y == 90 && square.w == 720 && square.h == 540,
                "Square-panel letterboxed menu viewport differs");
    ok &= Check(native.x == 0 && native.y == 0 && native.w == 720 && native.h == 720,
                "Gameplay must use the native 720x720 drawable");
    ok &= Check(layout.view_w == 528 && layout.view_h == 688 && layout.build_extra_rows == 4,
                "Dynamic gameplay geometry differs");
    return ok;
}

bool CheckTouchGeometry() {
    const auto maps_to = [](int dw, int dh, float x, float y, int gx, int gy) {
        const auto point = gl::TouchToLogical(gl::FitViewport(640, 480, dw, dh), x, y, 640, 480, dw, dh);
        return point && point->x == gx && point->y == gy;
    };
    bool ok = Check(maps_to(640, 480, 0.7f, 0.25f, 448, 120), "Touch drifted on an exact-fit display");
    ok &= Check(maps_to(640, 480, 0.0f, 0.0f, 0, 0) && maps_to(640, 480, 1.0f, 1.0f, 639, 479),
                "Normalized touch endpoints must clamp to valid frame pixels");
    ok &= Check(maps_to(720, 721, 0.5f, 0.5f, 320, 239),
                "Touch did not account for the asymmetric top and bottom bars");
    ok &= Check(maps_to(720, 720, 0.25f, 0.3125f, 160, 120) &&
                maps_to(720, 720, -0.1f, 0.0f, 0, 0) && maps_to(720, 720, 1.1f, 1.0f, 639, 479),
                "Letterboxed touch mapping or vertical clamping failed");
    ok &= Check(maps_to(960, 480, 0.25f, 0.75f, 80, 360) &&
                maps_to(960, 480, 0.125f, -0.1f, 0, 0) && maps_to(960, 480, 0.875f, 1.1f, 639, 479),
                "Pillarboxed touch mapping or horizontal clamping failed");
    ok &= Check(!gl::TouchToLogical({}, 0.5f, 0.5f, 640, 480, 0, 0),
                "Touch mapped before drawable geometry was available");
    return ok;
}

} // namespace

extern "C" int SDL_GL_SetAttribute(SDL_GLattr attr, int value) {
    if (attr == SDL_GL_RED_SIZE) attempts.color[0] = value;
    if (attr == SDL_GL_GREEN_SIZE) attempts.color[1] = value;
    if (attr == SDL_GL_BLUE_SIZE) attempts.color[2] = value;
    if (attr == SDL_GL_CONTEXT_PROFILE_MASK) attempts.es_profile = value == SDL_GL_CONTEXT_PROFILE_ES;
    if (attr == SDL_GL_CONTEXT_MAJOR_VERSION) attempts.major = value;
    if (attr == SDL_GL_CONTEXT_MINOR_VERSION) attempts.minor = value;
    return 0;
}

extern "C" SDL_Window* SDL_CreateWindow(const char*, int, int, int, int, Uint32 flags) {
    if (attempts.window_count < static_cast<int>(attempts.window_colors.size())) {
        attempts.window_colors[attempts.window_count] = attempts.color;
    }
    ++attempts.window_count;
    attempts.flags = flags;
    if (attempts.fail_both || (attempts.fail_window && attempts.window_count == 1)) return nullptr;
    return reinterpret_cast<SDL_Window*>(&window_storage);
}

extern "C" SDL_GLContext SDL_GL_CreateContext(SDL_Window*) {
    ++attempts.context_count;
    return attempts.fail_context && attempts.context_count == 1 ? nullptr : &context_storage;
}

extern "C" void* SDL_SetWindowData(SDL_Window*, const char*, void*) { return nullptr; }
extern "C" void SDL_DestroyWindow(SDL_Window*) { ++attempts.destroyed; }
extern "C" const char* SDL_GetError() { return "injected test failure"; }

int main() {
    const std::string_view vertex = gl::GlesVertexShaderSource();
    const std::string_view fragment = gl::GlesFragmentShaderSource();
    bool ok = Check(vertex.starts_with("#version 100\n") && fragment.starts_with("#version 100\n"),
                    "Expected GLES 2.0 shader version");
    ok &= Check(fragment.find("vec4(c.b, c.g, c.r, 1.0)") != std::string_view::npos,
                "Expected B/R channel swizzle and opaque alpha");
    const std::string_view indexed = gl::GlesIndexedFragmentShaderSource();
    ok &= Check(indexed.starts_with("#version 100\n") &&
                indexed.find("texture2D(u_index, v_uv).r") != std::string_view::npos &&
                indexed.find("texture2D(u_palette,") != std::string_view::npos &&
                indexed.find("(idx * 255.0 + 0.5) / 256.0") != std::string_view::npos &&
                indexed.find("vec4(c.b, c.g, c.r, 1.0)") != std::string_view::npos,
                "Expected GLES 2.0 indexed lookup with centered palette coordinates and B/R swizzle");
    ok &= CheckGeometry();
    ok &= CheckTouchGeometry();
    ok &= CheckFallback(false, false, false);
    ok &= CheckFallback(true, false, false);
    ok &= CheckFallback(false, true, false);
    ok &= CheckFallback(false, false, true);
    return ok ? 0 : 1;
}
