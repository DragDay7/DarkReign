#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace dk {

struct SPRITE;
struct DISPLAY_ELEMENT;
struct EXPLOSION_TYPE;
struct BUILDING;
struct UNIT;
struct WEAPON_TYPE;
struct PROJECTILE;
struct TILE_BITMAP;
struct GRAPH_CLIP_RECT;
struct GRAPH_DIRTY_GRID;

namespace video_gl { struct EnhancedOverlay; }

void SetEnhancedVisuals(bool enabled);

namespace motion {

using Clock = std::chrono::steady_clock;
constexpr int max_step = 32;

struct Position { int x{}, y{}; };
struct DrawRegion {
    Position screen_offset; // Added to the world position, including the sprite hotspot.
    int width, height;
    const GRAPH_CLIP_RECT& clip;
    GRAPH_DIRTY_GRID* dirty;
};

void begin_sim_tick(int speed, Clock::time_point now = Clock::now());
void end_sim_tick();
void begin_frame(bool paused, Clock::time_point now = Clock::now());
void record_spawn(const DISPLAY_ELEMENT* element);
// Called before the display element's authoritative coordinates are written.
void record_update(const DISPLAY_ELEMENT* element, int x, int y);
Position position(const DISPLAY_ELEMENT* element, const DrawRegion* draw = nullptr);
Position offset(const DISPLAY_ELEMENT* element);
void erase(const DISPLAY_ELEMENT* element);
void clear();

} // namespace motion

namespace wildlife {
struct Point { float x{}, y{}; };
}

namespace foliage {

enum class Kind { None, Tall, Low, Shadow };

struct Bend {
    float shift;
    float angle; // radians
};

struct Frame {
    double seconds;
    int padding; // maximum across cached foliage, for display-list culling
};

Kind classify(std::string_view name);
float wind_at(double world_x, double world_y, double seconds);
Bend bend_at(Kind kind, float wind, float height_fraction);
wildlife::Point soft_motion(float wind, wildlife::Point shock);

void invalidate_cache();
void invalidate_poses();
void clear_cache();
Frame begin_frame();
Kind sprite_kind(const SPRITE* sprite);

// Returns false if the encoding/effect isn't handled and the caller should use the legacy blitter.
bool draw(TILE_BITMAP* dest, const GRAPH_CLIP_RECT* clip, GRAPH_DIRTY_GRID* dirty,
          int x, int y, const std::uint8_t* source, int width, int height,
          const std::uint8_t* colors, int encoding, int effect, Kind kind, float wind, wildlife::Point shock = {});

} // namespace foliage

namespace wildlife {

struct Tree { int x{}, y{}; float canopy{}; };
struct Wave {
    Point origin;
    double start{};
    float strength{}, speed{}, radius{};
};
struct Bird {
    Point from, to;
    float from_height{}, to_height{}, lift{}, curve{}, duration{}, flap_rate{};
    double start{};
};
struct Pose { Point ground; float altitude; unsigned flap; };

constexpr std::size_t wave_capacity = 16, bird_capacity = 24;
constexpr int tree_margin = 96;

int explosion_size(const EXPLOSION_TYPE& type);
float wave_radius(const Wave& wave, double now);
float radial_decay(float distance, float max_radius);
Point wave_impulse(const Wave& wave, Point point, double now);
std::optional<Pose> bird_pose(const Bird& bird, double now);

class Scene {
public:
    explicit Scene(std::uint32_t seed = 1) : rng_(seed ? seed : 1) {}
    void blast(Point origin, float power, double now, float radius = 0.f);
    void advance(double now);
    void visit_trees(std::span<const Tree> trees, double now);
    Point impulse(Point point, double now) const;
    std::span<const Wave> waves() const { return waves_; }
    std::span<const Bird> birds() const { return {birds_.data(), bird_count_}; }

private:
    float random();
    void flight(const Tree& tree, Point to, float end_height, bool startled, double now);
    void ambient(std::span<const Tree> trees, double now);
    void startle(std::span<const Tree> trees, double now);

    struct Cooldown { int x{}, y{}; double until{}; };
    std::array<Wave, wave_capacity> waves_{};
    std::array<Bird, bird_capacity> birds_{};
    std::array<Cooldown, 128> cooldowns_{};
    std::size_t next_wave_{}, bird_count_{};
    double ambient_at_{}, previous_visit_{};
    std::uint32_t rng_;
};

void reset();
std::span<const Wave> active_waves();
void notify_heavy_blast(int x, int y, float power, float radius, bool shake = true);
float weapon_blast_power(int damage, int blast_radius_px);
void notify_heavy_blast(int world_x, int world_y, int damage, int blast_radius_px);
void notify_heavy_blast(int world_x, int world_y, float power);
void observe_tree(int x, int y, float canopy);
Point foliage_impulse(int x, int y, double now);
void draw_birds(TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip, GRAPH_DIRTY_GRID* dirty,
                int camera_x, int camera_y, double now);

} // namespace wildlife

namespace atmosphere {

using wildlife::Point;

constexpr std::size_t smoke_capacity = 48;
struct SmokePuff {
    Point origin, velocity;
    double start{}, duration{};
    float peak{}, phase{};
    float initial_radius = 14.f, final_radius = 34.f;
    Point emitter{};
    int viewer = -1;
    const DISPLAY_ELEMENT* source{}; // Identity only, never dereference after dispatch.
};
struct SmokePose { Point center; float radius{}, opacity{}; };
std::optional<SmokePose> smoke_pose(const SmokePuff& puff, double now);

constexpr std::size_t welding_spark_capacity = 48;
struct WeldingSpark {
    Point emitter, origin, velocity;
    double start{}, duration{};
};
struct WeldingSparkPose {
    Point center;
    float r{}, g{}, b{}, opacity{};
    int size{};
};
std::optional<WeldingSparkPose> welding_spark_pose(const WeldingSpark& spark, double now);
std::span<const WeldingSpark> welding_sparks();
void draw_assembly(TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip, GRAPH_DIRTY_GRID* dirty,
                   int world_origin_x, int world_origin_y, int team, double now);

struct Light {
    Point origin;
    float radius{}, r{}, g{}, b{}, intensity{};
};
struct ProjectileGlow {
    float radius{}, r{}, g{}, b{}, intensity{};
};
std::optional<ProjectileGlow> projectile_glow(std::string_view weapon_name, std::string_view anim_name);

enum class TrailKind { None, Smoke, FierySmoke, Energy, Tracer };
TrailKind projectile_trail(std::string_view weapon_name, std::string_view anim_name);

struct LightPulse {
    Light light;
    double start{}, duration{};
    int viewer = -1; // Battlefield effects use hard visibility as well as soft shroud.
    const DISPLAY_ELEMENT* source{};
    float intensity_at(double now) const;
};
std::optional<LightPulse> explosion_light(int size, Point origin, double now);

struct ShakeImpulse {
    float amplitude{};
    double start{};
    Point offset_at(double now) const;
};
constexpr float shake_cap = 2.5f;
ShakeImpulse blast_shake(float power, Point origin, const GRAPH_CLIP_RECT& world_view, double now);
Point shake_offset(std::span<const ShakeImpulse> impulses, double now);
Point presentation_shake();

enum class Biome { None, Snow, Barren, Jungle, Alien };
Biome detect_biome(std::string_view terrain, std::string_view palette);
Biome presentation_biome();

struct Particle {
    Point position;
    float depth{}, phase{}, vertical_phase{};
    float flutter_speed{}, bob_speed{}, drift{}, wind_response{};
    std::uint32_t wraps{};
};
class Weather {
public:
    void advance(Biome biome, const GRAPH_CLIP_RECT& world_view, double now);
    std::span<const Particle> particles() const { return {particles_.data(), count_}; }

private:
    std::array<Particle, 240> particles_{};
    Biome biome_ = Biome::None;
    std::size_t count_{};
    double last_{};
};

void notify_explosion_light(int size, int x, int y);
// Capture the sprite footprint before its display elements are removed.
void notify_building_destroyed(const BUILDING& building);
void notify_unit_destroyed(const UNIT& unit);
void notify_muzzle(float x, float y, const WEAPON_TYPE& weapon, const DISPLAY_ELEMENT* source = nullptr);
void notify_impact(const PROJECTILE& projectile, bool actor_hit = false);
void notify_support(const UNIT& unit, bool boosted);
void notify_transfer(const UNIT& unit, const BUILDING& building, int resource, bool unloading);
void notify_vortex(float x, float y, std::optional<int> projectile_id = std::nullopt);
void notify_vortex_hit(int projectile_id, const UNIT& unit);
void notify_vortex_hit(int projectile_id, const BUILDING& building);
void notify_phase(const UNIT& unit);
void notify_emp(const UNIT& unit);
void notify_power_spike(const BUILDING& building);
void draw_treads(TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip, GRAPH_DIRTY_GRID* dirty,
                 int world_origin_x, int world_origin_y, int team, double now);
void draw_weather(TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip, GRAPH_DIRTY_GRID* dirty,
                  int world_origin_x, int world_origin_y, int team, double now);
void reset();

} // namespace atmosphere

namespace sky {

float cloud_density(double world_x, double world_y, double seconds);
float sample(double world_x, double world_y, double seconds);

} // namespace sky

namespace mist {

struct Amount { float dim{}, shroud{}; };
struct Region { int x{}, y{}, width{}, height{}; };
struct View {
    Region tiles;
    int screen_x, screen_y; // screen position of the first tile
};

class FadeGrid {
public:
    // Targets are row-major within the supplied world-corner region.
    void update(int map_width, int map_height, Region region, std::span<const std::uint8_t> targets, float dt);
    Amount at(int x, int y) const;
    bool opaque_or_unsampled(int x, int y) const;

private:
    std::vector<Amount> amounts_;
    int width_{}, height_{};
    Region sampled_;
};

void reset();
bool shroud_opaque_or_unsampled(int team, int x, int y);
void capture(const TILE_BITMAP& dest, const GRAPH_CLIP_RECT& clip,
             const View& view, int map_width, int map_height, int team, Region region,
             std::span<const std::uint8_t> targets);

} // namespace mist

namespace visuals {

void clear_cache();
// Track opaque runs in the same order and at the same interpolated position
// as the display list. Connected parts share their parent's draw order.
void begin_sprites(const TILE_BITMAP& target, const GRAPH_CLIP_RECT& clip, int team);
void record_sprite(const DISPLAY_ELEMENT* head, int x, int y, const std::uint8_t* pixels, int width, int height);
// World coordinates at backbuffer pixel (0, 0); map dimensions are in pixels.
void record_sky(const GRAPH_CLIP_RECT& clip, int origin_x, int origin_y,
                 int map_width, int map_height, double seconds);
void record_gameplay(int team);
bool has_gameplay_frame();
// The fog grid, if supplied, remains valid until this frame is presented or discarded.
void capture_world(const TILE_BITMAP& world, const GRAPH_CLIP_RECT& clip,
                   mist::View view = {}, const mist::FadeGrid* fog = nullptr, double mist_seconds = 0.);
bool has_composite_frame();
void discard_frame();
video_gl::EnhancedOverlay prepare_overlay(const std::uint8_t* indexed, int width, int height, int pitch);
void composite_argb(std::uint32_t* argb, const std::uint8_t* indexed, int width, int height, int pitch = 0);

} // namespace visuals
} // namespace dk
