#include "platform/video_gl_filters.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

namespace dk::video_gl {
namespace {

#ifdef _WIN32
const char* GlString(GLenum name) {
    const auto* value = reinterpret_cast<const char*>(glGetString(name));
    return value ? value : "(unavailable)";
}

std::string GlError(GLenum code) {
    char text[32]{};
    std::snprintf(text, sizeof(text), "GL error 0x%04X", static_cast<unsigned>(code));
    return text;
}
#endif

int MapAxis(int origin, int extent, int position, int logical, int drawable, int client) {
    // Combine the two scales before truncating, especially on DPI-scaled clients.
    const auto numerator = static_cast<double>(origin) * logical + static_cast<double>(position) * extent;
    return static_cast<int>(numerator * client / (static_cast<double>(logical) * drawable));
}

} // namespace

bool IsDesktopVersionSupported(const char* version) noexcept {
    if (!version) return false;
    const auto* end = version + std::strlen(version);
    int major{}, minor{};
    const auto first = std::from_chars(version, end, major);
    if (first.ec != std::errc{} || first.ptr == end || *first.ptr != '.') return false;
    const auto second = std::from_chars(first.ptr + 1, end, minor);
    if (second.ec != std::errc{} || minor < 0) return false;
    auto suffix = second.ptr;
    if (suffix != end && *suffix == '.') {
        int release{};
        const auto third = std::from_chars(suffix + 1, end, release);
        if (third.ec != std::errc{} || release < 0) return false;
        suffix = third.ptr;
    }
    return (suffix == end || *suffix == ' ') && (major > 2 || (major == 2 && minor >= 1));
}

Viewport FitViewport(int frame_w, int frame_h, int drawable_w, int drawable_h) noexcept {
    if (frame_w <= 0 || frame_h <= 0 || drawable_w <= 0 || drawable_h <= 0) return {};
    const auto by_width = static_cast<std::int64_t>(drawable_w) * frame_h;
    const auto by_height = static_cast<std::int64_t>(drawable_h) * frame_w;
    const int w = by_width <= by_height ? drawable_w : static_cast<int>(by_height / frame_h);
    const int h = by_width <= by_height ? static_cast<int>(by_width / frame_w) : drawable_h;
    if (w == 0 || h == 0) return {};
    return {(drawable_w - w) / 2, (drawable_h - h) / 2, w, h};
}

Point LogicalToClient(Viewport viewport, int x, int y, int frame_w, int frame_h,
                      int drawable_w, int drawable_h, int client_w, int client_h) noexcept {
    if (viewport.w <= 0 || viewport.h <= 0 || frame_w <= 0 || frame_h <= 0 ||
        drawable_w <= 0 || drawable_h <= 0 || client_w <= 0 || client_h <= 0) return {};
    return {MapAxis(viewport.x, viewport.w, x, frame_w, drawable_w, client_w),
            MapAxis(viewport.y, viewport.h, y, frame_h, drawable_h, client_h)};
}

#ifdef DARKREIGN_PORTMASTER
std::optional<Point> TouchToLogical(Viewport viewport, float x, float y, int frame_w, int frame_h,
                                    int drawable_w, int drawable_h) noexcept {
    if (viewport.w <= 0 || viewport.h <= 0 || frame_w <= 0 || frame_h <= 0 ||
        drawable_w <= 0 || drawable_h <= 0 || !std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
    const auto map = [](float position, int drawable, int origin, int extent, int frame) {
        const double pixel = std::clamp(position, 0.0f, 1.0f) * static_cast<float>(drawable);
        const double logical = (pixel - origin) * frame / extent;
        return static_cast<int>(std::clamp(logical, 0.0, static_cast<double>(frame - 1)));
    };
    // Touch starts at the top; the OpenGL viewport starts at the bottom.
    return Point{map(x, drawable_w, viewport.x, viewport.w, frame_w),
                 map(y, drawable_h, drawable_h - viewport.y - viewport.h, viewport.h, frame_h)};
}
#endif

#ifdef _WIN32
bool Presenter::RequestAttributes(std::string& error) {
    constexpr struct {
        SDL_GLattr attribute;
        int value;
        const char* name;
    } attributes[] = {
        {SDL_GL_CONTEXT_MAJOR_VERSION, 2, "major version"},
        {SDL_GL_CONTEXT_MINOR_VERSION, 1, "minor version"},
        {SDL_GL_CONTEXT_PROFILE_MASK, 0, "profile"},
        {SDL_GL_CONTEXT_FLAGS, 0, "context flags"},
        {SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0, "context sharing"},
        {SDL_GL_RED_SIZE, 8, "red bits"},
        {SDL_GL_GREEN_SIZE, 8, "green bits"},
        {SDL_GL_BLUE_SIZE, 8, "blue bits"},
        {SDL_GL_DOUBLEBUFFER, 1, "double buffer"},
        {SDL_GL_DEPTH_SIZE, 0, "depth bits"},
        {SDL_GL_STENCIL_SIZE, 0, "stencil bits"},
        {SDL_GL_MULTISAMPLEBUFFERS, 0, "multisample buffers"},
        {SDL_GL_MULTISAMPLESAMPLES, 0, "multisample samples"},
    };
    for (const auto& item : attributes) {
        if (SDL_GL_SetAttribute(item.attribute, item.value) != 0) {
            error = std::string("SDL_GL_SetAttribute (") + item.name + "): " + SDL_GetError();
            return false;
        }
    }
    return true;
}

SDL_Window* Presenter::CreateGlWindow(const char* title, int width, int height,
                                      std::uint32_t flags, std::string& error) {
    if (!RequestAttributes(error)) return nullptr;

    // An explicit system path bypasses SDL_OPENGL_LIBRARY and application-
    // local renderer DLLs. Windows supplies the WGL front end and its driver.
    wchar_t directory[MAX_PATH]{};
    const auto length = GetSystemDirectoryW(directory, MAX_PATH);
    if (!length || length >= MAX_PATH) {
        error = "GetSystemDirectoryW: could not locate system OpenGL";
        return nullptr;
    }
    const std::wstring path = std::wstring(directory) + L"\\opengl32.dll";
    char utf8_path[4 * (MAX_PATH + 16)]{};
    if (!WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, utf8_path, sizeof(utf8_path), nullptr, nullptr)) {
        error = "WideCharToMultiByte: could not encode the system OpenGL path";
        return nullptr;
    }
    if (SDL_GL_LoadLibrary(utf8_path) != 0) {
        error = std::string("SDL_GL_LoadLibrary (system opengl32.dll): ") + SDL_GetError();
        return nullptr;
    }
    auto* window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                    width, height, flags | SDL_WINDOW_OPENGL);
    if (!window) error = std::string("SDL_CreateWindow (SDL_WINDOW_OPENGL): ") + SDL_GetError();
    SDL_GL_UnloadLibrary(); // The window retains its own SDL reference on success.
    return window;
}

bool Presenter::Open(SDL_Window* window, std::string& info, std::string& error) {
    context_ = SDL_GL_CreateContext(window);
    if (!context_) {
        error = std::string("SDL_GL_CreateContext: ") + SDL_GetError();
        return false;
    }
    window_ = window;
    if (SDL_GL_MakeCurrent(window_, context_) != 0) {
        error = std::string("SDL_GL_MakeCurrent: ") + SDL_GetError();
        Close();
        return false;
    }

    const std::string version = GlString(GL_VERSION);
    if (!IsDesktopVersionSupported(version.c_str())) {
        error = "GL_VERSION=" + version + ": desktop OpenGL 2.1 or later is required";
        if (const auto code = glGetError(); code != GL_NO_ERROR) error += " (" + GlError(code) + ")";
        Close();
        return false;
    }

    // A newer core context can report a sufficient version but reject these
    // fixed-function operations. Probe them before accepting the window.
    GLboolean double_buffered = GL_FALSE;
    GLint red{}, green{}, blue{};
    glGetBooleanv(GL_DOUBLEBUFFER, &double_buffered);
    glGetIntegerv(GL_RED_BITS, &red);
    glGetIntegerv(GL_GREEN_BITS, &green);
    glGetIntegerv(GL_BLUE_BITS, &blue);
    glDrawBuffer(GL_BACK);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DITHER);
    glDisable(GL_MULTISAMPLE);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glBegin(GL_QUADS);
    glEnd();
    const auto code = glGetError();
    if (code != GL_NO_ERROR || !double_buffered || red < 8 || green < 8 || blue < 8) {
        error = "GL_VERSION=" + version + ": compatibility/double-buffered RGB8 setup failed";
        if (code != GL_NO_ERROR) error += " (" + GlError(code) + ")";
        Close();
        return false;
    }

    SDL_GL_SetSwapInterval(1);
    swap_interval_ = SDL_GL_GetSwapInterval();
    info = std::string("OpenGL vendor=") + GlString(GL_VENDOR) + " renderer=" + GlString(GL_RENDERER) +
           " version=" + version + " swap interval=" + std::to_string(swap_interval_);
    return true;
}

void Presenter::Close() {
    if (!context_) return;
    // Normally this context stays current for the lifetime of the window.
    // Deleting the context also frees its objects if it cannot be rebound.
    const bool context_current = SDL_GL_GetCurrentContext() == context_ || SDL_GL_MakeCurrent(window_, context_) == 0;
    if (context_current) {
        ReleaseFrame();
    }
    ReleasePixelFilters(context_current);
    ReleaseOverlay(context_current);
    SDL_GL_DeleteContext(context_);
    texture_ = 0;
    width_ = height_ = 0;
    context_ = nullptr;
    window_ = nullptr;
    swap_interval_ = 0;
}

bool Presenter::AllocateFrame(int width, int height, bool linear, std::string& error, FrameFormat) {
    if (!context_ || SDL_GL_GetCurrentContext() != context_) {
        error = "frame texture allocation: desktop OpenGL context is not current";
        return false;
    }
    GLint max_size{};
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size);
    const auto query_error = glGetError();
    if (query_error != GL_NO_ERROR || width <= 0 || height <= 0 || width > max_size || height > max_size) {
        error = "frame texture size " + std::to_string(width) + "x" + std::to_string(height) +
                " is unsupported (GL_MAX_TEXTURE_SIZE=" + std::to_string(max_size) + ")";
        if (query_error != GL_NO_ERROR) error += ": " + GlError(query_error);
        return false;
    }

    const GLint filter = linear && scaling_filter_ == sdl_video::ScalingFilter::Off ? GL_LINEAR : GL_NEAREST;
    ActivateSourceTexture();
    GLuint texture{};
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    const auto code = glGetError();
    if (!texture || code != GL_NO_ERROR) {
        error = "GL_RGBA8 frame texture setup failed";
        if (code != GL_NO_ERROR) error += ": " + GlError(code);
        if (texture) glDeleteTextures(1, &texture);
        return false;
    }
    ReleaseFrame();
    texture_ = texture;
    width_ = width;
    height_ = height;
    linear_sampling_ = linear;
    return true;
}

void Presenter::ReleaseFrame() {
    ReleaseOverlayTextures();
    if (texture_ && SDL_GL_GetCurrentContext() == context_) glDeleteTextures(1, &texture_);
    texture_ = 0;
    width_ = height_ = 0;
    check_frame_error_ = true;
}

bool Presenter::Draw(const std::uint32_t* argb, Viewport viewport, int drawable_height, std::string* error,
                     const FrameEffects& effects) {
    if (!texture_ || !argb || viewport.w <= 0 || viewport.h <= 0 ||
        SDL_GL_GetCurrentContext() != context_) {
        if (error) *error = "frame draw: no usable texture, drawable or current OpenGL context";
        return false;
    }
    ActivateSourceTexture();
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_BGRA, GL_UNSIGNED_BYTE, argb);
    RenderBloom(effects, nullptr);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(viewport.x, drawable_height - viewport.y - viewport.h, viewport.w, viewport.h);
    const auto* filter = UsePixelFilter(viewport, FrameFormat::Rgba);
    glBegin(GL_QUADS);
    glTexCoord2i(0, 0);
    glVertex2i(-1, 1);
    glTexCoord2i(0, 1);
    glVertex2i(-1, -1);
    glTexCoord2i(1, 1);
    glVertex2i(1, -1);
    glTexCoord2i(1, 0);
    glVertex2i(1, 1);
    glEnd();
    if (filter) FinishPixelFilter();
    if (!check_frame_error_) return true;
    const auto code = glGetError();
    if (code == GL_NO_ERROR) {
        check_frame_error_ = false;
        return true;
    }
    if (error) *error = "frame upload/draw: " + GlError(code);
    return false;
}

bool Presenter::DrawIndexed(const std::uint8_t*, const std::uint32_t*, bool, Viewport, int, std::string* error,
                            const FrameEffects&) {
    if (error) *error = "Indexed presentation requires GLES";
    return false;
}

bool Presenter::Swap(std::string* error) {
    if (!context_ || SDL_GL_GetCurrentContext() != context_) {
        if (error) *error = "frame swap: desktop OpenGL context is not current";
        return false;
    }
    SDL_ClearError();
    SDL_GL_SwapWindow(window_);
    const char* detail = SDL_GetError();
    if (!*detail) return true;
    if (error) *error = std::string("SDL_GL_SwapWindow: ") + detail;
    return false;
}
#else
namespace {

constexpr char pending_context[] = "darkreign-gles-context";

bool SetGlesAttributes(int red, int green, int blue, std::string& error) {
    constexpr struct { SDL_GLattr attribute; int value; } common[]{
        {SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES},
        {SDL_GL_CONTEXT_MAJOR_VERSION, 2},
        {SDL_GL_CONTEXT_MINOR_VERSION, 0},
        {SDL_GL_CONTEXT_FLAGS, 0},
        {SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0},
        {SDL_GL_DOUBLEBUFFER, 1},
        {SDL_GL_DEPTH_SIZE, 0},
        {SDL_GL_STENCIL_SIZE, 0},
        {SDL_GL_MULTISAMPLEBUFFERS, 0},
        {SDL_GL_MULTISAMPLESAMPLES, 0},
    };
    for (const auto& entry : common) {
        if (SDL_GL_SetAttribute(entry.attribute, entry.value) != 0) {
            error = std::string("SDL_GL_SetAttribute (GLES): ") + SDL_GetError();
            return false;
        }
    }
    if (SDL_GL_SetAttribute(SDL_GL_RED_SIZE, red) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, green) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, blue) != 0) {
        error = std::string("SDL_GL_SetAttribute (RGB): ") + SDL_GetError();
        return false;
    }
    return true;
}

SDL_Window* CreateGlesWindow(const char* title, int width, int height, std::uint32_t flags,
                             std::string& error) {
    auto* window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                    width, height, flags | SDL_WINDOW_OPENGL);
    if (!window) {
        error = std::string("SDL_CreateWindow (GLES): ") + SDL_GetError();
        return nullptr;
    }
    if (auto context = SDL_GL_CreateContext(window)) {
        SDL_SetWindowData(window, pending_context, context);
        return window;
    }
    error = std::string("SDL_GL_CreateContext (GLES): ") + SDL_GetError();
    SDL_DestroyWindow(window);
    return nullptr;
}

GLuint CompileShader(const GlesFunctions& api, GLenum kind, const char* text, std::string& error) {
    const auto shader = api.glCreateShader(kind);
    if (!shader) {
        error = "glCreateShader failed";
        return 0;
    }
    api.glShaderSource(shader, 1, &text, nullptr);
    api.glCompileShader(shader);
    GLint good{};
    api.glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
    if (good) return shader;
    char log[1024]{};
    api.glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    error = std::string("GLES shader compilation failed: ") + log;
    api.glDeleteShader(shader);
    return 0;
}

std::string GlesError(const char* operation, GLenum code) {
    char value[16]{};
    std::snprintf(value, sizeof(value), "0x%04X", static_cast<unsigned>(code));
    return std::string(operation) + " failed with GLES error " + value;
}

bool LinkProgram(const GlesFunctions& api, GLuint vertex, const char* source, GLuint& program, std::string& error) {
    const auto fragment = CompileShader(api, GL_FRAGMENT_SHADER, source, error);
    if (!fragment) return false;
    program = api.glCreateProgram();
    GLint linked{};
    if (program) {
        api.glAttachShader(program, vertex);
        api.glAttachShader(program, fragment);
        api.glLinkProgram(program);
        api.glGetProgramiv(program, GL_LINK_STATUS, &linked);
    }
    api.glDeleteShader(fragment);
    if (linked) return true;
    char log[1024]{};
    if (program) api.glGetProgramInfoLog(program, sizeof(log), nullptr, log);
    error = std::string("GLES program link failed: ") + log;
    return false;
}

} // namespace

const char* GlesVertexShaderSource() noexcept {
    return "#version 100\n"
           "attribute vec2 a_position;\n"
           "attribute vec2 a_uv;\n"
           "varying vec2 v_uv;\n"
           "void main() {\n"
           "    v_uv = a_uv;\n"
           "    gl_Position = vec4(a_position, 0.0, 1.0);\n"
           "}\n";
}

const char* GlesFragmentShaderSource() noexcept {
    return "#version 100\n"
           "precision mediump float;\n"
           "varying vec2 v_uv;\n"
           "uniform sampler2D u_tex;\n"
           "void main() {\n"
           "    vec4 c = texture2D(u_tex, v_uv);\n"
           "    gl_FragColor = vec4(c.b, c.g, c.r, 1.0);\n"
           "}\n";
}

const char* GlesIndexedFragmentShaderSource() noexcept {
    return "#version 100\n"
           "precision mediump float;\n"
           "varying vec2 v_uv;\n"
           "uniform sampler2D u_index;\n"
           "uniform sampler2D u_palette;\n"
           "void main() {\n"
           "    float idx = texture2D(u_index, v_uv).r;\n"
           "    vec4 c = texture2D(u_palette, vec2((idx * 255.0 + 0.5) / 256.0, 0.5));\n"
           "    gl_FragColor = vec4(c.b, c.g, c.r, 1.0);\n"
           "}\n";
}

bool Presenter::RequestAttributes(std::string& error) { return SetGlesAttributes(8, 8, 8, error); }

SDL_Window* Presenter::CreateGlWindow(const char* title, int width, int height,
                                      std::uint32_t flags, std::string& error) {
    if (!RequestAttributes(error)) return nullptr;
    if (auto* window = CreateGlesWindow(title, width, height, flags, error)) return window;
    const auto rgb888_error = error;
    if (SetGlesAttributes(5, 6, 5, error)) {
        if (auto* window = CreateGlesWindow(title, width, height, flags, error)) {
            error.clear();
            return window;
        }
    }
    error = "RGB888: " + rgb888_error + "; RGB565: " + error;
    return nullptr;
}

bool Presenter::Open(SDL_Window* window, std::string& info, std::string& error) {
    if (context_) Close();
    window_ = window;
    context_ = SDL_SetWindowData(window, pending_context, nullptr);
    const auto fail = [&]() {
        Close();
        return false;
    };
    if (!context_ || SDL_GL_MakeCurrent(window_, context_) != 0) {
        error = std::string("SDL_GL_MakeCurrent (GLES): ") + SDL_GetError();
        return fail();
    }

    gles_ = new (std::nothrow) GlesFunctions;
    if (!gles_) {
        error = "Could not allocate GLES function table";
        return fail();
    }
    auto& api = *gles_;
    if (!api.Load(error)) return fail();

    const auto vertex = CompileShader(api, GL_VERTEX_SHADER, GlesVertexShaderSource(), error);
    if (!vertex) return fail();
    const bool linked = LinkProgram(api, vertex, GlesFragmentShaderSource(), program_, error) &&
                        LinkProgram(api, vertex, GlesIndexedFragmentShaderSource(), indexed_program_, error);
    api.glDeleteShader(vertex);
    if (!linked) return fail();

    position_location_ = api.glGetAttribLocation(program_, "a_position");
    uv_location_ = api.glGetAttribLocation(program_, "a_uv");
    const auto sampler = api.glGetUniformLocation(program_, "u_tex");
    indexed_position_location_ = api.glGetAttribLocation(indexed_program_, "a_position");
    indexed_uv_location_ = api.glGetAttribLocation(indexed_program_, "a_uv");
    const auto index_sampler = api.glGetUniformLocation(indexed_program_, "u_index");
    const auto palette_sampler = api.glGetUniformLocation(indexed_program_, "u_palette");
    if (position_location_ < 0 || uv_location_ < 0 || sampler < 0 ||
        indexed_position_location_ < 0 || indexed_uv_location_ < 0 || index_sampler < 0 || palette_sampler < 0) {
        error = "GLES shader program inputs are unavailable";
        return fail();
    }
    api.glUseProgram(indexed_program_);
    api.glUniform1i(index_sampler, 0);
    api.glUniform1i(palette_sampler, 1);
    api.glActiveTexture(GL_TEXTURE1);
    api.glGenTextures(1, &palette_texture_);
    api.glBindTexture(GL_TEXTURE_2D, palette_texture_);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    api.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    palette_uploaded_ = false;
    api.glActiveTexture(GL_TEXTURE0);
    api.glUseProgram(program_);
    api.glUniform1i(sampler, 0);
    api.glDisable(GL_DEPTH_TEST);
    api.glDisable(GL_STENCIL_TEST);
    api.glDisable(GL_BLEND);
    api.glDisable(GL_SCISSOR_TEST);
    api.glDisable(GL_CULL_FACE);
    const auto code = api.glGetError();
    if (!palette_texture_ || code != GL_NO_ERROR) {
        error = GlesError("GLES program setup", code);
        return fail();
    }
    const auto string = [&](GLenum name) {
        const auto* value = api.glGetString(name);
        return value ? reinterpret_cast<const char*>(value) : "(unavailable)";
    };
    SDL_GL_SetSwapInterval(1);
    swap_interval_ = SDL_GL_GetSwapInterval();
    int drawable_w{}, drawable_h{};
    SDL_GL_GetDrawableSize(window_, &drawable_w, &drawable_h);
    info = std::string("GL_VENDOR=") + string(GL_VENDOR) + " GL_RENDERER=" + string(GL_RENDERER) +
           " GL_VERSION=" + string(GL_VERSION) + " drawable=" + std::to_string(drawable_w) +
           "x" + std::to_string(drawable_h) + " swap interval=" + std::to_string(swap_interval_);
    return true;
}

void Presenter::Close() {
    if (context_) {
        const bool context_current = SDL_GL_GetCurrentContext() == context_ || SDL_GL_MakeCurrent(window_, context_) == 0;
        if (gles_ && context_current) {
            ReleaseFrame();
            if (program_) gles_->glDeleteProgram(program_);
            if (indexed_program_) gles_->glDeleteProgram(indexed_program_);
            if (palette_texture_) gles_->glDeleteTextures(1, &palette_texture_);
        }
        ReleasePixelFilters(context_current);
        ReleaseOverlay(context_current);
        SDL_GL_DeleteContext(context_);
    }
    delete gles_;
    gles_ = nullptr;
    texture_ = program_ = indexed_program_ = palette_texture_ = 0;
    width_ = height_ = swap_interval_ = 0;
    position_location_ = uv_location_ = -1;
    indexed_position_location_ = indexed_uv_location_ = -1;
    palette_uploaded_ = false;
    frame_format_ = FrameFormat::Rgba;
    context_ = nullptr;
    window_ = nullptr;
}

bool Presenter::AllocateFrame(int width, int height, bool linear, std::string& error, FrameFormat format) {
    if (!gles_ || SDL_GL_GetCurrentContext() != context_) {
        error = "frame texture allocation: GLES context is not current";
        return false;
    }
    auto& api = *gles_;
    GLint max_size{};
    api.glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size);
    if (width <= 0 || height <= 0 || width > max_size || height > max_size) {
        error = "Unsupported GLES frame texture size";
        return false;
    }
    // A selected filter must not stop startup or a movie if its first
    // program for this frame format fails to compile. Draw unfiltered.
    std::string filter_error;
    if (!PreparePixelFilter(scaling_filter_, format, filter_error))
        SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "%s unavailable for %s frames; using OFF: %s",
                    sdl_video::ScalingFilterName(scaling_filter_), format == FrameFormat::Indexed8 ? "indexed" : "RGBA",
                    filter_error.c_str());
    const bool indexed = format == FrameFormat::Indexed8;
    const GLint filter = linear && !indexed && scaling_filter_ == sdl_video::ScalingFilter::Off ? GL_LINEAR : GL_NEAREST;
    const GLenum pixel_format = indexed ? GL_LUMINANCE : GL_RGBA;
    api.glActiveTexture(GL_TEXTURE0);
    GLuint texture{};
    api.glGenTextures(1, &texture);
    api.glBindTexture(GL_TEXTURE_2D, texture);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    api.glPixelStorei(GL_UNPACK_ALIGNMENT, indexed ? 1 : 4);
    api.glTexImage2D(GL_TEXTURE_2D, 0, pixel_format, width, height, 0, pixel_format, GL_UNSIGNED_BYTE, nullptr);
    const auto code = api.glGetError();
    if (!texture || code != GL_NO_ERROR) {
        error = GlesError("GLES frame texture setup", code);
        if (texture) api.glDeleteTextures(1, &texture);
        return false;
    }
    ReleaseFrame();
    texture_ = texture;
    width_ = width;
    height_ = height;
    linear_sampling_ = linear && !indexed;
    frame_format_ = format;
    return true;
}

void Presenter::ReleaseFrame() {
    ReleaseOverlayTextures();
    if (texture_ && gles_ && SDL_GL_GetCurrentContext() == context_) gles_->glDeleteTextures(1, &texture_);
    texture_ = 0;
    width_ = height_ = 0;
    check_frame_error_ = true;
}

bool Presenter::Draw(const std::uint32_t* argb, Viewport viewport, int drawable_height, std::string* error,
                     [[maybe_unused]] const FrameEffects& effects) {
    if (!gles_ || !texture_ || !argb || frame_format_ != FrameFormat::Rgba || viewport.w <= 0 || viewport.h <= 0 ||
        SDL_GL_GetCurrentContext() != context_) {
        if (error) *error = "GLES frame or current context is unavailable";
        return false;
    }
    auto& api = *gles_;
    api.glActiveTexture(GL_TEXTURE0);
    api.glBindTexture(GL_TEXTURE_2D, texture_);
    api.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    api.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, argb);
#ifndef DARKREIGN_PORTMASTER
    RenderBloom(effects, nullptr);
#endif
    return DrawGlesFrame(viewport, drawable_height, FrameFormat::Rgba, error);
}

bool Presenter::DrawIndexed(const std::uint8_t* indices, const std::uint32_t* palette_argb, bool palette_dirty,
                            Viewport viewport, int drawable_height, std::string* error,
                            [[maybe_unused]] const FrameEffects& effects) {
    if (!gles_ || !texture_ || !palette_texture_ || !indexed_program_ || !indices || !palette_argb ||
        frame_format_ != FrameFormat::Indexed8 || viewport.w <= 0 || viewport.h <= 0 ||
        SDL_GL_GetCurrentContext() != context_) {
        if (error) *error = "GLES indexed frame or current context is unavailable";
        return false;
    }
    auto& api = *gles_;
    const bool upload_palette = palette_dirty || !palette_uploaded_;
    api.glActiveTexture(GL_TEXTURE1);
    api.glBindTexture(GL_TEXTURE_2D, palette_texture_);
    if (upload_palette) {
        api.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        api.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, palette_argb);
    }
    api.glActiveTexture(GL_TEXTURE0);
    api.glBindTexture(GL_TEXTURE_2D, texture_);
    api.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    api.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_LUMINANCE, GL_UNSIGNED_BYTE, indices);
#ifndef DARKREIGN_PORTMASTER
    RenderBloom(effects, palette_argb);
#endif
    const bool drawn = DrawGlesFrame(viewport, drawable_height, FrameFormat::Indexed8, error);
    if (upload_palette) palette_uploaded_ = drawn;
    return drawn;
}

bool Presenter::DrawGlesFrame(Viewport viewport, int drawable_height, FrameFormat format, std::string* error) {
    auto& api = *gles_;
    const auto* filter = UsePixelFilter(viewport, format);
    const bool indexed = format == FrameFormat::Indexed8;
    const GLint position = filter ? filter->position : indexed ? indexed_position_location_ : position_location_;
    const GLint uv = filter ? filter->uv : indexed ? indexed_uv_location_ : uv_location_;
    if (!filter) api.glUseProgram(indexed ? indexed_program_ : program_);
    api.glClearColor(0, 0, 0, 1);
    api.glClear(GL_COLOR_BUFFER_BIT);
    api.glViewport(viewport.x, drawable_height - viewport.y - viewport.h, viewport.w, viewport.h);
    constexpr GLfloat positions[]{-1, 1, -1, -1, 1, 1, 1, -1};
    constexpr GLfloat uvs[]{0, 0, 0, 1, 1, 0, 1, 1};
    api.glEnableVertexAttribArray(position);
    api.glEnableVertexAttribArray(uv);
    api.glVertexAttribPointer(position, 2, GL_FLOAT, GL_FALSE, 0, positions);
    api.glVertexAttribPointer(uv, 2, GL_FLOAT, GL_FALSE, 0, uvs);
    api.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    api.glDisableVertexAttribArray(position);
    api.glDisableVertexAttribArray(uv);
    if (!check_frame_error_) return true;
    const auto code = api.glGetError();
    if (code == GL_NO_ERROR) {
        check_frame_error_ = false;
        return true;
    }
    if (error) *error = GlesError("GLES frame upload/draw", code);
    return false;
}

bool Presenter::Swap(std::string* error) {
    if (!gles_ || SDL_GL_GetCurrentContext() != context_) {
        if (error) *error = "GLES context is not current for swap";
        return false;
    }
    SDL_ClearError();
    SDL_GL_SwapWindow(window_);
    const auto* detail = SDL_GetError();
    if (!*detail) return true;
    if (error) *error = std::string("SDL_GL_SwapWindow: ") + detail;
    return false;
}
#endif

namespace {

#ifdef _WIN32
#define OVERLAY_GL_FUNCTIONS(X) \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture) X(PFNGLCREATESHADERPROC, glCreateShader) \
    X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
    X(PFNGLDELETESHADERPROC, glDeleteShader) X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
    X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram) X(PFNGLUSEPROGRAMPROC, glUseProgram) \
    X(PFNGLGETATTRIBLOCATIONPROC, glGetAttribLocation) X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
    X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLUNIFORM2FPROC, glUniform2f) \
    X(PFNGLUNIFORM1FPROC, glUniform1f) X(PFNGLUNIFORM4FPROC, glUniform4f) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray) X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)

struct OverlayApi {
#define MEMBER(type, name) type name{};
    OVERLAY_GL_FUNCTIONS(MEMBER)
#undef MEMBER
#define CORE(name) static constexpr auto name = &::name;
    CORE(glGetError) CORE(glGenTextures) CORE(glDeleteTextures) CORE(glBindTexture)
    CORE(glTexParameteri) CORE(glPixelStorei) CORE(glTexImage2D) CORE(glTexSubImage2D)
    CORE(glEnable) CORE(glDisable) CORE(glScissor) CORE(glBlendFunc) CORE(glDrawArrays)
    CORE(glGetIntegerv) CORE(glViewport)
#ifndef DARKREIGN_PORTMASTER
    CORE(glCopyTexSubImage2D)
#endif
#undef CORE
    bool load(std::string& error) {
#define LOAD(type, name) \
        name = reinterpret_cast<type>(SDL_GL_GetProcAddress(#name)); \
        if (!name) { error = "Enhanced overlay missing " #name; return false; }
        OVERLAY_GL_FUNCTIONS(LOAD)
#undef LOAD
        return true;
    }
};
#undef OVERLAY_GL_FUNCTIONS
#else
using OverlayApi = GlesFunctions;
#endif

#ifndef DARKREIGN_PORTMASTER
#define BLOOM_FBO_FUNCTIONS(X) \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers)

struct FramebufferApi {
#ifdef _WIN32
#define MEMBER(type, name) type name{};
#else
#define MEMBER(type, name) decltype(&::name) name{};
#endif
    BLOOM_FBO_FUNCTIONS(MEMBER)
#undef MEMBER

    bool load() {
        const auto load_set = [&](bool ext) {
            bool complete = true;
#define LOAD(type, name) \
            name = reinterpret_cast<decltype(name)>(SDL_GL_GetProcAddress(ext ? #name "EXT" : #name)); \
            complete = complete && name;
            BLOOM_FBO_FUNCTIONS(LOAD)
#undef LOAD
            return complete;
        };
#ifdef _WIN32
        const auto* version = GlString(GL_VERSION);
        const bool core = (version[0] >= '3' && version[0] <= '9') ||
                          SDL_GL_ExtensionSupported("GL_ARB_framebuffer_object");
        return (core && load_set(false)) ||
               (SDL_GL_ExtensionSupported("GL_EXT_framebuffer_object") && load_set(true));
#else
        return load_set(false);
#endif
    }
};
#undef BLOOM_FBO_FUNCTIONS
#endif

constexpr int noise_size = 128, noise_period = 8;

auto make_overlay_noise() {
    std::array<std::uint8_t, noise_size * noise_size * 2> texels{};
    const auto perlin = [](float x, float y, unsigned seed) {
        const int ix = static_cast<int>(x), iy = static_cast<int>(y);
        const float u = x - ix, v = y - iy;
        const auto gradient = [seed](int gx, int gy, float dx, float dy) {
            unsigned hash = seed + (gx % noise_period) * 0x9E3779B9U + (gy % noise_period) * 0x85EBCA6BU;
            hash ^= hash >> 16;
            hash *= 0x7FEB352DU;
            hash ^= hash >> 15;
            constexpr float diagonal = .70710678f;
            const float dot[]{dx, -dx, dy, -dy, diagonal * (dx + dy), diagonal * (dx - dy),
                              diagonal * (dy - dx), -diagonal * (dx + dy)};
            return dot[hash & 7U];
        };
        const auto fade = [](float t) { return t * t * t * (t * (6.f * t - 15.f) + 10.f); };
        const float s = fade(u);
        return std::lerp(std::lerp(gradient(ix, iy, u, v), gradient(ix + 1, iy, u - 1.f, v), s),
                         std::lerp(gradient(ix, iy + 1, u, v - 1.f),
                                   gradient(ix + 1, iy + 1, u - 1.f, v - 1.f), s), fade(v));
    };
    const auto encode = [](float value) {
        // Match the contrast of the old overlay's value noise.
        return static_cast<std::uint8_t>(std::clamp(.5f + .825f * value, 0.f, 1.f) * 255.f + .5f);
    };
    for (int y = 0; y < noise_size; ++y) {
        for (int x = 0; x < noise_size; ++x) {
            // Sample at texel centers; GL_REPEAT interpolates across the seam.
            const float u = (x + .5f) * noise_period / noise_size;
            const float v = (y + .5f) * noise_period / noise_size;
            const auto offset = 2 * (y * noise_size + x);
            texels[offset] = encode(perlin(u, v, 17));
            texels[offset + 1] = encode(perlin(u + 3.375f, v + 5.625f, 131));
        }
    }
    return texels;
}

#ifdef _WIN32
constexpr char overlay_prefix[] = "#version 120\n#define COORD\n";
#else
constexpr char overlay_prefix[] = "#version 100\n"
#ifdef DARKREIGN_PORTMASTER
"#define PORTABLE_OVERLAY\n"
#endif
R"GLSL(
#define OVERLAY_GLES
precision mediump float;
#ifdef GL_FRAGMENT_PRECISION_HIGH
#define COORD highp
#else
#define COORD mediump
#endif
)GLSL";
#endif

constexpr char overlay_vertex[] = R"GLSL(
attribute vec2 a_position;
attribute COORD vec2 a_uv;
varying COORD vec2 v_uv;
void main() {
    gl_Position = vec4(a_position, 0.0, 1.0);
    v_uv = a_uv;
}
)GLSL";

constexpr char world_sampling[] = R"GLSL(
varying COORD vec2 v_uv;
uniform sampler2D u_mask;
uniform COORD vec2 u_clip_size, u_shake;
uniform sampler2D u_frame;
uniform COORD vec2 u_clip_origin, u_frame_size;
uniform sampler2D u_fog;
uniform COORD vec2 u_fog_origin, u_fog_size;
uniform sampler2D u_terrain;
uniform COORD vec2 u_terrain_origin, u_terrain_size;
#ifdef OVERLAY_GLES
uniform sampler2D u_palette;
uniform int u_indexed;
#endif

COORD vec2 world_uv_at(COORD vec2 uv) {
    if (u_shake == vec2(0.0)) return uv;
    COORD vec2 half_texel = 0.5 / u_clip_size;
    COORD vec2 shifted = clamp(uv - u_shake, half_texel, 1.0 - half_texel);
    // Keep pixels around an in-world UI element stationary when the shifted
    // sample would otherwise pick up the UI itself.
    return texture2D(u_mask, shifted).r < 0.5 ? uv : shifted;
}

COORD vec2 world_uv() { return world_uv_at(v_uv); }

vec2 scene_fog(COORD vec2 uv) {
    COORD vec2 cell = (uv * u_clip_size - u_fog_origin) / 24.0;
    if (all(greaterThanEqual(cell, vec2(0.0))) && all(lessThan(cell, u_fog_size - 1.0)))
        return smoothstep(vec2(0.15), vec2(0.70), texture2D(u_fog, (cell + 0.5) / u_fog_size).ra);
    return vec2(0.0);
}

vec2 terrain_flags(COORD vec2 uv) {
    COORD vec2 cell = floor((uv * u_clip_size - u_terrain_origin) / 24.0);
    if (any(lessThan(cell, vec2(0.0))) || any(greaterThanEqual(cell, u_terrain_size))) return vec2(0.0);
    return texture2D(u_terrain, (cell + 0.5) / u_terrain_size).ra;
}

bool terrain_visible(COORD vec2 uv) { return terrain_flags(uv).y >= 0.5; }

// Sample in shaken world coordinates, independently of the stationary HUD.
bool sprite_in_front(COORD vec2 uv, float depth) {
    return depth > 0.0 && texture2D(u_mask, uv).r * 255.0 + 0.5 < depth;
}

vec4 frame_texel(COORD vec2 uv) {
    // Read a texel center, including when the base frame uses linear filtering.
    COORD vec2 p = min(floor(uv * u_clip_size), u_clip_size - 1.0);
    return texture2D(u_frame, (u_clip_origin + p + 0.5) / u_frame_size);
}

vec3 frame_rgb(COORD vec2 uv) {
    vec4 c = frame_texel(uv);
#ifdef OVERLAY_GLES
    if (u_indexed != 0)
        c = texture2D(u_palette, vec2((c.r * 255.0 + 0.5) / 256.0, 0.5));
    return c.bgr;
#else
    return c.rgb;
#endif
}

COORD vec2 safe_world_sample(COORD vec2 uv, COORD vec2 offset) {
    COORD vec2 half_texel = 0.5 / u_clip_size;
    COORD vec2 sample_uv = clamp(uv + offset, half_texel, 1.0 - half_texel);
    COORD vec2 sample_pixel = floor(sample_uv * u_clip_size);
    if (sample_pixel == floor(uv * u_clip_size)) return uv;
    sample_uv = (sample_pixel + 0.5) / u_clip_size;
    if (texture2D(u_mask, sample_uv).r < 0.5 || scene_fog(sample_uv).y >= 0.95)
        return uv;
    return sample_uv;
}

float smoke_transmission(COORD vec2 uv) {
    float luma = dot(frame_rgb(uv), vec3(0.2126, 0.7152, 0.0722));
    return 1.0 - smoothstep(0.55, 0.85, luma);
}
)GLSL";

constexpr char overlay_fragment[] = R"GLSL(
uniform sampler2D u_noise, u_water;
uniform int u_biome;
)GLSL"
#ifndef DARKREIGN_PORTMASTER
R"GLSL(
uniform sampler2D u_bloom;
uniform int u_bloom_active, u_filmic;
uniform COORD vec2 u_weather_time; // Visual seconds, slow gust envelope.
uniform vec4 u_ambient_tint;
)GLSL"
#endif
R"GLSL(
uniform COORD vec2 u_inv_noise_period;
uniform COORD vec2 u_world, u_map, u_sky_min, u_sky_max;
uniform COORD vec2 u_cloud_broad, u_cloud_detail, u_mist_broad, u_mist_detail;
uniform COORD vec2 u_water_origin, u_water_size, u_wave_a, u_wave_b;

)GLSL"
#ifndef DARKREIGN_PORTMASTER
R"GLSL(
COORD vec2 weather_hash(COORD vec2 cell) {
    COORD vec3 h = fract(cell.xyx * vec3(0.1031, 0.11369, 0.13787));
    h += dot(h, h.yzx + 19.19);
    return fract((h.xx + h.yz) * h.zy);
}

float rain_streak(COORD vec2 world, vec2 size, float speed, vec2 lengths,
                  float half_width, float layer, float sparsity) {
    COORD vec2 slanted = vec2(world.x - 0.24 * world.y, world.y);
    COORD float col = floor(slanted.x / size.x);
    COORD vec2 col_seed = weather_hash(vec2(col, layer));
    COORD float sy = slanted.y - u_weather_time.x * speed * mix(0.82, 1.22, col_seed.x) + col_seed.y * 900.0;
    COORD vec2 cell = vec2(col, floor(sy / size.y)) + layer * vec2(41.7, 73.1);
    vec2 seed = weather_hash(cell);
    if (seed.x < sparsity) return 0.0;
    float dx = mod(slanted.x, size.x) - size.x * mix(0.15, 0.85, seed.y);
    if (abs(dx) >= half_width + 0.36) return 0.0;
    // Keep the entire stroke in its moving cell, so no drops pop at cell edges.
    float dy = mod(sy, size.y) - mix(lengths.y + 1.0, size.y - 1.0,
                                    weather_hash(cell + vec2(47.3, 29.8)).x);
    if (dy <= -lengths.y || dy >= 0.65) return 0.0;
    vec2 shape = weather_hash(cell + vec2(19.2, 8.7));
    float length_px = mix(lengths.x, lengths.y, shape.x);
    float head = smoothstep(-length_px, 0.0, dy);
    float width = half_width * mix(0.48, 1.0, head);
    float line = 1.0 - smoothstep(max(0.0, width - 0.36), width + 0.36, abs(dx));
    float tip = 1.0 - smoothstep(0.0, 0.65, dy);
    return line * head * tip * mix(0.55, 1.0, shape.y);
}

float rain_splash(COORD vec2 world, float water) {
    COORD vec2 size = vec2(27.0, 22.0);
    COORD vec2 grid = (world + vec2(6.7, 14.8)) / size;
    COORD vec2 cell = floor(grid);
    COORD vec2 base_seed = weather_hash(cell + vec2(31.0, 67.0));
    COORD float rate = mix(1.2, 1.9, base_seed.x);
    COORD float t = u_weather_time.x * rate + base_seed.y;
    COORD float cycle = floor(t);
    float phase = fract(t);
    bool on_water = water > 0.05;
    float age = phase / (rate * (on_water ? 0.43 : 0.35));
    if (age >= 1.0) return 0.0;
    COORD vec2 cycle_cell = cell + cycle * vec2(57.7, 11.3);
    if (weather_hash(cycle_cell + vec2(91.4, 17.6)).x >= (on_water ? 0.65 : 0.35)) return 0.0;
    COORD vec2 origin = mix(vec2(4.5, 3.0), size - vec2(4.5, 3.0), weather_hash(cycle_cell));
    COORD vec2 p = (fract(grid) * size - origin) * vec2(1.0, on_water ? 1.8 : 1.0);
    float radius = on_water ? mix(0.6, 3.6, age) : mix(0.4, 2.3, age);
    float ring = 1.0 - smoothstep(0.07, 0.45, abs(length(p) - radius));
    return ring * (1.0 - smoothstep(0.05, 1.0, age)) * (on_water ? 0.28 : 0.16);
}

// Drift the cells through world space. Keep each flake's flutter inside its
// own cell so it never pops in or out when crossing a tile or panning.
float snowfall(COORD vec2 world, vec2 size, vec2 velocity, float radius) {
    COORD vec2 grid = (world - velocity * u_weather_time.x) / size;
    vec2 seed = weather_hash(floor(grid) + velocity);
    vec2 p = (fract(grid) - 0.5 - (seed - 0.5) * vec2(0.64, 0.76)) * size;
    if (abs(p.y) > 2.8 || abs(p.x) > 0.18 * size.x) return 0.0;
    COORD float phase = u_weather_time.x * (0.9 + 1.2 * seed.y) + 6.28 * seed.x;
    p -= vec2(0.11 * size.x * sin(phase), 0.9 * cos(phase));
    p.x -= 0.28 * p.y;
    return (1.0 - smoothstep(0.08, radius, length(p))) * (0.50 + 0.50 * seed.y);
}

// RGB is the veil tint; alpha is coverage, converted to premultiplied color at the blend.
vec4 weather_veil(COORD vec2 world, COORD vec2 uv, float water) {
    COORD float time = u_weather_time.x;
    float gust = u_weather_time.y;
    if (u_biome == 3) {
        float distant = 0.13 * rain_streak(world, vec2(14.0, 64.0), 230.0, vec2(6.0, 9.0), 0.34, 1.0, 0.38);
        float middle = 0.20 * rain_streak(world, vec2(21.0, 88.0), 330.0, vec2(9.0, 13.0), 0.42, 2.0, 0.43);
        float near = 0.26 * rain_streak(world, vec2(33.0, 124.0), 440.0, vec2(12.0, 16.0), 0.50, 3.0, 0.55);
        float rain = (1.0 - (1.0 - distant) * (1.0 - middle) * (1.0 - near)) * mix(0.82, 1.08, gust);
        // Falling streaks cross the scene, but the expanding rings sit on the ground.
        float splash = sprite_in_front(uv, 255.0) ? 0.0 : rain_splash(world, water);
        return vec4(0.76, 0.88, 0.96, 1.0 - (1.0 - rain) * (1.0 - splash));
    }

    COORD vec2 grid = world * u_inv_noise_period;
    if (u_biome == 1) {
        // Slower crosswinds curl the banks and leave pockets of clear air.
        vec2 bend = texture2D(u_noise, (grid - vec2(2.6, 0.47) * time) / vec2(97.0, 74.0)).ra - 0.5;
        COORD vec2 flow = grid - vec2(4.5, 1.05) * time + bend * vec2(2.0, 4.2);
        flow.y -= 0.19 * flow.x;
        float bank = texture2D(u_noise, flow / vec2(107.0, 48.0)).r;
        float fine = texture2D(u_noise, (flow - vec2(2.2, 0.25) * time) / vec2(49.0, 16.0)).a;
        float drift = gust * smoothstep(0.25, 0.71, bank) * (0.054 + 0.10 * smoothstep(0.24, 0.75, fine));
        float distant = 0.27 * snowfall(world, vec2(29.0, 24.0), vec2(7.5, 13.0), 1.07);
        float near = 0.49 * snowfall(world, vec2(51.0, 43.0), vec2(19.5, 34.0), 1.63);
        return vec4(0.84, 0.92, 1.0, 1.0 - (1.0 - drift) * (1.0 - distant) * (1.0 - near));
    }
    if (u_biome == 2) {
        COORD vec2 flow = vec2(grid.x + 0.34 * grid.y, grid.y - 0.12 * grid.x);
        float broad = texture2D(u_noise, (flow - vec2(8.6, 1.2) * time) / vec2(108.0, 34.0) + vec2(0.17, 0.36)).a;
        float fine = texture2D(u_noise, (flow - vec2(16.0, 2.8) * time) / vec2(77.0, 13.0)).r;
        float sheet = smoothstep(0.24, 0.57, broad);
        float dust = smoothstep(0.29, 0.63, 0.6 * broad + 0.4 * fine);
        return vec4(0.82, 0.65, 0.44, 0.20 * gust * (0.57 * sheet + 0.43 * dust));
    }
    float bend = sin(world.x * 0.018 + 0.64 * time);
    float violet = texture2D(u_noise, (grid + vec2(-3.3 * time, 2.2 * bend)) / vec2(75.0, 24.0)).a;
    float cyan = texture2D(u_noise, (grid + vec2(2.4 * time, -1.6 * bend - 1.5 * time)) /
                                    vec2(52.0, 15.0) + vec2(0.49, 0.23)).r;
    float a = smoothstep(0.26, 0.61, violet);
    float b = smoothstep(0.28, 0.64, cyan);
    vec3 tint = mix(vec3(0.46, 0.38, 0.78), vec3(0.32, 0.72, 0.78), b / max(a + b, 0.001));
    return vec4(tint, 0.16 * (0.55 * a + 0.45 * b));
}
)GLSL"
#endif
R"GLSL(
void main() {
    if (texture2D(u_mask, v_uv).r < 0.5) discard;
    COORD vec2 uv = world_uv();
    COORD vec2 p = uv * u_clip_size;
    COORD vec2 noise_p = p * u_inv_noise_period;
    vec2 fog = scene_fog(uv);
    float mist = 0.0;
    if (fog.x > 0.0 || fog.y > 0.0) {
        float broad = texture2D(u_noise, noise_p / 132.0 + u_mist_broad).r;
        float fine = texture2D(u_noise, noise_p / 61.0 + u_mist_detail).a;
        mist = clamp(2.0 * (broad + 0.35 * fine) - 1.35, -1.0, 1.0);
    }
    vec3 dark = (vec3(7.0, 9.0, 13.0) + mist * 2.5) / 255.0;
    if (fog.y >= 0.98) {
        gl_FragColor = vec4(dark, 1.0);
        return;
    }

    COORD vec2 world = p + u_world;
    float cloud = 0.0;
    if (all(greaterThanEqual(p, u_sky_min)) && all(lessThan(p, u_sky_max)) &&
        all(greaterThanEqual(world, vec2(0.0))) && all(lessThan(world, u_map))) {
        float broad = texture2D(u_noise, noise_p / 240.0 + u_cloud_broad).r;
        float detail = texture2D(u_noise, noise_p / 110.0 + u_cloud_detail).a;
        float density = 0.65 * (2.0 * (broad + 0.35 * detail) - 1.35);
        cloud = 0.34 * smoothstep(0.06, 0.34, density);
    }
    float dim = fog.x * (0.61 - 0.07 * mist);
    float alpha = mix(cloud + (1.0 - cloud) * dim, 1.0, fog.y);
    // Stack the three layers and submit their premultiplied color.
    vec3 shadow = vec3(0.0, 2.0, 6.0) / 255.0;
    vec3 slate = vec3(0.0, 2.0, 7.0) / 255.0;
    vec3 rgb = mix(cloud * shadow * (1.0 - dim) + dim * slate, dark, fog.y);
    float water = 0.0;
    if (u_water_size.x > 0.0 && fog.y < 0.95 &&
        all(greaterThanEqual(world, vec2(0.0))) && all(lessThan(world, u_map))) {
        water = texture2D(u_water, (p - u_water_origin) / (24.0 * u_water_size)).r;
        if (water > 0.05 && !sprite_in_front(uv, 255.0)) {
            float a = texture2D(u_noise, noise_p / vec2(67.0, 28.0) + u_wave_a).r;
            float b = texture2D(u_noise, noise_p / vec2(39.0, 53.0) + u_wave_b).a;
            float wave = 0.6 * a + 0.4 * b;
            float sun = (1.0 - cloud) * (1.0 - fog.x) * (1.0 - fog.y);
            float ripple = smoothstep(0.45, 0.66, wave);
            float glint = smoothstep(0.58, 0.75, wave);
            float shimmer = smoothstep(0.05, 0.95, water) * sun * (0.045 * ripple + 0.14 * glint);
#ifndef PORTABLE_OVERLAY
            // The filtered water mask gives a narrow contour along the shore.
            // Two moving noise scales break it into short, shifting crests.
            if (water > 0.5 && water < 0.96) {
                COORD vec2 foam_p = (world + vec2(2.2, -1.7) * u_weather_time.x) * u_inv_noise_period;
                float flecks = texture2D(u_noise, foam_p / vec2(9.0, 5.0)).r;
                float edge = 0.69 + 0.24 * (a - b) + 0.13 * (flecks - 0.5);
                float crest = 1.0 - smoothstep(0.015, 0.10, abs(water - edge));
                float foam = crest * smoothstep(0.31, 0.69, 0.6 * flecks + 0.4 * wave);
                foam *= smoothstep(0.50, 0.57, water) * (1.0 - smoothstep(0.87, 0.96, water));
                shimmer += sun * 0.27 * foam;
                glint = max(glint, foam);
            }
#endif
            rgb = mix(rgb, mix(vec3(0.34, 0.62, 0.76), vec3(0.78, 0.91, 0.99), glint), shimmer);
            alpha += (1.0 - alpha) * shimmer;
        }
    }
)GLSL"
#ifdef DARKREIGN_PORTMASTER
R"GLSL(
    if (alpha <= 0.0) discard;
    gl_FragColor = vec4(rgb, alpha);
)GLSL"
#else
R"GLSL(
    if (u_ambient_tint.a > 0.0 && fog.y < 0.95 &&
        all(greaterThanEqual(world, vec2(0.0))) && all(lessThan(world, u_map))) {
        float dimming = u_ambient_tint.a * (1.0 - smoothstep(0.65, 0.95, fog.y));
        vec3 base = frame_rgb(uv) * (1.0 - alpha) + rgb;
        // Retain refracted detail in the framebuffer while adding colored ambient fill.
        rgb = rgb * (1.0 - dimming) + base * u_ambient_tint.rgb * (0.32 * dimming);
        alpha += (1.0 - alpha) * dimming;
    }
    float weather_alpha = 0.0;
    if (u_biome >= 1 && u_biome <= 4 && fog.y < 0.95 &&
        all(greaterThanEqual(world, vec2(0.0))) && all(lessThan(world, u_map))) {
        vec4 veil = weather_veil(world, uv, water);
        weather_alpha = veil.a * (1.0 - smoothstep(0.65, 0.95, fog.y)) * (1.0 - 0.63 * fog.x);
        rgb = rgb * (1.0 - weather_alpha) + veil.rgb * weather_alpha;
        alpha += (1.0 - alpha) * weather_alpha;
    }
    vec3 bloom = vec3(0.0);
    if (u_bloom_active != 0 && fog.y < 0.95)
        bloom = texture2D(u_bloom, v_uv).rgb * (0.26 * (1.0 - fog.y));
    if (u_filmic != 0 && any(greaterThan(bloom, vec3(0.0)))) {
        // Reserve headroom on the normalized backbuffer before additive effects stack.
        vec3 base = frame_rgb(uv) * (1.0 - alpha) + rgb;
        float peak = max(base.r, max(base.g, base.b));
        bloom *= 1.0 - 0.82 * smoothstep(0.52, 1.0, peak);
        if (weather_alpha > 0.0) {
            vec3 headroom = max(vec3(0.0), 1.0 - base) / max(bloom, vec3(0.0001));
            bloom *= min(1.0, min(headroom.r, min(headroom.g, headroom.b)));
        }
    }
    if (alpha <= 0.0 && all(equal(bloom, vec3(0.0)))) discard;
    gl_FragColor = vec4(rgb + bloom, alpha);
)GLSL"
#endif
R"GLSL(
}
)GLSL";

constexpr std::array overlay_uniform_names{
    "u_clip_size", "u_fog_origin", "u_fog_size", "u_world", "u_map", "u_sky_min", "u_sky_max",
    "u_cloud_broad", "u_cloud_detail", "u_mist_broad", "u_mist_detail",
    "u_water_origin", "u_water_size", "u_wave_a", "u_wave_b", "u_biome"};

constexpr char light_vertex[] = R"GLSL(
attribute vec2 a_position;
attribute COORD vec2 a_uv;
attribute COORD vec4 a_radial;
attribute vec4 a_color, a_style;
varying COORD vec2 v_uv;
varying COORD vec4 v_radial;
varying vec4 v_color, v_style;
void main() {
    gl_Position = vec4(a_position, 0.0, 1.0);
    v_uv = a_uv;
    v_radial = a_radial;
    v_color = a_color;
    v_style = a_style;
}
)GLSL";

constexpr char light_fragment[] = R"GLSL(
varying COORD vec4 v_radial; // XY in radii, Z inverse logical radius, W sprite depth.
varying vec4 v_color;
varying vec4 v_style; // Visibility, band width or terrain parameter, material, phase or inverse Y radius.
uniform sampler2D u_noise;
#ifndef PORTABLE_OVERLAY
uniform COORD vec2 u_reflection_phase;
#endif

// A jagged, advancing lip of sunlit soil, with dust rolling back into the
// hollow behind it. The noise coordinate is relative to the wave axis, so
// revealing another lane or scrolling never rephases an existing section.
vec4 seismic_front(vec2 p, vec2 forward, float offset, float extent, float time, bool object) {
    float along = dot(p, vec2(-forward.y, forward.x));
    float across = dot(p, forward);
    if (abs(along) > extent || abs(across) > 15.0) discard;
    float s = along + offset;
    vec2 strata = texture2D(u_noise, vec2(s * 0.009, time * 0.375)).ra;
    vec2 edge = texture2D(u_noise, vec2(s * 0.035, time * 0.625)).ra;
    float d = across + (strata.x - 0.5) * 8.5 + (edge.x - 0.5) * 5.3;
    float height = 3.4 + 6.4 * strata.y + 2.4 * edge.y;
    float face = smoothstep(-height, -0.5 * height, d) * (1.0 - smoothstep(0.0, 1.6, d));
    float rim = 1.0 - smoothstep(0.0, 1.3 + 2.8 * edge.y, abs(d - 0.65));
    float grit = texture2D(u_noise, vec2(s * 0.083, d * 0.075 - time)).a;
    float dust = (1.0 - smoothstep(0.0, 10.0, abs(d + 3.0))) * (0.26 + 0.54 * grit);
    float glint = smoothstep(0.40, 0.80, edge.y * 0.75 + grit * 0.5);
    vec3 earth = mix(vec3(0.093, 0.048, 0.023), vec3(0.58, 0.30, 0.13), grit * grit);
    vec3 color = mix(vec3(0.73, 0.55, 0.34), earth, face);
    color += vec3(1.0, 0.41, 0.075) * face * glint * smoothstep(-4.0, 0.0, d);
    color = mix(color, mix(vec3(0.47, 0.26, 0.12), vec3(1.0, 0.82, 0.46), glint), rim);
    float end_fade = 1.0 - smoothstep(extent - 5.0, extent, abs(along));
    float body = max(face, rim);
    // Keep a bright crest and a translucent wash on the struck sprite.
    // The deep cut in the ground belongs exclusively to the scar pass.
    float opacity = object ? max(dust * 0.57, max(0.58 * face, 0.94 * rim)) : max(dust, body);
    return vec4(color, opacity * end_fade);
}

// Broken, branching seams left in the earth. These stay fixed as the
// front advances. Vary their angle and length so they don't form stripes.
vec4 fracture(vec2 p, vec2 forward, float age, float seed) {
    vec2 side = vec2(-forward.y, forward.x);
    float x = dot(p, side), y = dot(p, forward);
    float along = x + (seed - 0.5) * y;
    vec2 ridge = texture2D(u_noise, vec2(along * 0.033 + seed, seed * 1.71)).ra;
    float tear = y - (seed - 0.5) * x * 1.55 + (ridge.x - 0.5) * 5.0 + (ridge.y - 0.5) * 2.1;
    float ends = 1.0 - smoothstep(2.4, 6.5 + 3.0 * seed, abs(along));
    float fresh = 1.0 - smoothstep(0.0, 0.28, age);
    float gap = ends * (0.38 + fresh * (0.55 + 1.3 * ridge.y));
    float depth = 1.0 - smoothstep(gap - 0.31, gap + 0.60, abs(tear));
    float lip = 1.0 - smoothstep(0.0, 1.1 + fresh * 1.3, abs(tear - gap));
    float grit = texture2D(u_noise, p * 0.078 + vec2(seed, -seed)).a;
    float loose = (1.0 - smoothstep(0.5, 6.5, abs(tear))) * smoothstep(0.44, 0.81, grit);
    vec3 rock = mix(vec3(0.23, 0.15, 0.095), vec3(0.89, 0.74, 0.49), grit);
    vec3 color = mix(rock * (0.54 + 0.67 * lip), vec3(0.11, 0.063, 0.039), depth);
    float opacity = ends * max(depth * (0.66 + 0.34 * fresh), max(lip * 0.46, loose * 0.70));
    return vec4(color, opacity * (1.0 - smoothstep(0.12, 1.0, age)));
}

void main() {
    if (texture2D(u_mask, v_uv).r < 0.5) discard;
    COORD vec2 uv = world_uv();
    if (sprite_in_front(uv, v_radial.w)) discard;
    if (v_style.x > 0.5) {
        vec2 flags = terrain_flags(uv);
        if (flags.y < 0.5 || (v_style.x > 1.5 && flags.x < 0.5) || (v_style.z < -1.5 && flags.x > 0.5)) discard;
    }
    COORD vec2 radial = v_radial.xy;
    if (u_shake != vec2(0.0)) {
        COORD vec2 inverse_radii = vec2(v_radial.z);
        if (v_style.z < 0.5) inverse_radii.y = v_style.w;
        radial += (uv - v_uv) * u_clip_size * inverse_radii;
    }
    float r2 = dot(radial, radial);
    if (v_style.z > -3.5 && r2 >= 1.0) discard;
    float shroud = scene_fog(uv).y;
    if (shroud >= 0.95) discard;
    if (v_style.z < -5.5) {
        if (r2 >= 1.0) discard;
        float phase = v_style.y;
        if (v_style.z < -6.5) {
            vec2 axis = vec2(cos(phase), sin(phase));
            vec2 leaf = vec2(dot(radial, axis), dot(radial, vec2(-axis.y, axis.x)));
            float edge = 1.0 - smoothstep(0.52, 1.0, abs(leaf.x) + 1.75 * abs(leaf.y));
            gl_FragColor = vec4(v_color.rgb * (leaf.y < 0.0 ? 1.0 : 0.55), edge * v_color.a * (1.0 - shroud));
        } else {
            // Streaks of powder roll along the ground in a passing gust.
            vec2 p = vec2(radial.x, radial.y - 0.24 * radial.x);
            float bend = texture2D(u_noise, vec2(p.x * 0.26 - phase, phase)).r;
            p.y += (bend - 0.5) * 0.48;
            vec2 wisps = texture2D(u_noise, p * vec2(0.35, 1.42) - vec2(phase, 0.17 * phase)).ra;
            float body = 1.0 - smoothstep(0.04, 0.92, r2);
            float fine = smoothstep(0.45, 0.77, wisps.x * 0.73 + wisps.y * 0.27);
            gl_FragColor = vec4(v_color.rgb, v_color.a * body * (0.13 + fine) * (1.0 - shroud));
        }
        return;
    }
    if (v_style.z < -4.5) {
        vec2 q = vec2(dot(radial, v_color.xy), dot(radial, vec2(-v_color.y, v_color.x)));
        float rock = max(abs(q.x + 0.28 * q.y), abs(q.y) * 1.25 + abs(q.x) * 0.38);
        float edge = 1.0 - smoothstep(0.55, 0.89, rock);
        float sun = 1.0 - smoothstep(-0.24, 0.08, radial.y + radial.x * 0.41 + 0.43 * q.x);
        vec3 light = mix(vec3(0.71, 0.44, 0.21), vec3(1.0, 0.89, 0.67), v_color.z);
        vec3 rock_color = mix(vec3(0.17, 0.094, 0.051), light, sun);
        if (v_style.y > 0.5) {
            // Hot fragments of the HQ cool as they tumble away from the core.
            vec3 metal = mix(vec3(0.095, 0.067, 0.052), vec3(0.37, 0.31, 0.28), sun);
            rock_color = metal + vec3(1.0, 0.36, 0.025) * v_color.z * smoothstep(0.08, 0.57, q.x);
        }
        gl_FragColor = vec4(rock_color, edge * v_color.a * (1.0 - shroud));
        return;
    }
    if (v_style.z < -3.5) {
        vec2 p = radial / vec2(v_radial.z, v_style.w);
        vec4 crest = seismic_front(p, v_color.xy, v_color.z, v_color.w, v_style.y, sprite_in_front(uv, 255.0));
        gl_FragColor = vec4(crest.rgb, crest.a * (1.0 - shroud));
        return;
    }
    if (v_style.z < -2.5) {
        vec4 fault = fracture(radial / v_radial.z, v_color.xy, v_style.y, v_color.z);
        gl_FragColor = vec4(fault.rgb, fault.a * (1.0 - shroud));
        return;
    }
    if (v_style.z < -1.5) {
        // Stretch the coarse noise along rays from the impact. A second,
        // fixed detail field breaks up the soot and picks out cooling coals.
        float d = sqrt(r2);
        vec2 phase = vec2(v_style.y, 0.71 * v_style.y);
        float rays = texture2D(u_noise, radial * (0.76 / (0.22 + d)) + phase).r;
        vec2 detail = texture2D(u_noise, radial * 1.83 + phase.yx).ra;
        float edge = d + (0.5 - rays) * 0.58 + (0.5 - detail.x) * 0.31;
        float ash = (1.0 - smoothstep(0.15, 0.77, edge)) * (0.73 + 0.27 * detail.y);
        float grit = smoothstep(0.61, 0.88, detail.x) * smoothstep(0.43, 0.77, rays);
        float cover = max(ash, 0.62 * grit) * (1.0 - smoothstep(0.76, 1.0, d));
        float coals = smoothstep(0.58, 0.82, detail.y) * (1.0 - smoothstep(0.24, 0.66, edge));
        vec3 color = vec3(0.055, 0.042, 0.039) + vec3(0.19, 0.13, 0.08) * grit;
        color += v_color.rgb * (0.09 * ash + 1.13 * coals);
        gl_FragColor = vec4(color, v_color.a * cover * (1.0 - shroud));
        return;
    }
    float falloff = 1.0 - r2;
    falloff *= falloff;
    if (v_style.y > 0.0) {
        float band = (1.0 - sqrt(r2)) / v_style.y;
        if (band >= 1.0) discard;
        falloff = smoothstep(0.0, 1.0, 1.0 - abs(2.0 * band - 1.0));
    }
    float alpha = v_color.a * falloff * (1.0 - shroud);
#ifndef PORTABLE_OVERLAY
    if (v_style.z < -0.5) {
        // Reflect the light's tint, never framebuffer colors from a bank or a hidden unit.
        COORD vec2 p = uv * u_clip_size;
        float streak = texture2D(u_noise, p / vec2(88.0, 15.0) + u_reflection_phase).a;
        alpha *= smoothstep(0.46, 0.78, streak);
    }
#endif
    if (v_style.z > 0.5) {
        float billow = texture2D(u_noise, radial * 0.24 + vec2(v_style.w, -v_style.w * 0.6)).r;
        float density = mix(0.36, 1.0, smoothstep(0.22, 0.77, billow));
        // Smoke thins over bright flames. Dust and vent plumes have their
        // own tint and don't need to sample the underlying framebuffer.
        alpha *= v_style.z > 1.5 ? density : density * density * smoke_transmission(uv);
    }
    gl_FragColor = vec4(v_color.rgb, alpha);
}
)GLSL";

constexpr char shake_fragment[] = R"GLSL(
void main() {
    if (texture2D(u_mask, v_uv).r < 0.5) discard;
    gl_FragColor = vec4(frame_rgb(world_uv()), 1.0);
}
)GLSL";

constexpr char blast_vertex[] = R"GLSL(
attribute vec2 a_position;
attribute COORD vec3 a_uv; // Clip UV and sprite depth.
attribute COORD vec4 a_radial; // XY in radii, ZW inverse logical radii.
attribute vec4 a_blast; // Age, noise seed, kind, intensity.
varying COORD vec2 v_uv;
varying COORD vec4 v_radial;
varying vec4 v_blast;
varying float v_depth;
void main() {
    gl_Position = vec4(a_position, 0.0, 1.0);
    v_uv = a_uv.xy;
    v_depth = a_uv.z;
    v_radial = a_radial;
    v_blast = a_blast;
}
)GLSL";

constexpr char blast_fragment[] = R"GLSL(
uniform sampler2D u_noise;
varying float v_depth;
)GLSL"
#ifndef DARKREIGN_PORTMASTER
R"GLSL(
uniform int u_filmic;
)GLSL"
#endif
R"GLSL(
varying COORD vec4 v_radial;
varying vec4 v_blast;

COORD vec2 lens_sample(COORD vec2 uv, COORD vec2 offset) {
    COORD vec2 sample_uv = safe_world_sample(uv, offset);
    return terrain_visible(sample_uv) && !sprite_in_front(sample_uv, v_depth) ? sample_uv : uv;
}

// The entire pillar breaks up into one fireball. Expand the sampling
// coordinates with the flame front, then let the hot pockets roll upward.
vec4 headquarters_fireball(vec2 p, float t, vec2 phase) {
    float growth = 1.0 - pow(1.0 - t, 4.0);
    // Ignite near the deck. The lower half is foreshortened against the
    // ground while the plume is free to rise as it cools.
    float dy = p.y - (0.45 - 0.23 * t);
    float height = dy > 0.0 ? 0.45 + 0.21 * t : 0.87 + 0.07 * growth;
    vec2 q = vec2(p.x / (0.25 + 0.53 * growth), dy / height);
    float d = length(q);
    if (d >= 1.18) return vec4(0.0);
    vec2 flow = q * (1.0 - 0.32 * t) + vec2(0.0, t * 0.55);
    vec2 curl = texture2D(u_noise, phase + flow * 0.38).ra - 0.5;
    vec2 flame = texture2D(u_noise, phase.yx + flow * 0.73 + curl * 0.18).ra;
    float grit = texture2D(u_noise, flow * 1.95 - phase + 0.12 * flame).r;
    float billow = curl.x * 0.44 + (flame.x - 0.50) * 0.33 + (grit - 0.50) * 0.16;
    float edge = d - billow;
    float body = (1.0 - smoothstep(0.52, 0.90, edge)) * (1.0 - smoothstep(0.92, 1.16, d));
    float heat = 1.10 - 0.80 * d - 0.99 * t + billow + (flame.y - 0.5) * 0.48;
    vec3 color = mix(vec3(0.10, 0.075, 0.068), vec3(0.98, 0.15, 0.02), smoothstep(0.06, 0.26, heat));
    color = mix(color, vec3(1.0, 0.59, 0.08), smoothstep(0.27, 0.48, heat));
    color = mix(color, vec3(1.0, 0.98, 0.82), smoothstep(0.48, 0.82, heat));
    float fade = 1.0 - smoothstep(0.46, 1.0, t);
    float hot = smoothstep(0.13, 0.53, heat);
    float glow = (1.0 - smoothstep(0.20, 1.16, d)) * (1.0 - smoothstep(0.08, 0.55, t));
    vec3 light = color * body * (0.82 + 0.34 * hot) + vec3(0.39, 0.16, 0.035) * glow;
    return vec4(light, body * 0.86) * fade;
}

vec4 headquarters_burst(vec2 p, float age, vec2 phase, float strength, bool on_sprite) {
    float x = abs(p.x);
    float lift = smoothstep(0.0, 0.215, age);
    float stretch = smoothstep(0.20, 0.29, age);
    float expand = smoothstep(0.335, 0.515, age);
    float burst = smoothstep(0.50, 0.595, age);
    if (x > 0.29 + 0.45 * expand + 0.26 * burst) discard;

    // A round, charged core clears the wreck before it stretches in both
    // directions. Its bottom stays planted at +.70 as the column widens.
    vec2 orb = p - vec2(0.0, 0.66 - 0.69 * lift);
    float radius = 0.048 + 0.036 * lift;
    float distance_to_orb = length(orb) / radius;
    float charge = smoothstep(0.0, 0.05, age) * (1.0 - smoothstep(0.19, 0.30, age));
    float ball = 1.0 - smoothstep(0.61, 0.97, distance_to_orb);
    float corona = 1.0 - smoothstep(0.55, 2.85, distance_to_orb);
    vec3 light = charge * (vec3(1.0, 1.0, 0.97) * ball + vec3(0.12, 0.72, 1.0) * corona * corona);

    if (stretch > 0.0 && burst < 1.0) {
        float top = smoothstep(-0.09, 0.16, orb.y + 0.81 * stretch);
        float base = -0.03 + 0.73 * stretch;
        float width = 0.021 + 0.076 * expand;
        float mantle = 0.066 + 0.212 * expand;
        // Project both sides of a tapered cylinder onto the tilted ground.
        // Each ray meets the near wall, the core and the rear wall at
        // different heights. The visible lip follows the near intersection.
        float u = p.x / (1.0 + 0.13 * p.y);
        float wall = sqrt(max(0.0, mantle * mantle - u * u));
        float depth = 0.48 * wall;
        float nearY = p.y - depth;
        float farY = p.y + depth;
        float front = 1.0 - smoothstep(base - 0.032, base + 0.02, nearY);
        float back = 1.0 - smoothstep(base - 0.05, base + 0.03, farY);
        float face = sqrt(max(0.0, width * width - u * u));
        float cap = 1.0 - smoothstep(base - 0.013, base + 0.019, p.y - 0.48 * face);
        vec2 flow = vec2(u * 1.55, nearY * 0.31 + age * 1.46);
        vec2 vapor = texture2D(u_noise, phase + flow).ra;
        float core = 1.0 - smoothstep(0.62, 1.20, abs(u) / width + (vapor.x - 0.5) * 0.43);
        float halo = 1.0 - smoothstep(0.0, mantle * 1.60, abs(u));
        float rim = abs(abs(u) - mantle + (vapor.y - 0.5) * 0.022);
        float shell = 1.0 - smoothstep(0.0, 0.021, rim);
        float filaments = smoothstep(0.50, 0.86, vapor.x) * (1.0 - smoothstep(0.54, 1.02, abs(u) / mantle));
        vec3 tint = mix(vec3(0.19, 0.68, 1.0), vec3(1.0, 0.36, 0.045), smoothstep(0.31, 0.42, age));
        vec3 beam = vec3(1.0, 0.98, 0.88) * core * cap;
        beam += tint * (halo * halo * (0.32 * front + 0.68 * back) + filaments * front);
        beam += expand * front * (tint * (1.0 - smoothstep(0.0, 0.093, rim)) * 0.52 +
                                  vec3(1.0, 0.65, 0.21) * shell);
        float clearance = on_sprite ? 1.0 - smoothstep(base - 0.12, base, nearY) : 1.0;
        light += beam * top * stretch * clearance;

        // A thin, inclined arc travels up around the pressure envelope.
        vec2 ring = vec2(p.x, (p.y - 0.49 + 0.88 * expand + 0.15 * p.x) * 3.9);
        float band = abs(length(ring) - (0.16 + 0.48 * expand));
        float near_side = smoothstep(-0.22, 0.20, ring.y);
        float streak = 1.0 - smoothstep(0.0, 0.027, band);
        float sweep = smoothstep(0.33, 0.39, age) * (1.0 - smoothstep(0.46, 0.54, age));
        light += vec3(0.95, 0.90, 0.72) * streak * sweep * mix(0.24, 0.85, near_side);
    }
    vec4 result = vec4(light, min(0.91, max(light.r, light.b) * 0.68));
    if (age > 0.50)
        result = mix(result, headquarters_fireball(p, (age - 0.50) * 2.0, phase), burst);
    // The projected foot stays in the wreck after the upper column
    // ignites. Keep its light and outward-running pressure rim on terrain.
    if (!on_sprite && age > 0.265 && age < 0.85 && p.y > 0.36) {
        float impact = smoothstep(0.485, 0.635, age);
        float reach = 0.075 + 0.23 * expand + 0.25 * impact;
        vec2 ground = vec2(p.x, (p.y - 0.70) / 0.44);
        float d = length(ground);
        vec2 grit = texture2D(u_noise, phase + ground * 0.83 - vec2(0.0, age * 0.54)).ra;
        float edge = d - reach + (grit.x - 0.5) * (0.04 + 0.16 * impact);
        float rim = 1.0 - smoothstep(0.0, 0.014 + 0.066 * impact, abs(edge));
        float shore = 1.0 - smoothstep(-0.11, 0.115, abs(edge));
        float flare = 1.0 - smoothstep(0.0, reach + 0.13, d);
        float facing = smoothstep(-0.06, 0.06, ground.y);
        float glow = smoothstep(0.265, 0.31, age) * (1.0 - smoothstep(0.51, 0.85, age));
        vec3 tint = mix(vec3(0.23, 0.69, 1.0), vec3(1.0, 0.32, 0.036), smoothstep(0.31, 0.42, age));
        vec3 lip = mix(0.30, 1.0, facing) * (vec3(1.0, 0.85, 0.55) * rim + tint * shore);
        result.rgb += glow * (lip * (0.48 + 0.78 * grit.y) + tint * flare);
    }
    return result * strength;
}
)GLSL"
// Keep the individual GLSL literals within MSVC's length limit.
R"GLSL(
void main() {
    if (texture2D(u_mask, v_uv).r < 0.5) discard;
    COORD vec2 uv = world_uv();
    if (sprite_in_front(uv, v_depth)) discard;
    vec2 terrain = terrain_flags(uv);
    if (terrain.y < 0.5) discard;
    vec2 fog = scene_fog(uv);
    if (fog.y >= 0.95) discard;

    COORD vec2 radial = v_radial.xy + (uv - v_uv) * u_clip_size * v_radial.zw;
    float d = length(radial);
    float age = v_blast.x, seed = v_blast.y;
    float strength = v_blast.w * (1.0 - fog.y) * (1.0 - 0.6 * fog.x);
    vec2 phase = vec2(seed, seed * 0.73);
    if (v_blast.z > 10.5) {
        gl_FragColor = headquarters_burst(radial, age, phase, strength, sprite_in_front(uv, 254.0));
        return;
    }
    if (v_blast.z > 8.5) { // A commissioning sweep rises from the foundation to the roof.
        float rise = age * (2.0 - age);
        float dy = radial.y - mix(0.76, -0.84, rise);
        float width = mix(0.94, 0.55, rise);
        float rim = length(vec2(radial.x / width, dy * 5.2));
        float edge = smoothstep(0.0, 0.09, age) * (1.0 - smoothstep(0.48, 1.0, age));
        float band = abs(rim - 0.91);
        float line = 1.0 - smoothstep(0.015, 0.145, band);
        float halo = 1.0 - smoothstep(0.02, 0.44, band);
        float bars = texture2D(u_noise, vec2(radial.x * 2.8, 0.17)).a;
        float curtain = smoothstep(0.49, 0.82, bars) * (1.0 - smoothstep(0.1, 0.78, dy)) *
                        smoothstep(-0.02, 0.12, dy) * (1.0 - smoothstep(0.6, 0.95, abs(radial.x) / width));
        vec3 tint = v_blast.z > 9.5 ? vec3(0.28, 0.85, 1.0) : vec3(1.0, 0.71, 0.32);
        float glow = (0.32 * line + 0.12 * halo + 0.18 * curtain) * edge * strength;
        gl_FragColor = vec4(mix(tint, vec3(1.0), 0.36 * line) * glow, 0.0);
        return;
    }
    if (v_blast.z > 5.5) {
        float fade = (1.0 - smoothstep(0.52, 1.0, age)) * (1.0 - smoothstep(0.86, 1.0, d));
        float core = 0.0, halo = 0.0;
        vec3 tint;
        if (v_blast.z < 6.5) { // Medic: three rising mint crosses, staggered in time.
            tint = vec3(0.22, 1.0, 0.57);
            for (int i = 0; i < 3; ++i) {
                float t = age * 1.35 - float(i) * 0.19;
                float x = (float(i) - 1.0) * 0.44 + 0.09 * sin(seed * 6.28 + t * 5.0);
                vec2 p = abs((radial - vec2(x, 0.48 - 1.24 * t)) / v_radial.zw);
                float cross_d = max(max(p.x, p.y) - 2.1, min(p.x, p.y) - 0.51);
                float pulse = smoothstep(0.0, 0.13, t) * (1.0 - smoothstep(0.54, 1.0, t));
                core += pulse * (1.0 - smoothstep(-0.32, 0.46, cross_d));
                halo += pulse * (1.0 - smoothstep(0.8, 5.8, length(p)));
            }
        } else if (v_blast.z < 7.5) { // Mechanic: a segmented ring on the ground, below all sprites.
            tint = vec3(1.0, 0.59, 0.16);
            vec2 p = vec2(radial.x, (radial.y - 0.31) * 1.72);
            float angle = atan(p.y, p.x + 0.00001) + age * 2.8 + seed * 6.28;
            float band = abs(length(p) - mix(0.88, 0.62, age));
            float segment = smoothstep(-0.45, 0.0, cos(angle * 6.0));
            core = segment * (1.0 - smoothstep(0.01, 0.094, band));
            halo = (0.3 + 0.7 * segment) * (1.0 - smoothstep(0.0, 0.23, band));
        } else { // Amper: paired violet coils climbing in opposite phases.
            tint = vec3(0.73, 0.37, 1.0);
            float turn = radial.y * 5.2 + age * 8.0 + seed * 6.28;
            float strand = abs(abs(radial.x) - abs(0.52 * sin(turn)));
            float sweep = 1.0 - smoothstep(0.13, 0.67, abs(radial.y - 0.56 + age * 1.36));
            core = sweep * (1.0 - smoothstep(0.012, 0.108, strand));
            halo = sweep * (1.0 - smoothstep(0.04, 0.32, strand));
        }
        vec3 glow = tint * (0.42 * core + 0.20 * halo) + vec3(0.22 * core);
        gl_FragColor = vec4(glow * (fade * strength), 0.0);
        return;
    }
    if (v_blast.z > 4.5) { // ElectricArc: flicker at roughly 20 Hz.
        if (d >= 1.0) discard;
        float strike = floor(age * v_blast.w * 20.0);
        vec2 tick = phase + vec2(strike * 0.119, strike * 0.091);
        float angle = atan(radial.y, radial.x + 0.00001);
        float warp = texture2D(u_noise, vec2(d * 0.83, angle * 0.16) + tick).r;
        float detail = texture2D(u_noise, radial * 1.8 + tick.yx).a;
        float ray = abs(sin(3.0 * angle + 1.7 * warp + d * 1.4 + strike * 0.63 + 4.0 * seed));
        float ridge = ray + (detail - 0.5) * 0.48;
        float core = 1.0 - smoothstep(0.035, 0.21, ridge);
        float halo = 1.0 - smoothstep(0.11, 0.52, ridge);
        float envelope = (1.0 - smoothstep(0.18, 1.0, age)) * (1.0 - smoothstep(0.70, 1.0, d));
        float glow = (core * 0.72 + halo * 0.20) * envelope * (1.0 - fog.y);
        vec3 color = mix(vec3(0.45, 0.88, 1.0), vec3(0.88, 0.98, 1.0), core);
        gl_FragColor = vec4(color * glow, 0.0); // Premultiplied blending adds emission at zero opacity.
        return;
    }
    if (v_blast.z > 3.5) { // VortexLens: rotating event horizon and plasma.
        if (d >= 1.0) discard;
        COORD vec2 dir = radial / max(d, 0.035);
        vec2 tangent = vec2(-dir.y, dir.x);
        float horizon = smoothstep(0.17, 0.58, d) * (1.0 - smoothstep(0.67, 1.0, d));
        COORD vec2 offset = (dir * 8.5 + tangent * 8.0) * (horizon * v_blast.w) / u_clip_size;
        COORD vec2 green = lens_sample(uv, offset);
#ifdef PORTABLE_OVERLAY
        // Two channel samples on handhelds; preserve a visible cyan/violet split.
        vec3 color = frame_rgb(green);
        color.r = frame_rgb(lens_sample(uv, offset * 1.22)).r;
#else
        vec3 color = vec3(frame_rgb(lens_sample(uv, offset * 1.22)).r, frame_rgb(green).g,
                          frame_rgb(lens_sample(uv, offset * 0.78)).b);
#endif
        float c = cos(age), s = sin(age);
        COORD vec2 spin = mat2(c, -s, s, c) * radial;
        // All offsets wrap by whole texture periods as the clock cycles.
        // Keep the eye clear and let the existing plasma rim break up.
        COORD float clock_phase = seed;
        float n1 = texture2D(u_noise, spin * 0.67 + vec2(clock_phase, -clock_phase)).r;
        float n2 = texture2D(u_noise, spin * 1.41 - vec2(clock_phase)).a;
        float tendril = smoothstep(0.36, 0.80, 0.63 * n1 + 0.37 * n2);
        float rim = 1.0 - smoothstep(0.025, 0.22, abs(d - 0.67 + (n1 - 0.5) * 0.14));
        float pulse = 0.80 + 0.20 * sin(seed * 18.84956);
        float alpha = horizon * 0.62 * strength;
        vec3 plasma = mix(vec3(0.45, 0.25, 1.0), vec3(0.35, 0.95, 1.0), n2);
        vec3 emission = plasma * (rim * (0.14 + 0.60 * tendril) * pulse);
        // Advect flecks down the spiral. Equal steps of the clock cover
        // more radial distance as they approach the eye.
        COORD float turn = atan(spin.y, spin.x + 0.00001) * 0.15915494 - 0.86 * d;
        COORD float infall = d * (0.20 + 0.80 * d) + clock_phase;
        float arm = smoothstep(0.10, 0.98, cos(18.84956 * turn + (n1 - 0.5) * 1.6));
        float spiral = smoothstep(0.12, 0.32, d) * (1.0 - smoothstep(0.60, 0.94, d));
        vec2 streak = texture2D(u_noise, vec2(turn * 5.0, infall * 8.0)).ra;
        float sparks = smoothstep(0.72, 0.94, streak.x) * (0.44 + 0.56 * streak.y);
        emission += (plasma * (0.055 + 0.22 * streak.y) * arm +
                     vec3(0.68, 0.93, 1.0) * sparks * (0.27 + 0.66 * arm)) * spiral;
        gl_FragColor = vec4(color * alpha + emission * strength, alpha);
        return;
    }
    if (v_blast.z > 1.5 && v_blast.z < 2.5) { // HeatHaze
        if (d >= 1.0) discard;
        float fade = 1.0 - smoothstep(0.15, 1.0, age);
        float plume = 1.0 - smoothstep(0.25, 1.0, d);
        vec2 noise = texture2D(u_noise, radial * vec2(0.34, 0.42) + phase + vec2(0.0, age * 3.2)).ra;
        COORD vec2 offset = (noise * 2.0 - 1.0) * vec2(4.0, 5.5) * (v_blast.w * fade * plume) / u_clip_size;
        COORD vec2 sample_uv = lens_sample(uv, offset);
        if (sample_uv == uv) discard;
        float alpha = plume * fade * (1.0 - fog.y);
        gl_FragColor = vec4(frame_rgb(sample_uv) * alpha, alpha);
        return;
    }
    if (v_blast.z > 0.5) { // Shockwave or VortexShockwave (pure refraction)
        if (d >= 1.125 || d <= 0.56) discard;
        float noise = texture2D(u_noise, radial * 0.44 + phase).r;
        float band = smoothstep(0.56, 0.81, d) * (1.0 - smoothstep(0.94, 1.125, d));
        band *= mix(0.85, 1.0, noise);
        COORD vec2 dir = normalize(radial);
        float decay = 1.0 - smoothstep(0.0, 1.0, age);
        float strength_px = 14.0 * v_blast.w * decay;
        COORD vec2 offset = dir * (band * strength_px) / u_clip_size;
        COORD vec2 uv_g = lens_sample(uv, offset);
        float end_fade = 1.0 - smoothstep(0.65, 1.0, age);
        float alpha = uv_g == uv ? 0.0 : band * end_fade * (1.0 - fog.y);
        if (alpha <= 0.0) discard;
        COORD vec2 uv_r = safe_world_sample(uv, offset * 1.22);
        COORD vec2 uv_b = safe_world_sample(uv, offset * 0.78);
        if (!terrain_visible(uv_r) || sprite_in_front(uv_r, v_depth)) uv_r = uv_g;
        if (!terrain_visible(uv_b) || sprite_in_front(uv_b, v_depth)) uv_b = uv_g;
        vec3 refracted = vec3(frame_rgb(uv_r).r, frame_rgb(uv_g).g, frame_rgb(uv_b).b) * alpha;
        gl_FragColor = vec4(refracted, alpha);
        return;
    }

    if (d >= 1.16) discard;
    vec2 direction = radial / max(d, 0.12);
    // Sample inward and downwind so the turbulent pattern moves outward and up.
    vec2 flow = radial - direction * age * min(d, 0.42) + vec2(0.0, 0.37 * age);
    float n1 = texture2D(u_noise, flow * 0.42 + phase).r;
    float n2 = texture2D(u_noise, flow * 1.08 - phase.yx + vec2(0.13, 0.41)).a;
    float fbm = 0.65 * n1 + 0.35 * n2;
    float density = 1.0 - smoothstep(0.15, 1.0, d + (fbm - 0.5) * 0.42);
    density *= 1.0 - smoothstep(0.99, 1.16, d);
    float heat = clamp(density * (1.35 - 1.15 * age) + (fbm - 0.45) * 0.45, 0.0, 1.0);
    vec3 charcoal = vec3(0.13, 0.11, 0.10);
    vec3 color = mix(charcoal, vec3(0.82, 0.15, 0.03), smoothstep(0.18, 0.26, heat));
    color = mix(color, vec3(1.0, 0.52, 0.10), smoothstep(0.38, 0.50, heat));
    color = mix(color, vec3(1.0, 0.97, 0.84), smoothstep(0.71, 0.85, heat));
    float hot = smoothstep(0.29, 0.49, heat);
    float fade = 1.0 - smoothstep(0.65, 1.0, age);
    float alpha = min(1.0, strength) * density * fade * mix(0.84, 0.16, hot);
    vec3 emission = strength * fade * density * hot * color * mix(0.67, 1.20, heat);
    vec3 out_rgb = color * alpha + emission;
)GLSL"
#ifndef DARKREIGN_PORTMASTER
R"GLSL(
    if (u_filmic != 0) {
        // Compress dome highlights before the normalized framebuffer can clip them.
        vec3 base = frame_rgb(uv) * (1.0 - alpha);
        vec3 combined = base + out_rgb;
        float peak = max(combined.r, max(combined.g, combined.b));
        float excess = max(0.0, peak - 0.82);
        float shoulder = 0.82 + excess / (1.0 + 5.6 * excess);
        out_rgb = max(vec3(0.0), combined * min(1.0, shoulder / max(peak, 0.001)) - base);
    }
)GLSL"
#endif
R"GLSL(
    gl_FragColor = vec4(out_rgb, alpha);
}
)GLSL";

#ifndef DARKREIGN_PORTMASTER
constexpr char grade_fragment[] = R"GLSL(
uniform sampler2D u_composite;
uniform COORD vec2 u_copy_origin, u_copy_size, u_drawable_game_size;
uniform int u_biome, u_filmic;
uniform COORD vec4 u_emp_pulse;
uniform float u_emp_kind;

vec3 composite_sample(COORD vec2 copy_uv, COORD vec2 offset, float layer, vec3 fallback) {
    COORD vec2 scale = u_drawable_game_size / u_copy_size;
    COORD vec2 target = copy_uv + offset * scale * vec2(1.0, -1.0);
    if (any(lessThan(target, vec2(0.0))) || any(greaterThanEqual(target, vec2(1.0)))) return fallback;
    target = (floor(target * u_copy_size) + 0.5) / u_copy_size;
    COORD vec2 screen = v_uv + (target - copy_uv) / scale * vec2(1.0, -1.0);
    COORD vec2 world = world_uv_at(screen);
    // Keep channel separation within the same layer. Otherwise the final
    // interference pass can pull the already-composited ground over a hull.
    if (texture2D(u_mask, screen).r < 0.5 || texture2D(u_mask, world).r != layer ||
        !terrain_visible(world) || scene_fog(world).y >= 0.5)
        return fallback;
    return texture2D(u_composite, target).rgb;
}

void main() {
    COORD vec2 world = world_uv();
    float shroud = scene_fog(world).y;
    if (texture2D(u_mask, v_uv).r < 0.5 || shroud >= 0.95) discard;
    COORD vec2 copy_uv = (gl_FragCoord.xy - u_copy_origin) / u_copy_size;
    vec3 rgb = texture2D(u_composite, copy_uv).rgb;
    float age = u_emp_pulse.z;
    if (u_emp_pulse.w > 0.0 && age > 0.0 && age < 1.0 && shroud < 0.5 && terrain_visible(world)) {
        COORD vec2 radial = (world - u_emp_pulse.xy) * u_clip_size;
        float radius = length(radial);
        float ring = 1.0 - smoothstep(0.018, 0.22, abs(radius / length(u_clip_size) - age * 1.15));
        if (ring > 0.0) {
            float envelope = (1.0 - smoothstep(0.0, 1.0, age)) * smoothstep(0.0, 0.045, age);
            float crest = ring * envelope * u_emp_pulse.w;
            COORD vec2 jitter = vec2(0.0);
            if (u_emp_kind > 0.5)
                jitter.x = sin(gl_FragCoord.y * 1.35 + age * 48.0) * (4.0 * crest / u_clip_size.x);
            COORD vec2 split = radial / max(radius, 1.0) * (10.0 * crest) / u_clip_size;
            float layer = texture2D(u_mask, world).r;
            vec3 separated = vec3(composite_sample(copy_uv, jitter + split, layer, rgb).r,
                                  composite_sample(copy_uv, jitter, layer, rgb).g,
                                  composite_sample(copy_uv, jitter - split, layer, rgb).b);
            rgb = mix(rgb, separated, clamp(2.0 * crest, 0.0, 1.0));
            if (u_emp_kind > 0.5)
                rgb += vec3(0.32, 0.78, 1.0) * (0.105 * crest);
        }
    }
    if (u_filmic == 0) {
        gl_FragColor = vec4(rgb, 1.0);
        return;
    }
    float luma = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    vec3 shadows = vec3(1.0), highlights = vec3(1.0);
    if (u_biome == 1) { shadows = vec3(0.48, 1.16, 1.72); highlights = vec3(0.83, 1.08, 1.28); }
    if (u_biome == 2) { shadows = vec3(1.54, 0.78, 0.46); highlights = vec3(1.30, 1.09, 0.70); }
    if (u_biome == 3) { shadows = vec3(0.52, 1.20, 1.37); highlights = vec3(1.12, 1.32, 0.62); }
    if (u_biome == 4) { shadows = vec3(1.18, 0.82, 1.81); highlights = vec3(0.79, 1.36, 1.52); }
    float source_peak = max(rgb.r, max(rgb.g, rgb.b));
    float contrast = mix(1.11, 1.0, smoothstep(0.72, 0.93, source_peak));
    vec3 graded = clamp((rgb - 0.5) * contrast + 0.5, 0.0, 1.0);
    graded *= mix(shadows, highlights, smoothstep(0.15, 0.78, luma));
    rgb = mix(rgb, graded, u_biome == 0 ? 0.68 : 0.25);
    float peak = max(rgb.r, max(rgb.g, rgb.b));
    float bright = max(0.0, peak - 0.85);
    rgb *= (peak - bright + bright / (1.0 + 2.8 * bright)) / max(peak, 0.0001);
    vec2 edge = abs(2.0 * v_uv - 1.0);
    float vignette = smoothstep(0.45, 1.37, length(edge));
    gl_FragColor = vec4(rgb * (1.0 - 0.18 * vignette), 1.0);
}
)GLSL";

constexpr char bloom_extract_fragment[] = R"GLSL(
uniform COORD vec2 u_grid;
#ifdef OVERLAY_GLES
uniform sampler2D u_emissive;
#endif
vec3 emissive(COORD vec2 world, COORD vec2 half_texel) {
    vec4 texel = frame_texel(clamp(world, half_texel, 1.0 - half_texel));
#ifdef OVERLAY_GLES
    if (u_indexed != 0)
        return texture2D(u_emissive, vec2((texel.r * 255.0 + 0.5) / 256.0, 0.5)).rgb;
    vec3 c = texel.bgr;
#else
    vec3 c = texel.rgb;
#endif
    float peak = max(c.r, max(c.g, c.b));
    float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float saturation = (peak - min(c.r, min(c.g, c.b))) / max(peak, 0.001);
    float threshold = mix(0.91, 0.77, saturation);
    // Require genuinely bright, colorful emissives so snow, sand, and team armor stay crisp.
    float weight = smoothstep(threshold, threshold + 0.16, peak) *
                   smoothstep(0.32, 0.56, luma) *
                   smoothstep(0.18, 0.40, saturation);
    return c * weight;
}
void main() {
    COORD vec2 world = world_uv();
    vec2 fog = scene_fog(world);
    if (fog.y >= 0.95) {
        gl_FragColor = vec4(0.0);
        return;
    }
    COORD vec2 half_texel = 0.5 / u_clip_size;
    vec4 coverage;
    COORD vec2 lo, hi;
    if (u_shake == vec2(0.0)) {
        // The quarter-res mask packs the four tap coverages in one texel.
        coverage = step(0.5, texture2D(u_mask, v_uv));
        COORD vec2 cell = floor(v_uv * u_grid);
        COORD vec2 scale = u_clip_size / u_grid;
        // Address exact texel centers to match the CPU-side mask packing.
        lo = (floor((cell + 0.25) * scale + 0.0001) + 0.5) / u_clip_size;
        hi = (floor((cell + 0.75) * scale + 0.0001) + 0.5) / u_clip_size;
    } else {
        // A blast moves the tap footprint; use the full mask for those frames.
        lo = v_uv - 0.25 / u_grid;
        hi = v_uv + 0.25 / u_grid;
        coverage = step(0.5, vec4(texture2D(u_mask, lo).r, texture2D(u_mask, vec2(hi.x, lo.y)).r,
                                  texture2D(u_mask, vec2(lo.x, hi.y)).r, texture2D(u_mask, hi).r));
    }
    if (all(equal(coverage, vec4(0.0)))) {
        gl_FragColor = vec4(0.0);
        return;
    }
    vec3 a = coverage.x * emissive(world_uv_at(lo), half_texel);
    vec3 b = coverage.y * emissive(world_uv_at(vec2(hi.x, lo.y)), half_texel);
    vec3 c = coverage.z * emissive(world_uv_at(vec2(lo.x, hi.y)), half_texel);
    vec3 d = coverage.w * emissive(world_uv_at(hi), half_texel);
    vec3 rgb = mix((a + b + c + d) * 0.25, max(max(a, b), max(c, d)), 0.28);
    gl_FragColor = vec4(rgb * ((1.0 - fog.y) * (1.0 - 0.85 * fog.x)), 1.0);
}
)GLSL";

constexpr char bloom_blur_fragment[] = R"GLSL(
uniform sampler2D u_bloom;
uniform COORD vec2 u_step;
void main() {
    vec3 c = texture2D(u_bloom, v_uv).rgb * 0.375;
    c += (texture2D(u_bloom, v_uv - u_step).rgb + texture2D(u_bloom, v_uv + u_step).rgb) * 0.25;
    c += (texture2D(u_bloom, v_uv - 2.0 * u_step).rgb + texture2D(u_bloom, v_uv + 2.0 * u_step).rgb) * 0.0625;
    gl_FragColor = vec4(c, 1.0);
}
)GLSL";

#endif

constexpr char trail_vertex[] = R"GLSL(
attribute COORD vec4 a_position;
attribute vec4 a_color;
attribute vec2 a_side;
uniform COORD vec2 u_clip_origin, u_clip_size, u_frame_size, u_shake;
varying COORD vec2 v_uv;
varying vec4 v_color;
varying vec2 v_side;
void main() {
    COORD vec2 p = a_position.xy + a_position.zw + u_shake * u_clip_size;
    v_uv = p / u_clip_size;
    v_color = a_color;
    v_side = a_side;
    gl_Position = vec4(((p + u_clip_origin) / u_frame_size) * vec2(2.0, -2.0) + vec2(-1.0, 1.0), 0.0, 1.0);
}
)GLSL";

constexpr char trail_fragment[] = R"GLSL(
varying vec4 v_color;
varying vec2 v_side;
uniform int u_additive, u_strict_fog;
void main() {
    if (any(lessThan(v_uv, vec2(0.0))) || any(greaterThanEqual(v_uv, vec2(1.0))) ||
        texture2D(u_mask, v_uv).r < 0.5) discard;
    COORD vec2 world = world_uv();
    if (sprite_in_front(world, v_side.y)) discard;
    if (u_strict_fog != 0 && !terrain_visible(world)) discard;
    vec2 fog = scene_fog(world);
    if (fog.y >= 0.95) discard;
    float alpha = v_color.a * max(0.0, 1.0 - abs(v_side.x)) * (1.0 - fog.y) * (1.0 - 0.6 * fog.x);
    if (u_additive == 0) alpha *= smoke_transmission(world);
    gl_FragColor = vec4(v_color.rgb, alpha);
}
)GLSL";

GLuint compile_overlay_shader(const OverlayApi& api, GLenum kind, const char* body, std::string& error) {
    const GLuint shader = api.glCreateShader(kind);
    if (!shader) {
        error = "Could not create enhanced overlay shader";
        return 0;
    }
    const char* sources[]{overlay_prefix, kind == GL_FRAGMENT_SHADER ? world_sampling : "", body};
    api.glShaderSource(shader, 3, sources, nullptr);
    api.glCompileShader(shader);
    GLint good{};
    api.glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
    if (good) return shader;
    char log[1024]{};
    api.glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    api.glDeleteShader(shader);
    error = std::string("Enhanced overlay shader: ") + log;
    return 0;
}

GLuint make_overlay_program(const OverlayApi& api, const char* vertex_source, const char* fragment_source,
                            std::string& error) {
    const auto vertex = compile_overlay_shader(api, GL_VERTEX_SHADER, vertex_source, error);
    if (!vertex) return 0;
    const auto fragment = compile_overlay_shader(api, GL_FRAGMENT_SHADER, fragment_source, error);
    GLuint program{};
    if (fragment) {
        program = api.glCreateProgram();
        if (program) {
            api.glAttachShader(program, vertex);
            api.glAttachShader(program, fragment);
            api.glLinkProgram(program);
        }
        api.glDeleteShader(fragment);
    }
    api.glDeleteShader(vertex);
    if (!fragment) return 0;
    GLint linked{};
    if (program) api.glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked) return program;
    char log[1024]{};
    if (program) {
        api.glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        api.glDeleteProgram(program);
    }
    error = std::string("Enhanced overlay link failed: ") + log;
    return 0;
}

struct OverlayPass {
    GLuint program{};
    GLint position{}, uv{}, clip_size{}, shake{}, clip_origin{}, frame_size{}, fog_origin{}, fog_size{}, indexed{}, step{};
    GLint terrain_origin{}, terrain_size{};

    bool prepare(const OverlayApi& api, const char* vertex, const char* fragment, std::string& error) {
        program = make_overlay_program(api, vertex, fragment, error);
        if (!program) return false;
        const auto location = [&](const char* name) { return api.glGetUniformLocation(program, name); };
        position = api.glGetAttribLocation(program, "a_position");
        uv = api.glGetAttribLocation(program, "a_uv");
        clip_size = location("u_clip_size");
        shake = location("u_shake");
        clip_origin = location("u_clip_origin");
        frame_size = location("u_frame_size");
        fog_origin = location("u_fog_origin");
        fog_size = location("u_fog_size");
        indexed = location("u_indexed");
        terrain_origin = location("u_terrain_origin");
        terrain_size = location("u_terrain_size");
#ifndef DARKREIGN_PORTMASTER
        step = location("u_step");
#endif
        api.glUseProgram(program);
        api.glUniform1i(location("u_frame"), 0);
        api.glUniform1i(location("u_mask"), 1);
        api.glUniform1i(location("u_fog"), 2);
        api.glUniform1i(location("u_noise"), 3);
        api.glUniform1i(location("u_palette"), 4);
        api.glUniform1i(location("u_terrain"), 5);
#ifndef DARKREIGN_PORTMASTER
        api.glUniform1i(location("u_bloom"), 6);
        api.glUniform1i(location("u_emissive"), 7);
#endif
        api.glUseProgram(0);
        return true;
    }

    void use(const OverlayApi& api, const EnhancedOverlay& overlay, int width, int height,
             float shift_x, float shift_y, bool is_indexed) const {
        api.glUseProgram(program);
        api.glUniform2f(clip_size, static_cast<float>(overlay.clip.w), static_cast<float>(overlay.clip.h));
        api.glUniform2f(shake, shift_x, shift_y);
        api.glUniform2f(clip_origin, static_cast<float>(overlay.clip.x), static_cast<float>(overlay.clip.y));
        api.glUniform2f(frame_size, static_cast<float>(width), static_cast<float>(height));
        api.glUniform2f(fog_origin, static_cast<float>(overlay.fog_origin.x), static_cast<float>(overlay.fog_origin.y));
        api.glUniform2f(fog_size, static_cast<float>(overlay.fog_width), static_cast<float>(overlay.fog_height));
        api.glUniform1i(indexed, is_indexed);
        api.glUniform2f(terrain_origin, static_cast<float>(overlay.water_origin.x),
                        static_cast<float>(overlay.water_origin.y));
        api.glUniform2f(terrain_size, overlay.terrain ? static_cast<float>(overlay.water_width) : 0.f,
                        overlay.terrain ? static_cast<float>(overlay.water_height) : 0.f);
    }

    void quad(const OverlayApi& api, const GLfloat* positions, const GLfloat* uv_data) const {
        api.glEnableVertexAttribArray(position);
        api.glEnableVertexAttribArray(uv);
        api.glVertexAttribPointer(position, 2, GL_FLOAT, GL_FALSE, 0, positions);
        api.glVertexAttribPointer(uv, 2, GL_FLOAT, GL_FALSE, 0, uv_data);
        api.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        api.glDisableVertexAttribArray(position);
        api.glDisableVertexAttribArray(uv);
    }
};

#ifndef DARKREIGN_PORTMASTER
struct Bloom {
    OverlayPass extract, blur;
    FramebufferApi framebuffer_api;
    std::array<GLuint, 2> targets{}, textures{};
    GLuint coverage_texture{};
    GLint grid{};
    std::vector<std::array<std::uint8_t, 4>> coverage;
    std::vector<std::array<int, 2>> coverage_columns;
    int coverage_pitch{};
#ifndef _WIN32
    std::array<std::uint32_t, 256> emissive_palette{};
    GLuint emissive_texture{};
#endif
    int width{}, height{};
    bool disabled{};

    void release_targets(const OverlayApi& api) {
        if (targets[0] || targets[1]) framebuffer_api.glDeleteFramebuffers(2, targets.data());
        if (textures[0] || textures[1]) api.glDeleteTextures(2, textures.data());
        if (coverage_texture) api.glDeleteTextures(1, &coverage_texture);
        coverage_texture = 0;
        targets = {};
        textures = {};
        width = height = 0;
        coverage_pitch = 0;
    }

    void prepare(const OverlayApi& api, int clip_width, int clip_height, GLuint framebuffer) {
        if (disabled) return;
        const auto& fb = framebuffer_api;
        if (!extract.program && !framebuffer_api.load()) {
            disabled = true;
            return;
        }
        if (!extract.program) {
            std::string error;
            if (!extract.prepare(api, overlay_vertex, bloom_extract_fragment, error) ||
                !blur.prepare(api, overlay_vertex, bloom_blur_fragment, error)) {
                SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "Enhanced bloom disabled: %s", error.c_str());
                disabled = true;
                return;
            }
            grid = api.glGetUniformLocation(extract.program, "u_grid");
        }
        const int w = std::max(1, clip_width / 4), h = std::max(1, clip_height / 4);
        if (width == w && height == h) return;
        release_targets(api);
        api.glGenTextures(2, textures.data());
        fb.glGenFramebuffers(2, targets.data());
        api.glActiveTexture(GL_TEXTURE6);
        bool complete = true;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            if (!targets[i] || !textures[i]) {
                complete = false;
                break;
            }
            api.glBindTexture(GL_TEXTURE_2D, textures[i]);
            api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            fb.glBindFramebuffer(GL_FRAMEBUFFER, targets[i]);
            fb.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[i], 0);
            if (fb.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                complete = false;
                break;
            }
        }
        fb.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        api.glGenTextures(1, &coverage_texture);
        api.glBindTexture(GL_TEXTURE_2D, coverage_texture);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        api.glBindTexture(GL_TEXTURE_2D, 0);
        api.glActiveTexture(GL_TEXTURE0);
        const auto error = api.glGetError();
        if (!complete || !coverage_texture || error != GL_NO_ERROR) {
            SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "Enhanced bloom disabled: quarter-resolution framebuffer unavailable");
            release_targets(api);
            disabled = true;
            return;
        }
        width = w;
        height = h;
        coverage.resize(static_cast<std::size_t>(w) * h);
    }

    void bind_coverage(const OverlayApi& api, const EnhancedOverlay& overlay) {
        const int pitch = overlay.clip.w;
        if (pitch != coverage_pitch) {
            coverage_columns.resize(width);
            for (int x = 0; x < width; ++x)
                coverage_columns[x] = {(4 * x + 1) * pitch / (4 * width), (4 * x + 3) * pitch / (4 * width)};
            coverage_pitch = pitch;
        }
        auto* out = coverage.data();
        for (int y = 0; y < height; ++y) {
            const auto* lo = overlay.mask + ((4 * y + 1) * overlay.clip.h / (4 * height)) * pitch;
            const auto* hi = overlay.mask + ((4 * y + 3) * overlay.clip.h / (4 * height)) * pitch;
            for (const auto& [a, b] : coverage_columns) {
                *out++ = {lo[a], lo[b], hi[a], hi[b]};
            }
        }
        api.glActiveTexture(GL_TEXTURE1);
        api.glBindTexture(GL_TEXTURE_2D, coverage_texture);
        api.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, coverage.data());
    }

#ifndef _WIN32
    bool bind_emissive(const OverlayApi& api, const std::uint32_t* palette) {
        api.glActiveTexture(GL_TEXTURE7);
        const bool allocate = !emissive_texture;
        if (allocate) api.glGenTextures(1, &emissive_texture);
        api.glBindTexture(GL_TEXTURE_2D, emissive_texture);
        if (allocate || !std::equal(emissive_palette.begin(), emissive_palette.end(), palette)) {
            std::copy_n(palette, emissive_palette.size(), emissive_palette.begin());
            std::array<std::array<std::uint8_t, 4>, 256> lut{};
            const auto smooth = [](float edge0, float edge1, float value) {
                const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.f, 1.f);
                return t * t * (3.f - 2.f * t);
            };
            const auto byte = [](float x) { return static_cast<std::uint8_t>(std::lround(255.f * x)); };
            for (std::size_t i = 0; i < lut.size(); ++i) {
                const auto color = palette[i];
                const float r = ((color >> 16) & 255) / 255.f;
                const float g = ((color >> 8) & 255) / 255.f;
                const float b = (color & 255) / 255.f;
                const float peak = std::max({r, g, b});
                const float luma = .2126f * r + .7152f * g + .0722f * b;
                const float sat = (peak - std::min({r, g, b})) / std::max(peak, .001f);
                const float threshold = .91f * (1.f - sat) + .77f * sat;
                const float weight = smooth(threshold, threshold + .16f, peak) *
                                     smooth(.32f, .56f, luma) * smooth(.18f, .40f, sat);
                lut[i] = {byte(r * weight), byte(g * weight), byte(b * weight), 255};
            }
            if (allocate) {
                api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, lut.data());
            } else {
                api.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, lut.data());
            }
            if (!emissive_texture || api.glGetError() != GL_NO_ERROR) {
                disabled = true;
                return false;
            }
        }
        return true;
    }
#endif

    void render(const OverlayApi& api, const EnhancedOverlay& overlay, int frame_w, int frame_h,
                float u_shift, float v_shift, bool indexed, GLuint framebuffer) const {
        const auto& fb = framebuffer_api;
        // Store gameplay row zero in texture row zero, not at the top of the FBO.
        constexpr GLfloat fbo_quad[]{-1, -1, -1, 1, 1, -1, 1, 1};
        constexpr GLfloat uv[]{0, 0, 0, 1, 1, 0, 1, 1};
        api.glDisable(GL_BLEND);
        api.glActiveTexture(GL_TEXTURE6);
        api.glViewport(0, 0, width, height);
        fb.glBindFramebuffer(GL_FRAMEBUFFER, targets[0]);
        extract.use(api, overlay, frame_w, frame_h, u_shift, v_shift, indexed);
        api.glUniform2f(grid, static_cast<float>(width), static_cast<float>(height));
        extract.quad(api, fbo_quad, uv);

        api.glUseProgram(blur.program);
        fb.glBindFramebuffer(GL_FRAMEBUFFER, targets[1]);
        api.glBindTexture(GL_TEXTURE_2D, textures[0]);
        api.glUniform2f(blur.step, 1.f / width, 0.f);
        blur.quad(api, fbo_quad, uv);
        fb.glBindFramebuffer(GL_FRAMEBUFFER, targets[0]);
        api.glBindTexture(GL_TEXTURE_2D, textures[1]);
        api.glUniform2f(blur.step, 0.f, 1.f / height);
        blur.quad(api, fbo_quad, uv);

        fb.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        api.glBindTexture(GL_TEXTURE_2D, 0);
    }
};

#endif
} // namespace

struct OverlayResources {
#ifdef _WIN32
    OverlayApi api;
#endif
    GLuint program{};
    GLuint noise{};
    GLint position{}, uv{}, shake_offset{};
    std::array<GLint, overlay_uniform_names.size()> uniforms{};
#ifndef DARKREIGN_PORTMASTER
    Bloom bloom;
    bool bloom_ready{};
    GLint bloom_active{}, filmic{}, frame_origin{}, frame_size{}, indexed{}, weather_time{}, ambient_tint{};
    GLint blast_filmic{};
    OverlayPass grade;
    GLint grade_origin{}, grade_size{}, grade_drawable_game_size{}, grade_biome{}, grade_filmic{}, emp_pulse{}, emp_kind{};
#ifndef _WIN32
    decltype(&::glCopyTexSubImage2D) copy_composite{};
#endif
#endif
    OverlayPass trail, blast;
    GLint trail_color{}, trail_side{}, trail_additive{}, trail_strict_fog{};
    GLint blast_radial{}, blast_style{};
    struct {
        GLuint program{};
        GLint position{}, uv{}, radial{}, color{}, style{}, clip_size{}, fog_origin{}, fog_size{};
        GLint shake_offset{}, terrain_origin{}, terrain_size{};
        GLint clip_origin{}, frame_size{}, indexed{}, reflection_phase{};
    } lights;
    struct {
        GLuint program{};
        GLint position{}, uv{}, clip_size{}, clip_origin{}, frame_size{}, shake_offset{}, indexed{};
    } shake;
    struct Texture {
        GLuint id{};
        int width{}, height{};
    } mask, fog, water;
#ifndef DARKREIGN_PORTMASTER
    Texture composite;
#endif

    void upload_mask_and_fog(const OverlayApi& gl, const EnhancedOverlay& overlay) const {
        gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        gl.glActiveTexture(GL_TEXTURE1);
        gl.glBindTexture(GL_TEXTURE_2D, mask.id);
        gl.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, overlay.clip.w, overlay.clip.h,
                            GL_LUMINANCE, GL_UNSIGNED_BYTE, overlay.mask);
        gl.glActiveTexture(GL_TEXTURE2);
        gl.glBindTexture(GL_TEXTURE_2D, fog.id);
        gl.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, overlay.fog_width, overlay.fog_height,
                            GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, overlay.fog);
    }
};

#ifndef DARKREIGN_PORTMASTER
void Presenter::RenderBloom(const FrameEffects& effects, const std::uint32_t* palette) {
    if (!overlay_) return;
    overlay_->bloom_ready = false;
    const auto* overlay = effects.overlay;
    if (!overlay || !overlay->gameplay || !overlay->mask) return;
#ifdef _WIN32
    const auto& api = overlay_->api;
#else
    const auto& api = *gles_;
#endif
    auto& bloom = overlay_->bloom;
    bloom.prepare(api, overlay->clip.w, overlay->clip.h, effects.framebuffer);
    if (!bloom.width || bloom.disabled) return;
    const bool indexed = palette != nullptr;
#ifndef _WIN32
    if (indexed && !bloom.bind_emissive(api, palette)) {
        api.glActiveTexture(GL_TEXTURE0);
        return;
    }
#endif
    overlay_->upload_mask_and_fog(api, *overlay);
    const auto& shake = effects.shake;
    if (!shake.active()) bloom.bind_coverage(api, *overlay);
    bloom.render(api, *overlay, width_, height_, shake.active() ? shake.x / overlay->clip.w : 0.f,
                 shake.active() ? shake.y / overlay->clip.h : 0.f, indexed, effects.framebuffer);
    overlay_->bloom_ready = true;
#ifdef _WIN32
    // The unfiltered desktop base draw uses the fixed-function pipeline.
    api.glUseProgram(0);
#else
    if (indexed) {
        api.glActiveTexture(GL_TEXTURE1);
        api.glBindTexture(GL_TEXTURE_2D, palette_texture_);
    }
#endif
    api.glActiveTexture(GL_TEXTURE0);
    api.glPixelStorei(GL_UNPACK_ALIGNMENT, indexed ? 1 : 4);
}
#endif

bool Presenter::PrepareOverlay(const EnhancedOverlay& overlay, std::string& error, bool shaking) {
    if (overlay_failed_) return false;
    if (!context_ || SDL_GL_GetCurrentContext() != context_) return false;
    const auto fail = [&] {
        ReleaseOverlay(true);
        overlay_failed_ = true;
        return false;
    };
    if (!overlay_) {
        overlay_ = new (std::nothrow) OverlayResources;
        if (!overlay_) {
            error = "Could not allocate enhanced overlay resources";
            return fail();
        }
#ifdef _WIN32
        const auto& api = overlay_->api;
        if (!overlay_->api.load(error)) return fail();
#else
        const auto& api = *gles_;
#endif
        const auto program = overlay_->program = make_overlay_program(api, overlay_vertex, overlay_fragment, error);
        if (!program) return fail();
        overlay_->position = api.glGetAttribLocation(program, "a_position");
        overlay_->uv = api.glGetAttribLocation(program, "a_uv");
        overlay_->shake_offset = api.glGetUniformLocation(program, "u_shake");
#ifndef DARKREIGN_PORTMASTER
        overlay_->bloom_active = api.glGetUniformLocation(program, "u_bloom_active");
        overlay_->weather_time = api.glGetUniformLocation(program, "u_weather_time");
        overlay_->ambient_tint = api.glGetUniformLocation(program, "u_ambient_tint");
        overlay_->filmic = api.glGetUniformLocation(program, "u_filmic");
        overlay_->frame_origin = api.glGetUniformLocation(program, "u_clip_origin");
        overlay_->frame_size = api.glGetUniformLocation(program, "u_frame_size");
        overlay_->indexed = api.glGetUniformLocation(program, "u_indexed");
#endif
        for (std::size_t i = 0; i < overlay_uniform_names.size(); ++i)
            overlay_->uniforms[i] = api.glGetUniformLocation(program, overlay_uniform_names[i]);
        api.glUseProgram(program);
        api.glUniform1i(api.glGetUniformLocation(program, "u_mask"), 1);
        api.glUniform1i(api.glGetUniformLocation(program, "u_fog"), 2);
        api.glUniform1i(api.glGetUniformLocation(program, "u_noise"), 3);
        api.glUniform1i(api.glGetUniformLocation(program, "u_water"), 5);
#ifndef DARKREIGN_PORTMASTER
        api.glUniform1i(api.glGetUniformLocation(program, "u_bloom"), 6);
        api.glUniform1i(api.glGetUniformLocation(program, "u_frame"), 0);
        api.glUniform1i(api.glGetUniformLocation(program, "u_palette"), 4);
#endif
        api.glUniform2f(api.glGetUniformLocation(program, "u_inv_noise_period"),
                        1.f / noise_period, 1.f / noise_period);
        api.glUseProgram(0);
    }

#ifdef _WIN32
    const auto& api = overlay_->api;
#else
    const auto& api = *gles_;
#endif
    auto& lights = overlay_->lights;
    bool has_trails = !overlay.trails.empty() || !overlay.vortex_lightning.empty();
#ifndef DARKREIGN_PORTMASTER
    has_trails |= !overlay.headlights.empty();
#endif
    if (overlay.has_radial_effects() && !lights.program) {
        const auto program = lights.program = make_overlay_program(api, light_vertex, light_fragment, error);
        if (!program) return fail();
        lights.position = api.glGetAttribLocation(program, "a_position");
        lights.uv = api.glGetAttribLocation(program, "a_uv");
        lights.radial = api.glGetAttribLocation(program, "a_radial");
        lights.color = api.glGetAttribLocation(program, "a_color");
        lights.style = api.glGetAttribLocation(program, "a_style");
        lights.clip_size = api.glGetUniformLocation(program, "u_clip_size");
        lights.fog_origin = api.glGetUniformLocation(program, "u_fog_origin");
        lights.fog_size = api.glGetUniformLocation(program, "u_fog_size");
        lights.shake_offset = api.glGetUniformLocation(program, "u_shake");
        lights.terrain_origin = api.glGetUniformLocation(program, "u_terrain_origin");
        lights.terrain_size = api.glGetUniformLocation(program, "u_terrain_size");
#ifndef DARKREIGN_PORTMASTER
        lights.reflection_phase = api.glGetUniformLocation(program, "u_reflection_phase");
#endif
        lights.clip_origin = api.glGetUniformLocation(program, "u_clip_origin");
        lights.frame_size = api.glGetUniformLocation(program, "u_frame_size");
        api.glUseProgram(program);
        api.glUniform1i(api.glGetUniformLocation(program, "u_frame"), 0);
        api.glUniform1i(api.glGetUniformLocation(program, "u_mask"), 1);
        api.glUniform1i(api.glGetUniformLocation(program, "u_fog"), 2);
        api.glUniform1i(api.glGetUniformLocation(program, "u_noise"), 3);
        api.glUniform1i(api.glGetUniformLocation(program, "u_terrain"), 5);
#ifndef _WIN32
        lights.indexed = api.glGetUniformLocation(program, "u_indexed");
        api.glUniform1i(api.glGetUniformLocation(program, "u_palette"), 4);
#endif
        api.glUseProgram(0);
    }
    if (shaking && !overlay_->shake.program) {
        auto& shake = overlay_->shake;
        const auto program = shake.program = make_overlay_program(api, overlay_vertex, shake_fragment, error);
        if (!program) return fail();
        shake.position = api.glGetAttribLocation(program, "a_position");
        shake.uv = api.glGetAttribLocation(program, "a_uv");
        shake.clip_size = api.glGetUniformLocation(program, "u_clip_size");
        shake.clip_origin = api.glGetUniformLocation(program, "u_clip_origin");
        shake.frame_size = api.glGetUniformLocation(program, "u_frame_size");
        shake.shake_offset = api.glGetUniformLocation(program, "u_shake");
        api.glUseProgram(program);
        api.glUniform1i(api.glGetUniformLocation(program, "u_frame"), 0);
        api.glUniform1i(api.glGetUniformLocation(program, "u_mask"), 1);
#ifndef _WIN32
        shake.indexed = api.glGetUniformLocation(program, "u_indexed");
        api.glUniform1i(api.glGetUniformLocation(program, "u_palette"), 4);
#endif
        api.glUseProgram(0);
    }
    if (has_trails && !overlay_->trail.program) {
        auto& trail = overlay_->trail;
        if (!trail.prepare(api, trail_vertex, trail_fragment, error)) return fail();
        overlay_->trail_color = api.glGetAttribLocation(trail.program, "a_color");
        overlay_->trail_side = api.glGetAttribLocation(trail.program, "a_side");
        overlay_->trail_additive = api.glGetUniformLocation(trail.program, "u_additive");
        overlay_->trail_strict_fog = api.glGetUniformLocation(trail.program, "u_strict_fog");
    }
    if ((!overlay.blasts.empty() || !overlay.abilities.empty()) && !overlay_->blast.program) {
        auto& blast = overlay_->blast;
        if (!blast.prepare(api, blast_vertex, blast_fragment, error)) return fail();
        overlay_->blast_radial = api.glGetAttribLocation(blast.program, "a_radial");
        overlay_->blast_style = api.glGetAttribLocation(blast.program, "a_blast");
#ifndef DARKREIGN_PORTMASTER
        overlay_->blast_filmic = api.glGetUniformLocation(blast.program, "u_filmic");
#endif
    }
#ifndef DARKREIGN_PORTMASTER
    if (overlay.gameplay && (overlay.color_grade || overlay.screen_pulse.strength > 0.f) && !overlay_->grade.program) {
#ifndef _WIN32
        overlay_->copy_composite = reinterpret_cast<decltype(overlay_->copy_composite)>(
            SDL_GL_GetProcAddress("glCopyTexSubImage2D"));
        if (!overlay_->copy_composite) {
            error = "Enhanced grading requires glCopyTexSubImage2D";
            return fail();
        }
#endif
        auto& grade = overlay_->grade;
        if (!grade.prepare(api, overlay_vertex, grade_fragment, error)) return fail();
        overlay_->grade_origin = api.glGetUniformLocation(grade.program, "u_copy_origin");
        overlay_->grade_size = api.glGetUniformLocation(grade.program, "u_copy_size");
        overlay_->grade_drawable_game_size = api.glGetUniformLocation(grade.program, "u_drawable_game_size");
        overlay_->grade_biome = api.glGetUniformLocation(grade.program, "u_biome");
        overlay_->grade_filmic = api.glGetUniformLocation(grade.program, "u_filmic");
        overlay_->emp_pulse = api.glGetUniformLocation(grade.program, "u_emp_pulse");
        overlay_->emp_kind = api.glGetUniformLocation(grade.program, "u_emp_kind");
        api.glUseProgram(grade.program);
        api.glUniform1i(api.glGetUniformLocation(grade.program, "u_composite"), 0);
        api.glUseProgram(0);
    }
#endif
    if (!overlay_->noise) {
        const auto texels = make_overlay_noise();
        api.glGenTextures(1, &overlay_->noise);
        api.glActiveTexture(GL_TEXTURE3);
        api.glBindTexture(GL_TEXTURE_2D, overlay_->noise);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        api.glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, noise_size, noise_size, 0,
                         GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, texels.data());
        api.glBindTexture(GL_TEXTURE_2D, 0);
        api.glActiveTexture(GL_TEXTURE0);
        if (!overlay_->noise || api.glGetError() != GL_NO_ERROR) {
            error = "Could not upload enhanced overlay noise texture";
            return fail();
        }
    }
    const auto allocate = [&](OverlayResources::Texture& texture, GLenum unit, GLint sampling,
                              GLenum format, int width, int height) {
        if (texture.id && texture.width == width && texture.height == height) return true;
        api.glActiveTexture(unit);
        if (!texture.id) api.glGenTextures(1, &texture.id);
        api.glBindTexture(GL_TEXTURE_2D, texture.id);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, sampling);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, sampling);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        api.glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(format), width, height, 0, format, GL_UNSIGNED_BYTE, nullptr);
        api.glBindTexture(GL_TEXTURE_2D, 0);
        api.glActiveTexture(GL_TEXTURE0);
        texture.width = width;
        texture.height = height;
        return texture.id && api.glGetError() == GL_NO_ERROR;
    };
    if (!allocate(overlay_->mask, GL_TEXTURE1, GL_NEAREST, GL_LUMINANCE, overlay.clip.w, overlay.clip.h) ||
        !allocate(overlay_->fog, GL_TEXTURE2, GL_LINEAR, GL_LUMINANCE_ALPHA, overlay.fog_width, overlay.fog_height) ||
        (overlay.terrain && !allocate(overlay_->water, GL_TEXTURE5, GL_LINEAR, GL_LUMINANCE_ALPHA,
                                    overlay.water_width, overlay.water_height))) {
        error = "Could not allocate enhanced overlay textures";
        return fail();
    }
    return true;
}

void Presenter::DrawOverlay(const EnhancedOverlay& overlay, const WorldShake& shake) {
#ifdef _WIN32
    const auto& api = overlay_->api;
    constexpr int unpack_alignment = 4;
#else
    const auto& api = *gles_;
    const int unpack_alignment = frame_format_ == FrameFormat::Indexed8 ? 1 : 4;
#endif
    constexpr GLfloat uv[]{0, 0, 0, 1, 1, 0, 1, 1};
    const auto& clip = overlay.clip;
    const auto screen_x = [this](float x) { return 2.f * x / width_ - 1.f; };
    const auto screen_y = [this](float y) { return 1.f - 2.f * y / height_; };
    const float l = screen_x(static_cast<float>(clip.x)), r = screen_x(static_cast<float>(clip.x + clip.w));
    const float t = screen_y(static_cast<float>(clip.y)), b = screen_y(static_cast<float>(clip.y + clip.h));
    const GLfloat positions[]{l, t, l, b, r, t, r, b};
#ifdef DARKREIGN_PORTMASTER
    overlay_->upload_mask_and_fog(api, overlay);
#else
    const bool bloom = overlay.gameplay && overlay_->bloom_ready;
    overlay_->bloom_ready = false;
    if (bloom) {
        api.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        api.glActiveTexture(GL_TEXTURE1);
        api.glBindTexture(GL_TEXTURE_2D, overlay_->mask.id);
        api.glActiveTexture(GL_TEXTURE2);
        api.glBindTexture(GL_TEXTURE_2D, overlay_->fog.id);
        api.glActiveTexture(GL_TEXTURE6);
        api.glBindTexture(GL_TEXTURE_2D, overlay_->bloom.textures[0]);
    } else {
        overlay_->upload_mask_and_fog(api, overlay);
    }
#endif
    if (overlay.terrain) {
        api.glActiveTexture(GL_TEXTURE5);
        api.glBindTexture(GL_TEXTURE_2D, overlay_->water.id);
        api.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, overlay.water_width, overlay.water_height,
                           GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, overlay.terrain);
    }
    api.glActiveTexture(GL_TEXTURE3);
    api.glBindTexture(GL_TEXTURE_2D, overlay_->noise);
    const auto set_vec2 = [&](GLint location, int x, int y) {
        api.glUniform2f(location, static_cast<float>(x), static_cast<float>(y));
    };
    const auto drawable_edge = [](int pixel, int origin, int extent, int logical) {
        return origin + static_cast<int>(std::ceil(static_cast<double>(pixel) * extent / logical - .5));
    };
    bool shaking = false;
    if (shake.active() && overlay_->shake.program) {
        const auto& view = shake.viewport;
        const int x0 = drawable_edge(clip.x, view.x, view.w, width_);
        const int x1 = drawable_edge(clip.x + clip.w, view.x, view.w, width_);
        const int y0 = drawable_edge(clip.y, view.y, view.h, height_);
        const int y1 = drawable_edge(clip.y + clip.h, view.y, view.h, height_);
        if (x1 > x0 && y1 > y0) {
            api.glEnable(GL_SCISSOR_TEST);
            api.glScissor(x0, shake.drawable_height - y1, x1 - x0, y1 - y0);
            shaking = true;
        }
    }
    const float shake_x = shaking ? shake.x : 0.f, shake_y = shaking ? shake.y : 0.f;
    const float u_shift = shake_x / clip.w, v_shift = shake_y / clip.h;
    const bool sample_frame = shaking || !overlay.smoke.empty() || !overlay.trails.empty() ||
                              !overlay.blasts.empty() || !overlay.abilities.empty()
#ifndef DARKREIGN_PORTMASTER
                              || (bloom && overlay.color_grade) || overlay.ambient_tint.darkness > 0.f
#endif
        ;
#ifndef DARKREIGN_PORTMASTER
    const bool filmic = overlay.gameplay && overlay.color_grade && overlay_->grade.program;
#endif
#ifdef _WIN32
    constexpr bool indexed = false;
#else
    const bool indexed = frame_format_ == FrameFormat::Indexed8;
#endif
    if (sample_frame) {
        // All effects sample the existing frame without changing its upload format.
        api.glActiveTexture(GL_TEXTURE0);
        api.glBindTexture(GL_TEXTURE_2D, texture_);
#ifndef _WIN32
        if (indexed) {
            api.glActiveTexture(GL_TEXTURE4);
            api.glBindTexture(GL_TEXTURE_2D, palette_texture_);
        }
#endif
        api.glActiveTexture(GL_TEXTURE3);
    }
    if (shaking) {
        const auto& program = overlay_->shake;
        api.glUseProgram(program.program);
#ifndef _WIN32
        api.glUniform1i(program.indexed, indexed);
#endif
        set_vec2(program.clip_size, clip.w, clip.h);
        set_vec2(program.clip_origin, clip.x, clip.y);
        set_vec2(program.frame_size, width_, height_);
        api.glUniform2f(program.shake_offset, u_shift, v_shift);
        api.glEnableVertexAttribArray(program.position);
        api.glEnableVertexAttribArray(program.uv);
        api.glVertexAttribPointer(program.position, 2, GL_FLOAT, GL_FALSE, 0, positions);
        api.glVertexAttribPointer(program.uv, 2, GL_FLOAT, GL_FALSE, 0, uv);
        api.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        api.glDisableVertexAttribArray(program.position);
        api.glDisableVertexAttribArray(program.uv);
    }
    enum class BlastLayer { Refraction, Emission };
    const auto draw_blasts = [&](BlastLayer layer) {
        struct BlastVertex {
            GLfloat position[2], uv[3], radial[4], style[4];
        };
        constexpr auto max_quads = blast_capacity + ability_capacity;
        std::array<BlastVertex, max_quads * 6> vertices;
        std::size_t count = 0;
        const float inv_w = 1.f / clip.w, inv_h = 1.f / clip.h;
        const auto append = [&](const BlastQuad& quad) {
            const bool dome = quad.kind == BlastQuad::Dome;
            const bool lens = quad.kind == BlastQuad::VortexLens;
            const bool shock = quad.kind == BlastQuad::Shockwave || quad.kind == BlastQuad::VortexShockwave;
            if (quad.radius_x <= 0.f || quad.radius_y <= 0.f ||
                (!lens && (quad.age < 0.f || quad.age >= 1.f))) return;
            const float pad = dome ? 1.16f : shock ? 1.13f : 1.f;
            const float rx = quad.radius_x * pad, ry = quad.radius_y * pad;
            const float x0 = std::max(0.f, quad.x - rx + std::min(0.f, shake_x));
            const float x1 = std::min(static_cast<float>(clip.w), quad.x + rx + std::max(0.f, shake_x));
            const float y0 = std::max(0.f, quad.y - ry + std::min(0.f, shake_y));
            const float y1 = std::min(static_cast<float>(clip.h), quad.y + ry + std::max(0.f, shake_y));
            if (x1 <= x0 || y1 <= y0) return;
            const float inv_x = 1.f / quad.radius_x, inv_y = 1.f / quad.radius_y;
            const bool surface = shock || quad.kind == BlastQuad::Repair || quad.kind == BlastQuad::HeatHaze;
            const float depth = surface ? ground_depth : quad.sprite_depth;
            const auto corner = [&](float x, float y) -> BlastVertex {
                return {{screen_x(clip.x + x), screen_y(clip.y + y)}, {x * inv_w, y * inv_h, depth},
                        {(x - quad.x) * inv_x, (y - quad.y) * inv_y, inv_x, inv_y},
                        {quad.age, quad.seed, static_cast<float>(quad.kind), quad.intensity}};
            };
            const auto tl = corner(x0, y0), bl = corner(x0, y1), tr = corner(x1, y0), br = corner(x1, y1);
            for (const auto* vertex : {&tl, &bl, &tr, &tr, &bl, &br}) vertices[count++] = *vertex;
        };
        const bool refraction = layer == BlastLayer::Refraction;
        for (const auto& quad : overlay.blasts.first(std::min(overlay.blasts.size(), blast_capacity)))
            if (quad.intensity > 0.f && quad.refracts() == refraction) append(quad);
        for (const auto& quad : overlay.abilities.first(std::min(overlay.abilities.size(), ability_capacity)))
            if (quad.intensity > 0.f && quad.refracts() == refraction) append(quad);
        if (!count) return;
        const auto& blast = overlay_->blast;
        blast.use(api, overlay, width_, height_, u_shift, v_shift, indexed);
#ifndef DARKREIGN_PORTMASTER
        api.glUniform1i(overlay_->blast_filmic, filmic);
#endif
        api.glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        const auto& first = vertices.front();
        constexpr GLsizei stride = sizeof(BlastVertex);
        const auto attribute = [&](GLint location, GLint size, const float* values) {
            api.glEnableVertexAttribArray(location);
            api.glVertexAttribPointer(location, size, GL_FLOAT, GL_FALSE, stride, values);
        };
        attribute(blast.position, 2, first.position);
        attribute(blast.uv, 3, first.uv);
        attribute(overlay_->blast_radial, 4, first.radial);
        attribute(overlay_->blast_style, 4, first.style);
        api.glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(count));
        for (const auto location : {blast.position, blast.uv, overlay_->blast_radial, overlay_->blast_style})
            api.glDisableVertexAttribArray(location);
        api.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    };
    api.glEnable(GL_BLEND);
    draw_blasts(BlastLayer::Refraction);
    api.glUseProgram(overlay_->program);
#ifndef DARKREIGN_PORTMASTER
    api.glUniform1i(overlay_->bloom_active, bloom);
    api.glUniform1i(overlay_->filmic, filmic);
    const double weather_seconds = overlay.weather_seconds;
    const double gust = 0.775 + 0.16 * std::sin(0.71 * weather_seconds + 1.1) +
                        0.065 * std::sin(1.31 * weather_seconds + 0.5);
    api.glUniform2f(overlay_->weather_time, static_cast<float>(weather_seconds), static_cast<float>(gust));
    const auto& ambient = overlay.ambient_tint;
    api.glUniform4f(overlay_->ambient_tint, ambient.r, ambient.g, ambient.b, ambient.darkness);
    if (sample_frame) {
        set_vec2(overlay_->frame_origin, clip.x, clip.y);
        set_vec2(overlay_->frame_size, width_, height_);
        api.glUniform1i(overlay_->indexed, indexed);
    }
#endif
    api.glUniform2f(overlay_->shake_offset, u_shift, v_shift);
    const auto& u = overlay_->uniforms;
    const auto vec = [&](std::size_t i, int x, int y) { set_vec2(u[i], x, y); };
    vec(0, clip.w, clip.h);
    vec(1, overlay.fog_origin.x, overlay.fog_origin.y);
    vec(2, overlay.fog_width, overlay.fog_height);
    vec(3, overlay.world_origin.x, overlay.world_origin.y);
    vec(4, overlay.map_size.x, overlay.map_size.y);
    vec(5, overlay.sky_clip.x, overlay.sky_clip.y);
    vec(6, overlay.sky_clip.x + overlay.sky_clip.w, overlay.sky_clip.y + overlay.sky_clip.h);
    api.glUniform1i(u[15], static_cast<int>(overlay.biome));
    // Keep the periodic noise phase small even on mediump-only hardware.
    const auto phase = [&](std::size_t i, double x, double y) {
        api.glUniform2f(u[i], static_cast<float>(std::fmod(x, noise_period) / noise_period),
                       static_cast<float>(std::fmod(y, noise_period) / noise_period));
    };
    const double cx = overlay.world_origin.x - 38.4 - 18. * overlay.cloud_seconds;
    const double cy = overlay.world_origin.y - 28.8 - 7. * overlay.cloud_seconds;
    phase(7, cx / 240. + 53.8, cy / 240. - 19.4);
    phase(8, cx / 110. - 37.2, cy / 110. + 71.6);
    const double mx = overlay.mist_origin.x, my = overlay.mist_origin.y, time = overlay.mist_seconds;
    phase(9, (mx - 6. * time) / 132., (my - 2. * time) / 132.);
    phase(10, (mx - 10. * time) / 61. + 17.4, (my - 3. * time) / 61. - 9.2);
    vec(12, overlay.water_shimmer ? overlay.water_width : 0, overlay.water_shimmer ? overlay.water_height : 0);
    if (overlay.water_shimmer) {
        vec(11, overlay.water_origin.x, overlay.water_origin.y);
        const double seconds = overlay.cloud_seconds, wx = overlay.world_origin.x, wy = overlay.world_origin.y;
        phase(13, (wx + 14. * seconds) / 67., (wy - 6. * seconds) / 28.);
        phase(14, (wx - 9. * seconds) / 39. + 21., (wy + 13. * seconds) / 53. - 34.);
    }
    api.glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    api.glEnableVertexAttribArray(overlay_->position);
    api.glEnableVertexAttribArray(overlay_->uv);
    api.glVertexAttribPointer(overlay_->position, 2, GL_FLOAT, GL_FALSE, 0, positions);
    api.glVertexAttribPointer(overlay_->uv, 2, GL_FLOAT, GL_FALSE, 0, uv);
    api.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    api.glDisableVertexAttribArray(overlay_->position);
    api.glDisableVertexAttribArray(overlay_->uv);
    api.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    const auto draw_trails = [&](std::span<const TrailRibbon> ribbons, bool additive) {
        if (!std::ranges::any_of(ribbons, [&](const TrailRibbon& ribbon) {
                return ribbon.additive == additive && ribbon.vertices.size() >= 4;
            })) return;
        const auto& trail = overlay_->trail;
        trail.use(api, overlay, width_, height_, u_shift, v_shift, indexed);
        api.glUniform1i(overlay_->trail_additive, additive);
        api.glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
        const auto color = overlay_->trail_color, side = overlay_->trail_side;
        api.glEnableVertexAttribArray(trail.position);
        api.glEnableVertexAttribArray(color);
        api.glEnableVertexAttribArray(side);
        for (const auto& ribbon : ribbons) {
            if (ribbon.additive != additive || ribbon.vertices.size() < 4) continue;
            api.glUniform1i(overlay_->trail_strict_fog, ribbon.strict_fog);
            const auto& first = ribbon.vertices.front();
            constexpr auto stride = static_cast<GLsizei>(sizeof(TrailVertex));
            api.glVertexAttribPointer(trail.position, 4, GL_FLOAT, GL_FALSE, stride, &first.x);
            api.glVertexAttribPointer(color, 4, GL_FLOAT, GL_FALSE, stride, &first.r);
            api.glVertexAttribPointer(side, 2, GL_FLOAT, GL_FALSE, stride, &first.side);
            api.glDrawArrays(GL_TRIANGLE_STRIP, 0, static_cast<GLsizei>(ribbon.vertices.size()));
        }
        api.glDisableVertexAttribArray(trail.position);
        api.glDisableVertexAttribArray(color);
        api.glDisableVertexAttribArray(side);
        api.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    };
    draw_trails(overlay.trails, false);
#ifndef DARKREIGN_PORTMASTER
    draw_trails(overlay.headlights, true);
#endif
    if (overlay.has_radial_effects()) {
        // Smoke and lights share clipped radial geometry and fog/UI masking.
        const auto& lights = overlay_->lights;
        api.glUseProgram(lights.program);
        api.glUniform2f(lights.shake_offset, u_shift, v_shift);
        set_vec2(lights.clip_size, clip.w, clip.h);
        set_vec2(lights.fog_origin, overlay.fog_origin.x, overlay.fog_origin.y);
        set_vec2(lights.fog_size, overlay.fog_width, overlay.fog_height);
        set_vec2(lights.terrain_origin, overlay.water_origin.x, overlay.water_origin.y);
        set_vec2(lights.terrain_size, overlay.terrain ? overlay.water_width : 0,
                 overlay.terrain ? overlay.water_height : 0);
#ifndef DARKREIGN_PORTMASTER
        if (overlay.water_shimmer && !overlay.lights.empty()) {
            const double seconds = overlay.cloud_seconds;
            api.glUniform2f(lights.reflection_phase,
                static_cast<float>(std::fmod((overlay.world_origin.x + 7. * seconds) / 88., 1.)),
                static_cast<float>(std::fmod((overlay.world_origin.y - 3. * seconds) / 15., 1.)));
        }
#endif
        if (!overlay.smoke.empty()) {
            set_vec2(lights.clip_origin, clip.x, clip.y);
            set_vec2(lights.frame_size, width_, height_);
#ifndef _WIN32
            api.glUniform1i(lights.indexed, indexed);
#endif
        }
        api.glEnableVertexAttribArray(lights.position);
        api.glEnableVertexAttribArray(lights.uv);
        api.glEnableVertexAttribArray(lights.radial);
        api.glEnableVertexAttribArray(lights.color);
        api.glEnableVertexAttribArray(lights.style);
        const float inv_w = 1.f / clip.w, inv_h = 1.f / clip.h;
        struct RadialVertex {
            GLfloat position[2], uv[2], radial[4], color[4], style[4];
        };
        // Flush in small batches instead of changing uniforms and drawing for every ember.
        std::array<RadialVertex, 48 * 6> vertices;
        std::size_t count = 0;
        const auto flush = [&] {
            if (!count) return;
            api.glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(count));
            count = 0;
        };
        constexpr GLsizei stride = sizeof(RadialVertex);
        api.glVertexAttribPointer(lights.position, 2, GL_FLOAT, GL_FALSE, stride, vertices[0].position);
        api.glVertexAttribPointer(lights.uv, 2, GL_FLOAT, GL_FALSE, stride, vertices[0].uv);
        api.glVertexAttribPointer(lights.radial, 4, GL_FLOAT, GL_FALSE, stride, vertices[0].radial);
        api.glVertexAttribPointer(lights.color, 4, GL_FLOAT, GL_FALSE, stride, vertices[0].color);
        api.glVertexAttribPointer(lights.style, 4, GL_FLOAT, GL_FALSE, stride, vertices[0].style);
        enum Material { Leaf = -7, Drift = -6, Shard = -5, Crest = -4, Fracture = -3, Scorch = -2, Reflection = -1,
                        Plain = 0, Smoke = 1, Vapor = 2, Ripple = 3 };
        const auto append_quad = [&](float x, float y, float radius, float r, float g, float b, float intensity,
                                     bool strict, float ring_width, Material material = Plain, float phase = 0.f,
                                     float radius_y = 0.f, float sprite_depth = 0.f) {
            if (radius <= 0.f || intensity <= 0.f) return;
            const float ry = radius_y > 0.f ? radius_y : radius;
            // Cover both positions where UI masking may suppress the displacement.
            const float x0 = std::max(0.f, x - radius + std::min(0.f, shake_x));
            const float y0 = std::max(0.f, y - ry + std::min(0.f, shake_y));
            const float x1 = std::min(static_cast<float>(clip.w), x + radius + std::max(0.f, shake_x));
            const float y1 = std::min(static_cast<float>(clip.h), y + ry + std::max(0.f, shake_y));
            if (x1 <= x0 || y1 <= y0) return;
            if (count == vertices.size()) flush();
            const float inv = 1.f / radius;
            const float inv_y = 1.f / ry;
            const float visibility = material == Reflection || material == Ripple ? 2.f : strict ? 1.f : 0.f;
            const float style = material == Ripple ? 0.f : static_cast<float>(material);
            const auto corner = [&](float px, float py) -> RadialVertex {
                return {{screen_x(clip.x + px), screen_y(clip.y + py)}, {px * inv_w, py * inv_h},
                        {(px - x) * inv, (py - y) * inv_y, inv, sprite_depth}, {r, g, b, intensity},
                        {visibility, material <= Scorch ? phase : ring_width, style,
                         material == Smoke || material == Vapor ? phase : inv_y}};
            };
            const auto tl = corner(x0, y0), bl = corner(x0, y1), tr = corner(x1, y0), br = corner(x1, y1);
            for (const auto* vertex : {&tl, &bl, &tr, &tr, &bl, &br}) vertices[count++] = *vertex;
        };
        // Bake heat into the ember tint once per mark. Smoke and flashes
        // still blend above it in the regular particle passes.
        for (const auto& mark : overlay.scorches) {
            const float heat = mark.heat;
            append_quad(mark.x, mark.y, mark.radius, heat, .38f * heat * heat, .065f * heat,
                        mark.opacity, true, 0.f, Scorch, mark.seed, .72f * mark.radius, ground_depth);
        }
        for (const auto& detail : overlay.ambient) {
            const auto material = detail.kind == AmbientDetail::Ripple ? Ripple :
                                  detail.kind == AmbientDetail::Leaf ? Leaf : Drift;
            append_quad(detail.x, detail.y, detail.radius_x, detail.r, detail.g, detail.b, detail.opacity,
                        true, detail.phase, material, detail.phase, detail.radius_y, ground_depth);
        }
        // Fractures use the color channels for direction and texture phase.
        for (const auto& f : overlay.fractures)
            append_quad(f.x, f.y, FractureQuad::radius, f.dx, f.dy, f.seed, 1.f, true, 0.f,
                        Fracture, f.age, 0.f, ground_depth);
        // The airborne part of the strike crosses the ground scene, including
        // units and foliage. Clip it only at aircraft, the HUD and fog.
        for (const auto& crest : overlay.seismic_fronts) {
            const float rx = std::abs(crest.dy) * crest.half_length + 15.f;
            const float ry = std::abs(crest.dx) * crest.half_length + 15.f;
            append_quad(crest.x, crest.y, rx, crest.dx, crest.dy, crest.offset, crest.half_length,
                        true, 0.f, Crest, crest.phase, ry, overlay.airborne_depth);
        }
        for (const auto& p : overlay.earth_particles) {
            if (p.dust) {
                append_quad(p.x, p.y, p.radius, .85f, .66f, .44f, p.opacity, true, 0.f,
                            Vapor, p.shade, 0.f, ground_depth);
            } else {
                append_quad(p.x, p.y, p.radius, std::cos(p.angle), std::sin(p.angle), p.shade,
                            p.opacity, true, 0.f, Shard, 0.f, 0.f, overlay.airborne_depth);
            }
        }
#ifndef DARKREIGN_PORTMASTER
        for (const auto& shadow : overlay.shadows)
            append_quad(shadow.x, shadow.y, shadow.radius, shadow.r, shadow.g, shadow.b,
                        shadow.intensity, true, 0.f, Plain, 0.f, shadow.radius_y, ground_depth);
#endif
        for (const auto& puff : overlay.smoke)
            append_quad(puff.x, puff.y, puff.radius, .22f, .19f, .17f, puff.opacity, puff.strict_fog, 0.f,
                        Smoke, puff.phase, 0.f, puff.sprite_depth);
        for (const auto& effect : overlay.battlefield)
            if (!effect.additive)
                append_quad(effect.x, effect.y, effect.radius, effect.r, effect.g, effect.b,
                            effect.intensity, effect.strict_fog, effect.ring_width,
                            effect.water_only ? Ripple : effect.billow_phase >= 0.f ? Vapor : Plain,
                            effect.billow_phase, effect.water_only ? .68f * effect.radius : effect.radius_y,
                            effect.water_only ? ground_depth : effect.sprite_depth);
        flush();
        api.glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        for (const auto& light : overlay.lights) {
            append_quad(light.x, light.y, light.radius, light.r, light.g, light.b, light.intensity,
                        light.strict_fog, light.ring_width, Plain, 0.f, 0.f, light.sprite_depth);
#ifndef DARKREIGN_PORTMASTER
            if (overlay.water_shimmer && light.radius >= 10.f && light.ring_width == 0.f)
                append_quad(light.x, light.y + .56f * light.radius, .38f * light.radius,
                            light.r, light.g, light.b, light.intensity * .76f, true, 0.f,
                            Reflection, 0.f, .76f * light.radius, ground_depth);
#endif
        }
        for (const auto& effect : overlay.battlefield)
            if (effect.additive)
                append_quad(effect.x, effect.y, effect.radius, effect.r, effect.g, effect.b,
                            effect.intensity, effect.strict_fog, effect.ring_width, Plain, 0.f, effect.radius_y,
                            effect.sprite_depth);
        flush();
        if (!overlay.wreckage.empty()) {
            api.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            for (const auto& p : overlay.wreckage)
                append_quad(p.x, p.y, p.radius, std::cos(p.angle), std::sin(p.angle), p.shade,
                            p.opacity, true, 0.f, Shard, 1.f, 0.f, overlay.airborne_depth);
            flush();
        }
        api.glDisableVertexAttribArray(lights.position);
        api.glDisableVertexAttribArray(lights.uv);
        api.glDisableVertexAttribArray(lights.radial);
        api.glDisableVertexAttribArray(lights.color);
        api.glDisableVertexAttribArray(lights.style);
        api.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    draw_blasts(BlastLayer::Emission);
    draw_trails(overlay.trails, true);
    draw_trails(overlay.vortex_lightning, true);
    api.glDisable(GL_BLEND);
    if (shaking) api.glDisable(GL_SCISSOR_TEST);
#ifndef DARKREIGN_PORTMASTER
    if (overlay.gameplay && (filmic || overlay.screen_pulse.strength > 0.f)) {
        // Read the composited gameplay rectangle only; never allocate a new framebuffer.
        GLint viewport[4]{};
        api.glGetIntegerv(GL_VIEWPORT, viewport);
        const int x0 = drawable_edge(clip.x, viewport[0], viewport[2], width_);
        const int x1 = drawable_edge(clip.x + clip.w, viewport[0], viewport[2], width_);
        const int y1 = viewport[1] + viewport[3] - drawable_edge(clip.y, 0, viewport[3], height_);
        const int y0 = viewport[1] + viewport[3] - drawable_edge(clip.y + clip.h, 0, viewport[3], height_);
        const int w = x1 - x0, h = y1 - y0;
        if (w > 0 && h > 0) {
            auto& target = overlay_->composite;
            api.glActiveTexture(GL_TEXTURE0);
            if (!target.id) api.glGenTextures(1, &target.id);
            api.glBindTexture(GL_TEXTURE_2D, target.id);
            if (target.width != w || target.height != h) {
                api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
                target.width = w;
                target.height = h;
            }
#ifdef _WIN32
            api.glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, x0, y0, w, h);
#else
            overlay_->copy_composite(GL_TEXTURE_2D, 0, 0, 0, x0, y0, w, h);
#endif
            const auto& grade = overlay_->grade;
            grade.use(api, overlay, width_, height_, u_shift, v_shift, indexed);
            set_vec2(overlay_->grade_origin, x0, y0);
            set_vec2(overlay_->grade_size, w, h);
            api.glUniform2f(overlay_->grade_drawable_game_size,
                            static_cast<float>(clip.w) * viewport[2] / width_,
                            static_cast<float>(clip.h) * viewport[3] / height_);
            api.glUniform1i(overlay_->grade_biome, static_cast<int>(overlay.biome));
            api.glUniform1i(overlay_->grade_filmic, filmic);
            const auto& pulse = overlay.screen_pulse;
            api.glUniform4f(overlay_->emp_pulse, pulse.u, pulse.v, pulse.age, pulse.strength);
            api.glUniform1f(overlay_->emp_kind, pulse.kind);
            grade.quad(api, positions, uv);
#ifdef _WIN32
            api.glBindTexture(GL_TEXTURE_2D, 0);
#else
            // The presentation path leaves the uploaded frame bound on unit zero.
            api.glBindTexture(GL_TEXTURE_2D, texture_);
#endif
            api.glActiveTexture(GL_TEXTURE3);
        }
    }
#endif
    api.glUseProgram(0);
    api.glBindTexture(GL_TEXTURE_2D, 0);
#ifndef _WIN32
    if (sample_frame && indexed) {
        api.glActiveTexture(GL_TEXTURE4);
        api.glBindTexture(GL_TEXTURE_2D, 0);
    }
#endif
    if (overlay.terrain) {
        api.glActiveTexture(GL_TEXTURE5);
        api.glBindTexture(GL_TEXTURE_2D, 0);
    }
#ifndef DARKREIGN_PORTMASTER
    if (bloom) {
        api.glActiveTexture(GL_TEXTURE6);
        api.glBindTexture(GL_TEXTURE_2D, 0);
    }
#endif
    api.glActiveTexture(GL_TEXTURE2);
    api.glBindTexture(GL_TEXTURE_2D, 0);
    api.glActiveTexture(GL_TEXTURE1);
    api.glBindTexture(GL_TEXTURE_2D, 0);
    api.glActiveTexture(GL_TEXTURE0);
    api.glPixelStorei(GL_UNPACK_ALIGNMENT, unpack_alignment);
}

void Presenter::ReleaseOverlayTextures() noexcept {
    if (!overlay_ || SDL_GL_GetCurrentContext() != context_) return;
#ifdef _WIN32
    const auto& api = overlay_->api;
#else
    const auto& api = *gles_;
#endif
    if (overlay_->mask.id) api.glDeleteTextures(1, &overlay_->mask.id);
    if (overlay_->fog.id) api.glDeleteTextures(1, &overlay_->fog.id);
    if (overlay_->water.id) api.glDeleteTextures(1, &overlay_->water.id);
    if (overlay_->noise) api.glDeleteTextures(1, &overlay_->noise);
#ifndef DARKREIGN_PORTMASTER
    if (overlay_->composite.id) api.glDeleteTextures(1, &overlay_->composite.id);
    overlay_->composite = {};
#endif
    overlay_->mask = {};
    overlay_->fog = {};
    overlay_->water = {};
    overlay_->noise = 0;
}

void Presenter::ReleaseOverlay(bool context_current) noexcept {
    if (overlay_ && context_current) {
        ReleaseOverlayTextures();
#ifdef _WIN32
        const auto& api = overlay_->api;
#else
        const auto& api = *gles_;
#endif
#ifndef DARKREIGN_PORTMASTER
        auto& bloom = overlay_->bloom;
        bloom.release_targets(api);
#ifndef _WIN32
        if (bloom.emissive_texture) api.glDeleteTextures(1, &bloom.emissive_texture);
#endif
#endif
        for (const auto program : {overlay_->program, overlay_->lights.program, overlay_->shake.program,
                                   overlay_->trail.program, overlay_->blast.program,
#ifndef DARKREIGN_PORTMASTER
                                   bloom.extract.program, bloom.blur.program, overlay_->grade.program,
#endif
                                   })
            if (program) api.glDeleteProgram(program);
    }
    delete overlay_;
    overlay_ = nullptr;
    overlay_failed_ = false;
}

} // namespace dk::video_gl
