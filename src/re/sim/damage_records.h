#pragma once

#include "platform/dk_platform.h"

namespace dk::damage_records {

struct Modifier {
    std::uint16_t scale;
    std::uint8_t variation, immunity;
};
DK_ASSERT_SIZE(Modifier, 4);
DK_ASSERT_OFFSET(Modifier, variation, 2);
DK_ASSERT_OFFSET(Modifier, immunity, 3);

struct alignas(4) Defense {
    char name[64];
    StoredData<Modifier> modifiers;
    std::uint16_t scale, variation, immunity;
};
DK_ASSERT_SIZE(Defense, 0x4C);
DK_ASSERT_OFFSET(Defense, modifiers, 0x40);
DK_ASSERT_OFFSET(Defense, scale, 0x44);
DK_ASSERT_OFFSET(Defense, variation, 0x46);
DK_ASSERT_OFFSET(Defense, immunity, 0x48);

inline constexpr int category_count = 260, defense_capacity = 40;
inline constexpr std::uint32_t defense_slots_va = 0x0072FE70U;
inline constexpr std::uint32_t offense_count_va = 0x0072FF10U;
inline constexpr std::uint32_t offense_slots_va = 0x0072FF20U;
inline constexpr std::uint32_t defense_count_va = 0x00730330U;

} // namespace dk::damage_records
