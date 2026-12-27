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

// Apply highlights after the classic bars, scale ticks and demand line have been drawn.
void animate_meters(TILE_BITMAP& target, int left, int bottom, int power_height,
                    int power_color, std::uint32_t now);

} // namespace hud
} // namespace dk
