#include "io/tfendcnd.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>
#include <cstdlib>
#include "ai/ai.h"
#include "core/debug.h"
#include "sim/endcond.h"
#include "core/error.h"
#include "core/tlog.h"

#include "core/genllist.h"
#include "core/id.h"
#include "world/region.h"
#include "io/tfparse.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace dk {
namespace {

inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }
inline auto& tf_error_file() noexcept { return ::dk::g_parser_error_file; }
inline auto& tf_error_line() noexcept { return ::dk::g_parser_error_line; }
inline auto& ai_trees() noexcept { return ::dk::g_primary_condition_trees; }
inline auto& end_trees() noexcept { return ::dk::g_secondary_condition_trees; }



template<typename T>
T* allocate() { return static_cast<T*>(dk_malloc(sizeof(T))); }

template<typename... Args>
void syntax(TextfileParser* parser, int line, const char* file, const char* format, Args... args) {
    tf_error_file() = file;
    tf_error_line() = line;
    _tferr(parser, format, args...);
}

template<typename... Args>
void error(int level, int line, const char* file, const char* format, Args... args) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(level, format, args...);
}

template<typename... Args>
void log(int line, const char* file, const char* format, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(1, format, args...);
}

void require(bool ok, int line, const char* file, const char* expression) {
    if (!ok) {
        ::dk::Debug_Assert(
            line, file, expression);
    }
}

struct Arguments {
    TextfileParser* parser;
    char token[64]{};

    bool begin() { return Textfile_GetArgumentBegin(parser) != 0; }
    bool end() { return Textfile_GetArgumentEnd(parser) != 0; }
    bool number(int& output, const char* expected = 0) {
        if (Textfile_GetInteger(parser, token, &output)) return true;
        if (expected) Textfile_ExpectationError(parser, expected, token);
        return false;
    }
    bool string(char* output, int capacity, const char* expected = 0) {
        if (Textfile_GetString(parser, output, capacity)) return true;
        if (expected) Textfile_ExpectationError(parser, expected, token);
        return false;
    }
};

using Pair = EndActionPair;
Pair* new_pair(int first, int second, int line, const char* file, const char* expr) {
    auto* data = allocate<Pair>();
    require(data != nullptr, line, file, expr);
    *data = {first, second};
    return data;
}

void* force_at(int id) {
    return ::dk::AI_IdToSpecialForces(id);
}

int difference(int left, int right) {
    return std::bit_cast<int>(static_cast<unsigned>(left) - static_cast<unsigned>(right));
}

bool empty_arguments(TextfileParser* parser) {
    return Textfile_GetArgumentBegin(parser) && Textfile_GetArgumentEnd(parser);
}

bool parse_region_criteria(TextfileParser* parser, END_CRITERIA* criteria,
                           const char* diagnostic, const char* team_diagnostic,
                           int line, const char* file, const char* format) {
    Arguments args{parser};
    auto& id = criteria->arguments[1];
    if (!args.begin() || !args.number(id, diagnostic) ||
        (team_diagnostic && !args.number(criteria->arguments[0], team_diagnostic))) return false;
    criteria->arguments[5] = 0;
    criteria->arguments[3] = 0;
    criteria->arguments[4] = 0;
    auto*& region = criteria->region;
    region = Region_FindRegionID(id);
    if (!region) {
        log(line, file, format, id);
        return false;
    }
    if (team_diagnostic && (criteria->arguments[0] < 0 || criteria->arguments[0] > 9)) {
        log(0x42B, original_data::str_005F32F4, original_data::str_005F331C, id);
        return false;
    }
    return args.end();
}

char* duplicate(const char* value, int line, const char* file, const char* expr) {
    auto* copy = dk_strdup(value);
    require(copy != nullptr, line, file, expr);
    return copy;
}

void append(GLL*& list, void* item) {
    if (!list) list = GLL_Create();
    GLL_Add(list, item);
}

template<typename Visitor>
void visit_list(GLL* list, Visitor visit) {
    if (!list) return;
    GLL_First(list);
    while (list->count && list->count >= list->position) {
        visit(GLL_Get(list));
        GLL_Next(list);
    }
}

void* list_integer(int value) {
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(static_cast<unsigned>(value)));
}

int integer_value(void* data) {
    return std::bit_cast<int>(static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(data)));
}

} // namespace

int Textfile_ParseDefineSpecialForces(TextfileParser* parser) {
    Arguments args{parser};
    int id{}, team{};
    if (!args.begin() || !args.number(id) || !args.number(team) || !args.end()) {
        syntax(parser, 0x6E, original_data::str_005F25C0, original_data::str_005F25E8);
    }
    auto* group = ::dk::AI_SpecialForcesNew(team, id);
    if (!group) syntax(parser, 0x73, original_data::str_005F260C, original_data::str_005F2634, id);
    if (!Textfile_GetBlockBegin(parser)) syntax(parser, 0x77, original_data::str_005F265C, original_data::str_005F2684, id);
    while (Textfile_NextToken(parser, args.token, sizeof(args.token)) && std::strcmp(args.token, "}") != 0) {
        ::dk::AI_SpecialForcesAdd(group, std::atoi(args.token));
    }
    return 1;
}

void* Textfile_ParseHaveSpecialForces(TextfileParser* parser) {
    Arguments args{parser};
    char name[64]{};
    int id{}, count{};
    if (!args.begin() || !args.number(id) || !args.string(name, sizeof(name)) ||
        !args.number(count) || !args.end()) error(2, 0x9E, original_data::str_005F26B0, original_data::str_005F26D8);
    if (!force_at(id)) error(4, 0xA4, original_data::str_005F26FC, original_data::str_005F2724, id);
    auto* data = allocate<EndForceRequirement>();
    require(data != nullptr, 0xA9, original_data::str_005F2758, original_data::str_005F274C);
    data->force_id = id;
    data->count = count;
    data->type = nullptr;
    require(std::strlen(name) < sizeof(data->symbol), 0xAF, original_data::str_005F2798, original_data::str_005F2780);
    std::memcpy(data->symbol, name, std::strlen(name) + 1);
    return data;
}

void* Textfile_ParseTriggerSpecialForces(TextfileParser* parser) {
    Arguments args{parser};
    int id{}, region_id{};
    if (!args.begin() || !args.number(id) || !args.number(region_id) || !args.end()) {
        error(2, 0xCC, original_data::str_005F27C0, original_data::str_005F27E8);
    }
    if (!force_at(id)) error(4, 0xD2, original_data::str_005F2810, original_data::str_005F2838, id);
    auto* region = Region_FindRegionID(region_id);
    if (!region) error(4, 0xD9, original_data::str_005F2860, original_data::str_005F2888, region_id);
    else if (region->type & 0xFFU) error(4, 0xDE, original_data::str_005F28B8, original_data::str_005F28E0, region_id);
    return new_pair(id, region_id, 0xE3, original_data::str_005F2928, original_data::str_005F291C);
}

int Textfile_ParseReleaseSpecialForces(TextfileParser* parser) {
    Arguments args{parser};
    int id{};
    if (!args.begin() || !args.number(id) || !args.end()) error(2, 0xFD, original_data::str_005F2950, original_data::str_005F2978);
    if (!force_at(id)) error(4, 0x102, original_data::str_005F29A0, original_data::str_005F29C8, id);
    return id;
}

void* Textfile_ParseGiveSpecialForces(TextfileParser* parser) {
    Arguments args{parser};
    int id{}, team{};
    if (!args.begin() || !args.number(id) || !args.number(team) || !args.end()) {
        error(2, 0x11C, original_data::str_005F29F0, original_data::str_005F2A18);
    }
    if (!force_at(id)) error(4, 0x122, original_data::str_005F2A3C, original_data::str_005F2A64, id);
    if (team < 0 || team > 7) error(4, 0x128, original_data::str_005F2A8C, original_data::str_005F2AB4, team);
    return new_pair(id, team, 0x12C, original_data::str_005F2AE4, original_data::str_005F2AD8);
}

void* Textfile_ParseGiveCredits(TextfileParser* parser, int fallback_team) {
    Arguments args{parser};
    int team{}, credits{};
    if (!args.begin() || !args.number(team) || !args.number(credits) || !args.end()) {
        error(2, 0x148, original_data::str_005F2B0C, original_data::str_005F2B34);
    }
    return new_pair(team < 0 || team > 9 ? fallback_team : team, credits, 0x156, original_data::str_005F2B64, original_data::str_005F2B50);
}

void* Textfile_ParseSetFlag(TextfileParser* parser, int) {
    Arguments args{parser};
    int id{}, value{};
    if (!args.begin() || !args.number(id) || !args.string(args.token, sizeof(args.token)) || !args.end()) {
        error(2, 0x172, original_data::str_005F2B8C, original_data::str_005F2BB4);
    }
    switch (args.token[0]) {
    case 'T':
    case 't': value = 1; break;
    case 'F':
    case 'f': break;
    default: error(2, 0x17A, original_data::str_005F2BCC, original_data::str_005F2BF4); break;
    }
    return new_pair(id, value, 0x17E, original_data::str_005F2C30, original_data::str_005F2C24);
}

char* Textfile_ParseTriggerMessage(TextfileParser* parser) {
    auto* data = static_cast<char*>(dk_malloc(64));
    require(data != nullptr, 0x191, original_data::str_005F2C60, original_data::str_005F2C58);
    if (!Textfile_GetArgumentBegin(parser)) syntax(parser, 0x195, original_data::str_005F2C88, original_data::str_005F2CB0);
    if (!Textfile_GetString(parser, data, 64) || !Textfile_GetArgumentEnd(parser)) {
        syntax(parser, 0x19D, original_data::str_005F2CC8, original_data::str_005F2CF0);
    }
    return data;
}

int* Textfile_ParseActionSetAlliance(TextfileParser* parser) {
    auto* data = static_cast<int*>(dk_malloc(8 * sizeof(int)));
    require(data != nullptr, 0x1B3, original_data::str_005F2D14, original_data::str_005F2D08);
    Arguments args{parser};
    if (!args.begin()) syntax(parser, 0x1B7, original_data::str_005F2D3C, original_data::str_005F2D64);
    int value{};
    for (int i = 0; i < 8; ++i) {
        if (!args.number(value)) syntax(parser, 0x1BF, original_data::str_005F2D7C, original_data::str_005F2DA4);
        if (value < 0 || value > 2) error(2, 0x1CE, original_data::str_005F2DBC, original_data::str_005F2DE4, value);
        else value = 1 << value;
        data[i] = value;
    }
    if (!args.end()) syntax(parser, 0x1D7, original_data::str_005F2E1C, original_data::str_005F2E44);
    return data;
}

int Textfile_ParseDefineRegion(TextfileParser* parser, int consumed) {
    Arguments args{parser};
    if (!consumed && !Textfile_SpecificToken(parser, original_data::str_005F2E5C, args.token)) {
        Textfile_ExpectationError(parser, original_data::str_005F2E6C, args.token);
        return 0;
    }
    int id{};
    if (!args.begin() || !args.number(id, original_data::str_005F2E7C)) return 0;
    REGION region{};
    region.id = id;
    Id_Claim(id);
    if (!args.string(args.token, sizeof(args.token), original_data::str_005F2E80)) return 0;
    if (args.token[0] == 'c') {
        if (!args.number(region.x, original_data::str_005F2E94) || !args.number(region.y, original_data::str_005F2E98) ||
            !args.number(region.right_or_radius, original_data::str_005F2E9C)) return 0;
        region.type = 1;
    } else if (args.token[0] == 'r') {
        if (!args.number(region.x, original_data::str_005F2E84) || !args.number(region.y, original_data::str_005F2E88) ||
            !args.number(region.right_or_radius, original_data::str_005F2E8C) || !args.number(region.bottom, original_data::str_005F2E90)) return 0;
    }
    if (!args.end()) return 0;
    Region_Add(&region);
    return 1;
}

int Textfile_ParseCritBoolean(TextfileParser* parser, END_CRITERIA* criteria) {
    if (!empty_arguments(parser) || !Textfile_GetBlockBegin(parser)) return 0;
    auto*& list = criteria->list;
    list = GLL_Create();
    do {
        END_CRITERIA* child{};
        if (!Textfile_ParseCriteria(parser, &child)) return 0;
        GLL_Add(list, child);
        char token[1000]{};
        Textfile_PeekNextToken(parser, token, sizeof(token));
        if (std::strcmp(token, "}") == 0) break;
    } while (true);
    return Textfile_GetBlockEnd(parser) != 0;
}

int Textfile_ParseCritUnary(TextfileParser* parser, END_CRITERIA* criteria, int has_parameter) {
    Arguments args{parser};
    criteria->arguments[1] = 0;
    return args.begin() && (!has_parameter || args.number(criteria->arguments[2], original_data::str_005F31BC)) &&
        args.end() && Textfile_GetBlockBegin(parser) &&
        Textfile_ParseCriteria(parser, &criteria->child) && Textfile_GetBlockEnd(parser);
}

int Textfile_ParseCritUseRegion(TextfileParser* parser, END_CRITERIA* criteria) {
    Arguments args{parser};
    auto& id = criteria->arguments[1];
    if (!args.begin() || !args.number(id, original_data::str_005F31C0) || !args.number(criteria->arguments[3], original_data::str_005F31C4) ||
        !args.number(criteria->arguments[4], original_data::str_005F31C8)) return 0;
    auto*& region = criteria->region;
    region = Region_FindRegionID(id);
    if (!region) syntax(parser, 0x3AB, original_data::str_005F31CC, original_data::str_005F31F4, id);
    criteria->arguments[5] = 0;
    return args.end();
}

int Textfile_ParseCritHoldRegion(TextfileParser* parser, END_CRITERIA* criteria) {
    Arguments args{parser};
    auto& id = criteria->arguments[1];
    auto& time = criteria->arguments[3];
    if (!args.begin() || !args.number(id, original_data::str_005F3210) || !args.number(time, original_data::str_005F3214) ||
        !args.number(criteria->arguments[4], original_data::str_005F3218)) return 0;
    auto*& region = criteria->region;
    region = Region_FindRegionID(id);
    if (!region) {
        log(0x3D9, original_data::str_005F321C, original_data::str_005F3244, id);
        return 0;
    }
    criteria->arguments[5] = time;
    return args.end();
}

int Textfile_ParseCritInRegion(TextfileParser* parser, END_CRITERIA* criteria) {
    return parse_region_criteria(parser, criteria, original_data::str_005F3260, 0, 0x3FE, original_data::str_005F3264, original_data::str_005F328C);
}

int Textfile_ParseCritTeamInRegion(TextfileParser* parser, END_CRITERIA* criteria) {
    return parse_region_criteria(parser, criteria, original_data::str_005F32A8, original_data::str_005F32AC, 0x425, original_data::str_005F32B0, original_data::str_005F32D8);
}

int Textfile_ParseCritBuildBuilding(TextfileParser* parser, END_CRITERIA* criteria) {
    Arguments args{parser};
    char name[64]{};
    int region_id{}, count{};
    if (!args.begin() || !args.string(name, sizeof(name), original_data::str_005F333C) ||
        !args.number(region_id, original_data::str_005F3340) || !args.number(count, original_data::str_005F3344) || !args.end()) return 0;
    auto* copy = duplicate(name, 0x45D, original_data::str_005F3350, original_data::str_005F3348);
    criteria->arguments[0] = region_id;
    criteria->region = Region_FindRegionID(region_id);
    criteria->name = copy;
    criteria->arguments[3] = 0;
    criteria->arguments[4] = count;
    return 1;
}

int Textfile_ParseCritBuildUnit(TextfileParser* parser, END_CRITERIA* criteria) {
    Arguments args{parser};
    char name[64]{};
    int count{};
    if (!args.begin() || !args.string(name, sizeof(name), original_data::str_005F3378) ||
        !args.number(count, original_data::str_005F337C) || !args.end()) return 0;
    auto* copy = duplicate(name, 0x489, original_data::str_005F3388, original_data::str_005F3380);
    criteria->arguments[0] = 0;
    criteria->arguments[1] = 0;
    criteria->arguments[4] = count;
    criteria->name = copy;
    criteria->arguments[3] = 0;
    return 1;
}

int Textfile_ParseCritMoveUnitsToRegion(TextfileParser* parser, END_CRITERIA* criteria) {
    auto& id = criteria->arguments[0];
    auto& target = criteria->arguments[3];
    if (!Textfile_Get2IntParam(parser, &id, &target)) return 0;
    auto*& region = criteria->region;
    region = Region_FindRegionID(id);
    if (!region) {
        log(0x4A1, original_data::str_005F33B0, original_data::str_005F33D8, id);
        return 0;
    }
    auto*& list = criteria->list;
    list = GLL_Create();
    const int result = Textfile_GetIntegerList(parser, list);
    if (result) criteria->arguments[4] = target ? difference(list->count, target) : 0;
    return result;
}

int Textfile_ParseCritDestroyItem(TextfileParser* parser, END_CRITERIA* criteria, int has_parameter) {
    criteria->arguments[0] = 0;
    criteria->arguments[1] = 0;
    auto*& list = criteria->list;
    list = GLL_Create();
    if (!(has_parameter ? Textfile_Get1IntParam(parser, &criteria->arguments[5]) : Textfile_Get0Param(parser))) return 0;
    return Textfile_GetIntegerList(parser, list);
}

#define DK_DEFINE_ONE(name, index) \
    int name(TextfileParser* parser, END_CRITERIA* criteria) { \
        return Textfile_Get1IntParam(parser, &criteria->arguments[index]); \
    }
DK_DEFINE_ONE(Textfile_ParseCritCollectResource, 0)
DK_DEFINE_ONE(Textfile_ParseCritDestroyEnemyBuildings, 1)
DK_DEFINE_ONE(Textfile_ParseCritHaveCredits, 0)
DK_DEFINE_ONE(Textfile_ParseCritFlag, 1)
#undef DK_DEFINE_ONE

#define DK_DEFINE_TWO(name, first, second) \
    int name(TextfileParser* parser, END_CRITERIA* criteria) { \
        return Textfile_Get2IntParam(parser, &criteria->arguments[first], &criteria->arguments[second]); \
    }
DK_DEFINE_TWO(Textfile_ParseCritCollectGenericResource, 1, 0)
DK_DEFINE_TWO(Textfile_ParseCritKillTeamUnits, 0, 1)
DK_DEFINE_TWO(Textfile_ParseCritDestroyTeamBuildings, 0, 1)
#undef DK_DEFINE_TWO

int Textfile_ParseCritStealPlan(TextfileParser* parser, END_CRITERIA* criteria) {
    Arguments args{parser};
    int team{};
    if (!args.begin() || !args.number(team, original_data::str_005F33F4) ||
        !args.string(args.token, sizeof(args.token), original_data::str_005F33F8) || !args.end()) return 0;
    auto* name = static_cast<char*>(dk_malloc(static_cast<std::uint32_t>(std::strlen(args.token) + 1)));
    require(name != nullptr, 0x537, original_data::str_005F3404, original_data::str_005F33FC);
    std::memcpy(name, args.token, std::strlen(args.token) + 1);
    criteria->prerequisite = 0;
    criteria->recipient = static_cast<std::uint8_t>(team);
    criteria->name = name;
    return 1;
}

int Textfile_ParseCritDestroyBuildingType(TextfileParser* parser, END_CRITERIA* criteria) {
    Arguments args{parser};
    char name[64]{};
    int count{};
    if (!args.begin() || !args.string(name, sizeof(name), original_data::str_005F342C) ||
        !args.number(count, original_data::str_005F3430) || !args.end()) return 0;
    auto* copy = duplicate(name, 0x599, original_data::str_005F343C, original_data::str_005F3434);
    criteria->arguments[0] = 0;
    criteria->arguments[1] = 0;
    criteria->arguments[4] = 0;
    criteria->name = copy;
    criteria->arguments[3] = 0;
    criteria->arguments[5] = count;
    return 1;
}

int Textfile_ParseCriteria(TextfileParser* parser, END_CRITERIA** out) {
    auto* criteria = static_cast<END_CRITERIA*>(dk_calloc(1, sizeof(END_CRITERIA)));
    *out = criteria;
    if (!criteria) error(3, 0x23C, original_data::str_005F2EA0, original_data::str_005F2EC8);
    char token[64]{};
    if (!Textfile_NextToken(parser, token, sizeof(token))) return 1;

    using Parser = int (*)(TextfileParser*, END_CRITERIA*);
    struct Criterion {
        const char* name;
        std::uint16_t kind;
        Parser parse;
    };
    static constexpr Criterion parsers[] = {
        {"CritOR", 0, Textfile_ParseCritBoolean},
        {"CritAND", 1, Textfile_ParseCritBoolean},
        {"CritHoldRegion", 3, Textfile_ParseCritHoldRegion},
        {"CritEnemyInRegion", 25, Textfile_ParseCritInRegion},
        {"CritTeamInRegion", 29, Textfile_ParseCritTeamInRegion},
        {"CritInRegion", 26, Textfile_ParseCritInRegion},
        {"CritHarassRegion", 4, Textfile_ParseCritUseRegion},
        {"CritBuildBuilding", 5, Textfile_ParseCritBuildBuilding},
        {"CritBeginBuildBuilding", 27, Textfile_ParseCritBuildBuilding},
        {"CritBuildUnit", 6, Textfile_ParseCritBuildUnit},
        {"CritMoveUnitsToRegion", 7, Textfile_ParseCritMoveUnitsToRegion},
        {"CritDestroyBuildingType", 19, Textfile_ParseCritDestroyBuildingType},
        {"CritKillUnitType", 30, Textfile_ParseCritDestroyBuildingType},
        {"CritCollectMineral", 11, Textfile_ParseCritCollectResource},
        {"CritCollectWater", 12, Textfile_ParseCritCollectResource},
        {"CritCollectResource", 32, Textfile_ParseCritCollectGenericResource},
        {"CritKillTeamUnits", 13, Textfile_ParseCritKillTeamUnits},
        {"CritKillEnemyUnits", 14, Textfile_ParseCritDestroyEnemyBuildings},
        {"CritMoreUnitsThanEnemy", 20, Textfile_ParseCritDestroyEnemyBuildings},
        {"CritLessUnitsThanEnemy", 21, Textfile_ParseCritDestroyEnemyBuildings},
        {"CritDestroyTeamBuildings", 15, Textfile_ParseCritDestroyTeamBuildings},
        {"CritDestroyEnemyBuildings", 16, Textfile_ParseCritDestroyEnemyBuildings},
        {"CritTimer", 22, Textfile_ParseCritHaveCredits},
        {"CritTimerGame", 23, Textfile_ParseCritHaveCredits},
        {"CritHaveCredits", 28, Textfile_ParseCritHaveCredits},
        {"CritFlag", 34, Textfile_ParseCritFlag},
        {"CritStealPlan", 24, Textfile_ParseCritStealPlan},
    };
    for (const auto& entry : parsers) {
        if (std::strcmp(token, entry.name) != 0) continue;
        if (!entry.parse(parser, criteria)) return 0;
        criteria->kind = entry.kind;
        return 1;
    }
    struct Variant {
        const char* name;
        std::uint16_t kind;
        int has_parameter;
    };
    static constexpr Variant unary[] = {
        {"CritNOT", 2, 0}, {"CritONCE", 31, 0}, {"CritEvalTeam", 33, 1}
    };
    for (const auto& entry : unary) {
        if (std::strcmp(token, entry.name) != 0) continue;
        if (!Textfile_ParseCritUnary(parser, criteria, entry.has_parameter)) return 0;
        criteria->kind = entry.kind;
        return 1;
    }
    static constexpr Variant items[] = {
        {"CritDestroyBuilding", 8, 0}, {"CritTeamDestroyBuilding", 35, 1},
        {"CritDestroyUnit", 9, 0}, {"CritTeamDestroyUnit", 36, 1},
        {"CritCaptureUnit", 10, 0}
    };
    for (const auto& entry : items) {
        if (std::strcmp(token, entry.name) != 0) continue;
        if (!Textfile_ParseCritDestroyItem(parser, criteria, entry.has_parameter)) return 0;
        criteria->kind = entry.kind;
        return 1;
    }
    if (std::strcmp(token, "CritKillAll") == 0) {
        if (!Textfile_Get0Param(parser)) return 0;
        criteria->kind = 17;
    } else if (std::strcmp(token, "CritKillAllAndAllies") == 0) {
        if (!Textfile_Get0Param(parser)) return 0;
        criteria->kind = 18;
    } else {
        syntax(parser, 0x321, original_data::str_005F317C, original_data::str_005F31A4);
    }
    return 1;
}

END_CONDITION* Textfile_ParseDefineCondition(TextfileParser* parser) {
    Arguments args{parser};
    int first{}, second{}, third{}, fourth{};
    char description[64]{};
    if (!args.begin() || !args.number(first) || !args.number(second) || !args.number(third) ||
        !args.number(fourth) || !args.string(description, sizeof(description)) || !args.end()) {
        syntax(parser, 0x5BE, original_data::str_005F3464, original_data::str_005F348C);
    }
    const auto size = std::strlen(description) + 1;
    if (size > sizeof(END_CONDITION::description)) {
        syntax(parser, 0x5BE, original_data::str_005F3464, original_data::str_005F348C);
        return nullptr;
    }
    auto* condition = allocate<END_CONDITION>();
    condition->arguments[0] = first;
    condition->arguments[2] = second;
    condition->arguments[1] = third;
    condition->arguments[3] = fourth;
    std::memcpy(condition->description, description, size);
    if (!Textfile_GetBlockBegin(parser) || !Textfile_ParseCriteria(parser, &condition->criteria) ||
        !Textfile_GetBlockEnd(parser)) syntax(parser, 0x5D4, original_data::str_005F34A4, original_data::str_005F34CC);
    return condition;
}

void* Textfile_ParseAdjustRegionPri(TextfileParser* parser) {
    Arguments args{parser};
    int id{}, first{}, second{}, third{};
    if (!args.begin() || !args.number(id) || !args.number(first) || !args.number(second) ||
        !args.number(third) || !args.end()) syntax(parser, 0x760, original_data::str_005F3B98, original_data::str_005F3BC0);
    auto* region = Region_FindRegionID(id);
    if (!region) syntax(parser, 0x767, original_data::str_005F3BD8, original_data::str_005F3C00, id);
    else if (region->type & 0xFFU) syntax(parser, 0x76B, original_data::str_005F3C1C, original_data::str_005F3C44, id);
    auto* data = allocate<EndRegionPriority>();
    *data = {region, id, first, second, third};
    return data;
}

char* Textfile_ParseDescription(END_TREE* tree, TextfileParser* parser) {
    require(tree->allocated_data == nullptr, 0x8A9, original_data::str_005F42AC, original_data::str_005F4294);
    char description[64]{};
    if (!Textfile_GetArgumentBegin(parser) || !Textfile_GetString(parser, description, sizeof(description)) ||
        !Textfile_GetArgumentEnd(parser)) syntax(parser, 0x8B2, original_data::str_005F42D4, original_data::str_005F42FC);
    auto* copy = dk_strdup(description);
    tree->allocated_data = copy;
    return copy;
}

END_STATE* Textfile_ParseCondState(TextfileParser* parser, int team) {
    if (!empty_arguments(parser)) return nullptr;
    auto* state = allocate<END_STATE>();
    state->conditions = nullptr;
    for (auto& list : state->action_lists) list = nullptr;
    std::ranges::fill(state->aip_name, '\0');
    state->aip = nullptr;
    std::ranges::fill(state->messages, '\0');
    state->allocated_data = nullptr;
    state->stop_messages = 0;
    if (!Textfile_GetBlockBegin(parser)) return nullptr;

    char token[64]{};
    while (Textfile_NextToken(parser, token, sizeof(token))) {
        const auto is = [&](const char* expected) { return std::strcmp(token, expected) == 0; };
        if (is("}")) break;
        if (is("HaveSpecialForces")) {
            if (auto* data = Textfile_ParseHaveSpecialForces(parser)) append(state->action_lists[2], data);
            else syntax(parser, 0x7B4, original_data::str_005F3C8C, original_data::str_005F3CC8, original_data::str_005F3CB4);
        } else if (is("TriggerSpecialForces")) {
            if (auto* data = Textfile_ParseTriggerSpecialForces(parser)) append(state->action_lists[3], data);
            else syntax(parser, 0x7C7, original_data::str_005F3CF4, original_data::str_005F3D34, original_data::str_005F3D1C);
        } else if (is("ReleaseSpecialForces")) {
            const int id = Textfile_ParseReleaseSpecialForces(parser);
            if (id) append(state->action_lists[4], list_integer(id));
            else syntax(parser, 0x7DA, original_data::str_005F3D60, original_data::str_005F3DA0, original_data::str_005F3D88);
        } else if (is("GiveSpecialForces")) {
            if (auto* data = Textfile_ParseGiveSpecialForces(parser)) append(state->action_lists[5], data);
            else syntax(parser, 0x7EC, original_data::str_005F3DC8, original_data::str_005F3E04, original_data::str_005F3DF0);
        } else if (is("BonusCredits")) {
            if (auto* data = Textfile_ParseGiveCredits(parser, team)) append(state->action_lists[6], data);
            else syntax(parser, 0x800, original_data::str_005F3E28, original_data::str_005F3E60, original_data::str_005F3E50);
        } else if (is("SetFlag")) {
            if (auto* data = Textfile_ParseSetFlag(parser, team)) append(state->action_lists[1], data);
            else syntax(parser, 0x813, original_data::str_005F3E7C, original_data::str_005F3EAC, original_data::str_005F3EA4);
        } else if (is("TriggerMessage")) {
            if (auto* data = Textfile_ParseTriggerMessage(parser)) append(state->action_lists[7], data);
            else syntax(parser, 0x822, original_data::str_005F3ED0, original_data::str_005F3F08, original_data::str_005F3EF8);
        } else if (is("SetAlliance")) {
            if (state->allocated_data) syntax(parser, 0x82B, original_data::str_005F3F28, original_data::str_005F3F50);
            state->allocated_data = Textfile_ParseActionSetAlliance(parser);
            if (!state->allocated_data) syntax(parser, 0x830, original_data::str_005F3F8C, original_data::str_005F3FC0, original_data::str_005F3FB4);
        } else if (is("StopMessages")) {
            auto& stop = state->stop_messages;
            if (stop) syntax(parser, 0x83A, original_data::str_005F3FE4, original_data::str_005F400C);
            stop = 1;
            if (!Textfile_GetArgumentBegin(parser)) syntax(parser, 0x842, original_data::str_005F4048, original_data::str_005F4070);
            if (!Textfile_GetArgumentEnd(parser)) syntax(parser, 0x847, original_data::str_005F4088, original_data::str_005F40B0);
        } else if (is("AdjustRegionPri")) {
            if (auto* data = Textfile_ParseAdjustRegionPri(parser)) append(state->action_lists[0], data);
            else syntax(parser, 0x85B, original_data::str_005F40D8, original_data::str_005F4110, original_data::str_005F4100);
        } else if (is("SetAIPFile")) {
            if (!Textfile_GetArgumentBegin(parser)) syntax(parser, 0x864, original_data::str_005F4130, original_data::str_005F4158);
            Textfile_GetFilename(parser, state->aip_name, sizeof(state->aip_name));
            if (!Textfile_GetArgumentEnd(parser)) syntax(parser, 0x86A, original_data::str_005F4170, original_data::str_005F4198);
        } else if (is("SetMessageFile")) {
            if (!Textfile_GetArgumentBegin(parser) ||
                !Textfile_GetFilename(parser, state->messages, sizeof(state->messages)) ||
                !Textfile_GetArgumentEnd(parser)) syntax(parser, 0x879, original_data::str_005F41C0, original_data::str_005F41E8);
        } else if (is("DefineCondition")) {
            if (auto* data = Textfile_ParseDefineCondition(parser)) append(state->conditions, data);
            else syntax(parser, 0x88C, original_data::str_005F4210, original_data::str_005F4238);
        } else {
            syntax(parser, 0x898, original_data::str_005F4258, original_data::str_005F4280, token);
        }
    }
    return state;
}

int Textfile_ParseDefineCondTree(TextfileParser* parser, int ai, int team) {
    Arguments args{parser};
    int kind{};
    if (!args.begin() || (!ai && !args.number(kind, original_data::str_005F4314)) || !args.end()) return 0;
    auto*& slot = ai ? ai_trees()[team] : end_trees()[team];
    if (slot) {
        syntax(parser, 0x8E0, original_data::str_005F4318, original_data::str_005F4354, ai ? original_data::str_005F4340 : original_data::str_005F4348, team);
    }
    slot = allocate<END_TREE>();
    ::dk::Endcond_InitCondTree(slot);
    auto* tree = slot;
    tree->time_limit = kind;
    tree->allocated_data = nullptr;
    if (!Textfile_GetBlockBegin(parser)) return 0;

    while (Textfile_NextToken(parser, args.token, sizeof(args.token))) {
        if (std::strcmp(args.token, "}") == 0) break;
        if (std::strcmp(args.token, "Description") == 0) {
            Textfile_ParseDescription(tree, parser);
        } else if (std::strcmp(args.token, "DefineCondState") == 0) {
            if (auto* state = Textfile_ParseCondState(parser, team)) append(tree->states, state);
            else syntax(parser, 0x901, original_data::str_005F4394, original_data::str_005F43CC, original_data::str_005F43BC);
        } else {
            syntax(parser, 0x90A, original_data::str_005F43E4, original_data::str_005F440C, args.token);
        }
    }
    return 1;
}

int Textfile_WriteIntegerList(void* stream, GLL* list, int indent) {
    if (!list || !list->count) return 1;
    const auto print = &std::fprintf;
    print(static_cast<std::FILE*>(stream), "%*s", indent, "");
    int columns = 0;
    visit_list(list, [&](void* item) {
        if (columns > 80) print(static_cast<std::FILE*>(stream), "\n%*s", indent, "");
        columns += 6;
        print(static_cast<std::FILE*>(stream), "%4d  ", integer_value(item));
    });
    print(static_cast<std::FILE*>(stream), "\n");
    return 1;
}

int Textfile_WriteCriteria(void* stream, END_CRITERIA* criteria, int indent) {
    const auto print = &std::fprintf;
    const auto no_args = [&](const char* name, const char* suffix = "\n") {
        print(static_cast<std::FILE*>(stream), "%*s%s()%s", indent, "", name, suffix);
    };
    const auto one = [&](const char* name, int value) {
        print(static_cast<std::FILE*>(stream), "%*s%s(%d)\n", indent, "", name, value);
    };
    const auto two = [&](const char* name, int first, int second) {
        print(static_cast<std::FILE*>(stream), "%*s%s(%d %d)\n", indent, "", name, first, second);
    };
    const auto region = [&](const char* name) {
        print(static_cast<std::FILE*>(stream), "%*s%s(%d %d %d)\n", indent, "", name,
              criteria->arguments[1], criteria->arguments[3], criteria->arguments[4]);
    };
    const auto building = [&](const char* name) {
        print(static_cast<std::FILE*>(stream), "%*s%s(%s %d %d)\n", indent, "", name,
              criteria->name, criteria->arguments[0], criteria->arguments[4]);
    };
    const auto named_count = [&](const char* name, int count) {
        print(static_cast<std::FILE*>(stream), "%*s%s(%s %d)\n", indent, "", name, criteria->name, count);
    };
    const auto close = [&] { print(static_cast<std::FILE*>(stream), "%*s}\n", indent, ""); };
    const auto integer_block = [&](const char* name) {
        no_args(name, " {\n");
        Textfile_WriteIntegerList(stream, criteria->list, indent + 2);
        close();
    };
    switch (criteria->kind) {
    case 0:
    case 1:
        no_args(criteria->kind == 0 ? "CritOR" : "CritAND", " {\n");
        visit_list(criteria->list, [&](void* item) {
            Textfile_WriteCriteria(stream, static_cast<END_CRITERIA*>(item), indent + 2);
        });
        close();
        break;
    case 2:
    case 31:
        no_args(criteria->kind == 2 ? "CritNOT" : "CritONCE", " {\n");
        Textfile_WriteCriteria(stream, criteria->child, indent + 2);
        close();
        break;
    case 3: region("CritHoldRegion"); break;
    case 4: region("CritHarassRegion"); break;
    case 5: building("CritBuildBuilding"); break;
    case 6: named_count("CritBuildUnit", criteria->arguments[4]); break;
    case 7:
        // The pinned format prints the region ID, not the extra target-count argument.
        print(static_cast<std::FILE*>(stream), "%*s%s(%d) {\n", indent, "", "CritMoveUnitsToRegion", criteria->arguments[0]);
        Textfile_WriteIntegerList(stream, criteria->list, indent + 2);
        close();
        break;
    case 8: integer_block("CritDestroyBuilding"); break;
    case 9: integer_block("CritDestroyUnit"); break;
    case 10: integer_block("CritCaptureUnit"); break;
    case 11: one("CritCollectMineral", criteria->arguments[0]); break;
    case 12: one("CritCollectWater", criteria->arguments[0]); break;
    case 13: two("CritKillTeamUnits", criteria->arguments[0], criteria->arguments[1]); break;
    case 14: one("CritKillEnemyUnits", criteria->arguments[1]); break;
    case 15: two("CritDestroyTeamBuildings", criteria->arguments[0], criteria->arguments[1]); break;
    case 16: one("CritDestroyEnemyBuildings", criteria->arguments[1]); break;
    case 17: no_args("CritKillAll"); break;
    case 18: no_args("CritKillAllAndAllies"); break;
    case 19: named_count("CritDestroyBuildingType", criteria->arguments[5]); break;
    case 20: one("CritMoreUnitsThanEnemy", criteria->arguments[1]); break;
    case 21: one("CritLessUnitsThanEnemy", criteria->arguments[1]); break;
    case 22: one("CritTimer", criteria->arguments[0]); break;
    case 23: one("CritTimerGame", criteria->arguments[0]); break;
    case 24:
        print(static_cast<std::FILE*>(stream), "%*s%s(%d %s)\n", indent, "", "CritStealPlan",
              int(criteria->recipient), criteria->name);
        break;
    case 25: one("CritEnemyInRegion", criteria->arguments[1]); break;
    case 26: one("CritInRegion", criteria->arguments[1]); break;
    case 27: building("CritBeginBuildBuilding"); break;
    case 28: one("CritStealPlan", criteria->arguments[0]); break;
    case 29: two("CritEnemyInRegion", criteria->arguments[1], criteria->arguments[0]); break;
    case 30: named_count("CritKillUnitType", criteria->arguments[5]); break;
    default: break;
    }
    return 1;
}

void Textfile_ScenWriteCondTree(void* stream, END_TREE* tree) {
    const auto print = &std::fprintf;
    const auto pairs = [&](GLL* list, const char* name) {
        visit_list(list, [&](void* item) {
            const auto* data = static_cast<const Pair*>(item);
            print(static_cast<std::FILE*>(stream), "    %s(%d %d)\n", name, data->first, data->second);
        });
    };
    visit_list(tree->states, [&](void* item) {
        auto* state = static_cast<END_STATE*>(item);
        print(static_cast<std::FILE*>(stream), "  ;\n  ; Conditional State #%d\n  ;\n", tree->states->position);
        print(static_cast<std::FILE*>(stream), "  %s()\n  {\n", "DefineCondState");
        visit_list(state->conditions, [&](void* element) {
            auto* condition = static_cast<END_CONDITION*>(element);
            print(static_cast<std::FILE*>(stream), "    %s(%d %d %d %d \"%s\")\n    {\n", "DefineCondition", condition->arguments[0],
                  condition->arguments[2], condition->arguments[1], condition->arguments[3], condition->description);
            Textfile_WriteCriteria(stream, condition->criteria, 6);
            print(static_cast<std::FILE*>(stream), "    }\n");
        });
        pairs(state->action_lists[3], "TriggerSpecialForces");
        visit_list(state->action_lists[4], [&](void* data) {
            print(static_cast<std::FILE*>(stream), "    %s(%d)\n", "ReleaseSpecialForces", integer_value(data));
        });
        pairs(state->action_lists[5], "GiveSpecialForces");
        pairs(state->action_lists[6], "BonusCredits");
        visit_list(state->action_lists[7], [&](void* data) {
            print(static_cast<std::FILE*>(stream), "    %s(%s)\n", "TriggerMessage", static_cast<const char*>(data));
        });
        if (const auto* alliances = static_cast<const int*>(state->allocated_data)) {
            print(static_cast<std::FILE*>(stream), "    %s(", "SetAlliance");
            for (int i = 0; i < 8; ++i) {
                if (i) print(static_cast<std::FILE*>(stream), " ");
                print(static_cast<std::FILE*>(stream), "%d", alliances[i] == 2 ? 1 : alliances[i] == 4 ? 2 : 0);
            }
            print(static_cast<std::FILE*>(stream), ")\n");
        }
        visit_list(state->action_lists[0], [&](void* item_data) {
            const auto* data = static_cast<const EndRegionPriority*>(item_data);
            print(static_cast<std::FILE*>(stream), "    %s(%d %d %d %d)\n", "AdjustRegionPri", data->id, data->first, data->second, data->third);
        });
        const auto* aip = state->aip_name;
        if (*aip) print(static_cast<std::FILE*>(stream), "    %s(%s)\n", "SetAIPFile", aip);
        const auto* messages = state->messages;
        if (*messages) print(static_cast<std::FILE*>(stream), "    %s(%s)\n", "SetMessageFile", messages);
        print(static_cast<std::FILE*>(stream), "  }\n");
    });
}

} // namespace dk
