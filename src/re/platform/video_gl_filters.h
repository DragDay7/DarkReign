#pragma once

#include "platform/video_gl.h"

#pragma warning(push, 3)
#include <SDL.h>
#ifdef _WIN32
#include <SDL_opengl.h>
#else
#define SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#include <SDL_opengles2.h>
#undef SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#endif
#pragma warning(pop)

namespace dk::video_gl {

struct FilterProgram {
    GLuint id{};
    GLint tex_size{-1}, view_size{-1}, position{-1}, uv{-1};
};

#ifndef _WIN32
#define DK_GLES_FUNCTIONS(X) \
    X(glGetString) X(glGetError) X(glGetIntegerv) X(glViewport) X(glScissor) X(glClearColor) X(glClear) X(glDisable) X(glEnable) X(glBlendFunc) \
    X(glGenTextures) X(glDeleteTextures) X(glBindTexture) X(glTexParameteri) X(glPixelStorei) \
    X(glTexImage2D) X(glTexSubImage2D) X(glActiveTexture) X(glCreateShader) X(glShaderSource) \
    X(glCompileShader) X(glGetShaderiv) X(glGetShaderInfoLog) X(glCreateProgram) X(glAttachShader) \
    X(glLinkProgram) X(glGetProgramiv) X(glGetProgramInfoLog) X(glDeleteShader) X(glDeleteProgram) \
    X(glUseProgram) X(glGetAttribLocation) X(glGetUniformLocation) X(glUniform1i) X(glUniform2f) \
    X(glUniform1f) X(glUniform4f) \
    X(glEnableVertexAttribArray) X(glDisableVertexAttribArray) X(glVertexAttribPointer) X(glDrawArrays)

struct GlesFunctions {
#define MEMBER(name) decltype(&::name) name = nullptr;
    DK_GLES_FUNCTIONS(MEMBER)
#undef MEMBER

    bool Load(std::string& error) {
#define LOAD(name)                                                              \
        name = reinterpret_cast<decltype(name)>(SDL_GL_GetProcAddress(#name));    \
        if (!name) { error = "Missing GLES entry point " #name; return false; }
        DK_GLES_FUNCTIONS(LOAD)
#undef LOAD
        return true;
    }
};
#undef DK_GLES_FUNCTIONS
#endif

} // namespace dk::video_gl
