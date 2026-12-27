#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct GRAPH_SCREEN_MOVE;

void graph_bmpfill(std::uint8_t* dest, int skip, int width, int height, int color);
void graph_bmpcopy(const std::uint8_t* source, std::uint8_t* dest, int source_skip,
                           int dest_skip, int width, int height);
void graph_bmpcopyxlate(const std::uint8_t* source, std::uint8_t* dest, int source_skip,
                                int dest_skip, int width, int height, const std::uint8_t* colors);
void graph_bmpoverlay(const std::uint8_t* source, std::uint8_t* dest, int source_skip,
                              int dest_skip, int width, int height);
void graph_bmpoverlayxlate(std::uint8_t* dest, const std::uint8_t* source, int width,
                                   int height, int dest_skip, int source_skip, const std::uint8_t* colors);
void graph_bmphline(std::uint8_t* dest, int width, int color);
void graph_bmpvline(std::uint8_t* dest, int pitch, int height, int color);
void graph_bmpoverlayfog(std::uint8_t* dest, int pitch, int x, int y, int width,
                                 int height, const std::uint8_t* fog, int fog_pitch, const std::uint8_t* colors);
void graph_drawfogbuffer(std::uint8_t* dest, const std::uint8_t* fog, int skip, int width,
                                 int height, int dest_skip, int fog_pitch, int parity);
void graph_bmpradarremap(const std::uint8_t* source, std::uint8_t* dest, int width, int height,
                                 int source_skip, int dest_skip, const std::uint8_t* colors);
void graph_bmprlefog(std::uint8_t* dest, int dest_skip, int parity, const std::uint16_t* runs);
void graph_screenmovearea(GRAPH_SCREEN_MOVE* move);
using SpriteBlit = void (std::uint8_t*, int, const std::uint8_t*, int, int, int, int, int, const std::uint8_t*);
SpriteBlit graph_bmprlesprite, graph_bmprlespritefullremap, graph_bmprlespriteshadow;
SpriteBlit graph_bmpshdspriteshadow, graph_bmplgtsprite;
void graph_stamp_sprite(std::uint8_t* dest, int pitch, const std::uint8_t* source, int source_width,
                        int x, int y, int width, int height, std::uint8_t value);
// Decodes standard or shadow RLE; bits 0..7 are the index, bit 8 is opaque, bit 9 requests remap.
void graph_decode_foliage_rle(std::uint16_t* dest, const std::uint8_t* source, int width, int height, bool shadow);
void graph_bmprlespritetranslucentlo(std::uint8_t* dest, int pitch, const std::uint8_t* source,
                                           int source_width, int x, int y, int width, int height,
                                           const std::uint8_t* colors, const std::uint8_t* blend);
void graph_bmprlespritetranslucenthi(std::uint8_t* dest, int pitch, const std::uint8_t* source,
                                           int source_width, int x, int y, int width, int height,
                                           const std::uint8_t* colors, const std::uint8_t* blend);
void graph_bmprlespriteremapstipple(std::uint8_t* dest, int pitch, const std::uint8_t* source,
                                          int source_width, int x, int y, int width, int height,
                                          const std::uint8_t* colors, int stipple, int parity);
void blitshift(std::uint8_t* screen, const std::uint8_t* map, std::uint8_t* scratch,
                       int x, int y, int side);
void blitshiftclip(std::uint8_t* screen, const std::uint8_t* map, std::uint8_t* scratch,
                           int x, int y, int side, int left, int top, int right, int bottom);
void blitshift_pitched(std::uint8_t* screen, const std::uint8_t* map, std::uint8_t* scratch,
                              int x, int y, int side, int pitch);
void blitshiftclip_pitched(std::uint8_t* screen, const std::uint8_t* map, std::uint8_t* scratch,
                                  int x, int y, int side, int left, int top, int right, int bottom, int pitch);
using CircleOctant = void (std::uint8_t*, int, const std::uint8_t*, int, int, int, int, int, int, int, int, int);
CircleOctant graph_circleoctant0, graph_circleoctant1, graph_circleoctant2, graph_circleoctant3;
CircleOctant graph_circleoctant4, graph_circleoctant5, graph_circleoctant6, graph_circleoctant7;
void VORTEX_apply(std::uint8_t* dest, const std::uint8_t* source, std::uint32_t u,
                          std::uint32_t v, std::uint32_t du, std::uint32_t dv,
                          int top, int bottom, int left, int right);
void VORTEX_apply_pitched(std::uint8_t* dest, const std::uint8_t* source, std::uint32_t u,
                                 std::uint32_t v, std::uint32_t du, std::uint32_t dv,
                                 int top, int bottom, int left, int right, int pitch);

} // namespace dk
