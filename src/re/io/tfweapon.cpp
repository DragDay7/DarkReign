#include "io/tfweapon.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cctype>
#include "core/tlog.h"

#include "render/anim.h"
#include "sim/damage.h"
#include "core/dk_numeric.h"
#include "platform/dk_platform.h"
#include "render/expl.h"
#include "audio/sound.h"
#include "core/str.h"
#include "io/textfile.h"
#include "io/tfparse.h"
#include "sim/weapon.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace dk {
namespace {



template<class... Args>
void trace_level(int level, int line, const char* file, const char* format, Args... args) {
    ::dk::g_trace_file = file;
    ::dk::g_trace_line = line;
    ::dk::tlog(level, format, args...);
}

template<class... Args>
void trace(int line, const char* file, const char* format, Args... args) {
    trace_level(1, line, file, format, args...);
}

bool matches(const char* token, const char* keyword) {
    return std::strcmp(token, keyword) == 0;
}

bool specific_token(TextfileParser* parser, int consumed, char* token, const char* keyword,
                    const char* expected, bool quiet_eof) {
    if (consumed || Textfile_SpecificToken(parser, keyword, token)) return true;
    if (!quiet_eof || !parser->eof) Textfile_ExpectationError(parser, expected, token);
    return false;
}

struct Arguments {
    TextfileParser* parser;
    char token[64]{};

    bool begin(int consumed, const char* keyword) {
        return Textfile_ExpectSpecificToken(parser, consumed, keyword) && Textfile_GetArgumentBegin(parser);
    }

    bool specific(int consumed, const char* keyword, const char* expected) {
        return specific_token(parser, consumed, token, keyword, expected, false) && Textfile_GetArgumentBegin(parser);
    }

    bool integer(int& value, const char* expected) {
        if (Textfile_GetInteger(parser, token, &value)) return true;
        Textfile_ExpectationError(parser, expected, token);
        return false;
    }

    bool real(double& value, const char* expected) {
        if (Textfile_GetDouble(parser, token, &value)) return true;
        Textfile_ExpectationError(parser, expected, token);
        return false;
    }

    template<std::size_t N>
    bool string(char (&value)[N], const char* expected) {
        if (Textfile_GetString(parser, value, N)) return true;
        Textfile_ExpectationError(parser, expected, value);
        return false;
    }

    bool end() { return Textfile_GetArgumentEnd(parser) != 0; }
};

template<const char* Keyword, std::uint8_t WEAPON_TYPE::*Member>
int parse_flag(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    if (!args.begin(consumed, Keyword) || !args.end()) return 0;
    weapon->*Member = 1;
    return 1;
}

int energy(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    int penetration{};
    if (!args.begin(consumed, original_data::str_005DF858) || !args.integer(penetration, original_data::str_005DF868) || !args.end()) return 0;
    weapon->shield_penetration = std::clamp(penetration, 0, 100);
    return 1;
}

int direct_damage(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    int nominal{}, variation{};
    if (!args.begin(consumed, original_data::str_005DF890) || !args.integer(nominal, original_data::str_005DF8A0) ||
        !args.integer(variation, original_data::str_005DF8A4) || !args.end()) return 0;
    weapon->alternate_damage = nominal;
    weapon->field_60 = variation;
    return 1;
}

ANIM* get_anim(TextfileParser* parser, char* name, int capacity) {
    if (!Textfile_GetString(parser, name, capacity)) {
        Textfile_ExpectationError(parser, original_data::str_005DF688, name);
        return nullptr;
    }
    auto* anim = Anim_FindType(name);
    if (!anim) trace(0x119, original_data::str_005DF68C, original_data::str_005DF6B4, name);
    return anim;
}

EXPLOSION_TYPE* get_expl(TextfileParser* parser, char* name, int capacity) {
    if (!Textfile_GetString(parser, name, capacity)) {
        Textfile_ExpectationError(parser, original_data::str_005DF6E0, name);
        return nullptr;
    }
    auto* explosion = Expl_FindType(name);
    if (!explosion) trace(0x12F, original_data::str_005DF6E4, original_data::str_005DF70C, name);
    return explosion;
}

int set_animation(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    char name[64]{};
    if (!args.begin(consumed, original_data::str_005DF944)) return 0;
    auto* anim = get_anim(parser, name, sizeof(name));
    if (!anim || !args.end()) return 0;
    weapon->animation = anim;
    return 1;
}

template<const char* Keyword, EXPLOSION_TYPE* WEAPON_TYPE::*Member>
int set_explosion(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    int interval{};
    if (!args.begin(consumed, Keyword)) return 0;
    if constexpr (Member == &WEAPON_TYPE::smoke_explosion) {
        if (!args.integer(interval, original_data::str_005DF968)) return 0;
    }
    auto* explosion = get_expl(parser, args.token, sizeof(args.token));
    if (!explosion || !args.end()) return 0;
    if constexpr (Member == &WEAPON_TYPE::smoke_explosion) weapon->smoke_interval = interval;
    weapon->*Member = explosion;
    return 1;
}

template<bool Hit>
int set_sound(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    char name[64]{};
    int volume{};
    if (!args.begin(consumed, Hit ? original_data::str_005DF9E0 : original_data::str_005DF9C0) ||
        !args.string(name, Hit ? original_data::str_005DF9EC : original_data::str_005DF9D0) ||
        !args.integer(volume, Hit ? original_data::str_005DF9F0 : original_data::str_005DF9D4) || !args.end()) return 0;
    Sound_InitEffect(Hit ? &weapon->impact_sound : &weapon->launch_sound, name, volume < 0 ? 80 : volume);
    return 1;
}

int copy_weapon(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    char name[64]{};
    if (!args.begin(consumed, original_data::str_005DF9FC) || !args.string(name, original_data::str_005DFA08) || !args.end()) return 0;
    auto* source = Weapon_FindType(name);
    if (!source) {
        trace(0x396, original_data::str_005DFA0C, original_data::str_005DFA34, name);
        return 0;
    }
    strmcpy(name, weapon->name, sizeof(name));
    if (source != weapon) *weapon = *source;
    strmcpy(weapon->name, name, sizeof(name));
    return 1;
}

} // namespace

int Textfile_ReadDamageFile(TextfileParser* parser) {
    char token[64]{}, offense[64]{}, name[64]{};
    while (Textfile_NextToken(parser, token, sizeof(token))) {
        if (matches(token, original_data::str_005DF4F4)) {
            if (!Textfile_Get0Param(parser) || !Textfile_GetBlockBegin(parser)) return 0;
            while (Textfile_NextToken(parser, token, sizeof(token)) && !matches(token, original_data::str_005DF504))
                Damage_AddOffensiveClass(Damage_StringToOffense(token));
        } else if (matches(token, original_data::str_005DF508)) {
            int scale{}, variation{}, immunity{};
            if (!Textfile_GetArgumentBegin(parser) || !Textfile_GetString(parser, name, sizeof(name)) ||
                !Textfile_GetInteger(parser, token, &scale) || !Textfile_GetInteger(parser, token, &variation) ||
                !Textfile_GetInteger(parser, token, &immunity) || !Textfile_GetArgumentEnd(parser)) return 0;
            const int defense = Damage_AddDefensiveClass(name, scale, variation, immunity);
            if (!Textfile_GetBlockBegin(parser)) return 0;
            while (Textfile_NextToken(parser, offense, sizeof(offense)) && !matches(offense, original_data::str_005DF51C)) {
                if (!Textfile_GetInteger(parser, token, &scale)) {
                    trace(0x8B, original_data::str_005DF520, original_data::str_005DF548, token);
                    return 0;
                }
                if (!Textfile_GetInteger(parser, token, &variation)) {
                    trace(0x90, original_data::str_005DF568, original_data::str_005DF590, token);
                    return 0;
                }
                if (!Textfile_GetInteger(parser, token, &immunity)) {
                    trace(0x95, original_data::str_005DF5B0, original_data::str_005DF5D8, token);
                    return 0;
                }
                const auto length = std::strlen(offense);
                if (length == 1) {
                    const auto upper = static_cast<int(*)(int)>(static_cast<int(*)(int)>(&std::toupper));
                    Damage_AddDefenseToOffense(defense, upper(static_cast<unsigned char>(offense[0])) - 'A',
                                               scale, variation, immunity);
                } else if (length == 2) {
                    Damage_AddDefenseToOffenseCat(defense, Damage_StringToOffense(offense), scale, variation, immunity);
                } else {
                    trace(0x9A, original_data::str_005DF5FC, original_data::str_005DF624, offense, name);
                    return 0;
                }
            }
        } else {
            ::dk::g_parser_error_file = original_data::str_005DF648;
            ::dk::g_parser_error_line = 0xA9;
            ::dk::_tferr(parser, original_data::str_005DF670, token);
        }
    }
    return 1;
}

int Textfile_LoadDamageFile(const char* filename, int packed) {
    auto* parser = Textfile_Open(filename, packed);
    if (!parser) return 0;
    const int result = Textfile_ReadDamageFile(parser);
    Textfile_Close(parser);
    return result != 0;
}

ANIM* Textfile_GetAnimType(TextfileParser* parser, char* name, int capacity) {
    return get_anim(parser, name, capacity);
}

EXPLOSION_TYPE* Textfile_GetExplType(TextfileParser* parser, char* name, int capacity) {
    return get_expl(parser, name, capacity);
}

int Textfile_ParseSetBooster(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    int duration{}, speed{}, cancel{};
    double factor{};
    if (!args.specific(consumed, original_data::str_005DF738, original_data::str_005DF744) ||
        !Textfile_GetInteger(parser, args.token, &duration) || !Textfile_GetInteger(parser, args.token, &speed) ||
        !Textfile_GetDouble(parser, args.token, &factor) || !Textfile_GetInteger(parser, args.token, &cancel) ||
        !args.end()) return 0;
    weapon->knockback_cancel = static_cast<std::uint8_t>(cancel);
    weapon->knockback_duration = duration;
    weapon->reject_field_10C = 1;
    weapon->knockback_speed = speed;
    weapon->knockback_factor = ftol_low_word(factor * 256.0);
    return 1;
}

int Textfile_ParseWeaponSetMovement(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    char movement[64]{};
    if (!args.begin(consumed, original_data::str_005DF750) || !args.string(movement, original_data::str_005DF75C) || !args.end()) return 0;
    const auto compare = &::_stricmp;
    constexpr const char* names[]{original_data::str_005DF760, original_data::str_005DF768, original_data::str_005DF770, original_data::str_005DF778, original_data::str_005DF780, original_data::str_005DF78C};
    for (int i = 0; i < 6; ++i) {
        if (compare(movement, names[i]) == 0) {
            weapon->kind = i;
            return 1;
        }
    }
    trace(0x17F, original_data::str_005DF79C, original_data::str_005DF810, original_data::str_005DF808, original_data::str_005DF800, original_data::str_005DF7F8,
          original_data::str_005DF7F0, original_data::str_005DF7E4, original_data::str_005DF7D4, original_data::str_005DF7C4,
          weapon->name);
    return 0;
}

int Textfile_ParseWeaponSetSpeed(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    double a{}, b{}, c{};
    int turn{};
    if (!args.begin(consumed, original_data::str_005DF83C) || !args.real(a, original_data::str_005DF848) || !args.real(b, original_data::str_005DF84C) ||
        !args.real(c, original_data::str_005DF850) || !args.integer(turn, original_data::str_005DF854) || !args.end()) return 0;
    weapon->field_6C = static_cast<float>(c);
    weapon->field_64 = static_cast<float>(a);
    weapon->field_68 = static_cast<float>(b);
    // The pinned CRT initializes x87 to 53-bit precision.
    weapon->field_70 = ftol_low_word(turn * 46603.37890625) & 0xFFFFFF;
    return 1;
}

int Textfile_ParseWeaponIsEnergyWeapon(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return energy(parser, consumed, weapon);
}

int Textfile_ParseWeaponAttributes(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    int maximum{}, minimum{}, a{}, b{}, c{};
    if (!args.begin(consumed, original_data::str_005DF86C) || !args.integer(minimum, original_data::str_005DF87C) ||
        !args.integer(maximum, original_data::str_005DF880) || !args.integer(a, original_data::str_005DF884) ||
        !args.integer(b, original_data::str_005DF888) || !args.integer(c, original_data::str_005DF88C) || !args.end()) return 0;
    weapon->max_range = maximum;
    weapon->min_range = minimum;
    weapon->ammo = a;
    weapon->reload_time = b;
    weapon->field_58 = c;
    weapon->travel_limit = static_cast<float>((maximum + 0.5) * 24.0);
    return 1;
}

int Textfile_ParseWeaponDirectDamage(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return direct_damage(parser, consumed, weapon);
}

int Textfile_ParseWeaponCanOnlyShootHumans(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return parse_flag<original_data::str_005DF8A8, &WEAPON_TYPE::human_only>(parser, consumed, weapon);
}

int Textfile_ParseWeaponCanOnlyShootNonHumans(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return parse_flag<original_data::str_005DF8BC, &WEAPON_TYPE::nonhuman_only>(parser, consumed, weapon);
}

int Textfile_ParseWeaponCanShootFlyer(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return parse_flag<original_data::str_005DF8D4, &WEAPON_TYPE::air>(parser, consumed, weapon);
}

int Textfile_ParseWeaponCanShootGround(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return parse_flag<original_data::str_005DF8E4, &WEAPON_TYPE::tile>(parser, consumed, weapon);
}

int Textfile_ParseWeaponCanShootBuilding(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return parse_flag<original_data::str_005DF8F4, &WEAPON_TYPE::building>(parser, consumed, weapon);
}

int Textfile_ParseWeaponCanShootGroundUnit(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return parse_flag<original_data::str_005DF908, &WEAPON_TYPE::ground>(parser, consumed, weapon);
}

int Textfile_ParseWeaponCanCancelBoosting(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return parse_flag<original_data::str_005DF91C, &WEAPON_TYPE::field_A4>(parser, consumed, weapon);
}

int Textfile_ParseWeaponCanShootIndirect(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return parse_flag<original_data::str_005DF930, &WEAPON_TYPE::ignore_line_if_visible>(parser, consumed, weapon);
}

int Textfile_ParseWeaponSetAnimation(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return set_animation(parser, consumed, weapon);
}

int Textfile_ParseWeaponSetSmokeExplosion(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return set_explosion<original_data::str_005DF954, &WEAPON_TYPE::smoke_explosion>(parser, consumed, weapon);
}

int Textfile_ParseWeaponSetHitExplosion(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return set_explosion<original_data::str_005DF96C, &WEAPON_TYPE::explosion>(parser, consumed, weapon);
}

int Textfile_ParseWeaponSetFireExplosion(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return set_explosion<original_data::str_005DF97C, &WEAPON_TYPE::launch_explosion>(parser, consumed, weapon);
}

int Textfile_ParseWeaponSetOffense(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    int strength{}, radius{};
    if (!args.begin(consumed, original_data::str_005DF98C) || !args.string(args.token, original_data::str_005DF998)) return 0;
    const int offense = Damage_GetOffensiveClass(Damage_StringToOffense(args.token));
    if (!args.integer(strength, original_data::str_005DF99C) || !args.integer(radius, original_data::str_005DF9B0) || !args.end()) return 0;
    weapon->offense = {offense, strength, radius};
    return 1;
}

int Textfile_ParseWeaponSetFireSound(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return set_sound<false>(parser, consumed, weapon);
}

int Textfile_ParseWeaponSetHitSound(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return set_sound<true>(parser, consumed, weapon);
}

int Textfile_ParseWeaponCopyWeapon(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return copy_weapon(parser, consumed, weapon);
}

int Textfile_ParseWeaponPersistentDamage(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    int duration{}, interval{}, strength{}, radius{};
    if (!args.begin(consumed, original_data::str_005DFA5C) || !args.integer(duration, original_data::str_005DFA70) ||
        !args.integer(interval, original_data::str_005DFA78) || !args.string(args.token, original_data::str_005DFA80)) return 0;
    const int offense = Damage_GetOffensiveClass(Damage_StringToOffense(args.token));
    if (!args.integer(strength, original_data::str_005DFA90) || !args.integer(radius, original_data::str_005DFAA4) || !args.end()) return 0;
    weapon->persistence_count = duration;
    weapon->persistence_delay = interval;
    weapon->persistent_offense = {offense, strength, radius};
    weapon->persistent = 1;
    return 1;
}

int Textfile_ParseWeaponIsSmartCollateral(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    return parse_flag<original_data::str_005DFAB4, &WEAPON_TYPE::field_9C>(parser, consumed, weapon);
}

int Textfile_ParseWeaponSetSelfDestruct(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon) {
    Arguments args{parser};
    int a{}, b{}, c{}, d{};
    if (!args.begin(consumed, original_data::str_005DFAC8) || !args.integer(a, original_data::str_005DFAD8) ||
        !args.integer(b, original_data::str_005DFAF0) || !args.integer(c, original_data::str_005DFB04) ||
        !args.integer(d, original_data::str_005DFB1C) || !args.end()) return 0;
    weapon->health_low = a;
    weapon->scale_low = b;
    weapon->health_high = c;
    weapon->scale_high = d;
    weapon->self_destruct = 1;
    return 1;
}

int Textfile_ReadWeaponFile(TextfileParser* parser) {
    struct Command {
        const char* token;
        int (* parse)(TextfileParser*, int, WEAPON_TYPE*);
        int line;
        const char* file;
        const char* command;
        const char* format;
    };
    constexpr Command commands[]{
        {original_data::str_005DFB84, Textfile_ParseWeaponSetMovement, 0x447, original_data::str_005DFB90, original_data::str_005DFBB8, original_data::str_005DFBC4},
        {original_data::str_005DFBD8, Textfile_ParseWeaponSetSpeed, 0x451, original_data::str_005DFBE4, original_data::str_005DFC0C, original_data::str_005DFC18},
        {original_data::str_005DFC2C, energy, 0x45B, original_data::str_005DFC3C, original_data::str_005DFC64, original_data::str_005DFC74},
        {original_data::str_005DFC88, Textfile_ParseWeaponAttributes, 0x465, original_data::str_005DFC98, original_data::str_005DFCC0, original_data::str_005DFCD0},
        {original_data::str_005DFCE4, direct_damage, 0x46F, original_data::str_005DFCF4, original_data::str_005DFD1C, original_data::str_005DFD2C},
        {original_data::str_005DFD40, parse_flag<original_data::str_005DF91C, &WEAPON_TYPE::field_A4>, 0x479, original_data::str_005DFD54, original_data::str_005DFD7C, original_data::str_005DFD90},
        {original_data::str_005DFDA4, parse_flag<original_data::str_005DF8A8, &WEAPON_TYPE::human_only>, 0x483, original_data::str_005DFDB8, original_data::str_005DFDE0, original_data::str_005DFDF4},
        {original_data::str_005DFE08, parse_flag<original_data::str_005DF8BC, &WEAPON_TYPE::nonhuman_only>, 0x48D, original_data::str_005DFE20, original_data::str_005DFE48, original_data::str_005DFE60},
        {original_data::str_005DFE74, parse_flag<original_data::str_005DF8D4, &WEAPON_TYPE::air>, 0x497, original_data::str_005DFE84, original_data::str_005DFEAC, original_data::str_005DFEBC},
        {original_data::str_005DFED0, parse_flag<original_data::str_005DF8E4, &WEAPON_TYPE::tile>, 0x4A1, original_data::str_005DFEE0, original_data::str_005DFF08, original_data::str_005DFF18},
        {original_data::str_005DFF2C, parse_flag<original_data::str_005DF8F4, &WEAPON_TYPE::building>, 0x4AB, original_data::str_005DFF40, original_data::str_005DFF68, original_data::str_005DFF7C},
        {original_data::str_005DFF90, parse_flag<original_data::str_005DF908, &WEAPON_TYPE::ground>, 0x4B5, original_data::str_005DFFA4, original_data::str_005DFFCC, original_data::str_005DFFE0},
        {original_data::str_005DFFF4, parse_flag<original_data::str_005DF930, &WEAPON_TYPE::ignore_line_if_visible>, 0x4BF, original_data::str_005E0008, original_data::str_005E0030, original_data::str_005E0044},
        {original_data::str_005E0058, set_animation, 0x4C9, original_data::str_005E0068, original_data::str_005E0090, original_data::str_005E00A0},
        {original_data::str_005E00B4, set_explosion<original_data::str_005DF954, &WEAPON_TYPE::smoke_explosion>, 0x4D3, original_data::str_005E00C8, original_data::str_005E00F0, original_data::str_005E0104},
        {original_data::str_005E0118, set_explosion<original_data::str_005DF96C, &WEAPON_TYPE::explosion>, 0x4DD, original_data::str_005E0128, original_data::str_005E0150, original_data::str_005E0160},
        {original_data::str_005E0174, Textfile_ParseWeaponSetOffense, 0x4E7, original_data::str_005E0180, original_data::str_005E01A8, original_data::str_005E01B4},
        {original_data::str_005E01C8, set_sound<false>, 0x4F1, original_data::str_005E01D8, original_data::str_005E0200, original_data::str_005E0210},
        {original_data::str_005E0224, set_sound<true>, 0x4FB, original_data::str_005E0230, original_data::str_005E0258, original_data::str_005E0264},
        {original_data::str_005E0278, copy_weapon, 0x505, original_data::str_005E0284, original_data::str_005E02AC, original_data::str_005E02B8},
        {original_data::str_005E02CC, Textfile_ParseSetBooster, 0x50F, original_data::str_005E02D8, original_data::str_005E0300, original_data::str_005E030C},
        {original_data::str_005E0320, set_explosion<original_data::str_005DF97C, &WEAPON_TYPE::launch_explosion>, 0x519, original_data::str_005E0334, original_data::str_005E035C, original_data::str_005E0370},
        {original_data::str_005E0384, Textfile_ParseWeaponPersistentDamage, 0x523, original_data::str_005E0398, original_data::str_005E03C0, original_data::str_005E03D4},
        {original_data::str_005E03E8, parse_flag<original_data::str_005DFAB4, &WEAPON_TYPE::field_9C>, 0x52D, original_data::str_005E03FC, original_data::str_005E0424, original_data::str_005E0438},
        {original_data::str_005E044C, Textfile_ParseWeaponSetSelfDestruct, 0x537, original_data::str_005E045C, original_data::str_005E0484, original_data::str_005E0494},
    };
    char token[64]{}, name[64]{};
    while (Textfile_NextToken(parser, token, sizeof(token)) && matches(token, original_data::str_005DFB30)) {
        if (!Textfile_GetArgumentBegin(parser) || !Textfile_GetString(parser, name, sizeof(name)) ||
            !Textfile_GetArgumentEnd(parser) || !Textfile_GetBlockBegin(parser)) return 0;
        auto* weapon = Weapon_FindType(name);
        if (weapon) {
            trace_level(4, 0x438, original_data::str_005DFB40, original_data::str_005DFB68, name);
            Weapon_InitType(weapon);
        } else {
            weapon = Weapon_NewType();
        }
        auto* weapon_name = weapon->name;
        std::memcpy(weapon_name, name, std::strlen(name) + 1);
        while (Textfile_NextToken(parser, token, sizeof(token)) && !matches(token, original_data::str_005DFB80)) {
            const auto command = std::find_if(std::begin(commands), std::end(commands),
                [&](const Command& entry) { return matches(token, entry.token); });
            if (command == std::end(commands)) {
                trace(0x53E, original_data::str_005E04A8, original_data::str_005E04D0, token, parser->line);
                Textfile_ErrorLocation(parser);
                return 0;
            }
            if (!command->parse(parser, 1, weapon)) {
                trace(command->line, command->file, command->format, command->command);
                Textfile_ErrorLocation(parser);
                return 0;
            }
        }
        const int kind = weapon->kind;
        if (kind == -1) {
            trace(0x548, original_data::str_005E04FC, original_data::str_005E0530, original_data::str_005E0524, weapon_name);
            return 0;
        }
        if (kind != 5 && weapon->travel_limit == -1.0f && weapon->ammo == -1 &&
            weapon->reload_time == -1 && weapon->field_58 == -1) {
            trace(0x559, original_data::str_005E055C, original_data::str_005E0594, original_data::str_005E0584, weapon_name);
        } else if (kind != 5 && weapon->field_64 == -1.0f && weapon->field_68 == -1.0f &&
                   weapon->field_6C == -1.0f && weapon->field_70 == -1) {
            trace(0x56B, original_data::str_005E05C0, original_data::str_005E05F4, original_data::str_005E05E8, weapon_name);
        } else if (kind == 5 && !weapon->self_destruct) {
            trace(0x572, original_data::str_005E0620, original_data::str_005E0658, original_data::str_005E0648, weapon_name);
        } else if (weapon->offense.category == -1) {
            trace(0x579, original_data::str_005E0684, original_data::str_005E06B8, original_data::str_005E06AC, weapon_name);
        } else continue;
        Textfile_ErrorLocation(parser);
        return 0;
    }
    return 1;
}

int Textfile_LoadWeaponFile(const char* filename, int packed) {
    auto* parser = Textfile_Open(filename, packed);
    if (!parser) return 0;
    const int result = Textfile_ReadWeaponFile(parser);
    Textfile_Close(parser);
    return result != 0;
}

int Textfile_GetRenderType(TextfileParser* parser, char* name, int capacity, int* render_type) {
    if (!Textfile_GetString(parser, name, capacity)) {
        Textfile_ExpectationError(parser, original_data::str_005E06E4, name);
        return 0;
    }
    const auto compare = &::_stricmp;
    constexpr const char* names[]{original_data::str_005E06F4, original_data::str_005E06FC, original_data::str_005E070C, original_data::str_005E071C, original_data::str_005E072C, original_data::str_005E073C};
    constexpr int types[]{0, 3, 4, 5, 6, 9};
    for (int i = 0; i < 6; ++i) {
        if (!compare(name, names[i])) {
            *render_type = types[i];
            return 1;
        }
    }
    Textfile_ExpectationError(parser, original_data::str_005E0744, name);
    return 0;
}

int Textfile_ParseExplPlayAnimation(TextfileParser* parser, int consumed, EXPLOSION_TYPE* explosion) {
    Arguments args{parser};
    char name[64]{};
    int delay{}, first{}, last{}, render{};
    if (!specific_token(parser, consumed, args.token, original_data::str_005E0760, original_data::str_005E0770, true) ||
        !Textfile_GetArgumentBegin(parser) || !args.integer(delay, original_data::str_005E0780) ||
        !args.integer(first, original_data::str_005E0784) || !args.integer(last, original_data::str_005E0788) || !args.string(name, original_data::str_005E078C) ||
        !Textfile_GetRenderType(parser, args.token, sizeof(args.token), &render) || !args.end()) return 0;
    auto* anim = Anim_FindType(name);
    if (!anim) {
        trace(0x613, original_data::str_005E0790, original_data::str_005E07B8, name);
        return 0;
    }
    if (!Expl_AddAnimationToType(explosion, delay, first, last, anim, render)) {
        trace(0x61A, original_data::str_005E07E4, original_data::str_005E080C, reinterpret_cast<const char*>(explosion));
        return 0;
    }
    return 1;
}

int Textfile_ParseDefineExplosionType(TextfileParser* parser, int consumed) {
    Arguments args{parser};
    char name[64]{};
    if (!specific_token(parser, consumed, args.token, original_data::str_005E0840, original_data::str_005E0854, true)) {
        Textfile_ErrorLocation(parser);
        return 0;
    }
    if (!Textfile_GetArgumentBegin(parser) || !args.string(name, original_data::str_005E0868) ||
        !args.end() || !Textfile_GetBlockBegin(parser)) return 0;
    auto* explosion = Expl_FindType(name);
    if (explosion) Expl_FreeType(explosion);
    else if (!(explosion = Expl_AddType(name))) {
        trace(0x654, original_data::str_005E086C, original_data::str_005E0894, name);
        return 0;
    }
    while (Textfile_NextToken(parser, args.token, sizeof(args.token))) {
        if (!matches(args.token, original_data::str_005E0930)) {
            if (matches(args.token, original_data::str_005E0940)) return 1;
            trace(0x66F, original_data::str_005E0944, original_data::str_005E0990, original_data::str_005E0980, original_data::str_005E096C, name, args.token);
            return 0;
        }
        if (!Textfile_ParseExplPlayAnimation(parser, 1, explosion)) return 0;
    }
    trace(0x65E, original_data::str_005E08C0, original_data::str_005E090C, original_data::str_005E08FC, original_data::str_005E08E8, name, args.token);
    return 0;
}

namespace {

int parse_frame(TextfileParser* parser, int consumed, ANIM* anim) {
    Arguments args{parser};
    int frame{}, duration{};
    if (!args.specific(consumed, original_data::str_005E09B4, original_data::str_005E09BC) || !args.integer(frame, original_data::str_005E09C4) ||
        !args.integer(duration, original_data::str_005E09C8) || !args.end()) return 0;
    if (Anim_AddFramesToType(anim, frame, frame, duration)) return 1;
    trace(0x6A0, original_data::str_005E09CC, original_data::str_005E09F4);
    return 0;
}

int parse_link(TextfileParser* parser, int consumed, ANIM* anim) {
    Arguments args{parser};
    char name[64]{};
    if (!args.specific(consumed, original_data::str_005E0A88, original_data::str_005E0A90) || !args.string(name, original_data::str_005E0A98) || !args.end()) return 0;
    auto* link = Anim_FindType(name);
    if (!link) {
        trace(0x707, original_data::str_005E0A9C, original_data::str_005E0AC4, name);
        return 0;
    }
    if (Anim_AddLinkToType(anim, link)) return 1;
    trace(0x70D, original_data::str_005E0AF0, original_data::str_005E0B18);
    return 0;
}

int parse_sprite(TextfileParser* parser, int consumed, ANIM* anim) {
    Arguments args{parser};
    char name[64]{};
    if (!args.specific(consumed, original_data::str_005E0B40, original_data::str_005E0B4C) || !args.string(name, original_data::str_005E0B58) || !args.end()) return 0;
    auto* sprite = reinterpret_cast<SPRITE*>(Textfile_SearchLoadSprite(name));
    if (Anim_AddSpriteToType(anim, sprite)) return 1;
    trace(0x73B, original_data::str_005E0B5C, original_data::str_005E0B84);
    return 0;
}

int read_explosions(TextfileParser* parser) {
    char token[64]{};
    while (Textfile_NextToken(parser, token, sizeof(token))) {
        if (matches(token, original_data::str_005E0D38)) {
            if (!Textfile_ParseDefineAnimationType(parser, 1)) return 0;
        } else if (matches(token, original_data::str_005E0D4C)) {
            if (!Textfile_ParseDefineExplosionType(parser, 1)) return 0;
        } else {
            trace(0x7C6, original_data::str_005E0D60, original_data::str_005E0DB0, original_data::str_005E0D9C, original_data::str_005E0D88, token);
            return 0;
        }
    }
    return 1;
}

} // namespace

int Textfile_ParseAnimationTypeFrame(TextfileParser* parser, int consumed, ANIM* anim) {
    return parse_frame(parser, consumed, anim);
}

int Textfile_ParseAnimationTypeFrames(TextfileParser* parser, int consumed, ANIM* anim) {
    Arguments args{parser};
    int first{}, last{}, duration{};
    if (!args.specific(consumed, original_data::str_005E0A1C, original_data::str_005E0A24) || !args.integer(first, original_data::str_005E0A2C) ||
        !args.integer(last, original_data::str_005E0A30) || !args.integer(duration, original_data::str_005E0A34) || !args.end()) return 0;
    if (Anim_AddFramesToType(anim, first, last, duration)) return 1;
    trace(0x6D9, original_data::str_005E0A38, original_data::str_005E0A60);
    return 0;
}

int Textfile_ParseAnimationTypeLink(TextfileParser* parser, int consumed, ANIM* anim) {
    return parse_link(parser, consumed, anim);
}

int Textfile_ParseSetAnimationTypeSprite(TextfileParser* parser, int consumed, ANIM* anim) {
    return parse_sprite(parser, consumed, anim);
}

int Textfile_ParseDefineAnimationType(TextfileParser* parser, int consumed) {
    Arguments args{parser};
    char name[64]{};
    if (!specific_token(parser, consumed, args.token, original_data::str_005E0BAC, original_data::str_005E0BC0, true) ||
        !Textfile_GetArgumentBegin(parser) || !args.string(name, original_data::str_005E0BD4) ||
        !args.end() || !Textfile_GetBlockBegin(parser)) return 0;
    auto* anim = Anim_FindType(name);
    if (anim) Anim_FreeType(anim);
    else if (!(anim = Anim_AddType(name))) {
        trace(0x774, original_data::str_005E0BD8, original_data::str_005E0C00, name);
        return 0;
    }
    if (!parse_sprite(parser, 0, anim)) return 0;
    while (Textfile_NextToken(parser, args.token, sizeof(args.token))) {
        if (matches(args.token, original_data::str_005E0CA4)) {
            if (!parse_frame(parser, 1, anim)) return 0;
        } else if (matches(args.token, original_data::str_005E0CAC)) {
            if (Textfile_ParseAnimationTypeFrames(parser, 1, anim)) continue;
            break;
        } else if (matches(args.token, original_data::str_005E0CB4)) {
            return parse_link(parser, 1, anim) && Textfile_GetBlockEnd(parser);
        } else if (matches(args.token, original_data::str_005E0CBC)) return 1;
        else {
            trace(0x7A0, original_data::str_005E0CC0, original_data::str_005E0D0C, original_data::str_005E0D04, original_data::str_005E0CFC, original_data::str_005E0CE8, name, args.token);
            return 0;
        }
    }
    trace(0x782, original_data::str_005E0C2C, original_data::str_005E0C78, original_data::str_005E0C70, original_data::str_005E0C68, original_data::str_005E0C54, name, args.token);
    return 0;
}

int Textfile_ReadExplosionFile(TextfileParser* parser) {
    return read_explosions(parser);
}

int Textfile_LoadAnimationFile(const char* filename, int packed) {
    auto* parser = Textfile_Open(filename, packed);
    if (!parser) return 0;
    read_explosions(parser);
    Textfile_Close(parser);
    return 1;
}

} // namespace dk
