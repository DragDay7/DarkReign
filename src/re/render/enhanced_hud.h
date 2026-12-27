#pragma once

#include <cstdint>

namespace dk {
struct GRAPH_CLIP_RECT;
struct TILE_BITMAP;

namespace hud {

void reset();
void notify_attack(int defender, int attacker, int world_x, int world_y);
void draw_attack_alerts(TILE_BITMAP& target, const GRAPH_CLIP_RECT& clip, int camera_x, int camera_y,
                        std::uint32_t now);

struct Meters {
    int demand, supply, scale, segments;
    int water, capacity;
};

void draw_meters(TILE_BITMAP& target, int left, int bottom, const Meters& meters, std::uint32_t now);

} // namespace hud
} // namespace dk
