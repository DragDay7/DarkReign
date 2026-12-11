#pragma once

#include "platform/dk_platform.h"

namespace dk {

using TileBlend = void (*)(std::uint8_t*, const std::uint8_t*, const std::uint8_t*,
                                 const std::uint8_t*, const std::uint8_t*, const std::uint8_t*);

void Blend_BlendTile4(std::uint8_t* out, const std::uint8_t* weights, const std::uint8_t* a,
                             const std::uint8_t* b, const std::uint8_t* c, const std::uint8_t* d);
void Blend_BlendTile4Mipmap1(std::uint8_t* out, const std::uint8_t* weights, const std::uint8_t* a,
                                    const std::uint8_t* b, const std::uint8_t* c, const std::uint8_t* d);
void Blend_BlendTile4Mipmap2(std::uint8_t* out, const std::uint8_t* weights, const std::uint8_t* a,
                                    const std::uint8_t* b, const std::uint8_t* c, const std::uint8_t* d);
void Blend_BlendTile4Mipmap3(std::uint8_t* out, const std::uint8_t* weights, const std::uint8_t* a,
                                    const std::uint8_t* b, const std::uint8_t* c, const std::uint8_t* d);
std::uint32_t Blend_AvgColor(const std::uint8_t* weights, std::uint32_t a, std::uint32_t b,
                                    std::uint32_t c, std::uint32_t d);
void Blend_PhongShade(const std::uint8_t* edges, std::uint8_t* pixels);

} // namespace dk
