#include "world/stratmap.h"
#include "core/dk_data.h"
#include "ai/ai_team.h"
#include "core/debug.h"


namespace dk {
namespace {

void assert_map(int line, const char* file, const char* condition) {
    ::dk::Debug_Assert(line, file,
                               condition);
}

} // namespace

STRATEGY_MAP* Strategy_Map_New(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    auto* map = static_cast<STRATEGY_MAP*>(dk_malloc(sizeof(STRATEGY_MAP)));
    if (!map) assert_map(0x30, original_data::str_005CF4EC, original_data::str_005CF4E0);
    for (auto& team : map->teams) team = nullptr;
    map->field_0x28 = a;
    map->field_0x24 = b;
    map->field_0x2C = c;
    map->field_0x30 = 0;
    map->field_0x34 = 0;
    return map;
}

void Strategy_Map_Delete(STRATEGY_MAP* map) {
    if (!map) assert_map(0x54, original_data::str_005CF51C, original_data::str_005CF514);
    for (auto& team : map->teams) {
        if (!team) continue;
        ::dk::AI_Team_Delete(team);
        team = nullptr;
    }
    void* allocation = map;
    dk_free(&allocation);
}

} // namespace dk
