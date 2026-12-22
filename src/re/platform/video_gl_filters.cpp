#include "platform/video_gl_filters.h"

#include <array>
#include <new>

namespace dk::video_gl {
namespace {

constexpr char pixel_fragment_common[] = R"GLSL(
varying COORD_PRECISION vec2 v_uv;
uniform sampler2D u_source;
uniform COORD_PRECISION vec2 u_tex_size;
#ifdef HQ4X_GRID
uniform COORD_PRECISION vec2 u_view_size;
#endif
#ifdef INDEXED_SOURCE
uniform sampler2D u_palette;
#endif

// Work in byte-valued RGB so palette comparisons and integer blend weights
// do not depend on equality of normalized texture samples.
vec3 fetch(COORD_PRECISION vec2 coord) {
    COORD_PRECISION vec2 uv = (clamp(coord, vec2(0.0), u_tex_size - 1.0) + 0.5) / u_tex_size;
#ifdef INDEXED_SOURCE
    float index = floor(texture2D(u_source, uv).r * 255.0 + 0.5);
    vec3 rgb = texture2D(u_palette, vec2((index + 0.5) / 256.0, 0.5)).bgr;
#elif defined(GLES_SOURCE)
    vec3 rgb = texture2D(u_source, uv).bgr;
#else
    vec3 rgb = texture2D(u_source, uv).rgb;
#endif
    return floor(rgb * 255.0 + 0.5);
}

bool same(vec3 a, vec3 b) { return all(equal(a, b)); }
vec3 filter_pixel(COORD_PRECISION vec2 p, vec2 q);

void main() {
#ifdef HQ4X_GRID
    // At 2x presentation a destination sample falls on a 4x subpixel
    // boundary. Recover the destination pixel before mapping to the HQ grid.
    COORD_PRECISION vec2 center = floor(v_uv * u_view_size) + 0.5;
    COORD_PRECISION vec2 pixel = min(floor(center * (u_tex_size * 4.0 / u_view_size)), u_tex_size * 4.0 - 1.0);
    COORD_PRECISION vec2 p = floor(pixel * 0.25);
    gl_FragColor = vec4(filter_pixel(p, pixel - 4.0 * p) / 255.0, 1.0);
#else
    COORD_PRECISION vec2 pixel = min(floor(v_uv * u_tex_size * 2.0), u_tex_size * 2.0 - 1.0);
    COORD_PRECISION vec2 p = floor(pixel * 0.5);
    gl_FragColor = vec4(filter_pixel(p, pixel - 2.0 * p) / 255.0, 1.0);
#endif
}
)GLSL";

// Derek Liauw Kie Fa's 2xSaI decision tree (GPL-2.0-or-later).
constexpr char sai_fragment[] = R"GLSL(
float vote(vec3 a, vec3 b, vec3 c, vec3 d) {
    float first = (same(a, c) ? 1.0 : 0.0) + (same(a, d) ? 1.0 : 0.0);
    float second = (!same(a, c) && same(b, c) ? 1.0 : 0.0)
                 + (!same(a, d) && same(b, d) ? 1.0 : 0.0);
    return step(first, 1.0) - step(second, 1.0);
}

vec3 filter_pixel(COORD_PRECISION vec2 p, vec2 q) {
    vec3 a = fetch(p);
    if (q.x + q.y == 0.0) return a;
    vec3 b = fetch(p + vec2(1, 0));
    vec3 c = fetch(p + vec2(0, 1));
    vec3 d = fetch(p + vec2(1, 1));
    if (same(a, b) && same(a, c) && same(a, d)) return a;
    bool ad = same(a, d), bc = same(b, c);

    if (q.y == 0.0) {
        vec3 e = fetch(p + vec2(0, -1)), f = fetch(p + vec2(1, -1));
        if (ad && !bc) {
            if ((same(a, e) && same(b, fetch(p + vec2(2, 1)))) ||
                (same(a, c) && same(a, f) && !same(b, e) && same(b, fetch(p + vec2(2, -1))))) return a;
        } else if (bc && !ad) {
            if ((same(b, f) && same(a, fetch(p + vec2(-1, 1)))) ||
                (same(b, e) && same(b, d) && !same(a, f) && same(a, fetch(p + vec2(-1, -1))))) return b;
        } else if (!ad && !bc) {
            if (same(a, c) && same(a, f) && !same(b, e) && same(b, fetch(p + vec2(2, -1)))) return a;
            if (same(b, e) && same(b, d) && !same(a, f) && same(a, fetch(p + vec2(-1, -1)))) return b;
        }
        return floor((a + b) * 0.5);
    }

    if (q.x == 0.0) {
        vec3 g = fetch(p + vec2(-1, 0)), h = fetch(p + vec2(-1, 1));
        if (ad && !bc) {
            if ((same(a, g) && same(c, fetch(p + vec2(1, 2)))) ||
                (same(a, b) && same(a, h) && !same(g, c) && same(c, fetch(p + vec2(-1, 2))))) return a;
        } else if (bc && !ad) {
            if ((same(c, h) && same(a, fetch(p + vec2(1, -1)))) ||
                (same(c, g) && same(c, d) && !same(a, h) && same(a, fetch(p + vec2(-1, -1))))) return c;
        } else if (!ad && !bc) {
            if (same(a, b) && same(a, h) && !same(g, c) && same(c, fetch(p + vec2(-1, 2)))) return a;
            if (same(c, g) && same(c, d) && !same(a, h) && same(a, fetch(p + vec2(-1, -1)))) return c;
        }
        return floor((a + c) * 0.5);
    }

    if (ad && !bc) return a;
    if (bc && !ad) return b;
    if (ad && bc) {
        float edge = vote(a, b, fetch(p + vec2(-1, 0)), fetch(p + vec2(0, -1)))
                   - vote(b, a, fetch(p + vec2(2, 0)), fetch(p + vec2(1, -1)))
                   - vote(b, a, fetch(p + vec2(-1, 1)), fetch(p + vec2(0, 2)))
                   + vote(a, b, fetch(p + vec2(2, 1)), fetch(p + vec2(1, 2)));
        if (edge > 0.0) return a;
        if (edge < 0.0) return b;
    }
    return floor((a + b + c + d) * 0.25);
}
)GLSL";

// HQ4x by Maxim Stepin. Each subpixel uses the upstream hqx neighbor weights.
constexpr char hq_fragment[] = R"GLSL(
uniform sampler2D u_rules;

// Rounding a YUV component before floor() can cross a decision threshold.
// RGB samples and the rule blend do not need this extra precision.
EXACT_PRECISION vec3 yuv(EXACT_PRECISION vec3 c) {
    EXACT_PRECISION float y = dot(c, vec3(0.299, 0.587, 0.114));
    EXACT_PRECISION vec2 uv = vec2(dot(c, vec3(-0.169, -0.331, 0.500)),
                                   dot(c, vec3(0.500, -0.419, -0.081)));
    return vec3(floor(y), sign(uv) * floor(abs(uv)));
}

float differs(EXACT_PRECISION vec3 a, EXACT_PRECISION vec3 b) {
    return any(greaterThan(abs(a - b), vec3(48.0, 7.0, 6.0))) ? 1.0 : 0.0;
}

vec3 neighbor(float i, vec3 c0, vec3 c1, vec3 c2, vec3 c3, vec3 c4,
              vec3 c5, vec3 c6, vec3 c7, vec3 c8) {
    if (i < 4.0) {
        if (i < 2.0) return i == 0.0 ? c0 : c1;
        return i == 2.0 ? c2 : c3;
    }
    if (i < 6.0) return i == 4.0 ? c4 : c5;
    if (i < 8.0) return i == 6.0 ? c6 : c7;
    return c8;
}

vec3 filter_pixel(COORD_PRECISION vec2 p, vec2 q) {
    vec3 c0 = fetch(p + vec2(-1, -1)), c1 = fetch(p + vec2(0, -1)), c2 = fetch(p + vec2(1, -1));
    vec3 c3 = fetch(p + vec2(-1, 0)), c5 = fetch(p + vec2(1, 0));
    vec3 c6 = fetch(p + vec2(-1, 1)), c7 = fetch(p + vec2(0, 1)), c8 = fetch(p + vec2(1, 1));
    vec3 center = fetch(p);
    EXACT_PRECISION vec3 n = yuv(c1), e = yuv(c5), s = yuv(c7), w = yuv(c3);
    EXACT_PRECISION vec3 c = yuv(center);
    float pattern = differs(c, yuv(c0)) + 2.0 * differs(c, n) + 4.0 * differs(c, yuv(c2))
                  + 8.0 * differs(c, w) + 16.0 * differs(c, e) + 32.0 * differs(c, yuv(c6))
                  + 64.0 * differs(c, s) + 128.0 * differs(c, yuv(c8));
    // Pattern zero can still interpolate different colors in a gradient.
    if (pattern == 0.0 && same(c0, center) && same(c1, center) && same(c2, center) &&
        same(c3, center) && same(c5, center) && same(c6, center) && same(c7, center) && same(c8, center))
        return center;
    float row = differs(n, e) + 2.0 * differs(w, n) + 4.0 * differs(e, s) + 8.0 * differs(s, w)
              + 16.0 * (q.x + 4.0 * q.y);
    vec4 rule = floor(texture2D(u_rules, (vec2(pattern, row) + 0.5) / 256.0) * 255.0 + 0.5);
    vec3 a = neighbor(mod(rule.x, 16.0), c0, c1, c2, c3, center, c5, c6, c7, c8);
    vec3 b = neighbor(floor(rule.x / 16.0), c0, c1, c2, c3, center, c5, c6, c7, c8);
    vec3 d = neighbor(rule.y, c0, c1, c2, c3, center, c5, c6, c7, c8);
    return floor((a * rule.z + b * rule.w + d * (16.0 - rule.z - rule.w)) * (1.0 / 16.0));
}
)GLSL";

#ifndef DARKREIGN_PORTMASTER
// Zenju's xBRZ 1.8: directional corner preprocessing and the 2x blend rules.
// The game frame is opaque and sampler edges are clamped, not transparent.
constexpr char xbrz_fragment[] = R"GLSL(
// Full byte-range distances can overflow a mediump squared length. Keep
// the comparisons and weighted rounding at the original precision.
EXACT_PRECISION float dist(EXACT_PRECISION vec3 a, EXACT_PRECISION vec3 b) {
    EXACT_PRECISION vec3 d = a - b;
    EXACT_PRECISION float y = dot(d, vec3(0.2627, 0.6780, 0.0593));
    return length(vec3(y, (d.b - y) * (0.5 / 0.9407), (d.r - y) * (0.5 / 0.7373)));
}

bool near_color(vec3 a, vec3 b) { return dist(a, b) < 30.0; }

bool needs_corner(vec3 f, vec3 g, vec3 j) {
    return !same(f, g) && !same(f, j);
}

float corner(vec3 f, vec3 g, vec3 j, vec3 k, vec3 i, vec3 c, vec3 n,
             vec3 h, vec3 e, vec3 o, vec3 b, vec3 l) {
    EXACT_PRECISION float jg = dist(i, f) + dist(f, c) + dist(n, k) + dist(k, h) + 4.0 * dist(j, g);
    EXACT_PRECISION float fk = dist(e, j) + dist(j, o) + dist(b, g) + dist(g, l) + 4.0 * dist(f, k);
    return jg < fk ? (3.6 * jg < fk ? 2.0 : 1.0) : 0.0;
}

vec3 blend(EXACT_PRECISION vec3 result, vec2 q, float current, float top_right, float bottom_left,
           vec3 b, vec3 c, vec3 d, vec3 e, vec3 f, vec3 g, vec3 h, vec3 i) {
    if (current == 0.0 || q.x + q.y == 0.0) return result;
    bool line = current == 2.0 || !(
         (top_right != 0.0 && !near_color(e, g)) ||
         (bottom_left != 0.0 && !near_color(e, c)) ||
         (!near_color(e, i) && near_color(g, h) && near_color(h, i) && near_color(i, f) && near_color(f, c)));
    EXACT_PRECISION vec3 selected = dist(e, f) <= dist(e, h) ? f : h;
    if (!line) return q.x * q.y == 1.0 ? floor((79.0 * result + 21.0 * selected) / 100.0 + 0.0001) : result;
    EXACT_PRECISION float fg = dist(f, g), hc = dist(h, c);
    bool shallow = 2.2 * fg <= hc && !same(e, g) && !same(d, g);
    bool steep = 2.2 * hc <= fg && !same(e, c) && !same(b, c);
    if (q.x * q.y == 1.0) {
        if (shallow && steep) return floor((result + 5.0 * selected) / 6.0 + 0.0001);
        if (shallow || steep) return floor((result + 3.0 * selected) / 4.0);
        return floor((result + selected) * 0.5);
    }
    if ((q.x == 0.0 && shallow) || (q.y == 0.0 && steep))
        return floor((3.0 * result + selected) * 0.25);
    return result;
}

vec3 filter_pixel(COORD_PRECISION vec2 p, vec2 q) {
    vec3 e = fetch(p);
    vec3 b = fetch(p + vec2(0, -1)), d = fetch(p + vec2(-1, 0));
    vec3 f = fetch(p + vec2(1, 0)), h = fetch(p + vec2(0, 1));
    if ((same(e, b) || same(e, d)) && (same(e, f) || same(e, h)) &&
        (same(e, b) || same(e, f)) && (same(e, d) || same(e, h))) return e;
    vec3 a = fetch(p + vec2(-1, -1)), c = fetch(p + vec2(1, -1));
    vec3 g = fetch(p + vec2(-1, 1)), i = fetch(p + vec2(1, 1));

    float br = 0.0, tr = 0.0, tl = 0.0, bl = 0.0;
    bool need_br = needs_corner(e, f, h), need_tr = needs_corner(e, b, f);
    bool need_tl = needs_corner(e, d, b), need_bl = needs_corner(e, h, d);
    vec3 east, south, west, north;
    if (need_br || need_tr) east = fetch(p + vec2(2, 0));
    if (need_br || need_bl) south = fetch(p + vec2(0, 2));
    if (need_tl || need_bl) west = fetch(p + vec2(-2, 0));
    if (need_tr || need_tl) north = fetch(p + vec2(0, -2));
    if (need_br)
        br = corner(e, f, h, i, g, c, south, east,
                    d, fetch(p + vec2(1, 2)), b, fetch(p + vec2(2, 1)));
    if (need_tr)
        tr = corner(e, b, f, c, i, a, east, north,
                    h, fetch(p + vec2(2, -1)), d, fetch(p + vec2(1, -2)));
    if (need_tl)
        tl = corner(e, d, b, a, c, g, north, west,
                    f, fetch(p + vec2(-1, -2)), h, fetch(p + vec2(-2, -1)));
    if (need_bl)
        bl = corner(e, h, d, g, a, i, west, south,
                    b, fetch(p + vec2(-2, 1)), f, fetch(p + vec2(-1, 2)));

    vec3 result = blend(e, q, br, tr, bl, b, c, d, e, f, g, h, i);
    result = blend(result, vec2(1.0 - q.y, q.x), tr, tl, br, d, a, h, e, b, i, f, c);
    result = blend(result, 1.0 - q, tl, bl, tr, h, g, f, e, d, c, b, a);
    return blend(result, vec2(q.y, 1.0 - q.x), bl, br, tl, f, i, b, e, h, a, d, g);
}
)GLSL";
#endif

} // namespace

#ifdef _WIN32
#define DK_FILTER_GL_FUNCTIONS(X) \
    X(glCreateShader, PFNGLCREATESHADERPROC) X(glShaderSource, PFNGLSHADERSOURCEPROC) \
    X(glCompileShader, PFNGLCOMPILESHADERPROC) X(glGetShaderiv, PFNGLGETSHADERIVPROC) \
    X(glGetShaderInfoLog, PFNGLGETSHADERINFOLOGPROC) X(glCreateProgram, PFNGLCREATEPROGRAMPROC) \
    X(glAttachShader, PFNGLATTACHSHADERPROC) X(glLinkProgram, PFNGLLINKPROGRAMPROC) \
    X(glGetProgramiv, PFNGLGETPROGRAMIVPROC) X(glGetProgramInfoLog, PFNGLGETPROGRAMINFOLOGPROC) \
    X(glDeleteShader, PFNGLDELETESHADERPROC) X(glDeleteProgram, PFNGLDELETEPROGRAMPROC) \
    X(glUseProgram, PFNGLUSEPROGRAMPROC) X(glGetUniformLocation, PFNGLGETUNIFORMLOCATIONPROC) \
    X(glGetAttribLocation, PFNGLGETATTRIBLOCATIONPROC) X(glUniform1i, PFNGLUNIFORM1IPROC) \
    X(glUniform2f, PFNGLUNIFORM2FPROC) X(glActiveTexture, PFNGLACTIVETEXTUREPROC) \
    X(glGenTextures, decltype(&::glGenTextures)) X(glDeleteTextures, decltype(&::glDeleteTextures)) \
    X(glBindTexture, decltype(&::glBindTexture)) X(glTexParameteri, decltype(&::glTexParameteri)) \
    X(glTexImage2D, decltype(&::glTexImage2D)) X(glPixelStorei, decltype(&::glPixelStorei)) \
    X(glGetError, decltype(&::glGetError))

struct FilterFunctions {
#define MEMBER(name, type) type name{};
    DK_FILTER_GL_FUNCTIONS(MEMBER)
#undef MEMBER
    bool Load(std::string& error) {
#define LOAD(name, type)                                                                     \
        name = reinterpret_cast<type>(SDL_GL_GetProcAddress(#name));                          \
        if (!name) { error = "Missing GL filter entry point " #name; return false; }
        DK_FILTER_GL_FUNCTIONS(LOAD)
#undef LOAD
        return true;
    }
};
#undef DK_FILTER_GL_FUNCTIONS
#else
using FilterFunctions = GlesFunctions;
#endif

struct PixelFilterPrograms
#ifdef _WIN32
    : FilterFunctions
#endif
{
    std::array<std::array<FilterProgram, 2>, 3> programs{};
    GLuint rules{};
};

namespace {

#include "video_hq4x_rules.inc"

constexpr auto MakeHqTexture() {
    static_assert(std::size(hq_rule_ids) == 256);
    std::array<std::uint8_t, 128> by_id{};
    for (std::size_t i = 0; i < std::size(hq_rules); ++i)
        by_id[static_cast<unsigned char>(hq_rule_alphabet[i])] = static_cast<std::uint8_t>(i);
    std::array<std::array<std::uint8_t, 4>, 256 * 256> result{};
    for (std::size_t row = 0; row < 256; ++row)
        for (std::size_t x = 0; x < 256; ++x)
            result[row * 256 + x] = hq_rules[by_id[static_cast<unsigned char>(hq_rule_ids[row][x])]];
    return result;
}

bool MakeHqTexture(const FilterFunctions& api, GLuint& rules, std::string& error) {
    static const auto table = MakeHqTexture();
    api.glActiveTexture(GL_TEXTURE2);
    api.glGenTextures(1, &rules);
    api.glBindTexture(GL_TEXTURE_2D, rules);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    api.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, table.data());
    api.glActiveTexture(GL_TEXTURE0);
    if (api.glGetError() == GL_NO_ERROR && rules) return true;
    if (rules) api.glDeleteTextures(1, &rules);
    rules = 0;
    error = "Could not allocate the HQ4x rules texture";
    return false;
}

GLuint CompileFilterShader(const FilterFunctions& api, GLenum kind, const char* text, std::string& error) {
    const auto shader = api.glCreateShader(kind);
    if (!shader) {
        error = "glCreateShader failed for the scaling filter";
        return 0;
    }
    api.glShaderSource(shader, 1, &text, nullptr);
    api.glCompileShader(shader);
    GLint compiled{};
    api.glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled) return shader;
    char log[1024]{};
    api.glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    api.glDeleteShader(shader);
    error = std::string("Scaling filter shader compile failed: ") + log;
    return 0;
}

bool BuildPixelFilter(const FilterFunctions& api, sdl_video::ScalingFilter filter, bool indexed,
                      FilterProgram& result, std::string& error) {
#ifdef _WIN32
    constexpr char vertex_source[] = R"GLSL(#version 120
varying vec2 v_uv;
void main() {
    v_uv = gl_MultiTexCoord0.xy;
    gl_Position = gl_Vertex;
}
)GLSL";
    std::string source = "#version 120\n#define COORD_PRECISION\n";
#else
    // Both stages use the same qualifier on the interpolated source position.
    constexpr char vertex_source[] = R"GLSL(#version 100
#ifdef GL_FRAGMENT_PRECISION_HIGH
varying highp vec2 v_uv;
#else
varying mediump vec2 v_uv;
#endif
attribute vec2 a_position;
attribute vec2 a_uv;
void main() {
    v_uv = a_uv;
    gl_Position = vec4(a_position, 0.0, 1.0);
}
)GLSL";
    std::string source = R"GLSL(#version 100
precision mediump float;
#ifdef GL_FRAGMENT_PRECISION_HIGH
#define COORD_PRECISION highp
#else
#define COORD_PRECISION mediump
#endif
#define GLES_SOURCE
)GLSL";
    if (indexed) source += "#define INDEXED_SOURCE\n";
#endif
    using sdl_video::ScalingFilter;
    source += "#define EXACT_PRECISION COORD_PRECISION\n";
    if (filter == ScalingFilter::Hq4x) source += "#define HQ4X_GRID\n";
    source += pixel_fragment_common;
    switch (filter) {
    case ScalingFilter::Sai2x: source += sai_fragment; break;
    case ScalingFilter::Xbrz2x:
#ifdef DARKREIGN_PORTMASTER
        return false;
#else
        source += xbrz_fragment;
        break;
#endif
    case ScalingFilter::Hq4x: source += hq_fragment; break;
    case ScalingFilter::Off: return false;
    }
    const auto vertex = CompileFilterShader(api, GL_VERTEX_SHADER, vertex_source, error);
    if (!vertex) return false;
    const auto fragment = CompileFilterShader(api, GL_FRAGMENT_SHADER, source.c_str(), error);
    if (!fragment) {
        api.glDeleteShader(vertex);
        return false;
    }
    const auto program = api.glCreateProgram();
    GLint linked{};
    if (program) {
        api.glAttachShader(program, vertex);
        api.glAttachShader(program, fragment);
        api.glLinkProgram(program);
        api.glGetProgramiv(program, GL_LINK_STATUS, &linked);
    }
    api.glDeleteShader(vertex);
    api.glDeleteShader(fragment);
    if (!linked) {
        char log[1024]{};
        if (program) {
            api.glGetProgramInfoLog(program, sizeof(log), nullptr, log);
            api.glDeleteProgram(program);
        }
        error = std::string("Scaling filter program link failed: ") + log;
        return false;
    }

    FilterProgram built{program, api.glGetUniformLocation(program, "u_tex_size")};
    built.view_size = api.glGetUniformLocation(program, "u_view_size");
#ifndef _WIN32
    built.position = api.glGetAttribLocation(program, "a_position");
    built.uv = api.glGetAttribLocation(program, "a_uv");
#endif
    const auto input = api.glGetUniformLocation(program, "u_source");
    const auto palette = indexed ? api.glGetUniformLocation(program, "u_palette") : -1;
    const auto rules = filter == ScalingFilter::Hq4x ? api.glGetUniformLocation(program, "u_rules") : -1;
    if (built.tex_size < 0 || input < 0 || (indexed && palette < 0) ||
        (filter == ScalingFilter::Hq4x && (rules < 0 || built.view_size < 0))
#ifndef _WIN32
        || built.position < 0 || built.uv < 0
#endif
    ) {
        api.glDeleteProgram(program);
        error = "Scaling filter shader inputs are unavailable";
        return false;
    }
    api.glUseProgram(program);
    api.glUniform1i(input, 0);
    if (palette >= 0) api.glUniform1i(palette, 1);
    if (rules >= 0) api.glUniform1i(rules, 2);
    api.glUseProgram(0);
    if (api.glGetError() != GL_NO_ERROR) {
        api.glDeleteProgram(program);
        error = "Could not configure scaling filter shader inputs";
        return false;
    }
    result = built;
    return true;
}

std::size_t FilterIndex(sdl_video::ScalingFilter filter) {
    return static_cast<std::size_t>(filter) - 1;
}

} // namespace

bool Presenter::SetScalingFilter(sdl_video::ScalingFilter filter, std::string& error) {
    using sdl_video::ScalingFilter;
    if (!sdl_video::ScalingFilterAvailable(filter)) {
        error = "Scaling filter is unavailable in this build";
        return false;
    }
    if (filter != ScalingFilter::Off && (!context_ || SDL_GL_GetCurrentContext() != context_)) {
        error = "Scaling filter requires a current GL context";
        return false;
    }
#ifdef _WIN32
    if (!PreparePixelFilter(filter, FrameFormat::Rgba, error)) return false;
#else
    if (texture_ && !PreparePixelFilter(filter, frame_format_, error)) return false;
#endif
    if (scaling_filter_ != filter) check_frame_error_ = true;
    scaling_filter_ = filter;
    UpdateFrameSampling();
    return true;
}

bool Presenter::PreparePixelFilter(sdl_video::ScalingFilter filter, FrameFormat format, std::string& error) {
    using sdl_video::ScalingFilter;
    if (filter == ScalingFilter::Off) return true;
    if (!pixel_filters_) {
        auto* filters = new (std::nothrow) PixelFilterPrograms;
        if (!filters) {
            error = "Could not allocate the scaling filter cache";
            return false;
        }
#ifdef _WIN32
        if (!filters->Load(error)) {
            delete filters;
            return false;
        }
#endif
        pixel_filters_ = filters;
    }
#ifdef _WIN32
    const auto& api = *pixel_filters_;
#else
    const auto& api = *gles_;
#endif
    const auto fail = [&] {
        api.glUseProgram(0);
        api.glActiveTexture(GL_TEXTURE0);
        // A failed shader/texture allocation must not poison the first
        // unfiltered frame with an error left by the optional path.
        for (int i = 0; i < 16 && api.glGetError() != GL_NO_ERROR; ++i) {}
        return false;
    };
    const bool indexed = format == FrameFormat::Indexed8;
    auto& program = pixel_filters_->programs[FilterIndex(filter)][indexed];
    if (!program.id && !BuildPixelFilter(api, filter, indexed, program, error)) return fail();
    auto& rules = pixel_filters_->rules;
    if (filter == ScalingFilter::Hq4x && !rules && !MakeHqTexture(api, rules, error)) return fail();
    return true;
}

void Presenter::UpdateFrameSampling() {
    if (!texture_ || SDL_GL_GetCurrentContext() != context_) return;
#ifdef _WIN32
    if (!pixel_filters_) return;
    const auto& api = *pixel_filters_;
#else
    const auto& api = *gles_;
#endif
    const GLint sampler = scaling_filter_ == sdl_video::ScalingFilter::Off && linear_sampling_ ? GL_LINEAR : GL_NEAREST;
    api.glActiveTexture(GL_TEXTURE0);
    api.glBindTexture(GL_TEXTURE_2D, texture_);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, sampler);
    api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, sampler);
}

const FilterProgram* Presenter::UsePixelFilter(Viewport viewport, FrameFormat format) {
    if (!pixel_filters_ || scaling_filter_ == sdl_video::ScalingFilter::Off ||
        (viewport.w <= width_ && viewport.h <= height_))
        return nullptr;
#ifdef _WIN32
    const auto& api = *pixel_filters_;
#else
    const auto& api = *gles_;
#endif
    const auto& program = pixel_filters_->programs[FilterIndex(scaling_filter_)][format == FrameFormat::Indexed8];
    if (!program.id || (scaling_filter_ == sdl_video::ScalingFilter::Hq4x && !pixel_filters_->rules))
        return nullptr;
    if (scaling_filter_ == sdl_video::ScalingFilter::Hq4x) {
        api.glActiveTexture(GL_TEXTURE2);
        api.glBindTexture(GL_TEXTURE_2D, pixel_filters_->rules);
        api.glActiveTexture(GL_TEXTURE0);
    }
    api.glUseProgram(program.id);
    api.glUniform2f(program.tex_size, static_cast<float>(width_), static_cast<float>(height_));
    if (program.view_size >= 0)
        api.glUniform2f(program.view_size, static_cast<float>(viewport.w), static_cast<float>(viewport.h));
    return &program;
}

#ifdef _WIN32
void Presenter::ActivateSourceTexture() const {
    if (pixel_filters_) pixel_filters_->glActiveTexture(GL_TEXTURE0);
}

void Presenter::FinishPixelFilter() const {
    pixel_filters_->glUseProgram(0);
}
#endif

void Presenter::ReleasePixelFilters(bool context_current) noexcept {
    if (pixel_filters_ && context_current) {
#ifdef _WIN32
        const auto& api = *pixel_filters_;
#else
        const auto& api = *gles_;
#endif
        for (auto& pair : pixel_filters_->programs)
            for (const auto& program : pair)
                if (program.id) api.glDeleteProgram(program.id);
        if (pixel_filters_->rules) api.glDeleteTextures(1, &pixel_filters_->rules);
    }
    delete pixel_filters_;
    pixel_filters_ = nullptr;
    scaling_filter_ = sdl_video::ScalingFilter::Off;
}

} // namespace dk::video_gl
