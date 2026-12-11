#include "io/tfovl.h"
#include <cctype>
#include <cstdlib>
#include "core/error.h"
#include "core/tlog.h"

#include "render/anim.h"
#include "core/dk_globals.h"
#include "render/effects.h"
#include "render/expl.h"
#include "render/graph.h"
#include "render/hlthexpl.h"
#include "render/ovl.h"
#include "render/sprite.h"
#include "core/str.h"
#include "io/textfile.h"
#include "io/tfparse.h"

#include <bit>
#include <cstring>

namespace dk {
namespace {

inline auto& error_file() noexcept { return ::dk::g_parser_error_file; }
inline auto& error_line() noexcept { return ::dk::g_parser_error_line; }
inline const char*& debug_file() noexcept { return ::dk::g_error_file; }
inline int& debug_line() noexcept { return ::dk::g_error_line; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }


template<class... Args>
void error(TextfileParser* parser, const char* file, int line, const char* format, Args... args) {
    error_file() = file;
    error_line() = line;
    _tferr(parser, format, args...);
}

template<class... Args>
void log(int level, int line, const char* file, const char* format, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(level, format, args...);
}

bool begin(TextfileParser* parser, int consumed, char* token, const char* keyword, const char* expectation) {
    if (!consumed && !Textfile_SpecificToken(parser, keyword, token)) {
        Textfile_ExpectationError(parser, expectation, token);
        return false;
    }
    return Textfile_GetArgumentBegin(parser) != 0;
}

bool integer(TextfileParser* parser, char* token, int& result, const char* expectation) {
    if (Textfile_GetInteger(parser, token, &result)) return true;
    Textfile_ExpectationError(parser, expectation, token);
    return false;
}

bool string(TextfileParser* parser, char* value, int size, const char* expectation) {
    if (Textfile_GetString(parser, value, size)) return true;
    Textfile_ExpectationError(parser, expectation, value);
    return false;
}

int parse_max_levels(TextfileParser* parser, int consumed) {
    char token[64]{};
    int ignored{};
    return begin(parser, consumed, token, original_data::str_005E1220, original_data::str_005E1234) &&
        integer(parser, token, ignored, original_data::str_005E1248) && Textfile_GetArgumentEnd(parser);
}

int parse_flag(TextfileParser* parser, int consumed, OVERLAY_TYPE* type, const char* keyword,
               const char* expectation, unsigned flag) {
    char token[64]{};
    if (!begin(parser, consumed, token, keyword, expectation)) return 0;
    type->flags |= flag;
    return Textfile_GetArgumentEnd(parser) != 0;
}

int parse_shadow(OVERLAY_TYPE* type, TextfileParser* parser, int consumed) {
    char token[64]{}, name[64]{};
    if (!begin(parser, consumed, token, original_data::str_005E12DC, original_data::str_005E12F0) ||
        !string(parser, name, sizeof(name), original_data::str_005E1304) || !Textfile_GetArgumentEnd(parser)) return 0;
    auto* animation = Anim_FindType(name);
    if (!animation) {
        log(1, 0x108, original_data::str_005E1308, original_data::str_005E132C, name);
        return 0;
    }
    type->secondary_animation = animation;
    return 1;
}

int parse_level(OVERLAY_TYPE* type, TextfileParser* parser, int consumed) {
    char token[64]{};
    int layer{};
    if (!begin(parser, consumed, token, original_data::str_005E124C, original_data::str_005E1258) ||
        !integer(parser, token, layer, original_data::str_005E1264) || !Textfile_GetArgumentEnd(parser)) return 0;
    type->display_layer = layer;
    return 1;
}

int scale_extent(int extent, int scale) {
    return std::bit_cast<int>(static_cast<unsigned>(extent) * static_cast<unsigned>(scale)) >> 8;
}

} // namespace

int Textfile_ParseSetMaxThingLevels(TextfileParser* parser, int consumed) {
    return parse_max_levels(parser, consumed);
}

int Textfile_ParseOverlaySetHealthExplosion(OVERLAY_TYPE* type, TextfileParser* parser, int consumed) {
    char token[64]{}, name[64]{};
    if (!consumed && !Textfile_SpecificToken(parser, original_data::str_005E11AC, token)) {
        if (!parser->eof) Textfile_ExpectationError(parser, original_data::str_005E11C0, token);
        return 0;
    }
    int threshold{};
    if (!Textfile_GetArgumentBegin(parser) || !integer(parser, token, threshold, original_data::str_005E11D4) ||
        !string(parser, name, sizeof(name), original_data::str_005E11D8) || !Textfile_GetArgumentEnd(parser)) return 0;
    auto* explosion = Expl_FindType(name);
    if (!explosion) {
        log(1, 0x5F, original_data::str_005E11DC, original_data::str_005E1200, name);
        return 0;
    }
    return Healthexpl_Add(reinterpret_cast<HEALTH_EXPLOSION**>(&type->health_explosions), threshold, 0, explosion) != 0;
}

int Textfile_ParseSetLevel(OVERLAY_TYPE* type, TextfileParser* parser, int consumed) {
    return parse_level(type, parser, consumed);
}

int Textfile_ParseSetThingImage(OVERLAY_TYPE* type, TextfileParser* parser, int consumed) {
    char token[64]{}, name[64]{};
    if (!begin(parser, consumed, token, original_data::str_005E1268, original_data::str_005E1278) ||
        !string(parser, name, sizeof(name), original_data::str_005E1288) || !Textfile_GetArgumentEnd(parser)) return 0;
    auto* animation = Anim_FindType(name);
    if (!animation) {
        log(1, 0xD0, original_data::str_005E128C, original_data::str_005E12B0, name);
        return 0;
    }
    type->animation = animation;
    type->sprite = animation->sprite;
    type->x_extent = Sprite_XSize(type->sprite);
    type->y_extent = Sprite_YSize(type->sprite);
#ifdef _WIN32
    char stem[0x100]{}, extension[0x100]{}, filename[0x104]{};
    ::_splitpath(Sprite_Name(animation->sprite), nullptr, nullptr, stem, extension);
    ::_makepath(filename, nullptr, nullptr, stem, extension);
#else
    const auto* filename = Sprite_Name(animation->sprite);
    for (const auto* next = filename; *next; ++next) {
        if (*next == '/' || *next == '\\' || *next == ':') filename = next + 1;
    }
#endif
    strmcpy(type->name, filename, sizeof(type->name));
    return 1;
}

int Textfile_ParseSetThingShadowImage(OVERLAY_TYPE* type, TextfileParser* parser, int consumed) {
    return parse_shadow(type, parser, consumed);
}

int Textfile_ParseCanBeMorphedInto(OVERLAY_TYPE* type, TextfileParser* parser, int consumed) {
    return parse_flag(parser, consumed, type, original_data::str_005E1358, original_data::str_005E136C, 1);
}

int Textfile_ParseTerraformDestroys(OVERLAY_TYPE* type, TextfileParser* parser, int consumed) {
    return parse_flag(parser, consumed, type, original_data::str_005E1380, original_data::str_005E1394, 2);
}

void Textfile_CreateOvlMenuImage(OVERLAY_TYPE* type) {
    TILE_BITMAP source{};
    Graph_BmpCreate(&source, type->x_extent, type->y_extent, nullptr);
    Graph_BmpFill(&source, nullptr, nullptr, 0);
    auto* sprite = type->sprite;
    const int encoding = Sprite_Caps(sprite);
    const int width = type->x_extent, height = type->y_extent;
    const auto* pixmap = Sprite_Pixmap(sprite, 0, 0);
    Graph_BmpRleSpriteRender(&source, nullptr, nullptr, 0, 0, pixmap, width, height,
        ::dk::palette_remaps, encoding, 0);
    const int original_width = type->x_extent, original_height = type->y_extent;
    const int x_scale = original_width > 54 ? 0x3680 / original_width : 0x100;
    const int y_scale = original_height > 40 ? 0x2880 / original_height : 0x100;
    const int scale = x_scale < y_scale ? x_scale : y_scale;
    const int target_width = scale_extent(original_width, scale);
    const int target_height = scale_extent(original_height, scale);
    Graph_BmpCreate(&type->menu_image, target_width, target_height, nullptr);
    Graph_BmpScaledCopy(&type->menu_image, nullptr, nullptr, 0, 0, target_width, target_height,
        &source, 0, 0, type->x_extent, type->y_extent);
    Graph_BmpDispose(&source);
}

int Textfile_ParseDefineThingType(TextfileParser* parser, int consumed) {
    char token[64]{}, symbol[64]{};
    if (!consumed && !Textfile_SpecificToken(parser, original_data::str_005E13A8, token)) {
        if (!parser->eof) Textfile_ExpectationError(parser, original_data::str_005E13B8, token);
        return 0;
    }
    if (!Textfile_GetArgumentBegin(parser) || !string(parser, symbol, sizeof(symbol), original_data::str_005E13C8) ||
        !Textfile_GetArgumentEnd(parser) || !Textfile_GetBlockBegin(parser)) return 0;
    const int index = Ovl_FindType(symbol);
    OVERLAY_TYPE* type;
    if (index == -1) {
        type = Ovl_NewType();
        if (!type) {
            debug_file() = original_data::str_005E13DC;
            debug_line() = 0x19A;
            ::dk::_error(4, original_data::str_005E1400);
        }
    } else {
        log(4, 0x19F, original_data::str_005E1424, original_data::str_005E1448, symbol);
        type = &overlay_types()[index];
        Ovl_FreeType(type);
        Ovl_InitType(type, index);
    }
    std::memcpy(type->lookup_name, symbol, std::strlen(symbol) + 1);
    if (!Textfile_ParseSetThingImage(type, parser, 0)) return 0;
    while (Textfile_NextToken(parser, token, sizeof(token))) {
        if (!::_stricmp(token, original_data::str_005E1460)) {
            if (!parse_shadow(type, parser, 1)) return 0;
        } else if (!::_stricmp(token, original_data::str_005E1474)) {
            if (!parse_level(type, parser, 1)) return 0;
        } else if (!::_stricmp(token, original_data::str_005E1480)) {
            if (!parse_flag(parser, 1, type, original_data::str_005E1358, original_data::str_005E136C, 1)) return 0;
        } else if (!::_stricmp(token, original_data::str_005E1494)) {
            if (!parse_flag(parser, 1, type, original_data::str_005E1380, original_data::str_005E1394, 2)) return 0;
        } else if (!::_stricmp(token, original_data::str_005E14A8)) {
            int crater{};
            if (!Textfile_Get1IntParam(parser, &crater)) return 0;
            if (static_cast<unsigned>(crater) >= 150) {
                log(1, 0x1E2, original_data::str_005E14B4, original_data::str_005E14D8, 149);
                return 0;
            }
            crater_types[crater] = type;
        } else if (!std::memcmp(token, original_data::str_005E14FC, 0x13)) {
            int height{};
            if (!Textfile_ParseSetImageSortHeight(parser, 1, &height)) return 0;
        } else if (!::_stricmp(token, original_data::str_005E1510)) {
            int ignored{};
            if (!Textfile_ParseSetHitpoints(parser, 1, &type->initial_health, &ignored)) return 0;
        } else if (!std::memcmp(token, original_data::str_005E1520, 0x13)) {
            if (!Textfile_ParseOverlaySetHealthExplosion(type, parser, 1)) return 0;
        } else if (!std::memcmp(token, original_data::str_005E1534, 0xC)) {
            int crater{};
            if (!Textfile_Get1IntParam(parser, &crater)) return 0;
            type->flags = (type->flags & ~0x7F8U) | ((static_cast<unsigned>(crater) << 3) & 0x7F8U);
        } else if (!std::memcmp(token, original_data::str_005E1540, 7)) {
            if (!Textfile_GetArgumentBegin(parser) || !Textfile_GetArgumentEnd(parser)) return 0;
            type->flags |= 4U;
        } else if (!std::memcmp(token, original_data::str_005E1548, 2)) {
            Textfile_CreateOvlMenuImage(type);
            return 1;
        } else {
            log(1, 0x224, original_data::str_005E154C, original_data::str_005E1580, token, original_data::str_005E1570);
            return 0;
        }
    }
    return 0;
}

int Textfile_LoadEffectTypes(const char* filename, int packed) {
    auto* parser = Textfile_Open(filename, packed);
    if (!parser) return 0;
    char token[64]{};
    while (Textfile_NextToken(parser, token, sizeof(token))) {
        if (!::_stricmp(token, original_data::str_005E15B0)) Textfile_ParseDefineEffectType(parser, 1);
        else if (!::_stricmp(token, original_data::str_005E15C4)) Textfile_ParseSetTerrainOffense(parser, 1);
        else error(parser, original_data::str_005E15D8, 0x24B, original_data::str_005E15FC, token);
    }
    Textfile_Close(parser);
    return 1;
}

int Textfile_ParseSetTerrainOffense(TextfileParser* parser, int consumed) {
    char token[64]{}, offense[64]{};
    int terrain{}, variant{}, strength{};
    if (!begin(parser, consumed, token, original_data::str_005E1610, original_data::str_005E1624) ||
        !integer(parser, token, terrain, original_data::str_005E1638) || !integer(parser, token, variant, original_data::str_005E163C) ||
        !string(parser, offense, sizeof(offense), original_data::str_005E1640) ||
        !integer(parser, token, strength, original_data::str_005E1650) || !Textfile_GetArgumentEnd(parser)) return 0;
    const int effect = 10 * std::toupper(static_cast<unsigned char>(offense[0])) +
        static_cast<unsigned char>(offense[1]) - 0x2BA;
    Effects_SetTerrainOffense(terrain, variant, static_cast<std::int16_t>(effect), static_cast<std::uint16_t>(strength));
    return 1;
}

int Textfile_ParseDefineEffectType(TextfileParser* parser, int consumed) {
    char token[64]{}, name[64]{};
    int passable{}, speed{};
    if (!begin(parser, consumed, token, original_data::str_005E1664, original_data::str_005E1678) ||
        !string(parser, name, sizeof(name), original_data::str_005E168C) || !integer(parser, token, passable, original_data::str_005E1690) ||
        !integer(parser, token, speed, original_data::str_005E1694)) return 0;
    auto* type = Effects_Create(name, static_cast<std::uint8_t>(passable), static_cast<std::uint8_t>(speed));
    if (!Textfile_GetArgumentEnd(parser) || !Textfile_GetBlockBegin(parser)) return 0;
    while (Textfile_NextToken(parser, token, sizeof(token))) {
        if (!std::memcmp(token, original_data::str_005E1698, 0xA)) {
            if (!Textfile_ParseSetEffect(parser, 1, type)) return 0;
        } else if (!std::memcmp(token, original_data::str_005E16A4, 0xD)) {
            if (!Textfile_ParseSetOvlEffect(parser, type)) return 0;
        } else if (!std::memcmp(token, original_data::str_005E16B4, 2)) {
            return 1;
        } else {
            error(parser, original_data::str_005E16B8, 0x2C3, original_data::str_005E16DC, token);
        }
    }
    return 0;
}

int Textfile_ParseSetEffect(TextfileParser* parser, int consumed, EFFECT_TYPE* type) {
    char token[64]{};
    int terrain{}, variant{}, passable{}, speed{};
    if (!begin(parser, consumed, token, original_data::str_005E16F8, original_data::str_005E1704) ||
        !integer(parser, token, terrain, original_data::str_005E1710) || !integer(parser, token, variant, original_data::str_005E1714) ||
        !integer(parser, token, passable, original_data::str_005E1718) || !integer(parser, token, speed, original_data::str_005E171C) ||
        !Textfile_GetArgumentEnd(parser)) return 0;
    Effects_Set(type, terrain, variant, static_cast<std::uint8_t>(passable), static_cast<std::uint8_t>(speed));
    return 1;
}

int Textfile_ParseSetOvlEffect(TextfileParser* parser, EFFECT_TYPE* type) {
    char token[64]{};
    int index{}, passable{}, speed{};
    if (!Textfile_GetArgumentBegin(parser) ||
        !integer(parser, token, index, original_data::str_005E1720) || !integer(parser, token, passable, original_data::str_005E1724) ||
        !integer(parser, token, speed, original_data::str_005E1728) || !Textfile_GetArgumentEnd(parser)) return 0;
    if (index > 16) error(parser, original_data::str_005E172C, 0x322, original_data::str_005E1750, 16);
    Effects_Set(type, 16 + index / 8, index % 8, static_cast<std::uint8_t>(passable), static_cast<std::uint8_t>(speed));
    return 1;
}

int Textfile_ParseDefineOvlEffect(TextfileParser* parser, int consumed) {
    char token[64]{}, name[64]{};
    int width{}, height{};
    if (!begin(parser, consumed, token, original_data::str_005E1778, original_data::str_005E1788) ||
        !string(parser, name, sizeof(name), original_data::str_005E1798) || !integer(parser, token, width, original_data::str_005E179C) ||
        !integer(parser, token, height, original_data::str_005E17A0) || !Textfile_GetArgumentEnd(parser) ||
        !Textfile_GetBlockBegin(parser)) return 0;
    void* cells = dk_malloc(static_cast<unsigned>(width) * static_cast<unsigned>(height) * 2U);
    auto* cursor = static_cast<std::uint8_t*>(cells);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int terrain{}, variant{};
            if (!integer(parser, token, terrain, original_data::str_005E17A4) || !integer(parser, token, variant, original_data::str_005E17A8)) {
                dk_free(&cells);
                return 0;
            }
            *cursor++ = static_cast<std::uint8_t>(terrain == -1 ? 31 : terrain);
            *cursor++ = static_cast<std::uint8_t>(variant);
        }
    }
    if (!Textfile_GetBlockEnd(parser)) return 0;
    if (!Effects_AddOvlEffect(name, static_cast<std::int16_t>(width), static_cast<std::int16_t>(height), cells))
        error(parser, original_data::str_005E17AC, 0x377, original_data::str_005E17D0);
    return 1;
}

int Textfile_LoadOvlEffects(const char* filename, int packed) {
    auto* parser = Textfile_Open(filename, packed);
    if (!parser) return 0;
    char token[64]{};
    while (Textfile_NextToken(parser, token, sizeof(token))) {
        if (std::memcmp(token, original_data::str_005E17EC, 0x10)) {
            error(parser, original_data::str_005E17FC, 0x395, original_data::str_005E1820, token, filename);
            break;
        }
        if (!Textfile_ParseDefineOvlEffect(parser, 1)) break;
    }
    Textfile_Close(parser);
    return 1;
}

int Textfile_LoadOvlTypes(const char* filename, int packed) {
    auto* parser = Textfile_Open(filename, packed);
    if (!parser) return 0;
    parse_max_levels(parser, 0);
    char token[64]{};
    while (Textfile_SpecificToken(parser, original_data::str_005E1834, token)) {
        if (!Textfile_ParseDefineThingType(parser, 1)) error(parser, original_data::str_005E1844, 0x3BA, original_data::str_005E1868);
    }
    Textfile_Close(parser);
    return 1;
}

void Textfile_ReCreateOverlayMenuImages(OverlayImageProgress progress) {
    const int count = Ovl_NrTypes();
    for (int i = 0; i < count; ++i) {
        auto& type = overlay_types()[i];
        if (type.menu_image.pixels) Graph_BmpDispose(&type.menu_image);
        Textfile_CreateOvlMenuImage(&type);
        if (progress) progress(original_data::str_005E1888);
    }
}

} // namespace dk
