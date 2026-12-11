#include "io/tfgen.h"
#include "core/dk_globals.h"
#include "core/dk_globals.h"
#include "net/net.h"
#include "core/tactics.h"

#include "platform/dk_platform.h"
#include "sim/team.h"
#include "io/tfparse.h"

#include <bit>
#include <cstring>

namespace dk {
namespace {

struct IntegerSetting {
    const char* token;
    std::size_t token_size;
    const char* parse_name;
    int* value;
};

constexpr IntegerSetting integer_settings[] = {
    {original_data::str_005DB914, 0x0D, original_data::str_005DB924, &g_healing_step},
    {original_data::str_005DB934, 0x0C, original_data::str_005DB940, &g_repair_cost},
    {original_data::str_005DB94C, 0x0F, original_data::str_005DB95C, &g_repair_step},
    {original_data::str_005DB96C, 0x0E, original_data::str_005DB97C, &g_healing_cost},
    {original_data::str_005DB98C, 0x0E, original_data::str_005DB99C, &g_rearm_step},
    {original_data::str_005DBA2C, 0x16, original_data::str_005DBA44, &g_retaliation_range},
    {original_data::str_005DBA5C, 0x1A, original_data::str_005DBA78, &g_rapid_defense_range},
};

inline auto& low_health_level() noexcept { return ::dk::health_thresholds[0]; }
inline auto& high_health_level() noexcept { return ::dk::health_thresholds[1]; }
inline auto& sound_effect_radius() noexcept { return ::dk::tactics_settings.sound_effect_radius; }
inline auto& general_error_file() noexcept { return ::dk::g_parser_error_file; }
inline auto& general_error_line() noexcept { return ::dk::g_parser_error_line; }


bool is_token(const char* token, const char* name, std::size_t size) {
    return std::memcmp(token, name, size) == 0;
}

bool parse_integer_setting(TextfileParser* parser, const char* token) {
    for (const auto& setting : integer_settings) {
        if (!is_token(token, setting.token, setting.token_size)) continue;
        Textfile_GetInt1Function(parser, setting.parse_name, setting.value);
        return true;
    }
    return false;
}

} // namespace

int Textfile_LoadGeneral(const char* filename, int packed) {
    auto* parser = Textfile_Open(filename, packed);
    if (!parser) return 0;
    Textfile_InterpretGeneral(parser);
    Textfile_Close(parser);
    return 1;
}

int Textfile_InterpretGeneral(TextfileParser* parser) {
    low_health_level() = 33;
    high_health_level() = 66;
    sound_effect_radius() = 40;
    char token[64]{};
    int multiplayer_speed{}, radius{}, tenacity{}, preservation{}, autonomy{};
    while (Textfile_PeekNextToken(parser, token, sizeof(token))) {
        if (parse_integer_setting(parser, token)) continue;
        if (is_token(token, original_data::str_005DB9AC, 0x10)) {
            Textfile_GetInt2Function(parser, original_data::str_005DB9BC, &low_health_level(), &high_health_level());
        } else if (is_token(token, original_data::str_005DB9CC, 0x12)) {
            Textfile_GetInt1Function(parser, original_data::str_005DB9E0, &multiplayer_speed);
            if (::dk::NET_multiplay()) {
                ::dk::Tactics_SetGameSpeed(multiplayer_speed);
            }
        } else if (is_token(token, original_data::str_005DB9F4, 0x0D)) {
            Textfile_GetInt1Function(parser, original_data::str_005DBA04, &radius);
            sound_effect_radius() = radius > 1 ? radius : 1;
        } else if (is_token(token, original_data::str_005DBA14, 0x0A)) {
            Textfile_GetInt3Function(parser, original_data::str_005DBA20, &tenacity, &preservation, &autonomy);
            for (int team = 0; team < 9; ++team) {
                Team_SetDefaultTenacity(team, tenacity);
                Team_SetDefaultSelfPres(team, std::bit_cast<int>(2U - static_cast<unsigned>(preservation)));
                Team_SetDefaultAutonomy(team, autonomy);
            }
        } else {
            general_error_file() = original_data::str_005DBA94;
            general_error_line() = 0x7C;
            ::dk::_tferr(
                parser, original_data::str_005DBAB8, token);
        }
    }
    return 1;
}

} // namespace dk
