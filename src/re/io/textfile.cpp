#include "io/textfile.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "sim/damage.h"
#include "core/debug.h"
#include "core/error.h"
#include "render/ovl.h"
#include "render/sprite.h"
#include "io/tfparse.h"
#include "core/tlog.h"
#include "sim/unitmisc.h"

#include "core/utils.h"

#include <cstring>

namespace dk {
namespace {


inline auto& building_count() noexcept { return ::dk::g_building_type_count; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline std::uint32_t& error_line() noexcept { return reinterpret_cast<std::uint32_t&>(::dk::g_error_line); }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline std::uint32_t& log_line() noexcept { return reinterpret_cast<std::uint32_t&>(::dk::g_trace_line); }


using Token = char[0x40];


void expectation(TextfileParser* parser, const char* name, const Token& token) {
    ::dk::Textfile_ExpectationError(parser, name, token);
}

bool require_token(TextfileParser* parser, Token& token, const char* name, const char* expected) {
    if (::dk::Textfile_SpecificToken(parser, name, token)) {
        return true;
    }
    expectation(parser, expected, token);
    return false;
}

bool begin_arguments(TextfileParser* parser) {
    return ::dk::Textfile_GetArgumentBegin(parser) != 0;
}

bool end_arguments(TextfileParser* parser) {
    return ::dk::Textfile_GetArgumentEnd(parser) != 0;
}

bool start_command(TextfileParser* parser, std::int32_t consumed, Token& token,
                   const char* name, const char* expected) {
    return (consumed || require_token(parser, token, name, expected)) && begin_arguments(parser);
}

bool get_integer(TextfileParser* parser, Token& token, std::int32_t* result) {
    return ::dk::Textfile_GetInteger(parser, token, result) != 0;
}

bool require_integer(TextfileParser* parser, Token& token, std::int32_t* result, const char* expected) {
    if (get_integer(parser, token, result)) {
        return true;
    }
    expectation(parser, expected, token);
    return false;
}

bool peek_matches(TextfileParser* parser, Token& token, const char* text, std::size_t size) {
    if (!::dk::Textfile_PeekNextToken(parser, token, sizeof(token))) {
        return false;
    }
    const auto* expected = text;
    for (std::size_t i = 0; i < size; ++i) {
        if (token[i] != expected[i]) {
            return false;
        }
    }
    return true;
}

bool read_requirement_list(TextfileParser* parser, Token& token, std::uint16_t* values,
                           const char* name, const char* expected, const char* close_token) {
    if (!require_token(parser, token, name, expected) || !begin_arguments(parser)) {
        return false;
    }
    for (int i = 0; i < 8 && !peek_matches(parser, token, close_token, 2); ++i) {
        std::int32_t value;
        if (!get_integer(parser, token, &value)) {
            return false;
        }
        values[i] = static_cast<std::uint16_t>(value);
    }
    return end_arguments(parser);
}

template<class... Args>
void error(const char* file, std::uint32_t line, std::uint32_t severity,
           const char* message, Args... args) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(severity, message, args...);
}

TextfileSprite* search_sprite(const char* filename) {
    auto* sprite = ::dk::Sprite_Load(filename, 0, 0);
    if (!sprite) {
        error(original_data::str_005C2D8C, 527, 0, original_data::str_005C2DB4, filename);
    }
    return reinterpret_cast<TextfileSprite*>(sprite);
}

} // namespace

std::int32_t Textfile_C2BuildingType(const char* name) {
    for (std::int32_t i = 0; i < building_count(); ++i) {
        const auto compare = &std::strncmp;
        const auto* symbol = building_definitions[i].name;
        if (compare(symbol, name, 0x40) == 0) {
            return i;
        }
    }
    return -1;
}

std::int32_t Textfile_C2OverlayType(const char* name) {
    return ::dk::Ovl_FindType(name);
}

std::int32_t Textfile_ParseSetSide(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* side) {
    Token token;
    return start_command(parser, token_consumed, token, original_data::str_005C2AF8, original_data::str_005C2B00)
        && require_integer(parser, token, side, original_data::str_005C2B08) && end_arguments(parser);
}

std::int32_t Textfile_ParseSetImageSortHeight(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* height) {
    Token token;
    return start_command(parser, token_consumed, token, original_data::str_005C2B0C, original_data::str_005C2B20)
        && require_integer(parser, token, height, original_data::str_005C2B34) && end_arguments(parser);
}

std::int32_t Textfile_ParseSetDescription(TextfileParser* parser, std::int32_t token_consumed,
                                                   char* text, std::uint32_t capacity) {
    Token token;
    if (!start_command(parser, token_consumed, token, original_data::str_005C2B38, original_data::str_005C2B48)) {
        return 0;
    }
    if (!::dk::Textfile_GetString(parser, text, capacity)) {
        // The native diagnostic gets this scratch token, not the output string.
        expectation(parser, original_data::str_005C2B58, token);
        return 0;
    }
    return end_arguments(parser);
}

std::int32_t Textfile_ParseSetCPULoad(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* load) {
    Token token;
    return start_command(parser, token_consumed, token, original_data::str_005C2B5C, original_data::str_005C2B68)
        && require_integer(parser, token, load, original_data::str_005C2B74) && end_arguments(parser);
}

std::int32_t Textfile_ParseSetCost(TextfileParser* parser, std::int32_t token_consumed,
                                            std::int32_t* cost, std::int32_t* time) {
    Token token;
    if (!start_command(parser, token_consumed, token, original_data::str_005C2B78, original_data::str_005C2B80)
        || !require_integer(parser, token, cost, original_data::str_005C2B88)
        || !require_integer(parser, token, time, original_data::str_005C2B8C)) {
        return 0;
    }
    *time = *time > 1 ? *time : 1;
    return end_arguments(parser);
}

std::int32_t Textfile_ParseSetRequirements(TextfileParser* parser, std::int32_t token_consumed,
    std::uint16_t* type, std::uint16_t* makers, std::uint16_t* prerequisites,
    std::uint16_t* equivalence, std::uint8_t* tech_level) {
    *type = 0;
    std::memset(prerequisites, 0, 8 * sizeof(*prerequisites));
    std::memset(makers, 0, 8 * sizeof(*makers));
    *equivalence = 0;
    *tech_level = 0;

    Token token;
    if ((!token_consumed && !require_token(parser, token, original_data::str_005C2B90, original_data::str_005C2BA0))
        || !::dk::Textfile_GetBlockBegin(parser)
        || !require_token(parser, token, original_data::str_005C2BB0, original_data::str_005C2BB8) || !begin_arguments(parser)) {
        return 0;
    }
    std::int32_t value;
    if (!get_integer(parser, token, &value)) {
        return 0;
    }
    *type = static_cast<std::uint16_t>(value);
    if (!end_arguments(parser)
        || !read_requirement_list(parser, token, prerequisites, original_data::str_005C2BC0, original_data::str_005C2BCC, original_data::str_005C2BD8)
        || !read_requirement_list(parser, token, makers, original_data::str_005C2BDC, original_data::str_005C2BE8, original_data::str_005C2BF4)) {
        return 0;
    }
    if (peek_matches(parser, token, original_data::str_005C2BF8, 15)) {
        if (!require_token(parser, token, original_data::str_005C2C08, original_data::str_005C2C18) || !begin_arguments(parser)
            || !get_integer(parser, token, &value)) {
            return 0;
        }
        *equivalence = static_cast<std::uint16_t>(value);
        if (!end_arguments(parser)) {
            return 0;
        }
    }
    if (peek_matches(parser, token, original_data::str_005C2C28, 13)) {
        if (!require_token(parser, token, original_data::str_005C2C38, original_data::str_005C2C48) || !begin_arguments(parser)
            || !get_integer(parser, token, &value)) {
            return 0;
        }
        *tech_level = static_cast<std::uint8_t>(value);
        if (*tech_level > 100) {
            error(original_data::str_005C2C58, 365, 2, original_data::str_005C2C80, static_cast<int>(*tech_level));
        }
        if (!end_arguments(parser)) {
            return 0;
        }
    }
    return ::dk::Textfile_GetBlockEnd(parser) != 0;
}

std::int32_t Textfile_ParseSetHitpoints(TextfileParser* parser, std::int32_t token_consumed,
                                                 std::int32_t* first, std::int32_t* second) {
    Token token;
    return start_command(parser, token_consumed, token, original_data::str_005C2CA0, original_data::str_005C2CB0)
        && require_integer(parser, token, first, original_data::str_005C2CC0)
        && require_integer(parser, token, second, original_data::str_005C2CC4) && end_arguments(parser);
}

std::int32_t Textfile_UnitLocationOK(std::int32_t x, std::int32_t y, std::int32_t level) {
    return ::dk::Units_UnitAtMapLevel(level, x, y) == nullptr;
}

std::int32_t Textfile_ParseSetDefense(TextfileParser* parser, std::int32_t token_consumed,
                                               std::int32_t* defense, std::int32_t* strength) {
    Token token;
    if (!start_command(parser, token_consumed, token, original_data::str_005C2CC8, original_data::str_005C2CDC)) {
        return 0;
    }
    if (!::dk::Textfile_GetString(parser, token, sizeof(token))) {
        expectation(parser, original_data::str_005C2CF0, token);
        return 0;
    }
    *defense = ::dk::Damage_StringToDefense(token);
    if (*defense == -1) {
        log_file() = original_data::str_005C2D00;
        log_line() = 452;
        ::dk::tlog(1, original_data::str_005C2D28, token);
        return 0;
    }
    return require_integer(parser, token, strength, original_data::str_005C2D50) && end_arguments(parser);
}

std::int32_t Textfile_ParseCanRepair(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* flag) {
    Token token;
    if (!start_command(parser, token_consumed, token, original_data::str_005C2D64, original_data::str_005C2D70)) {
        return 0;
    }
    *flag = 1;
    return end_arguments(parser);
}

std::int32_t Textfile_ParseCanHeal(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* flag) {
    Token token;
    if (!start_command(parser, token_consumed, token, original_data::str_005C2D7C, original_data::str_005C2D84) || !end_arguments(parser)) {
        return 0;
    }
    *flag = 1;
    return 1;
}

TextfileSprite* Textfile_SearchLoadSprite(const char* filename) {
    return search_sprite(filename);
}

void Textfile_ReloadSprite(TextfileSprite* sprite) {
    if (!sprite) {
        ::dk::Debug_Assert(541, original_data::str_005C2DC8, original_data::str_005C2DC0);
    }
    const auto name = [](const TextfileSprite* value) {
        return ::dk::Sprite_Name(reinterpret_cast<const SPRITE*>(value));
    };
    char filename[0x104];
    ::dk::Utils_GetPathFileName(filename, name(sprite));
    auto* replacement = search_sprite(filename);
    if (!replacement) {
        error(original_data::str_005C2DF0, 550, 4, original_data::str_005C2E18, filename);
    }
    if (replacement == sprite) {
        ::dk::Sprite_Free(reinterpret_cast<dk::SPRITE*>(replacement));
    } else if (!::dk::Sprite_CopyFree(reinterpret_cast<dk::SPRITE*>(sprite), reinterpret_cast<dk::SPRITE*>(replacement))) {
        error_file() = original_data::str_005C2E30;
        error_line() = 570;
        const auto* replacement_name = name(replacement);
        const auto* sprite_name = name(sprite);
        ::dk::_error(4, original_data::str_005C2E58, sprite_name, replacement_name);
    }
}

} // namespace dk
