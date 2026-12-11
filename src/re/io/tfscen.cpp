#include "io/tfscen.h"
#include "core/dk_data.h"
#include <cstdio>
#ifdef _WIN32
#include <io.h>
#endif
#include "ai/ai.h"
#include "core/debug.h"
#include "core/error.h"
#include "net/net.h"
#include "core/tactics.h"
#include "io/tfendcnd.h"
#include "core/tlog.h"

#include "sim/build.h"
#include "sim/buildid.h"
#include "core/dk_globals.h"
#include "core/id.h"
#include "sim/iterate.h"
#include "world/map.h"
#include "render/ovl.h"
#include "render/palstuff.h"
#include "world/region.h"
#include "sim/team.h"
#include "io/textfile.h"
#include "io/tfparse.h"
#include "world/tile.h"
#include "render/trail.h"
#include "sim/unitact.h"
#include "sim/unitinit.h"
#include "sim/unitmisc.h"
#include "core/utils.h"

#include <bit>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {
namespace {

int default_team_storage{};
inline auto& default_team() noexcept { return default_team_storage; }
inline int& suppress_alliances() noexcept { return ::dk::g_instant_action; }
inline auto& tech_level() noexcept { return ::dk::g_game_tech_level; }
inline auto& end_names() noexcept { return ::dk::g_objective_names; }
inline const char*& debug_file() noexcept { return ::dk::g_error_file; }
inline int& debug_line() noexcept { return ::dk::g_error_line; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
inline auto& parser_error_file() noexcept { return ::dk::g_parser_error_file; }
inline auto& parser_error_line() noexcept { return ::dk::g_parser_error_line; }
auto* building_types() noexcept { return building_definitions; }
inline int& campaign_types() noexcept { return ::dk::g_active_expansion_rules; }
inline auto& unavailable_campaign_type() noexcept { return ::dk::tactics_save_state.campaign_warnings[0]; }
inline auto& unavailable_type() noexcept { return ::dk::tactics_save_state.campaign_warnings[1]; }
inline auto& restricted_type() noexcept { return ::dk::tactics_save_state.campaign_warnings[2]; }
inline auto& skip_active_team_placement() noexcept { return ::dk::game_rule_flags[5]; }
inline auto& suppress_placement_error() noexcept { return ::dk::g_editing_flags; }
std::uint8_t placement_error_storage{};
inline auto& placement_error() noexcept { return placement_error_storage; }
inline auto& fixed_terrain() noexcept { return ::dk::game_rule_flags[6]; }
inline auto& show_overlays() noexcept { return ::dk::game_rule_flags[1]; }
inline auto& retain_overlay_visibility() noexcept { return ::dk::game_rule_flags[0]; }
inline auto& override_credits() noexcept { return ::dk::game_rule_flags[7]; }
inline auto& tech_override() noexcept { return ::dk::g_game_tech_override; }
inline int& visible_team() noexcept { return ::dk::g_viewing_team; }
int preserve_team_side_storage{};
inline auto& preserve_team_side() noexcept { return preserve_team_side_storage; }
inline auto& scenario_path() noexcept { return ::dk::scenario_paths.definition; }
inline auto& scenario_map_path() noexcept { return ::dk::scenario_paths.map; }

int percent(int health, int maximum) {
    return std::bit_cast<int>(static_cast<unsigned>(health) * 100U) / maximum;
}
int& team_side(int team) { return teams()[team].side; }
int scaled_health(int maximum, int percentage) {
    const int health = std::bit_cast<int>(static_cast<unsigned>(maximum) * static_cast<unsigned>(percentage)) / 100;
    return health > 0 ? health : 1;
}

bool multiplayer() { return ::dk::NET_multiplay() != 0; }
bool permitted_team(int team) {
    if (!skip_active_team_placement() && ((!multiplayer() && !suppress_alliances()) || teams()[team].type != 0))
        return true;
    return team >= 8;
}

template<class... Args>
void debug_error(int level, int line, const char* file, const char* format, Args... args) {
    debug_file() = file;
    debug_line() = line;
    ::dk::_error(level, format, args...);
}

void require(bool condition, int line, const char* file, const char* expression) {
    if (!condition) ::dk::Debug_Assert(
        line, file, expression);
}

template<class... Args>
void print(ScenarioFile* file, const char* format, Args... args) {
    if constexpr (sizeof...(args) == 0) std::fputs(format, file);
    else std::fprintf(file, format, args...);
}

template<class... Args>
void trace(int level, int line, const char* file, const char* format, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(level, format, args...);
}

template<class... Args>
void log_parse(TextfileParser* parser, int line, const char* file, const char* format, Args... args) {
    trace(1, line, file, format, parser->line, args...);
}

template<class... Args>
void parse_error(TextfileParser* parser, int line, const char* file, const char* format, Args... args) {
    parser_error_file() = file;
    parser_error_line() = line;
    _tferr(parser, format, args...);
}

bool keyword(TextfileParser* parser, int consumed, char* token, const char* name, const char* expected) {
    if (consumed || Textfile_SpecificToken(parser, name, token)) return true;
    Textfile_ExpectationError(parser, expected, token);
    return false;
}

bool integer(TextfileParser* parser, char* token, int& result, const char* expected) {
    if (Textfile_GetInteger(parser, token, &result)) return true;
    Textfile_ExpectationError(parser, expected, token);
    return false;
}

bool string(TextfileParser* parser, char* value, int size, const char* expected) {
    if (Textfile_GetString(parser, value, size)) return true;
    Textfile_ExpectationError(parser, expected, value);
    return false;
}

bool begin(TextfileParser* parser, int consumed, char* token, const char* name, const char* expected) {
    return keyword(parser, consumed, token, name, expected) && Textfile_GetArgumentBegin(parser);
}

int find_token(const char* const* table, int count, const char* name) {
    for (int i = 0; i < count; ++i) if (!::_stricmp(table[i], name)) return i;
    return -1;
}

void add_fsm(int team, int index, const char* name) {
    ::dk::AI_FSMAdd(team, index, name);
}

void load_tree(int team, const char* filename, bool fsm) {
    auto* parser = Textfile_Open(filename, 0);
    if (!parser) debug_error(0, fsm ? 0xD6 : 0x181, fsm ? original_data::str_005F69F4 : original_data::str_005F6C20,
        fsm ? original_data::str_005F6A18 : original_data::str_005F6C44, filename);
    default_team() = team;
    char token[64]{};
    if (!Textfile_NextToken(parser, token, sizeof(token))) {
        debug_error(4, fsm ? 0xDE : 0x189, fsm ? original_data::str_005F6A28 : original_data::str_005F6C58,
            fsm ? original_data::str_005F6A4C : original_data::str_005F6C7C, filename);
    }
    if (!std::memcmp(token, fsm ? original_data::str_005F6A68 : original_data::str_005F6C98, fsm ? 0x11 : 0x12)) {
        ::dk::Textfile_ParseDefineCondTree(parser, fsm, team);
    } else {
        debug_error(4, fsm ? 0xE6 : 0x191, fsm ? original_data::str_005F6A7C : original_data::str_005F6CAC,
            fsm ? original_data::str_005F6AA0 : original_data::str_005F6CD0, filename);
    }
    Textfile_Close(parser);
}

int end_filename(char* output, const char* filename) {
    Utils_MakeFN(output, ::dk::scenario_paths.directory, nullptr, nullptr, filename, nullptr);
    if (::_access(output, 0) != -1) return 1;
    Utils_MakeFN(output, ::dk::tactics_save_state.ai_directory, nullptr, nullptr, filename, nullptr);
    if (::_access(output, 0) != -1) return 1;
    *output = '\0';
    return 0;
}

void load_end_files() {
    char path[0x104]{};
    for (int team = 0; team < 9; ++team) {
        const auto* name = end_names()[team];
        if (!name) continue;
        if (end_filename(path, name)) load_tree(team, path, false);
        else debug_error(4, 0x1B3, original_data::str_005F6CEC, original_data::str_005F6D10, team, name);
    }
}

int write_global(ScenarioFile* file) {
    print(file, original_data::str_005F7F98, ::dk::scenario_paths.definition);
    print(file, original_data::str_005F7FC0, original_data::str_005F7FB4, original_data::str_005F7FA8);
    print(file, original_data::str_005F7FE4, original_data::str_005F7FD8, 2);
    print(file, original_data::str_005F7FF0);
    print(file, original_data::str_005F8020, original_data::str_005F800C, ::dk::scenario_paths.terrain_name);
    print(file, original_data::str_005F8028);
    print(file, original_data::str_005F8050, original_data::str_005F8040, tech_level());
    return 1;
}

int write_things(ScenarioFile* file) {
    print(file, original_data::str_005F8380);
    print(file, original_data::str_005F83A8);
    for (auto* thing = overlay_head(); thing; thing = thing->next) {
        if (thing->type == -1) continue;
        print(file, original_data::str_005F83C4, original_data::str_005F83B8, thing->owner_id,
            overlay_types()[thing->type].lookup_name, thing->tile_x, thing->tile_y);
    }
    return 1;
}

} // namespace

int Textfile_AllianceParse(TextfileParser* parser, int team) {
    if (!Textfile_GetArgumentBegin(parser)) return 0;
    char token[64]{};
    for (int other = 0; other < 8; ++other) {
        int relation{};
        if (!integer(parser, token, relation, original_data::str_005F6990)) return 0;
        if (other == team || multiplayer() || suppress_alliances()) continue;
        if (static_cast<unsigned>(relation) <= 2) Team_SetRelation(team, other, 1 << relation);
        else debug_error(2, 0x8C, original_data::str_005F6994, original_data::str_005F69B8, relation);
    }
    return Textfile_GetArgumentEnd(parser) != 0;
}

int Textfile_FSMParse(TextfileParser* parser, int team) {
    if (!Textfile_GetArgumentBegin(parser)) return 0;
    char name[64]{};
    for (int i = 0; i < 3; ++i) {
        if (!string(parser, name, sizeof(name), original_data::str_005F69F0)) return 0;
        add_fsm(team, i, name);
    }
    return Textfile_GetArgumentEnd(parser) != 0;
}

void Textfile_FSMLoadTeam(int team, const char* filename) {
    load_tree(team, filename, true);
}

void Textfile_FSMLoadAll() {
    char fallback[13]{}, path[0x104]{};
    std::memcpy(fallback, original_data::str_005F6ABC, sizeof(fallback));
    for (int team = 0; team < 9; ++team) {
        const auto* name = ::dk::AI_FSMGetSetVariationName(team);
        if (!name && (teams()[team].type == 1 || teams()[team].type == 2)) {
            int side = team_side(team);
            if (static_cast<unsigned>(side) >= 6) side = 0;
            require(side >= 0, 0x109, original_data::str_005F6ADC, original_data::str_005F6ACC);
            require(side <= 99, 0x10A, original_data::str_005F6B10, original_data::str_005F6B00);
            fallback[4] = static_cast<char>('0' + side / 10);
            fallback[5] = static_cast<char>('0' + side % 10);
            fallback[7] = static_cast<char>('0' + ::dk::AI_FSMVariationGet(team));
            name = fallback;
        }
        if (!name) continue;
        if (::dk::AI_MakeFilename(path, name))
            load_tree(team, path, true);
        else debug_error(4, 0x122, original_data::str_005F6B34, original_data::str_005F6B58, team, name);
    }
}

int Textfile_EndParse(TextfileParser* parser, int team) {
    if (end_names()[team]) debug_error(4, 0x13B, original_data::str_005F6B80, original_data::str_005F6BA4);
    if (!Textfile_GetArgumentBegin(parser)) return 0;
    char filename[64]{};
    if (!string(parser, filename, sizeof(filename), original_data::str_005F6BE4)) return 0;
    end_names()[team] = dk_strdup(filename);
    require(end_names()[team] != nullptr, 0x14E, original_data::str_005F6BFC, original_data::str_005F6BE8);
    return Textfile_GetArgumentEnd(parser) != 0;
}

int Textfile_EndMakeFilename(char* output, const char* filename) {
    return end_filename(output, filename);
}

void Textfile_EndLoadTeam(int team, const char* filename) {
    load_tree(team, filename, false);
}

void Textfile_EndLoadAll() {
    load_end_files();
}

bool Textfile_ScenarioAssetsPresent() {
    const auto exists = [](const char* path) {
        const auto attributes = GetFileAttributesA(path);
        return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
    };
    const auto* root = ::dk::scenario_paths.directory;
    char path[0x104]{};
    Utils_MakeFN(path, root, original_data::str_005F6D64, original_data::str_005F6D60, original_data::str_005F6D58, original_data::str_005F6D50);
    if (!exists(path) && !exists(scenario_path())) return false;
    Utils_MakeFN(path, root, original_data::str_005F7020, original_data::str_005F701C, original_data::str_005F7014, original_data::str_005F700C);
    return exists(path) || exists(scenario_map_path());
}

void Textfile_ScenarioLoad(ScenarioProgress progress) {
    const auto report = [progress](const char* message) {
        if (progress) progress(message);
    };
    const auto* root = ::dk::scenario_paths.directory;
    report(original_data::str_005F6D44);
    Utils_MakeFN(scenario_path(), root, original_data::str_005F6D64, original_data::str_005F6D60, original_data::str_005F6D58, original_data::str_005F6D50);
    auto* parser = Textfile_Open(scenario_path(), 0);
    if (!parser) {
        Utils_MakeFN(scenario_path(), root, original_data::str_005F6D74, original_data::str_005F6D70, ::dk::scenario_paths.name, original_data::str_005F6D68);
        parser = Textfile_Open(scenario_path(), 0);
        if (!parser) debug_error(0, 0x1D4, original_data::str_005F6D78, original_data::str_005F6D9C, scenario_path());
    }
    default_team() = 0;
    report(original_data::str_005F6DB0);
    char token[0x104]{};
    int version{};
    Textfile_PeekNextToken(parser, token, sizeof(token));
    if (std::memcmp(token, original_data::str_005F6DC4, 0xB) ||
        !Textfile_GetInt1Function(parser, original_data::str_005F6DD0, &version) || version != 2) {
        debug_error(4, 0x1E5, original_data::str_005F6DDC, original_data::str_005F6E00, parser);
    }
    if (!Textfile_GetStr1Function(parser, original_data::str_005F6E24, token, sizeof(token)))
        parse_error(parser, 0x1E9, original_data::str_005F6E38, original_data::str_005F6E5C);
    report(original_data::str_005F6E74);
    const auto load_config = &::dk::Tactics_LoadPackConfigFiles;
    if (!fixed_terrain()) {
        ::dk::Tactics_SetTerrainName(token);
        load_config();
        if (!Palstuff_Init(::dk::scenario_paths.terrain_palette)) debug_error(0, 0x1F7, original_data::str_005F6E88, original_data::str_005F6EAC, token);
        if (!Tile_Init(::dk::scenario_paths.terrain_tiles)) debug_error(0, 0x1FB, original_data::str_005F6EC4, original_data::str_005F6EE8, token);
    } else load_config();
    Textfile_PeekNextToken(parser, token, 64);
    if (!std::memcmp(token, original_data::str_005F6EFC, 0xD)) {
        if (!Textfile_GetInt1Function(parser, original_data::str_005F6F0C, &tech_level()))
            parse_error(parser, 0x209, original_data::str_005F6F1C, original_data::str_005F6F40);
    } else {
        tech_level() = 100;
        trace(2, 0x20F, original_data::str_005F6F58, original_data::str_005F6F7C);
    }
    if (tech_override() != 100) {
        trace(4, 0x214, original_data::str_005F6FAC, original_data::str_005F6FD0, tech_override());
        const int replacement = tech_override();
        tech_override() = 100;
        tech_level() = replacement;
    }
    ::dk::Tactics_SetupScenario(progress);
    ::dk::Units_PostScenarioLoadProcessing();
    report(original_data::str_005F6FFC);
    Utils_MakeFN(scenario_map_path(), root, original_data::str_005F7020, original_data::str_005F701C, original_data::str_005F7014, original_data::str_005F700C);
    if (::_access(scenario_map_path(), 0))
        Utils_MakeFN(scenario_map_path(), root, original_data::str_005F7030, original_data::str_005F702C, ::dk::scenario_paths.name, original_data::str_005F7024);
    Map_GetMap(scenario_map_path());
    for (auto& team : teams()) {
        team.start = {-1, -1};
    }
    report(original_data::str_005F7034);
    char team_token[64]{};
    while (Textfile_PeekNextToken(parser, team_token, sizeof(team_token)) && !std::memcmp(team_token, original_data::str_005F704C, 8)) {
        if (!Textfile_ScenarioLoadTeam(parser)) parse_error(parser, 0x233, original_data::str_005F7054, original_data::str_005F7078);
    }
    report(original_data::str_005F70A0);
    Textfile_Interpreter(parser);
    Textfile_Close(parser);
    if (show_overlays() && !retain_overlay_visibility()) Ovl_MakeAllOverlaysVisible();
    report(original_data::str_005F70B8);
    load_end_files();
    report(original_data::str_005F70D4);
    Textfile_FSMLoadAll();
    report(original_data::str_005F70E4);
}

int Textfile_ScenarioLoadTeam(TextfileParser* parser) {
    char token[64]{};
    if (!Textfile_NextToken(parser, token, sizeof(token)) || std::memcmp(token, original_data::str_005F70F8, 8)) {
        Textfile_ExpectationError(parser, original_data::str_005F7310, token);
        return 1;
    }
    int team{};
    if (!Textfile_GetArgumentBegin(parser) || !Textfile_GetInteger(parser, token, &team) ||
        !Textfile_GetArgumentEnd(parser)) return 0;
    if (static_cast<unsigned>(team) >= 9) parse_error(parser, 0x269, original_data::str_005F7100, original_data::str_005F7124);
    if (!Textfile_GetBlockBegin(parser)) return 0;
    while (Textfile_NextToken(parser, token, sizeof(token))) {
        const auto match = [&](const char* va, std::size_t length) {
            return std::memcmp(token, va, length) == 0;
        };
        if (match(original_data::str_005F713C, 2)) break;
        if (match(original_data::str_005F7140, 0xC)) {
            int side{};
            if (!Textfile_Get1IntParam(parser, &side)) return 0;
            if (team_side(team) != -1) {
                preserve_team_side() = 1;
                continue;
            }
            team_side(team) = side < 0 ? 0 : side > 6 ? 6 : side;
            if (teams()[team].expansion_units) continue;
            if (team_side(team) == 5) {
                trace(2, 0x27E, original_data::str_005F714C, original_data::str_005F7170, team);
                trace(2, 0x27F, original_data::str_005F71AC, original_data::str_005F71D0);
                team_side(team) = 1;
            } else if (team_side(team) == 4) {
                trace(2, 0x285, original_data::str_005F71E8, original_data::str_005F720C, team);
                trace(2, 0x286, original_data::str_005F7244, original_data::str_005F7268);
                team_side(team) = 0;
            }
        } else if (match(original_data::str_005F7284, 0xA)) {
            int credits{};
            if (!Textfile_Get1IntParam(parser, &credits)) return 0;
            if (!override_credits()) Team_SetCredits(team, credits);
            else if (suppress_alliances()) Team_SetCredits(team, teams()[team].starting_credits);
        } else if (match(original_data::str_005F7290, 9)) {
            int group{};
            if (!Textfile_Get1IntParam(parser, &group)) return 0;
            Team_SetGroup(team, group);
        } else if (match(original_data::str_005F729C, 7)) {
            if (!Textfile_FSMParse(parser, team)) return 0;
        } else if (match(original_data::str_005F72A4, 7)) {
            if (!Textfile_EndParse(parser, team)) return 0;
        } else if (match(original_data::str_005F72AC, 0xC)) {
            if (!Textfile_AllianceParse(parser, team)) return 0;
        } else if (match(original_data::str_005F72B8, 0xB)) {
            auto* max = &teams()[team].command_point_capacity;
            if (!Textfile_Get1IntParam(parser, max)) return 0;
            if (*max < 0) *max = 0;
        } else if (match(original_data::str_005F72C4, 0x11)) {
            auto* x = &teams()[team].start.x;
            auto* y = &teams()[team].start.y;
            if (!Textfile_Get2IntParam(parser, x, y)) return 0;
            if (team == visible_team()) Map_JumpScroll(((*x - 223) / 24) * 24, ((*y - 223) / 24) * 24);
        } else parse_error(parser, 0x2D5, original_data::str_005F72D8, original_data::str_005F72FC, token);
    }
    return 1;
}

int Textfile_Interpreter(TextfileParser* parser) {
    placement_error() = 0;
    char token[64]{};
    while (Textfile_NextToken(parser, token, sizeof(token))) {
        const auto match = [&](const char* va, std::size_t length) {
            return std::memcmp(token, va, length) == 0;
        };
        if (match(original_data::str_005F7318, 0xE)) Textfile_ParseAddBuildingAt(parser, 1, 0);
        else if (match(original_data::str_005F7328, 0x15)) Textfile_ParseAddBuildingAt(parser, 1, 1);
        else if (match(original_data::str_005F7340, 0xB)) Textfile_ParseAddThingAt(parser, 1);
        else if (match(original_data::str_005F734C, 0xF)) Textfile_ParseSetDefaultTeam(parser, 1);
        else if (match(original_data::str_005F735C, 0xA)) Textfile_ParsePutUnitAt(parser, 1, 0);
        else if (match(original_data::str_005F7368, 0x11)) Textfile_ParsePutUnitAt(parser, 1, 1);
        else if (match(original_data::str_005F737C, 0xD)) ::dk::Textfile_ParseDefineRegion(parser, 1);
        else if (match(original_data::str_005F738C, 0xA)) Textfile_ParseSetTactAI(parser, 1);
        else if (match(original_data::str_005F7398, 0x12)) Textfile_ParseSetSOrderAutomove(parser, 1);
        else if (match(original_data::str_005F73AC, 0xF)) Textfile_ParseSetSOrderTrail(parser, 1);
        else if (match(original_data::str_005F73BC, 0xC)) Textfile_ParseAddWaypoint(parser, 1);
        else if (match(original_data::str_005F73C8, 0x14)) ::dk::Textfile_ParseDefineSpecialForces(parser);
        else parse_error(parser, 0x328, original_data::str_005F73DC, original_data::str_005F7400, token);
    }
    if (!suppress_placement_error() && placement_error()) {
        ::dk::Error_RegStr(original_data::str_005F7414);
        debug_error(4, 0x32E, original_data::str_005F7440, original_data::str_005F7464);
    }
    return 1;
}

int Textfile_ParseSetDefaultTeam(TextfileParser* parser, int consumed) {
    char token[64]{};
    return keyword(parser, consumed, token, original_data::str_005F7498, original_data::str_005F74A8) && Textfile_GetArgumentBegin(parser) &&
        integer(parser, token, default_team(), original_data::str_005F74B8) && Textfile_GetArgumentEnd(parser);
}

int Textfile_ParseSetTeamSide(TextfileParser* parser, int consumed) {
    char token[64]{};
    int team{}, side{};
    if (!keyword(parser, consumed, token, original_data::str_005F74BC, original_data::str_005F74CC) || !Textfile_GetArgumentBegin(parser) ||
        !integer(parser, token, team, original_data::str_005F74DC) || !integer(parser, token, side, original_data::str_005F74E0) ||
        !Textfile_GetArgumentEnd(parser)) return 0;
    team_side(team) = side % 3;
    return 1;
}

int Textfile_ParsePutUnitAt(TextfileParser* parser, int consumed, int damaged) {
    char token[64]{}, name[64]{};
    int id{}, x{}, y{}, health{};
    const int team = default_team();
    if (!begin(parser, consumed, token, damaged ? original_data::str_005F74FC : original_data::str_005F74E4, damaged ? original_data::str_005F7510 : original_data::str_005F74F0) ||
        !integer(parser, token, id, original_data::str_005F7524) || !string(parser, name, sizeof(name), original_data::str_005F7530) ||
        !integer(parser, token, x, original_data::str_005F7534) || !integer(parser, token, y, original_data::str_005F7538) ||
        (damaged && !integer(parser, token, health, original_data::str_005F753C)) || !Textfile_GetArgumentEnd(parser)) return 0;
    auto* type = Units_SymToTypePtr(name);
    bool missing_campaign = false, missing = false, restricted = false;
    if (!type) {
        if (campaign_types()) {
            trace(1, 0x3D0, original_data::str_005F7540, original_data::str_005F7564, name);
            missing_campaign = true;
        } else {
            trace(1, 0x3D6, original_data::str_005F758C, original_data::str_005F75B0, name);
            missing = true;
        }
    } else if (!teams()[team].expansion_units && ((type->special_flags & 1U) || type->side > 3)) {
        trace(1, 0x3DE, original_data::str_005F75F4, original_data::str_005F7618, team, name);
        restricted = true;
    }
    if (!permitted_team(team)) return 1;
    if (restricted) restricted_type() = 1;
    else if (missing_campaign) unavailable_campaign_type() = 1;
    else if (missing) unavailable_type() = 1;
    else if (type) {
        if (Units_UnitAtMapLevel(type->map_level, x, y)) {
            parse_error(parser, 0x42A, original_data::str_005F7658, original_data::str_005F767C, name, x, y);
            return 0;
        }
        if (!x || !y) parse_error(parser, 0x42F, original_data::str_005F769C, original_data::str_005F76C0, id, x, y);
        if (auto* unit = Units_NewAt(type, team, id, x, y)) {
            if (damaged) unit->hp = scaled_health(unit->type->max_hp, health);
        } else debug_error(4, 0x43F, original_data::str_005F76F0, original_data::str_005F7714);
    }
    return 1;
}

void Textfile_ParseSetTactAI(TextfileParser* parser, int consumed) {
    char token[64]{};
    int id{}, tenacity{}, preservation{}, autonomy{};
    if (!begin(parser, consumed, token, original_data::str_005F772C, original_data::str_005F7738) ||
        !integer(parser, token, id, original_data::str_005F7744) || !integer(parser, token, tenacity, original_data::str_005F7748) ||
        !integer(parser, token, preservation, original_data::str_005F774C) || !integer(parser, token, autonomy, original_data::str_005F7750) ||
        !Textfile_GetArgumentEnd(parser)) return;
    auto* unit = Units_IdToUnitPtr(id, default_team());
    if (!unit) {
        log_parse(parser, 0x482, original_data::str_005F7754, original_data::str_005F7778, id);
        return;
    }
    if (static_cast<unsigned>(tenacity) < 3) {
        unit->default_behavior[0] = unit->behavior[0] = static_cast<unsigned>(tenacity);
    } else log_parse(parser, 0x488, original_data::str_005F77A4, original_data::str_005F77C8, tenacity);
    if (static_cast<unsigned>(preservation) < 3) {
        unit->default_behavior[2] = unit->behavior[2] = static_cast<unsigned>(preservation);
    } else log_parse(parser, 0x48F, original_data::str_005F77F0, original_data::str_005F7814, preservation);
    if (static_cast<unsigned>(autonomy) < 3) {
        unit->default_behavior[1] = unit->behavior[1] = static_cast<unsigned>(autonomy);
    } else log_parse(parser, 0x496, original_data::str_005F7844, original_data::str_005F7868, autonomy);
}

void Textfile_ParseSetSOrderAutomove(TextfileParser* parser, int consumed) {
    char token[64]{};
    int id{}, mode{};
    if (!begin(parser, consumed, token, original_data::str_005F7890, original_data::str_005F78A4) ||
        !integer(parser, token, id, original_data::str_005F78B8) || !integer(parser, token, mode, original_data::str_005F78BC) ||
        !Textfile_GetArgumentEnd(parser)) return;
    auto* unit = Units_IdToUnitPtr(id, default_team());
    if (!unit) log_parse(parser, 0x4CD, original_data::str_005F78C0, original_data::str_005F78E4, id);
    else if (static_cast<unsigned>(mode) <= 2) Units_SOrderAutomove(unit, mode);
    else log_parse(parser, 0x4D2, original_data::str_005F7918, original_data::str_005F793C, mode);
}

void Textfile_ParseSetSOrderTrail(TextfileParser* parser, int consumed) {
    char token[64]{}, source[64]{}, direction[64]{}, mode[64]{};
    int id{};
    if (!begin(parser, consumed, token, original_data::str_005F796C, original_data::str_005F797C) || !integer(parser, token, id, original_data::str_005F798C) ||
        !Textfile_GetString(parser, source, sizeof(source)) || !Textfile_GetString(parser, direction, sizeof(direction)) ||
        !Textfile_GetString(parser, mode, sizeof(mode)) || !Textfile_GetArgumentEnd(parser)) return;
    auto* unit = Units_IdToUnitPtr(id, default_team());
    if (!unit) {
        log_parse(parser, 0x503, original_data::str_005F7990, original_data::str_005F79B4, id);
        return;
    }
    if (find_token(original_data::trail_directions.data(), 2, mode) == -1) {
        log_parse(parser, 0x50A, original_data::str_005F79E8, original_data::str_005F7A0C, mode);
        return;
    }
    const int index = find_token(original_data::waypoint_directions.data(), 3, direction);
    if (index == -1) {
        log_parse(parser, 0x511, original_data::str_005F7A48, original_data::str_005F7A6C, direction);
        return;
    }
    if (::_stricmp(source, original_data::str_005F7AA0)) {
        log_parse(parser, 0x517, original_data::str_005F7AA8, original_data::str_005F7ACC, source);
        return;
    }
    Units_SOrderFollowLocalTrail(unit, index);
}

WAYPOINT* Textfile_ParseAddWaypoint(TextfileParser* parser, int consumed) {
    char token[64]{}, name[64]{};
    int id{}, x{}, y{}, delay{};
    if (!begin(parser, consumed, token, original_data::str_005F7B00, original_data::str_005F7B0C) || !integer(parser, token, id, original_data::str_005F7B18) ||
        !Textfile_GetString(parser, name, sizeof(name)) || !integer(parser, token, x, original_data::str_005F7B1C) ||
        !integer(parser, token, y, original_data::str_005F7B20) || !integer(parser, token, delay, original_data::str_005F7B24) ||
        !Textfile_GetArgumentEnd(parser)) return nullptr;
    auto* unit = Units_IdToUnitPtr(id, default_team());
    if (!unit) {
        log_parse(parser, 0x552, original_data::str_005F7B28, original_data::str_005F7B4C, id);
        return nullptr;
    }
    const int action = find_token(original_data::waypoint_actions.data(), 2, name);
    if (action == -1) {
        log_parse(parser, 0x559, original_data::str_005F7B7C, original_data::str_005F7BA0, name);
        return nullptr;
    }
    if (x < 1 || x >= map_width() || y < 1 || y >= map_height()) {
        log_parse(parser, 0x55F, original_data::str_005F7BD4, original_data::str_005F7BF8, x, y);
        return nullptr;
    }
    return Trail_AddWaypoint(unit->local_trail, action, x, y, delay);
}

int Textfile_ParseAddBuildingAt(TextfileParser* parser, int consumed, int damaged) {
    char token[64]{}, name[64]{}, ignored[64]{};
    int id{}, x = -1, y = -1, health = -1;
    const int team = default_team();
    if ((!consumed && !Textfile_SpecificToken(parser, damaged ? original_data::str_005F7C40 : original_data::str_005F7C30, token)) ||
        !Textfile_GetArgumentBegin(parser) || !Textfile_GetInteger(parser, token, &id) ||
        !Textfile_GetString(parser, name, sizeof(name)) || !Textfile_GetInteger(parser, token, &x) ||
        !Textfile_GetInteger(parser, token, &y) || !Textfile_GetString(parser, ignored, sizeof(ignored)) ||
        (damaged && !Textfile_GetInteger(parser, token, &health)) || !Textfile_GetArgumentEnd(parser)) return 0;
    const int index = Textfile_C2BuildingType(name);
    bool missing_campaign = false, missing = false, restricted = false;
    if (index < 0) {
        if (campaign_types()) {
            trace(1, 0x5AF, original_data::str_005F7C58, original_data::str_005F7C7C, name);
            missing_campaign = true;
        } else {
            trace(1, 0x5B5, original_data::str_005F7CA8, original_data::str_005F7CCC, name);
            missing = true;
        }
    } else if (!teams()[team].expansion_units &&
        std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(building_types()[index].placement >> 8)) > 3) {
        trace(1, 0x5BD, original_data::str_005F7D14, original_data::str_005F7D38, team, name);
        restricted = true;
    }
    if (!permitted_team(team)) return 1;
    if (restricted) restricted_type() = 1;
    else if (missing_campaign) unavailable_campaign_type() = 1;
    else if (missing) unavailable_type() = 1;
    else if (index != -1) {
        if (x <= 0 || y <= 0) parse_error(parser, 0x5F7, original_data::str_005F7D7C, original_data::str_005F7DA0, x, y);
        if (!Build_CanBuildHere(&building_types()[index], x, y, nullptr, nullptr)) {
            trace(1, 0x5FB, original_data::str_005F7DC4, original_data::str_005F7DE8, building_types()[index].description,
                id, x, y);
            placement_error() = 1;
        }
        Id_Claim(id);
        auto* building = Build_NewAtCompleted(&building_types()[index], team, id, x, y);
        require(building != nullptr, 0x603, original_data::str_005F7E18, original_data::str_005F7E10);
        if (damaged) Build_DoDamaged(building, scaled_health(building->type->max_hp, health));
    }
    return 1;
}

int Textfile_ParseAddThingAt(TextfileParser* parser, int consumed) {
    char token[64]{}, name[64]{};
    int id{}, x = -1, y = -1;
    if ((!consumed && !Textfile_SpecificToken(parser, original_data::str_005F7E3C, token)) ||
        !Textfile_GetArgumentBegin(parser) || !Textfile_GetInteger(parser, token, &id) ||
        !Textfile_GetString(parser, name, sizeof(name)) || !Textfile_GetInteger(parser, token, &x) ||
        !Textfile_GetInteger(parser, token, &y) || !Textfile_GetArgumentEnd(parser)) return 0;
    const int index = Textfile_C2OverlayType(name);
    if (index < 0) {
        if (campaign_types()) {
            trace(1, 0x645, original_data::str_005F7E48, original_data::str_005F7E6C, name);
            unavailable_campaign_type() = 1;
        } else {
            trace(1, 0x64B, original_data::str_005F7E98, original_data::str_005F7EBC, name);
            unavailable_type() = 1;
        }
    } else if (x <= 0 || y <= 0 || x >= map_width() || y >= map_height()) {
        trace(1, 0x654, original_data::str_005F7F04, original_data::str_005F7F28, name, x, y);
    } else {
        auto& type = overlay_types()[index];
        int left{}, top{};
        Ovl_GetEffectsPosAt(type.name, x, y, &left, &top);
        if (!Ovl_CanBuildHere(type.name, left, top, nullptr, 0)) {
            trace(1, 0x65E, original_data::str_005F7F4C, original_data::str_005F7F70, name, x, y);
        } else {
            Id_Claim(id);
            Ovl_New(index, id, -1, type.display_layer, type.sprite, type.x_extent, type.y_extent, x, y);
            Ovl_GetEffects(type.name, left, top);
        }
    }
    return 1;
}

int Textfile_ScenarioSave() {
    auto* file = reinterpret_cast<ScenarioFile*>(::dk::FOPEN(
        ::dk::scenario_paths.definition, original_data::str_005F7F94));
    if (!file) return 0;
    write_global(file);
    if (!Textfile_ScenWriteTeamStuff(file) || !Textfile_ScenWriteUnits(file) ||
        !Textfile_ScenWriteBuildings(file)) return 0;
    write_things(file);
    Region_ApplyToAll(Textfile_WriteRegion, file);
    ::dk::AI_SpecialForcesWrite(reinterpret_cast<_iobuf*>(file));
    std::fclose(file);
    return 1;
}

int Textfile_ScenWriteGlobal(ScenarioFile* file) {
    return write_global(file);
}

int Textfile_ScenWriteTeamStuff(ScenarioFile* file) {
    const auto fsm_name = &::dk::AI_FSMGetName;
    for (int team = 0; team < 9; ++team) {
        const auto& data = teams()[team];
        print(file, original_data::str_005F8058, team);
        print(file, original_data::str_005F8084, original_data::str_005F807C, team);
        print(file, original_data::str_005F809C, original_data::str_005F8090, team_side(team));
        print(file, original_data::str_005F80E0, original_data::str_005F80D4, data.group);
        print(file, original_data::str_005F80F8, original_data::str_005F80EC, data.credits);
        print(file, original_data::str_005F8110, original_data::str_005F8104, data.command_point_capacity);
        if (data.start.x != -1)
            print(file, original_data::str_005F8130, original_data::str_005F811C, data.start.x, data.start.y);
        if (const auto* end = end_names()[team]; end && *end) print(file, original_data::str_005F8148, original_data::str_005F8140, end);
        bool all_names = true;
        for (int i = 0; i < 3; ++i) if (!fsm_name(team, i)) all_names = false;
        if (all_names) {
            print(file, original_data::str_005F815C, original_data::str_005F8154);
            for (int i = 0; i < 3; ++i) {
                if (i) print(file, original_data::str_005F8164);
                print(file, original_data::str_005F8168, fsm_name(team, i));
            }
            print(file, original_data::str_005F816C);
        }
        print(file, original_data::str_005F817C, original_data::str_005F8170);
        for (int other = 0; other < 8; ++other) {
            if (other) print(file, original_data::str_005F8184);
            const int relation = team == other ? 4 : Team_GetRelation(team, other);
            print(file, original_data::str_005F8188, relation == 4 ? 2 : relation == 2 ? 1 : 0);
        }
        print(file, original_data::str_005F818C);
        print(file, original_data::str_005F8190);
    }
    return 1;
}

int Textfile_ScenWriteUnits(ScenarioFile* file) {
    print(file, original_data::str_005F8194);
    for (int team = 0; team < 9; ++team) {
        print(file, original_data::str_005F81B4, team);
        print(file, original_data::str_005F81E0, original_data::str_005F81D0, team);
        ITERATOR iterator{};
        Iterate_UnitInit(&iterator, team, 0, 6);
        while (auto* unit = Iterate_UnitNext(&iterator)) {
            if (BuildId_Valid(&unit->pickup_building) || BuildId_Valid(&unit->service_building)) continue;
            const auto* name = unit->type->name;
            const int maximum = unit->type->max_hp;
            if (unit->hp == maximum) {
                print(file, original_data::str_005F81F4, original_data::str_005F81E8, unit->id, name, unit->tile_x, unit->tile_y);
            } else {
                print(file, original_data::str_005F821C, original_data::str_005F8208, unit->id, name, unit->tile_x, unit->tile_y,
                    percent(unit->hp, maximum));
            }
            if (unit->current_order.kind != 0x12) {
                const auto& defaults = teams()[unit->team];
                const int tenacity = std::bit_cast<int>(unit->default_behavior[0]);
                const int autonomy = std::bit_cast<int>(unit->default_behavior[1]);
                const int preservation = std::bit_cast<int>(unit->default_behavior[2]);
                if (tenacity != defaults.tenacity || autonomy != defaults.autonomy ||
                    preservation != defaults.self_preservation) {
                    print(file, original_data::str_005F823C, original_data::str_005F8230, unit->id, tenacity, preservation, autonomy);
                }
            }
            if (auto* trail = unit->local_trail) {
                for (auto* point = trail->head; point; point = point->next)
                    print(file, original_data::str_005F825C, original_data::str_005F8250, unit->id,
                          original_data::waypoint_actions[point->action],
                        point->x, point->y, point->delay);
            }
            const int order = unit->current_order.kind;
            if (order == 9) {
                print(file, original_data::str_005F82A0, original_data::str_005F8290, unit->id,
                    original_data::waypoint_directions[unit->current_order.data.trail.value],
                    original_data::trail_directions[unit->current_order.data.trail.mode]);
            } else if (order == 0x12) {
                print(file, original_data::str_005F8284, original_data::str_005F8270, unit->id,
                      std::bit_cast<int>(unit->current_order.data.words[0]));
            }
        }
    }
    return 1;
}

int Textfile_ScenWriteBuildings(ScenarioFile* file) {
    print(file, original_data::str_005F82B4);
    for (int team = 0; team < 9; ++team) {
        bool printed = false;
        for (auto* building = building_head(); building; building = building->next) {
            if (building->team != team) continue;
            if (!printed) {
                print(file, original_data::str_005F82D8, team);
                print(file, original_data::str_005F8308, original_data::str_005F82F8, team);
                printed = true;
            }
            const auto* name = building->type->name;
            const int maximum = building->type->max_hp;
            if (building->hp == maximum) {
                print(file, original_data::str_005F8330, original_data::str_005F8320, building->id, name,
                    building->tile_x, building->tile_y, original_data::str_005F8314);
            } else {
                print(file, original_data::str_005F8368, original_data::str_005F8350, building->id, name, building->tile_x, building->tile_y,
                    original_data::str_005F8344, percent(building->hp, maximum));
            }
        }
    }
    return 1;
}

int Textfile_ScenWriteThings(ScenarioFile* file) {
    return write_things(file);
}

int Textfile_WriteRegion(REGION* region, void* output) {
    auto* file = static_cast<ScenarioFile*>(output);
    if (!static_cast<std::uint8_t>(region->type)) {
        print(file, original_data::str_005F83E8, original_data::str_005F83D8, region->id, region->x, region->y,
            region->right_or_radius, region->bottom);
    } else {
        print(file, original_data::str_005F8410, original_data::str_005F8400, region->id, region->x, region->y, region->right_or_radius);
    }
    return 0;
}

int Textfile_ScenWriteRegions(ScenarioFile* file) {
    Region_ApplyToAll(Textfile_WriteRegion, file);
    return 1;
}

} // namespace dk
