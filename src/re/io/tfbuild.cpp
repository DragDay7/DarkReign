#include "io/tfbuild.h"
#include "core/debug.h"
#include "core/error.h"
#include "core/str.h"
#include "io/tfweapon.h"
#include "core/tlog.h"
#include "sim/unitinit.h"

#include "sim/build.h"
#include "core/dk_globals.h"
#include "render/effects.h"
#include "render/expl.h"
#include "audio/gamemsg.h"
#include "render/hlthexpl.h"
#include "core/mlstring.h"
#include "sim/mp_teams.h"
#include "render/ovl.h"
#include "audio/sound.h"
#include "render/sprite.h"
#include "io/textfile.h"
#include "io/tfparse.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace dk {
namespace {

inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }
inline auto& tf_error_file() noexcept { return ::dk::g_parser_error_file; }
inline auto& tf_error_line() noexcept { return ::dk::g_parser_error_line; }


unsigned& flags(BUILDING_TYPE* type) { return type->flags; }

template<typename... Args>
void log(int level, int line, const char* file, const char* format, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(level, format, args...);
}

template<typename... Args>
void error(int level, int line, const char* file, const char* format, Args... args) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(level, format, args...);
}

void require(bool ok, int line, const char* file, const char* expr) {
    if (!ok) ::dk::Debug_Assert(line, file, expr);
}

struct Arguments {
    TextfileParser* parser;
    char token[64]{};

    bool command(int consumed, const char* expected, const char* diagnostic) {
        if (consumed || Textfile_SpecificToken(parser, expected, token)) return true;
        Textfile_ExpectationError(parser, diagnostic, token);
        return false;
    }
    bool begin() { return Textfile_GetArgumentBegin(parser) != 0; }
    bool end() { return Textfile_GetArgumentEnd(parser) != 0; }
    bool number(int& out, const char* diagnostic = 0) {
        if (Textfile_GetInteger(parser, token, &out)) return true;
        if (diagnostic) Textfile_ExpectationError(parser, diagnostic, token);
        return false;
    }
    bool string(char* out, int capacity, const char* diagnostic) {
        if (Textfile_GetString(parser, out, capacity)) return true;
        Textfile_ExpectationError(parser, diagnostic, out);
        return false;
    }
    bool string(const char* diagnostic) { return string(token, sizeof(token), diagnostic); }
};

bool set_flag(BUILDING_TYPE* type, TextfileParser* parser, int consumed,
              const char* expected, const char* diagnostic, unsigned mask) {
    Arguments args{parser};
    if (!args.command(consumed, expected, diagnostic) || !args.begin()) return false;
    flags(type) |= mask;
    return args.end();
}

UNIT_TYPE* unit_type(const char* name) {
    return ::dk::Units_SymToTypePtr(name);
}

EXPLOSION_TYPE* explosion(TextfileParser* parser, char* token) {
    return ::dk::Textfile_GetExplType(parser, token, 64);
}

void copy_name(char* dest, const char* source, int size) {
    ::dk::strmcpy(dest, source, size);
}

int signed_nibble(unsigned value) {
    return static_cast<int>((value & 0xFU) ^ 8U) - 8;
}

void update_pixel_size(BUILDING_TYPE* type, int x, int y) {
    auto& size = type->sprite_extent;
    size = (size & 0xFF000000U) | (unsigned(x) & 0xFFFU) | ((unsigned(y) & 0xFFFU) << 12);
}

int finish_definition(BUILDING_TYPE* type, const char (*equivalents)[64], int count) {
    Textfile_UnderscoresToSpaces(type->description);
    ::_strupr(type->base_sprite_name);
    ::_strupr(type->idle_sprite_name);
    if (std::strcmp(type->base_sprite_name, original_data::str_005D3844) == 0) {
        error(4, 0x7A8, original_data::str_005D384C, original_data::str_005D3870, type->description);
    }

    auto*& idle = type->overlay_sprites[1];
    idle = reinterpret_cast<SPRITE*>(Textfile_SearchLoadSprite(type->idle_sprite_name));
    if (!idle) return 0;
    const int idle_x = Sprite_XSize(reinterpret_cast<const SPRITE*>(idle));
    const int idle_y = Sprite_YSize(reinterpret_cast<const SPRITE*>(idle));
    update_pixel_size(type, idle_x, idle_y);

    auto*& base = type->overlay_sprites[0];
    base = reinterpret_cast<SPRITE*>(Textfile_SearchLoadSprite(type->base_sprite_name));
    if (!base) return 0;
    const int x_size = Sprite_XSize(reinterpret_cast<const SPRITE*>(base));
    const int y_size = Sprite_YSize(reinterpret_cast<const SPRITE*>(base));
    update_pixel_size(type, x_size, y_size);
    type->placement = (type->placement & ~0xFF0000U) |
        ((unsigned(x_size / 24) & 0xFU) << 16) | ((unsigned(y_size / 24) & 0xFU) << 20);

    auto*& damaged = type->damaged_sprite;
    damaged = reinterpret_cast<SPRITE*>(Textfile_SearchLoadSprite(type->damaged_sprite_name));
    if (!damaged) return 0;
    const auto& parts = type->active_parts;
    const int width = signed_nibble(type->placement >> 16);
    const int height = signed_nibble(type->placement >> 20);
    const auto* footprint = type->footprint;
    const auto tile_at = [footprint](int x, int y) -> std::uint8_t& {
        return static_cast<std::uint8_t (*)[2]>(footprint->cells)[y * footprint->width + x][0];
    };
    for (int i = 0; i < 4; ++i) {
        if (!parts[i].type) continue;
        const int x = parts[i].x / 24;
        const int y = parts[i].y / 24;
        if (x < 0 || x >= width || y < 0 || y >= height ||
            tile_at(x, y) == 0x1F) {
            log(1, 0x7E9, original_data::str_005D389C, original_data::str_005D38C0, type->name, i);
        }
    }
    Sprite_XSize(reinterpret_cast<const SPRITE*>(damaged));
    Sprite_YSize(reinterpret_cast<const SPRITE*>(damaged));

    auto*& shadow = type->overlay_sprites[2];
    shadow = nullptr;
    if (*type->shadow_sprite_name) {
        shadow = reinterpret_cast<SPRITE*>(Textfile_SearchLoadSprite(type->shadow_sprite_name));
        if (!shadow) return 0;
    }

    const auto bay = type->bay;
    if ((flags(type) & 0x40U) && (bay & 0xFU) != 0xFU) {
        const int x = signed_nibble(bay);
        const int y = signed_nibble(bay >> 4);
        tile_at(x, y) = 5;
    }
    MP_Teams_Add_Equivalent_Buildings(type, equivalents, count);
    type->action_sprite = idle;
    return 1;
}

int efficiency(BUILDING_TYPE::EfficiencyCurve& curve, TextfileParser* parser, int consumed,
               const char* command, const char* expectation, const char* value_error) {
    Arguments args{parser};
    if (!args.command(consumed, command, expectation) || !Textfile_GetBlockBegin(parser)) return 0;
    auto& values = curve.points;
    for (int i = 0; i < 4; i += 2) {
        if (!args.begin()) return 0;
        for (int j = 0; j < 2; ++j) {
            int value{};
            if (!args.number(value, value_error)) return 0;
            values[i + j] = static_cast<std::uint8_t>(value);
        }
        if (!args.end()) return 0;
    }
    if (!Textfile_GetBlockEnd(parser)) return 0;
    const int slope = ((values[2] - values[0]) * 65536) / (values[3] - values[1]);
    curve.slope = slope;
    curve.intercept = values[0] - (slope >> 16) * values[1];
    return 1;
}

} // namespace

int Textfile_ParseSetTransportUnit(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    char name[64]{};
    int pack{}, unpack{};
    if (!args.command(consumed, original_data::str_005D2C14, original_data::str_005D2C28) || !args.begin() ||
        !args.string(name, sizeof(name), original_data::str_005D2C3C) || !args.number(pack, original_data::str_005D2C48) ||
        !args.number(unpack, original_data::str_005D2C54) || !args.end()) return 0;
    auto* transport = unit_type(name);
    if (!transport) {
        log(1, 0x97, original_data::str_005D2C60, original_data::str_005D2C84, name);
        return 0;
    }
    type->transport_unit = transport;
    type->unpack_time = unpack;
    type->pack_time = pack;
    return 1;
}

int Textfile_ParseIsDecoyOf(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    if (!args.command(consumed, original_data::str_005D2C94, original_data::str_005D2CA0) || !args.begin() ||
        !args.string(original_data::str_005D2CAC) || !args.end()) return 0;
    const int id = Textfile_C2BuildingType(args.token);
    if (id == -1) {
        log(1, 0xF1, original_data::str_005D2D40, original_data::str_005D2D64);
        return 0;
    }
    auto* real = &native_building_types()[id];
    if (real->pack_version) {
        log(1, 0xD2, original_data::str_005D2CB0, original_data::str_005D2CD4, real->name);
        return 0;
    }
    if (real->unpack_version) {
        log(1, 0xD9, original_data::str_005D2CEC, original_data::str_005D2D10, real->name);
        return 0;
    }
    std::ranges::copy(real->base_sprite_name, type->base_sprite_name);
    type->footprint = real->footprint;
    std::ranges::copy(real->idle_sprite_name, type->idle_sprite_name);
    std::ranges::copy(real->damaged_sprite_name, type->damaged_sprite_name);
    std::memcpy(type->description, original_data::str_005D2D38, 6);
    type->cost = real->cost / 2;
    type->construction_time = real->construction_time / 2;
    type->max_hp = real->max_hp / 2;
    type->sight = real->sight;
    type->bay = (type->bay & ~0xF00U) | (real->bay & 0xF00U);
    real->pack_version = type;
    type->unpack_version = real;
    return 1;
}

int Textfile_ParseSetMsg(TextfileParser* parser, GAME_MSG** message) {
    Arguments args{parser};
    if (!args.begin() || !args.string(original_data::str_005D2D7C) || !args.end()) return 0;
    *message = GameMsg_SymToData(args.token);
    return 1;
}

int Textfile_ParseIsUpgradeOf(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    if (!args.command(consumed, original_data::str_005D2D80, original_data::str_005D2D8C) || !args.begin() ||
        !args.string(original_data::str_005D2D98) || !args.end()) return 0;
    const int id = Textfile_C2BuildingType(args.token);
    if (id == -1) {
        log(1, 0x14E, original_data::str_005D2DD8, original_data::str_005D2DFC);
        return 0;
    }
    auto* base = &native_building_types()[id];
    if (base->upgrade) {
        log(1, 0x142, original_data::str_005D2D9C, original_data::str_005D2DC0, base->name);
        return 0;
    }
    base->upgrade = type;
    type->upgrade_base = base;
    return 1;
}

int Textfile_ParseSetSell(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int value{}, rate{};
    if (!args.command(consumed, original_data::str_005D2E14, original_data::str_005D2E1C) ||
        !Textfile_Get2IntParam(parser, &value, &rate)) return 0;
    type->sell_value = value < 0 ? -1 : value;
    type->sell_rate = rate < 0 ? 1 : rate;
    return 1;
}

int Textfile_ParseSetResource(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int index{}, rate{}, capacity{}, initial{};
    if (!args.command(consumed, original_data::str_005D2E24, original_data::str_005D2E30) ||
        !Textfile_Get4IntParam(parser, &index, &rate, &capacity, &initial)) return 0;
    if (index < 0 || index >= 5 || rate < 0 || capacity < 0 || initial < 0 || initial > capacity) {
        log(1, 0x195, original_data::str_005D2E3C, original_data::str_005D2E60, type->description, index, rate, capacity);
        return 0;
    }
    auto& value = type->resources[index];
    value.generation = rate;
    value.capacity = capacity;
    value.initial_amount = initial;
    return 1;
}

int Textfile_ParseSetResourceSale(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int index{}, amount{}, price{};
    if (!args.command(consumed, original_data::str_005D2E90, original_data::str_005D2EA0) ||
        !Textfile_Get3IntParam(parser, &index, &amount, &price)) return 0;
    if (index < 0 || index >= 5 || amount <= 0 || price < 0) {
        log(1, 0x1BC, original_data::str_005D2EB0, original_data::str_005D2ED4, type->description, index, amount, price);
        return 0;
    }
    auto& value = type->resources[index];
    value.sale_price = amount;
    value.sale_cost = price;
    return 1;
}

int Textfile_ParseSupplyResource(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int index{}, rate{}, supplied{}, supply_rate{};
    if (!args.command(consumed, original_data::str_005D2F08, original_data::str_005D2F18) ||
        !Textfile_Get4IntParam(parser, &index, &rate, &supplied, &supply_rate)) return 0;
    if (index < 0 || index >= 5 || supplied < 0 || supplied >= 5 || rate < 0 || supply_rate < 0) {
        log(1, 0x1E3, original_data::str_005D2F28, original_data::str_005D2F4C, type->description, index, rate, supplied, supply_rate);
        return 0;
    }
    auto& value = type->resources[index];
    value.supplied = supplied;
    value.supply_scale = supply_rate;
    return 1;
}

int Textfile_ParseNeedResource(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int index{}, required{};
    if (!args.command(consumed, original_data::str_005D2F84, original_data::str_005D2F94) ||
        !Textfile_Get2IntParam(parser, &index, &required)) return 0;
    if (index < 0 || index >= 5 || required <= 0) {
        log(1, 0x207, original_data::str_005D2FA4, original_data::str_005D2FC8, type->description, index, required);
        return 0;
    }
    type->resources[index].used = required;
    return 1;
}

int Textfile_ParseSetOffOnTimes(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int off{}, on{};
    if (!args.command(consumed, original_data::str_005D2FF8, original_data::str_005D3008) ||
        !Textfile_Get2IntParam(parser, &off, &on)) return 0;
    type->idle_off_frame = (std::max)(off, 0);
    type->idle_on_frame = (std::max)(on, 0);
    return 1;
}

#define DK_DEFINE_FLAG(name, command, diagnostic, mask) \
    int name(BUILDING_TYPE* type, TextfileParser* parser, int consumed) { \
        return set_flag(type, parser, consumed, command, diagnostic, mask); \
    }
DK_DEFINE_FLAG(Textfile_ParseCanRearm, original_data::str_005D3018, original_data::str_005D3024, 0x10)
DK_DEFINE_FLAG(Textfile_ParseCanRearmFlyer, original_data::str_005D3030, original_data::str_005D3040, 0x20)
DK_DEFINE_FLAG(Textfile_ParseCanMake, original_data::str_005D3050, original_data::str_005D3058, 0x40)
DK_DEFINE_FLAG(Textfile_ParseIsBridge, original_data::str_005D3160, original_data::str_005D316C, 0x100)
DK_DEFINE_FLAG(Textfile_ParseIsNotBuilderEater, original_data::str_005D3178, original_data::str_005D318C, 0x1000)
DK_DEFINE_FLAG(Textfile_ParseIsBuiltFromEdge, original_data::str_005D31A0, original_data::str_005D31B0, 0x2000)
DK_DEFINE_FLAG(Textfile_ParseSetForbiddenException, original_data::str_005D34BC, original_data::str_005D34D4, 4)
#undef DK_DEFINE_FLAG

int Textfile_ParseSetSpyType(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    if (!args.command(consumed, original_data::str_005D3060, original_data::str_005D306C) || !args.begin() || !args.string(original_data::str_005D3078)) return 0;
    if (std::strcmp(args.token, original_data::str_005D307C) == 0) type->spy_effect = 1;
    else if (std::strcmp(args.token, original_data::str_005D3080) == 0) type->spy_effect = 2;
    else if (std::strcmp(args.token, original_data::str_005D308C) == 0) type->spy_effect = 3;
    else {
        log(1, 0x295, original_data::str_005D3098, original_data::str_005D30BC);
        return 0;
    }
    return args.end();
}

int Textfile_ParseSetDeathSfx(BUILDING_TYPE* type, TextfileParser* parser) {
    Arguments args{parser};
    if (!args.begin() || !args.string(original_data::str_005D30E0) || !args.end()) return 0;
    Sound_InitEffect(&type->destruction_sound, args.token, 80);
    return 1;
}

int Textfile_ParseBuildSetHealthExplosion(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    if (!consumed && !Textfile_SpecificToken(parser, original_data::str_005D30E4, args.token)) {
        if (!parser->eof) Textfile_ExpectationError(parser, original_data::str_005D30F8, args.token);
        return 0;
    }
    char name[64]{};
    int threshold{};
    if (!args.begin() || !args.number(threshold, original_data::str_005D310C) ||
        !args.string(name, sizeof(name), original_data::str_005D3110) || !args.end()) return 0;
    auto* info = Expl_FindType(name);
    if (!info) {
        log(1, 0x2EA, original_data::str_005D3114, original_data::str_005D3138, name);
        return 0;
    }
    return Healthexpl_Add(&type->health_explosions, threshold, 0, info) != 0;
}

int Textfile_ParseSetInterface(BUILDING_TYPE* type, TextfileParser* parser) {
    Arguments args{parser};
    int first{}, second{};
    if (!args.begin() || !args.number(first, original_data::str_005D3158) ||
        !args.number(second, original_data::str_005D315C) || !args.end()) return 0;
    type->status_id = first;
    type->status_detail_id = second;
    return 1;
}

int Textfile_ParseIsTeleport(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int delay{};
    if (!args.command(consumed, original_data::str_005D31E0, original_data::str_005D31EC) || !args.begin() ||
        !args.number(delay, original_data::str_005D31F8)) return 0;
    auto* info = explosion(parser, args.token);
    if (!info) {
        Textfile_ExpectationError(parser, original_data::str_005D31FC, args.token);
        return 0;
    }
    if (!args.end()) return 0;
    type->destruction_explosion = info;
    flags(type) |= 0x200U;
    type->idle_delay = delay;
    return 1;
}

int Textfile_ParseActivePart(BUILDING_TYPE* type, TextfileParser* parser, int consumed, const char* command) {
    Arguments args{parser};
    if (!args.command(consumed, command, command) || !args.begin()) return 0;
    char name[64]{};
    for (auto& part : type->active_parts) {
        if (!args.string(name, sizeof(name), original_data::str_005D3200)) return 0;
        if (std::strcmp(name, original_data::str_005D3204) != 0) {
            auto* candidate = unit_type(name);
            if (!candidate) {
                log(1, 0x3CE, original_data::str_005D320C, original_data::str_005D3230, name);
                return 0;
            }
            part.type = candidate;
        }
        int x{}, y{};
        if (!args.number(x, original_data::str_005D3250) || !args.number(y, original_data::str_005D3254)) return 0;
        part.x = x;
        part.y = y;
    }
    return args.end();
}

int Textfile_ParseAssociatedUnit(BUILDING_TYPE* type, TextfileParser* parser, int consumed, const char* command) {
    Arguments args{parser};
    char name[64]{};
    int mode{};
    if (!args.command(consumed, command, command) || !args.begin() ||
        !args.string(name, sizeof(name), original_data::str_005D3258) || !args.number(mode, original_data::str_005D3264) || !args.end()) return 0;
    auto* candidate = unit_type(name);
    if (!candidate) {
        log(1, 0x415, original_data::str_005D3268, original_data::str_005D328C, name);
        return 0;
    }
    type->associated_unit = candidate;
    flags(type) = (flags(type) & ~0x400U) | ((unsigned(mode) & 1U) << 10);
    return 1;
}

int Textfile_ParseSetBuildingImages(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    if (!args.command(consumed, original_data::str_005D32B0, original_data::str_005D32C4) || !args.begin() || !args.string(original_data::str_005D32D8)) return 0;
    auto* first = type->base_sprite_name;
    copy_name(first, args.token, 13);
    auto*& source = type->footprint;
    source = Effects_FindOvlEffect(first);
    if (!source) error(4, 0x43A, original_data::str_005D32DC, original_data::str_005D3300, first);
    auto*& derived = type->build_effect;
    derived = Effects_AddBuildEffects(source);
    if (!derived) error(4, 0x43F, original_data::str_005D3314, original_data::str_005D3338, first);
    if (!args.string(original_data::str_005D3360)) return 0;
    copy_name(type->idle_sprite_name, args.token, sizeof(type->idle_sprite_name));
    if (!args.string(original_data::str_005D3364)) return 0;
    copy_name(type->damaged_sprite_name, args.token, sizeof(type->damaged_sprite_name));
    return args.end();
}

int Textfile_ParseSetBuildingShadowImage(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    if (!args.command(consumed, original_data::str_005D3368, original_data::str_005D3378) || !args.begin() || !args.string(original_data::str_005D3388)) return 0;
    copy_name(type->shadow_sprite_name, args.token, sizeof(type->shadow_sprite_name));
    return args.end();
}

int Textfile_ParseSetBay(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int x{}, y{};
    if (!args.command(consumed, original_data::str_005D338C, original_data::str_005D3394) || !args.begin() ||
        !args.number(x, original_data::str_005D339C) || !args.number(y, original_data::str_005D33A0)) return 0;
    auto& packed = type->bay;
    packed = (packed & ~0xFFU) | (unsigned(x) & 0xFU) | ((unsigned(y) & 0xFU) << 4);
    return args.end();
}

int Textfile_ParseSetRooms(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int first{}, second{};
    if (!args.command(consumed, original_data::str_005D33A4, original_data::str_005D33B0) || !args.begin() ||
        !args.number(first, original_data::str_005D33BC) || !args.number(second, original_data::str_005D33C0)) return 0;
    type->hold_slots = static_cast<std::uint8_t>(first);
    type->hold_mass = static_cast<std::uint8_t>(second);
    return args.end();
}

int Textfile_ParseSetSeeingRange(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int range{};
    if (!args.command(consumed, original_data::str_005D33C4, original_data::str_005D33D4) || !args.begin() ||
        !args.number(range, original_data::str_005D33E4)) return 0;
    type->sight = static_cast<std::uint8_t>(std::clamp(range, 0, 20));
    return args.end();
}

int Textfile_ParseSetSeeingHeight(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int height{};
    if (!args.command(consumed, original_data::str_005D33E8, original_data::str_005D33F8) || !args.begin() ||
        !args.number(height, original_data::str_005D3408)) return 0;
    auto& value = type->bay;
    value = (value & ~0xF00U) | ((unsigned(height) & 0xFU) << 8);
    return args.end();
}

int Textfile_ParseSetRadar(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int x{}, y{};
    if (!args.command(consumed, original_data::str_005D340C, original_data::str_005D3414) || !args.begin() ||
        !args.number(x, original_data::str_005D341C) || !args.number(y, original_data::str_005D3420)) return 0;
    auto& value = type->sprite_extent;
    value = (value & 0xFFFFFFU) | ((unsigned(x) & 0xFU) << 24) | (unsigned(y) << 28);
    return args.end();
}

int Textfile_ParseSetCPUGainPercent(TextfileParser* parser, int consumed, int* value) {
    Arguments args{parser};
    return args.command(consumed, original_data::str_005D3424, original_data::str_005D3430) && args.begin() &&
        args.number(*value, original_data::str_005D343C) && args.end();
}

int Textfile_ParseSetStealTime(BUILDING_TYPE* type, TextfileParser* parser) {
    Arguments args{parser};
    int value{};
    if (!args.begin() || !args.number(value) || !args.end()) return 0;
    type->steal_time = (std::max)(value, 0);
    return 1;
}

int Textfile_ParseSetRepairCost(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int first{}, second{};
    if (!args.command(consumed, original_data::str_005D3440, original_data::str_005D3450) || !args.begin()) return 0;
    if (!args.number(first) || first < 0) {
        Textfile_ExpectationError(parser, original_data::str_005D3460, args.token);
        return 0;
    }
    if (!args.number(second) || second < 0) {
        Textfile_ExpectationError(parser, original_data::str_005D3470, args.token);
        return 0;
    }
    type->repair_cost = second;
    type->repair_rate = first;
    return args.end();
}

int Textfile_ParseSetForbiddenRange(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    Arguments args{parser};
    int range{};
    if (!args.command(consumed, original_data::str_005D3480, original_data::str_005D3494) || !args.begin() ||
        !args.number(range, original_data::str_005D34A8)) return 0;
    type->forbidden_range = range;
    return args.end();
}

int Textfile_ParseSetEfficiencyHitPoints(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    return efficiency(type->health_efficiency, parser, consumed, original_data::str_005D34EC, original_data::str_005D3504, original_data::str_005D351C);
}

int Textfile_ParseSetEfficiencyResource(BUILDING_TYPE* type, TextfileParser* parser, int consumed) {
    return efficiency(type->resource_efficiency, parser, consumed, original_data::str_005D3534, original_data::str_005D354C, original_data::str_005D3564);
}

int Textfile_ParseSetGroup(TextfileParser* parser, int consumed, BUILDING_TYPE* type) {
    for (auto& influence : type->influence) influence = {};
    Arguments args{parser};
    if (!args.command(consumed, original_data::str_005D357C, original_data::str_005D3588) || !Textfile_GetBlockBegin(parser)) return 0;
    constexpr const char* names[][2] = {
        {original_data::str_005D3594, original_data::str_005D35A0}, {original_data::str_005D35AC, original_data::str_005D35BC},
        {original_data::str_005D35CC, original_data::str_005D35D8}, {original_data::str_005D35E4, original_data::str_005D35F4}
    };
    for (int i = 0; i < 4; ++i) {
        int value{};
        if (!args.command(0, names[i][0], names[i][1]) || !args.begin() || !args.number(value)) return 0;
        if (i & 1) type->influence[i / 2].range = value;
        else type->influence[i / 2].mask = static_cast<unsigned>(value);
        if (value && !(i & 1)) flags(type) |= 1U << (i / 2);
        if (!args.end()) return 0;
    }
    return Textfile_GetBlockEnd(parser) != 0;
}

int Textfile_ParseSetEquivalentBuilding(TextfileParser* parser, int consumed, char* name, int capacity) {
    Arguments args{parser};
    if (!args.command(consumed, original_data::str_005D3604, original_data::str_005D361C) || !args.begin()) return 0;
    if (!Textfile_GetString(parser, name, capacity)) {
        Textfile_ExpectationError(parser, original_data::str_005D3634, args.token);
        return 0;
    }
    return args.end();
}

int Textfile_LoadBuildingTypes(const char* filename, int packed) {
    auto* parser = Textfile_Open(filename, packed);
    if (!parser) return 0;
    char token[64]{};
    while (true) {
        if (native_building_type_count() == 200) {
            log(4, 0x708, original_data::str_005D3638, original_data::str_005D365C, 200);
            break;
        }
        if (!Textfile_SpecificToken(parser, original_data::str_005D3680, token)) break;
        if (!Textfile_ParseDefineBuildingType(parser, 1)) {
            tf_error_file() = original_data::str_005D3694;
            tf_error_line() = 0x714;
            _tferr(parser, original_data::str_005D36B8);
        }
    }
    Textfile_Close(parser);
    MP_Teams_Convert_Equivalents_To_Buildingtypeptrs();
    return 1;
}

int Textfile_ParseSetBuildingAnimation(BUILDING_TYPE* type, TextfileParser* parser, int index) {
    require(index >= 0, 0x728, original_data::str_005D36EC, original_data::str_005D36E4);
    require(index < 8, 0x729, original_data::str_005D3724, original_data::str_005D3710);
    Arguments args{parser};
    int section{};
    if (!args.begin() || !args.number(section, original_data::str_005D3748) || !args.end()) return 0;
    type->action_frames[index] = section;
    return 1;
}

int Textfile_ParseSetBuildingActionIndicator(BUILDING_TYPE* type, TextfileParser* parser, int index) {
    require(index >= 0, 0x73E, original_data::str_005D3760, original_data::str_005D3758);
    require(index < 5, 0x73F, original_data::str_005D379C, original_data::str_005D3784);
    Arguments args{parser};
    if (!args.begin() || !args.string(original_data::str_005D37C0) || !args.end()) return 0;
    const auto id = Ovl_FindType(args.token);
    if (id == -1) {
        Textfile_ExpectationError(parser, original_data::str_005D37D0, original_data::str_005D37C4);
        return 0;
    }
    type->indicator_overlay_ids[index] = id;
    return 1;
}

int Textfile_ParseDefineBuildingType(TextfileParser* parser, int consumed) {
    Arguments args{parser};
    if (!consumed && !Textfile_SpecificToken(parser, original_data::str_005D37D4, args.token)) {
        if (!parser->eof) Textfile_ExpectationError(parser, original_data::str_005D37E8, args.token);
        return 0;
    }
    if (!args.begin() || !args.string(original_data::str_005D37FC)) return 0;
    auto* type = Build_FindType(args.token);
    if (type) {
        log(4, 0x784, original_data::str_005D3800, original_data::str_005D3824, args.token);
        Build_FreeType(type);
        Build_InitType(type);
    } else {
        type = Build_NewType();
        if (!type) return 0;
    }
    copy_name(type->name, args.token, sizeof(type->name));
    if (!args.end() || !Textfile_GetBlockBegin(parser)) return 0;

    char equivalents[6][64]{};
    int equivalent_count = 0;
    char command[64]{};
    while (Textfile_NextToken(parser, command, sizeof(command))) {
        const auto is = [&](const char* expected) { return std::strcmp(command, expected) == 0; };
        if (is("}")) return finish_definition(type, equivalents, equivalent_count);

        using TypeParser = int (*)(BUILDING_TYPE*, TextfileParser*, int);
        struct Directive {
            const char* name;
            TypeParser parse;
        };
        static constexpr Directive directives[] = {
            {"SetBuildingImages", Textfile_ParseSetBuildingImages},
            {"SetShadowImage", Textfile_ParseSetBuildingShadowImage},
            {"IsDecoyOf", Textfile_ParseIsDecoyOf},
            {"IsUpgradeOf", Textfile_ParseIsUpgradeOf},
            {"SetSell", Textfile_ParseSetSell},
            {"SetResource", Textfile_ParseSetResource},
            {"SetResourceSale", Textfile_ParseSetResourceSale},
            {"SupplyResource", Textfile_ParseSupplyResource},
            {"NeedResource", Textfile_ParseNeedResource},
            {"SetOffOnTimes", Textfile_ParseSetOffOnTimes},
            {"SetRadar", Textfile_ParseSetRadar},
            {"SetSeeingRange", Textfile_ParseSetSeeingRange},
            {"SetSeeingHeight", Textfile_ParseSetSeeingHeight},
            {"SetBay", Textfile_ParseSetBay},
            {"SetRooms", Textfile_ParseSetRooms},
            {"SetRepairCost", Textfile_ParseSetRepairCost},
            {"SetForbiddenRange", Textfile_ParseSetForbiddenRange},
            {"SetForbiddenException", Textfile_ParseSetForbiddenException},
            {"IsBridge", Textfile_ParseIsBridge},
            {"IsNotBuilderEater", Textfile_ParseIsNotBuilderEater},
            {"IsBuiltFromEdge", Textfile_ParseIsBuiltFromEdge},
            {"IsTeleport", Textfile_ParseIsTeleport},
            {"CanRearm", Textfile_ParseCanRearm},
            {"CanRearmFlyer", Textfile_ParseCanRearmFlyer},
            {"CanMake", Textfile_ParseCanMake},
            {"SetSpyType", Textfile_ParseSetSpyType},
            {"SetHealthExplosion", Textfile_ParseBuildSetHealthExplosion},
            {"SetEfficiencyHitPoints", Textfile_ParseSetEfficiencyHitPoints},
            {"SetEfficiencyResource", Textfile_ParseSetEfficiencyResource},
            {"SetTransportUnit", Textfile_ParseSetTransportUnit}
        };
        const auto* directive = std::find_if(std::begin(directives), std::end(directives),
                                             [&](const Directive& entry) { return is(entry.name); });
        if (directive != std::end(directives)) {
            if (!directive->parse(type, parser, 1)) return 0;
            continue;
        }

        if (is("SetDescription")) {
            char key[64]{};
            if (!Textfile_ParseSetDescription(parser, 1, key, sizeof(key))) return 0;
            MLString_KeyLookup(key, type->description, sizeof(type->description), 1);
        } else if (is("SetMsgConstruct")) {
            if (!Textfile_ParseSetMsg(parser, &type->construction_message)) return 0;
        } else if (is("SetMsgCharged")) {
            if (!Textfile_ParseSetMsg(parser, &type->upgrade_message)) return 0;
        } else if (is("SetCPULoad")) {
            if (!Textfile_ParseSetCPULoad(parser, 1, &type->command_point_supply)) return 0;
        } else if (is("SetCPUGainPercent")) {
            if (!Textfile_ParseSetCPUGainPercent(parser, 1, &type->command_point_capacity)) return 0;
        } else if (is("SetStealTime")) {
            if (!Textfile_ParseSetStealTime(type, parser)) return 0;
        } else if (is("SetRequirements")) {
            if (!Textfile_ParseSetRequirements(parser, 1, &type->prerequisite_id,
                    type->makers, type->prerequisites, &type->equivalence_id, &type->tech_level)) return 0;
        } else if (is("SetGroup")) {
            flags(type) |= 0x4000U;
            if (!Textfile_ParseSetGroup(parser, 1, type)) return 0;
        } else if (is("SetHitpoints")) {
            if (!Textfile_ParseSetHitpoints(parser, 1, &type->max_hp, &type->damage_scale)) return 0;
        } else if (is("SetImageSortHeight")) {
            int unused{};
            if (!Textfile_ParseSetImageSortHeight(parser, 1, &unused)) return 0;
        } else if (is("SetSide")) {
            int side{};
            if (!Textfile_ParseSetSide(parser, 1, &side)) return 0;
            type->placement = (type->placement & ~0xFF00U) | ((unsigned(side) & 0xFFU) << 8);
        } else if (is("SetEquivalentBuilding")) {
            char name[64]{};
            if (!Textfile_ParseSetEquivalentBuilding(parser, 1, name, sizeof(name))) return 0;
            if (equivalent_count == 6) {
                log(1, 0x8EF, original_data::str_005D3A90, original_data::str_005D3AB4);
                return 0;
            }
            std::memcpy(equivalents[equivalent_count++], name, std::strlen(name) + 1);
        } else if (is("SetCost")) {
            if (!Textfile_ParseSetCost(parser, 1, &type->cost, &type->construction_time)) return 0;
        } else if (is("GivesMiniMap")) {
            if (!set_flag(type, parser, 1, original_data::str_005D3B4C, original_data::str_005D3B4C, 0x800U)) return 0;
        } else if (is("CanRepair") || is("CanHeal")) {
            const bool repair = is("CanRepair");
            int flag{};
            if (!(repair ? Textfile_ParseCanRepair(parser, 1, &flag) : Textfile_ParseCanHeal(parser, 1, &flag))) {
                return 0;
            }
            const unsigned shift = repair ? 3U : 7U;
            flags(type) = (flags(type) & ~(1U << shift)) | ((unsigned(flag) & 1U) << shift);
        } else if (is("ActivePart")) {
            if (!Textfile_ParseActivePart(type, parser, 1, original_data::str_005D3BA4)) return 0;
        } else if (is("AssociatedUnit")) {
            if (!Textfile_ParseAssociatedUnit(type, parser, 1, original_data::str_005D3BC0)) return 0;
        } else if (is("SetVulnerability")) {
            int defense{}, strength{};
            if (!Textfile_ParseSetDefense(parser, 1, &defense, &strength)) return 0;
            type->defense = static_cast<std::uint16_t>(defense);
            type->strength = static_cast<std::uint16_t>(strength);
        } else if (is("MakesCrater")) {
            int index{};
            if (!Textfile_Get1IntParam(parser, &index)) return 0;
            flags(type) = (flags(type) & ~0x7F8000U) | (((unsigned(index) + 1U) << 15) & 0x7F8000U);
        } else if (is("SetInterface")) {
            if (!Textfile_ParseSetInterface(type, parser)) return 0;
        } else if (is("SetDeathSfx")) {
            if (!Textfile_ParseSetDeathSfx(type, parser)) return 0;
        } else {
            constexpr const char* animations[] = {
                "SetConstructAnimation", "SetIdleAnimation", "SetDestructAnimation", "SetUpgradeAnimation",
                "SetRepairAnimation", "SetRearmAnimation", "SetResourceSaleAnimation", "SetBoardAnimation"
            };
            constexpr const char* indicators[] = {
                "SetSellActionIndicator", "SetRepairActionIndicator", "SetPowerUpActionIndicator",
                "SetPowerDownActionIndicator", "SetPackActionIndicator"
            };
            const auto* animation = std::find_if(std::begin(animations), std::end(animations), is);
            if (animation != std::end(animations)) {
                if (!Textfile_ParseSetBuildingAnimation(type, parser, static_cast<int>(animation - animations))) return 0;
                continue;
            }
            const auto* indicator = std::find_if(std::begin(indicators), std::end(indicators), is);
            if (indicator != std::end(indicators)) {
                if (!Textfile_ParseSetBuildingActionIndicator(type, parser, static_cast<int>(indicator - indicators))) {
                    return 0;
                }
                continue;
            }
            log(1, 0x9EE, original_data::str_005D3DAC, original_data::str_005D3DD0, command);
            return 0;
        }
    }
    return 0;
}

void Textfile_ReloadBuildingSprites(BuildingSpriteProgress progress) {
    for (int i = 0; i < native_building_type_count(); ++i) {
        const auto& type = native_building_types()[i];
        Textfile_ReloadSprite(reinterpret_cast<TextfileSprite*>(type.overlay_sprites[1]));
        Textfile_ReloadSprite(reinterpret_cast<TextfileSprite*>(type.overlay_sprites[0]));
        Textfile_ReloadSprite(reinterpret_cast<TextfileSprite*>(type.damaged_sprite));
        if (type.overlay_sprites[2]) Textfile_ReloadSprite(reinterpret_cast<TextfileSprite*>(type.overlay_sprites[2]));
        if (progress) progress(original_data::str_005D3DEC);
    }
}

} // namespace dk
