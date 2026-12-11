#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct SpecialForceCell {
    std::uint32_t data; // Group reference in the registry; numeric unit ID in a group.
    portmaster::LegacyRef<SpecialForceCell> next, previous;
};
struct SpecialForceList {
    std::int32_t modified{-999};
    portmaster::LegacyRef<SpecialForceCell> cached;
    std::int32_t count;
    portmaster::LegacyRef<SpecialForceCell> head, tail;
};
struct SPECIAL_FORCES {
    std::int32_t id;
    SpecialForceList units;
    std::int32_t team, state;
    std::int32_t arguments[3];
};
DK_ASSERT_SIZE(SpecialForceCell, 0xC);
DK_ASSERT_OFFSET(SpecialForceCell, next, 4);
DK_ASSERT_OFFSET(SpecialForceCell, previous, 8);
DK_ASSERT_SIZE(SpecialForceList, 0x14);
DK_ASSERT_OFFSET(SpecialForceList, count, 8);
DK_ASSERT_OFFSET(SpecialForceList, head, 0xC);
DK_ASSERT_OFFSET(SpecialForceList, tail, 0x10);
DK_ASSERT_SIZE(SPECIAL_FORCES, 0x2C);
DK_ASSERT_OFFSET(SPECIAL_FORCES, units, 4);
DK_ASSERT_OFFSET(SPECIAL_FORCES, team, 0x18);
DK_ASSERT_OFFSET(SPECIAL_FORCES, state, 0x1C);
DK_ASSERT_OFFSET(SPECIAL_FORCES, arguments, 0x20);

} // namespace dk
