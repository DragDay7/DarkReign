#include "sim/damage.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cctype>
#include "core/debug.h"
#include "core/error.h"
#include "core/random.h"
#include "core/tlog.h"


#include <bit>
#include <cstring>

namespace dk {

struct DamageModifier {
    std::uint16_t scale;
    std::uint8_t variation, immunity;
};

struct DefenseClass {
    char name[64];
    DamageModifier* modifiers;
    std::uint16_t scale, variation, immunity;
};

namespace {

constexpr int category_count = damage_category_count;
auto& defenses() noexcept { return damage_classes.defenses; }
auto& offense_count() noexcept { return damage_classes.offense_count; }
auto& offenses() noexcept { return damage_classes.offenses; }
auto& defense_count() noexcept { return damage_classes.defense_count; }
inline const char*& damage_error_file() noexcept { return ::dk::g_error_file; }
inline int& damage_error_line() noexcept { return ::dk::g_error_line; }
inline const char*& damage_log_file() noexcept { return ::dk::g_trace_file; }
inline int& damage_log_line() noexcept { return ::dk::g_trace_line; }

void assert_native(bool condition, int line, const char* file, const char* expr) {
    if (!condition) ::dk::Debug_Assert(
        line, file, expr);
}
void allocation_error(int line, const char* file, const char* message) {
    damage_error_file() = file;
    damage_error_line() = line;
    ::dk::_error(3, message);
}
void truncate_name(char* name) {
    if (std::strlen(name) > 63) name[63] = '\0';
}
int find_defense(const char* name) {
    const auto compare = &::_stricmp;
    for (int i = 0; i < defense_count(); ++i) {
        if (compare(name, defenses()[i]->name) == 0) return i;
    }
    return -1;
}
int mul(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) * std::uint32_t(b)); }
int sub(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) - std::uint32_t(b)); }
int random_sync(int limit) { return ::dk::Random_Sync(limit); }

} // namespace

void Damage_Init() {
    defense_count() = offense_count() = 0;
    for (auto& offense : offenses()) offense = -1;
}

int Damage_AddOffensiveClass(int category) {
    assert_native(category >= 0 && category < category_count, 0x4A, original_data::str_005DBC1C, original_data::str_005DBBF0);
    if (offenses()[category] != -1) return -1;
    const int offense = offense_count();
    offenses()[category] = offense;
    ++offense_count();
    return offense;
}

int Damage_AddDefensiveClass(char* name, int scale, int variation, int immunity) {
    truncate_name(name);
    const int existing = find_defense(name);
    if (existing != -1) return existing;
    defenses()[defense_count()] = static_cast<DefenseClass*>(dk_malloc(sizeof(DefenseClass)));
    if (!defenses()[defense_count()]) allocation_error(0x74, original_data::str_005DBC40, original_data::str_005DBC64);
    auto* entry = defenses()[defense_count()];
    std::memcpy(entry->name, name, std::strlen(name) + 1);
    entry->scale = static_cast<std::uint16_t>(scale);
    entry->variation = static_cast<std::uint16_t>(variation);
    entry->immunity = static_cast<std::uint16_t>(immunity);
    entry->modifiers = nullptr;
    return defense_count()++;
}

int Damage_GetOffensiveClass(int category) {
    assert_native(category >= 0 && category < category_count, 0x88, original_data::str_005DBCA0, original_data::str_005DBC74);
    return offenses()[category];
}

void Damage_AddDefenseToOffenseCat(int defense, int category, int scale, int variation, int immunity) {
    assert_native(defense >= 0 && defense <= defense_count(), 0xA4, original_data::str_005DBCF0, original_data::str_005DBCC4);
    assert_native(category >= 0 && category <= category_count, 0xA5, original_data::str_005DBD34, original_data::str_005DBD14);
    // The native inclusive check permits 260; its dword is defense_count.
    const int offense = category == category_count ? defense_count() : offenses()[category];
    if (offense == -1) return;
    auto* entry = defenses()[defense];
    if (!entry->modifiers) {
        entry->modifiers = static_cast<DamageModifier*>(dk_malloc(category_count * sizeof(DamageModifier)));
        if (!entry->modifiers) allocation_error(0xAC, original_data::str_005DBD58, original_data::str_005DBD7C);
        for (int i = 0; i < category_count; ++i) {
            entry->modifiers[i] = {entry->scale, static_cast<std::uint8_t>(entry->variation),
                                   static_cast<std::uint8_t>(entry->immunity)};
        }
    }
    entry->modifiers[offense] = {static_cast<std::uint16_t>(scale), static_cast<std::uint8_t>(variation),
                                 static_cast<std::uint8_t>(immunity)};
}

void Damage_AddDefenseToOffense(int defense, int category, int scale, int variation, int immunity) {
    const auto start = static_cast<std::uint32_t>(category) * 10U;
    for (unsigned i = 0; i < 10; ++i) {
        Damage_AddDefenseToOffenseCat(defense, std::bit_cast<int>(start + i), scale, variation, immunity);
    }
}

void Damage_Close() {
    for (int i = 0; i < defense_count(); ++i) {
        auto*& entry = defenses()[i];
        if (entry->modifiers) {
            dk_free(reinterpret_cast<void**>(&entry->modifiers));
            entry->modifiers = nullptr;
        }
        dk_free(reinterpret_cast<void**>(&entry));
    }
    offense_count() = defense_count() = 0;
}

int Damage_ComputeDamage(int offense, int defense, int base, int scale, int radius, int distance,
                                    int* immune) {
    assert_native(offense < offense_count(), 0xFA, original_data::str_005DBDA4, original_data::str_005DBD84);
    assert_native(defense < defense_count(), 0xFB, original_data::str_005DBDE4, original_data::str_005DBDC8);
    if (distance > radius) {
        *immune = 0;
        return 0;
    }
    const auto* entry = defenses()[defense];
    if (!entry->modifiers) {
        damage_log_file() = original_data::str_005DBE08;
        damage_log_line() = 0x109;
        ::dk::tlog(
            1, original_data::str_005DBE2C, defense, entry->name);
        return base;
    }
    const auto* modifier = &entry->modifiers[offense];
    *immune = modifier->immunity != 0 && static_cast<unsigned>(random_sync(100)) < modifier->immunity;
    if (*immune) return base;
    const int variation = modifier->variation;
    const int delta = variation ? sub(random_sync(variation * 2), variation) : 0;
    int falloff;
    if (radius == 0) {
        falloff = distance == 0 ? 100 : 0;
    } else {
        if (distance >= radius) return 0;
        const int squared = mul(radius, radius);
        falloff = mul(sub(squared, mul(distance, distance)), 100) / squared;
    }
    return mul(mul(mul(modifier->scale + delta, scale), falloff) / 100 / 100, base) / 100;
}

int Damage_StringToOffense(const char* name) {
    if (std::strlen(name) != 2) return -1;
    const auto upper = static_cast<int(*)(int)>(static_cast<int(*)(int)>(&std::toupper));
    const auto first = static_cast<std::uint8_t>(name[0]);
    if (upper(first) < 'A' || upper(first) > 'Z') return -1;
    const auto second = static_cast<std::uint8_t>(name[1]);
    if (second < '0' || second > '9') return -1;
    const int letter = upper(first);
    return (letter - 'A') * 10 + upper(second) - '0';
}

int Damage_StringToDefense(char* name) {
    truncate_name(name);
    return find_defense(name);
}

} // namespace dk
