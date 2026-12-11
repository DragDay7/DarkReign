#pragma once

#include "core/dk_structs.h"

namespace dk {

void Terrain_SetupFine2CoarseShades();
VECTOR3* Vector_SubAssign(VECTOR3* out, const VECTOR3* left, const VECTOR3* right);
VECTOR3* Vector_AddAssign(VECTOR3* out, const VECTOR3* other);
VECTOR3* Vector_UnitAssign(VECTOR3* vector);
VECTOR3* Vector_Scale(VECTOR3* vector, float factor);
double Vector_Dot(const VECTOR3* left, const VECTOR3* right);
void Terrain_ShadeTile(std::int32_t x, std::int32_t y, std::uint8_t* pixels);
std::int32_t Terrain_ShadedAverageTileColor(std::int32_t x, std::int32_t y);
std::int32_t Terrain_ShadedAverageSeenTileColor(std::int32_t x, std::int32_t y);
void Terrain_SurfacePosition(VECTOR3* result, int x, int y, float fx, float fy);
std::int32_t Terrain_RayHitsSurface(int x, int y, float fx, float fy, const VECTOR3* direction);
std::int32_t Terrain_RayIntersectsCellTri(const VECTOR3* origin, const VECTOR3* direction,
                                                    const VECTOR3* cell, const VECTOR3* normal,
                                                    const VECTOR3* plane_point, float* x, float* y);
void Terrain_SetAltitude(std::int32_t x, std::int32_t y, std::int32_t altitude);
void Terrain_Tighten();
void Terrain_AltitudeChanged(int x, int y, int width, int height,
                                        int* out_x, int* out_y, int* out_width, int* out_height);
void Terrain_RecomputeShades(int x, int y, int width, int height);
void Terrain_SetupCellNormal(TERRAIN_NORMALS* normals, int x, int y);
void Terrain_Init(std::int32_t width, std::int32_t height);

} // namespace dk
