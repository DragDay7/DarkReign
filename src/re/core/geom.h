#pragma once

#include "core/dk_structs.h"

namespace dk {

// The native result is consumed directly from ST0, before any binary32 store.
double Geom_VectorMagnitude(const VECTOR2* vector);
std::uint32_t Geom_VectorToAngle(const VECTOR2* vector);
float Geom_Sin(std::int32_t angle);
float Geom_Cos(std::int32_t angle);
void Geom_SinCos(std::int32_t angle, float* sine, float* cosine);
std::int32_t Geom_OrientationScale(std::uint32_t angle, std::int32_t count);

} // namespace dk
