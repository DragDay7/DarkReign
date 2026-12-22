#include "platform/video_gl_filters.h"

#include <array>
#include <charconv>
#include <cstdio>
#include <cstring>
#ifdef DARKREIGN_PORTMASTER
#include <algorithm>
#include <cmath>
#endif
#include <new>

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
    if (texture_ && SDL_GL_GetCurrentContext() == context_) glDeleteTextures(1, &texture_);
    texture_ = 0;
    width_ = height_ = 0;
    check_frame_error_ = true;
}

bool Presenter::Draw(const std::uint32_t* argb, Viewport viewport, int drawable_height, std::string* error) {
    if (!texture_ || !argb || viewport.w <= 0 || viewport.h <= 0 ||
        SDL_GL_GetCurrentContext() != context_) {
        if (error) *error = "frame draw: no usable texture, drawable or current OpenGL context";
        return false;
    }
    ActivateSourceTexture();
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_BGRA, GL_UNSIGNED_BYTE, argb);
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

bool Presenter::DrawIndexed(const std::uint8_t*, const std::uint32_t*, bool, Viewport, int, std::string* error) {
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
    if (texture_ && gles_ && SDL_GL_GetCurrentContext() == context_) gles_->glDeleteTextures(1, &texture_);
    texture_ = 0;
    width_ = height_ = 0;
    check_frame_error_ = true;
}

bool Presenter::Draw(const std::uint32_t* argb, Viewport viewport, int drawable_height, std::string* error) {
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
    return DrawGlesFrame(viewport, drawable_height, FrameFormat::Rgba, error);
}

bool Presenter::DrawIndexed(const std::uint8_t* indices, const std::uint32_t* palette_argb, bool palette_dirty,
                            Viewport viewport, int drawable_height, std::string* error) {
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

} // namespace dk::video_gl
