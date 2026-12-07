#pragma once

#include <cstdint>

namespace dk {

void Id_Reset();
std::int32_t Id_New();
std::int32_t Id_Claim(std::int32_t id);

} // namespace dk
