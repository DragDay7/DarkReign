#pragma once

#include "render/video_display.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#ifdef DARKREIGN_PORTMASTER
#include <optional>
#endif

struct SDL_Window;
namespace dk::atmosphere { enum class Biome; }

namespace dk::video_gl {

enum class FrameFormat { Rgba, Indexed8 };
struct FilterProgram;
struct PixelFilterPrograms;

struct Viewport {
    int x{}, y{}, w{}, h{};
};

struct Point {
    int x{}, y{};
};

struct WorldShake {
    Viewport viewport; // Stationary presentation viewport, in drawable pixels.
    int drawable_height{};
    float x{}, y{}; // World displacement in logical pixels.
    bool active() const noexcept { return (x != 0.f || y != 0.f) && viewport.w > 0 && viewport.h > 0; }
};

// Craters can receive an HQ discharge without lighting the next building
// or a unit that has already driven over the ruins.
inline constexpr std::uint8_t ground_depth = 255, crater_depth = 254, foundation_depth = 253;

struct LightQuad {
    float x{}, y{}, radius{}; // Logical pixels relative to the overlay clip.
    float r{}, g{}, b{}, intensity{};
    bool strict_fog{};
    float ring_width{}; // Fraction of radius. Zero uses the ordinary radial falloff.
    bool additive{}; // Used for battlefield quads; point lights are always additive.
    float radius_y{}; // Zero uses a circular quad.
    bool water_only{}; // Surface waves stay on visible water.
    float sprite_depth{}; // Minimum visible sprite mask value, in bytes. Zero ignores sprite depth.
    float billow_phase{-1.f}; // Nonnegative for drifting dust and vapor, in noise UVs.
};

struct SmokeQuad {
    float x{}, y{}, radius{}, opacity{}, phase{}; // Overlay-local pixels; phase in noise UVs.
    bool strict_fog{};
    float sprite_depth{};
};

struct ScorchQuad {
    float x{}, y{}, radius{}, opacity{}, heat{}, seed{};
};

struct AmbientDetail {
    enum Kind { Drift, Leaf, Ripple } kind;
    float x{}, y{}, radius_x{}, radius_y{};
    float r{}, g{}, b{}, opacity{};
    float phase{}; // Noise offset, leaf angle or fractional ripple width.
};

struct FractureQuad {
    static constexpr float radius = 18.f;
    float x{}, y{}, dx{}, dy{}, age{}, seed{}; // Travel direction, normalized age and fixed texture phase.
};

struct SeismicFront {
    float x{}, y{}, dx{}, dy{}; // Midpoint of a continuous run of land, and direction of travel.
    float half_length{}, offset{}, phase{};
};

struct EarthParticle {
    float x{}, y{}, radius{}, opacity{}, angle{}, shade{};
    bool dust{};
};

inline constexpr std::size_t blast_capacity = 32;
struct BlastQuad {
    enum Kind { Dome, Shockwave, HeatHaze, VortexShockwave, VortexLens, ElectricArc,
                Heal, Repair, Boost, Construction, Upgrade, Headquarters };
    float x{}, y{}, radius_x{}, radius_y{}; // Clip-local logical pixels.
    float age{}, seed{}; // Normalized age and tileable noise phase.
    Kind kind{};
    float intensity{};
    float sprite_depth{};

    bool refracts() const {
        return kind == Shockwave || kind == VortexShockwave || kind == HeatHaze || kind == VortexLens;
    }
};

inline constexpr std::size_t vortex_lens_capacity = 8, electric_arc_capacity = 16;
inline constexpr std::size_t support_capacity = 16, completion_capacity = 8;
inline constexpr std::size_t ability_capacity = vortex_lens_capacity + electric_arc_capacity +
                                                support_capacity + completion_capacity;
#ifndef DARKREIGN_PORTMASTER
struct AmbientTint {
    float r{1.f}, g{1.f}, b{1.f}, darkness{};
};

struct ScreenPulse {
    float u{}, v{}, age{}, strength{}, kind{}; // Top-down clip UV; 0 = shock, 1 = interference.
};
#endif

struct TrailVertex {
    float x{}, y{}, offset_x{}, offset_y{}; // Clip-local logical pixels, before camera shake.
    float r{}, g{}, b{}, alpha{}, side{};
    float sprite_depth{};
};

struct TrailRibbon {
    std::span<const TrailVertex> vertices;
    bool additive{};
    bool strict_fog{};
};

struct EnhancedOverlay {
    Viewport clip;
    const std::uint8_t* mask{}; // 0 = UI, 128..252 = sprites front to back, then foundation, crater and terrain.
    const std::uint8_t* fog{};
    int fog_width{}, fog_height{};
    Point fog_origin;       // First fog corner relative to clip
    Point world_origin;     // World pixel at the clip origin
    Point map_size;
    Viewport sky_clip;      // Local to the overlay clip; empty disables clouds
    Point mist_origin;
    double cloud_seconds{}, mist_seconds{};
#ifndef DARKREIGN_PORTMASTER
    double weather_seconds{}; // Monotonic visual clock, shared with the captured sky.
    AmbientTint ambient_tint;
    ScreenPulse screen_pulse;
    std::span<const LightQuad> shadows;
    std::span<const TrailRibbon> headlights;
#endif
    std::span<const LightQuad> lights; // Backed by the presentation thread's fixed light buffer.
    const std::uint8_t* terrain{}; // Luminance: water coverage. Alpha: current tile visibility.
    int water_width{}, water_height{};
    Point water_origin; // Top-left of the first tile relative to the clip.
    bool water_shimmer{};
    std::span<const AmbientDetail> ambient;
    std::span<const ScorchQuad> scorches;
    std::span<const FractureQuad> fractures;
    std::span<const SeismicFront> seismic_fronts;
    std::span<const EarthParticle> earth_particles, wreckage;
    float airborne_depth{}; // Raised crests and flying debris pass behind aircraft.
    std::span<const SmokeQuad> smoke;
    std::span<const LightQuad> battlefield; // Additive shockwaves/sparks and alpha-blended wakes/dust.
    std::span<const BlastQuad> blasts;
    std::span<const BlastQuad> abilities;
    std::span<const TrailRibbon> trails;
    std::span<const TrailRibbon> vortex_lightning;
    bool gameplay{};
    bool color_grade{};
    atmosphere::Biome biome{};

    bool has_radial_effects() const {
#ifndef DARKREIGN_PORTMASTER
        if (!shadows.empty()) return true;
#endif
        return !lights.empty() || !smoke.empty() || !battlefield.empty() || !ambient.empty() || !scorches.empty() ||
               !fractures.empty() || !seismic_fronts.empty() || !earth_particles.empty() || !wreckage.empty();
    }
};

struct OverlayResources;

struct FrameEffects {
    const EnhancedOverlay* overlay{}; // Prepared by PrepareOverlay, valid through this draw.
    WorldShake shake{};
    unsigned framebuffer{}; // Target to restore after the offscreen bloom passes.
};

bool IsDesktopVersionSupported(const char* version) noexcept;
Viewport FitViewport(int frame_w, int frame_h, int drawable_w, int drawable_h) noexcept;
Point LogicalToClient(Viewport viewport, int x, int y, int frame_w, int frame_h,
                      int drawable_w, int drawable_h, int client_w, int client_h) noexcept;

#ifdef DARKREIGN_PORTMASTER
std::optional<Point> TouchToLogical(Viewport viewport, float x, float y, int frame_w, int frame_h,
                                    int drawable_w, int drawable_h) noexcept;
#endif

#ifndef _WIN32
struct GlesFunctions;
const char* GlesVertexShaderSource() noexcept;
const char* GlesFragmentShaderSource() noexcept;
const char* GlesIndexedFragmentShaderSource() noexcept;
#endif

// The window owner calls all presenter operations on its own thread.
// The context belongs to the window, independent of the current frame texture.
class Presenter {
public:
    static bool RequestAttributes(std::string& error);
    static SDL_Window* CreateGlWindow(const char* title, int width, int height,
                                      std::uint32_t flags, std::string& error);
    bool Open(SDL_Window* window, std::string& info, std::string& error);
    void Close();
    bool AllocateFrame(int width, int height, bool linear, std::string& error,
                       FrameFormat format = FrameFormat::Rgba);
    bool SetScalingFilter(sdl_video::ScalingFilter filter, std::string& error);
    void ReleaseFrame(); // Also releases the overlay textures, including its noise tile.
    bool Draw(const std::uint32_t* argb, Viewport viewport, int drawable_height, std::string* error = nullptr,
              const FrameEffects& effects = {});
    bool DrawIndexed(const std::uint8_t* indices, const std::uint32_t* palette_argb, bool palette_dirty,
                     Viewport viewport, int drawable_height, std::string* error, const FrameEffects& effects = {});
    bool PrepareOverlay(const EnhancedOverlay& overlay, std::string& error, bool shaking = false);
    void DrawOverlay(const EnhancedOverlay& overlay, const WorldShake& shake = {});
    bool OverlayAvailable() const noexcept { return !overlay_failed_; }
    bool Swap(std::string* error = nullptr);
    int SwapInterval() const noexcept { return swap_interval_; }
    bool HasFrame() const noexcept { return texture_ != 0; }

private:
    void RenderBloom(const FrameEffects& effects, const std::uint32_t* palette);
    void ReleaseOverlay(bool context_current) noexcept;
    void ReleaseOverlayTextures() noexcept;
    bool PreparePixelFilter(sdl_video::ScalingFilter filter, FrameFormat format, std::string& error);
    const FilterProgram* UsePixelFilter(Viewport viewport, FrameFormat format);
    void ReleasePixelFilters(bool context_current) noexcept;
    void UpdateFrameSampling();
#ifdef _WIN32
    void ActivateSourceTexture() const;
    void FinishPixelFilter() const;
#endif
    SDL_Window* window_ = nullptr;
    void* context_ = nullptr;
    PixelFilterPrograms* pixel_filters_ = nullptr;
    OverlayResources* overlay_ = nullptr;
    bool overlay_failed_ = false;
    sdl_video::ScalingFilter scaling_filter_ = sdl_video::ScalingFilter::Off;
    unsigned texture_ = 0;
    int width_ = 0;
    int height_ = 0;
    bool linear_sampling_ = false;
    // Validate the first draw after allocation or a filter change, not steady state.
    bool check_frame_error_ = true;
#ifndef _WIN32
    bool DrawGlesFrame(Viewport viewport, int drawable_height, FrameFormat format, std::string* error);
    GlesFunctions* gles_ = nullptr;
    unsigned program_ = 0;
    int position_location_ = -1;
    int uv_location_ = -1;
    unsigned indexed_program_ = 0;
    unsigned palette_texture_ = 0;
    int indexed_position_location_ = -1;
    int indexed_uv_location_ = -1;
    bool palette_uploaded_ = false;
    FrameFormat frame_format_ = FrameFormat::Rgba;
#endif
    int swap_interval_ = 0;
};

} // namespace dk::video_gl
