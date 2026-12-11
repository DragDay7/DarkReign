#include "platform/audio_backend.h"
#include "core/dk_data.h"
#include "platform/movie_backend.h"
#include "platform/video_gl.h"

#include <SDL.h>

#include <array>
#include <cstdio>
#include <iostream>
#include <vector>

namespace {

bool Render(SDL_Window* window, dk::video_gl::Presenter& presenter, std::string& error) {
    std::string info;
    if (!presenter.Open(window, info, error)) return false;
    std::cout << info << std::endl;
    int w{}, h{};
    SDL_GL_GetDrawableSize(window, &w, &h);
    if (w <= 0 || h <= 0 || !presenter.AllocateFrame(640, 480, false, error)) return false;
    const auto viewport = dk::video_gl::FitViewport(640, 480, w, h);
    using GetError = unsigned (*)();
    const auto get_error = reinterpret_cast<GetError>(SDL_GL_GetProcAddress("glGetError"));
    if (!get_error) {
        error = "glGetError unavailable";
        return false;
    }
    for (auto color : std::array{0xFFFF0000U, 0xFF0000FFU}) {
        const std::vector<std::uint32_t> pixels(640 * 480, color);
        SDL_PumpEvents();
        if (!presenter.Draw(pixels.data(), viewport, h, &error) || !presenter.Swap(&error)) return false;
        if (get_error() != 0) {
            error = "GLES reported an error after swap";
            return false;
        }
    }
    std::cout << "frames=2 gl_error=0\n";
    return true;
}

bool VerifyMovie(const char* path) {
    dk::movie::Movie movie;
    if (!movie.open(std::fopen(path, "rb"), true) || !movie.frame().indices) {
        std::cerr << "Smacker: " << movie.error() << '\n';
        return false;
    }
    if (!movie.rate() || !dk::audio::begin_movie_audio(movie.rate(), movie.channels(), movie.bits())) {
        std::cerr << "Smacker PCM unavailable: " << dk::audio::last_error() << '\n';
        return false;
    }
    bool queued = false;
    for (unsigned i = 0; i < 8; ++i) {
        const auto frame = movie.frame();
        if (frame.pcm && frame.pcm_bytes) {
            queued = dk::audio::queue_movie_audio(frame.pcm, frame.pcm_bytes);
            break;
        }
        if (movie.advance() != dk::movie::Movie::Step::frame) break;
    }
    dk::audio::end_movie_audio();
    if (!queued) {
        std::cerr << "Smacker PCM was not decoded and queued\n";
        return false;
    }
    std::cout << "Smacker=" << movie.width() << 'x' << movie.height()
              << " audio_rate=" << movie.rate() << '\n';
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: gles_boot_probe <owned dkreign.exe> <owned .smk>\n";
        return 2;
    }
    std::string error;
    if (!dk::original_data::LoadFromExecutable(argv[1], error)) {
        std::cerr << error << '\n';
        return 1;
    }
    std::cout << "PE32 loader=ok" << std::endl;
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::cerr << SDL_GetError() << '\n';
        return 1;
    }
    auto* window = dk::video_gl::Presenter::CreateGlWindow(
        "Dark Reign GLES boot probe", 640, 480, SDL_WINDOW_FULLSCREEN_DESKTOP, error);
    dk::video_gl::Presenter presenter;
    const bool presented = window && Render(window, presenter, error);
    if (!presented) std::cerr << error << '\n';
    presenter.Close();
    if (window) SDL_DestroyWindow(window);
    const bool audio = dk::audio::open(false);
    if (!audio) std::cerr << dk::audio::last_error() << '\n';
    else std::cout << "SDL_mixer=ok\n";
    const bool movie = VerifyMovie(argv[2]);
    dk::audio::close();
    SDL_Quit();
    return presented && audio && movie ? 0 : 1;
}
