#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct VECTOR3 {
    float x;
    float y;
    float z;
};
DK_ASSERT_SIZE(VECTOR3, 0x0C);
DK_ASSERT_OFFSET(VECTOR3, x, 0);
DK_ASSERT_OFFSET(VECTOR3, y, 4);
DK_ASSERT_OFFSET(VECTOR3, z, 8);

struct TERRAIN_NORMALS {
    VECTOR3 first;
    VECTOR3 second;
    float first_sun_dot;
    float second_sun_dot;
};
DK_ASSERT_SIZE(TERRAIN_NORMALS, 0x20);
DK_ASSERT_OFFSET(TERRAIN_NORMALS, first, 0);
DK_ASSERT_OFFSET(TERRAIN_NORMALS, second, 0x0C);
DK_ASSERT_OFFSET(TERRAIN_NORMALS, first_sun_dot, 0x18);
DK_ASSERT_OFFSET(TERRAIN_NORMALS, second_sun_dot, 0x1C);

} // namespace dk
