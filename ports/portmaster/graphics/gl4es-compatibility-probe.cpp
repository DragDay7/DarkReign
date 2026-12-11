// Diagnostic only: identify the first rejected GL 2.1 setup operation.
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_opengl.h>

#include "platform/video_gl.h"

#include <cstdio>
#include <cstdlib>

int main() {
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        return 1;
    }
    std::string error;
    auto* window = dk::video_gl::Presenter::CreateGlWindow("GL4ES capability diagnostic", 640, 480,
        SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_ALLOW_HIGHDPI, error);
    if (!window) {
        std::fprintf(stderr, "%s\n", error.c_str());
        SDL_Quit();
        return 1;
    }
    const auto context = SDL_GL_CreateContext(window);
    if (!context || SDL_GL_MakeCurrent(window, context) != 0) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
#define LOAD(name) const auto name = reinterpret_cast<decltype(&::name)>(SDL_GL_GetProcAddress(#name))
    LOAD(glGetBooleanv);
    LOAD(glGetIntegerv);
    LOAD(glDrawBuffer);
    LOAD(glDisable);
    LOAD(glEnable);
    LOAD(glTexEnvi);
    LOAD(glMatrixMode);
    LOAD(glLoadIdentity);
    LOAD(glBegin);
    LOAD(glEnd);
    LOAD(glGetError);
    LOAD(glFlush);
#undef LOAD
    if (!glGetBooleanv || !glGetIntegerv || !glDrawBuffer || !glDisable || !glEnable || !glTexEnvi ||
        !glMatrixMode || !glLoadIdentity || !glBegin || !glEnd || !glGetError || !glFlush) {
        std::fputs("Missing GL compatibility entry point\n", stderr);
        SDL_GL_DeleteContext(context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    bool success = true;
    const auto check = [&](const char* name) {
        const auto code = glGetError();
        std::printf("%s: 0x%04X\n", name, static_cast<unsigned>(code));
        std::fflush(stdout); // Keep the evidence if provider teardown faults.
        success = success && code == GL_NO_ERROR;
    };
#define TEST(call) do { call; check(#call); } while (false)
    check("initial error");
    GLboolean double_buffer{};
    GLint red{}, green{}, blue{};
    TEST(glGetBooleanv(GL_DOUBLEBUFFER, &double_buffer));
    TEST(glGetIntegerv(GL_RED_BITS, &red));
    TEST(glGetIntegerv(GL_GREEN_BITS, &green));
    TEST(glGetIntegerv(GL_BLUE_BITS, &blue));
    std::printf("double buffer=%u RGB=%d,%d,%d\n", static_cast<unsigned>(double_buffer), red, green, blue);
    TEST(glDrawBuffer(GL_BACK));
    TEST(glDisable(GL_BLEND));
    TEST(glDisable(GL_DEPTH_TEST));
    TEST(glDisable(GL_CULL_FACE));
    TEST(glDisable(GL_LIGHTING));
    TEST(glDisable(GL_SCISSOR_TEST));
    TEST(glDisable(GL_DITHER));
    TEST(glDisable(GL_MULTISAMPLE));
    TEST(glEnable(GL_TEXTURE_2D));
    TEST(glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE));
    TEST(glMatrixMode(GL_TEXTURE));
    TEST(glLoadIdentity());
    TEST(glMatrixMode(GL_PROJECTION));
    TEST(glLoadIdentity());
    TEST(glMatrixMode(GL_MODELVIEW));
    TEST(glLoadIdentity());
    glBegin(GL_QUADS);
    glEnd();
    check("glBegin/glEnd");
    TEST(glFlush());
#undef TEST
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return success ? 0 : 1;
}
