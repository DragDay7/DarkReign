#include "sim/weapon.h"

#include "render/anim_records.h"
#include "render/explosion_records.h"

#include <cstdio>
#include <cstring>
#include <memory>

namespace {

using namespace dk;

void require(bool condition, const char* detail) {
    if (!condition) throw std::runtime_error(detail);
}

template<class T>
struct ArenaRecord {
    void* allocation = dk_malloc(sizeof(T));
    ArenaRecord() { require(allocation != nullptr, "arena fixture allocation"); std::construct_at(get()); }
    ~ArenaRecord() { dk_free(&allocation); }
    T* get() const { return static_cast<T*>(allocation); }
};

void check_defaults(const WEAPON_TYPE& type) {
    require(std::strcmp(type.name, "DEFAULT WEAPON") == 0 && type.kind == -1 && type.max_range == -1 &&
            type.min_range == 0 && type.field_50 == -1 && type.field_54 == -1 && type.field_58 == -1 &&
            type.field_70 == -1 && type.travel_limit == -1.0F && type.field_64 == -1.0F &&
            type.field_68 == -1.0F && type.field_6C == -1.0F && type.smoke_interval == -1,
            "pinned weapon identity and movement defaults");
    require(type.offense.category == -1 && type.offense.base == 50 && type.offense.radius == 5 &&
            type.persistent_offense.category == -1 && type.persistent_offense.base == 50 &&
            type.persistent_offense.radius == 5 && type.persistence_delay == 1 && !type.persistent &&
            type.health_low == 0 && type.scale_low == 100 && type.health_high == 100 && type.scale_high == 100,
            "pinned offense and scaling defaults");
    const auto cleared = [](const SOUND_EFFECT& sound) {
        return sound.id == -1 && sound.volume == -1 && sound.loops == -1 && !sound.asset;
    };
    require(!type.animation && !type.smoke_explosion && !type.explosion && !type.fire_explosion &&
            !type.booster_speed && !type.booster_factor && !type.booster_duration &&
            cleared(type.launch_sound) && cleared(type.impact_sound), "cleared definition links and sounds");
}

void require_retired(portmaster::LegacyAddressSpace& memory, portmaster::LegacyWord word) {
    try {
        memory.resolve(word, sizeof(WEAPON_TYPE));
    } catch (const std::out_of_range&) {
        return;
    }
    throw std::runtime_error("weapon definition survived close");
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-weapon-definition-probe <gamedata>\n", stderr);
        return 2;
    }
    portmaster::EnginePlatform platform(argv[1]);
    auto& memory = platform.memory();
    Weapon_Close();
    require(!Weapon_DefaultType() && !Weapon_FindType("DEFAULT WEAPON"), "empty registry");
    Weapon_Init();
    auto* initial = Weapon_DefaultType();
    require(initial && Weapon_FindType("DEFAULT WEAPON") == initial && !Weapon_FindType("default weapon"),
            "first slot holds the case-sensitive stock default");
    check_defaults(*initial);
    const auto initial_word = memory.encode(initial);
    require(portmaster::load_word(memory.resolve(0x0061B5D0U, 4)) == initial_word, "four-byte registry slot");

    auto* added = Weapon_NewType();
    check_defaults(*added);
    std::strcpy(added->name, "fixture-weapon");
    ArenaRecord<ANIM> animation;
    ArenaRecord<EXPLOSION_TYPE> explosion;
    added->animation = animation.get();
    added->explosion = explosion.get();
    added->smoke_explosion = explosion.get();
    added->fire_explosion = explosion.get();
    added->booster_speed = -17;
    const auto added_word = memory.encode(added);
    auto* data = memory.resolve(added_word, sizeof(WEAPON_TYPE));
    const auto explosion_word = memory.encode(explosion.get());
    require(Weapon_FindType("fixture-weapon") == added &&
            portmaster::load_word(data + 0x7C) == memory.encode(animation.get()) &&
            portmaster::load_word(data + 0x84) == explosion_word &&
            portmaster::load_word(data + 0x88) == explosion_word &&
            portmaster::load_word(data + 0x8C) == explosion_word &&
            portmaster::load_word(data + 0xC0) == static_cast<std::uint32_t>(-17), "checked references and booster word");
    Weapon_InitType(added);
    check_defaults(*added);
    require(!Weapon_FindType("fixture-weapon") && Weapon_FindType("DEFAULT WEAPON") == initial,
            "reset updates the existing slot and preserves first-match lookup");
    added->animation = animation.get();
    added->fire_explosion = explosion.get();

    for (int i = 2; i < 128; ++i) Weapon_NewType();
    bool full = false;
    try { Weapon_NewType(); }
    catch (const std::length_error&) { full = true; }
    require(full && Weapon_DefaultType() == initial, "the default counts toward the 128-entry limit");
    Weapon_Close();
    Weapon_Close();
    require(!Weapon_DefaultType() && !Weapon_FindType("DEFAULT WEAPON") &&
            !portmaster::load_word(memory.resolve(0x0061B5D0U, 4)) &&
            !portmaster::load_word(memory.resolve(0x0061B7CCU, 4)), "close clears every registered slot");
    require_retired(memory, initial_word);
    require_retired(memory, added_word);
    require(memory.encode(animation.get()) && memory.encode(explosion.get()), "close does not own referenced types");
    Weapon_Init();
    require(Weapon_DefaultType() && memory.encode(Weapon_DefaultType()) != initial_word, "reopen allocates a fresh default");
    Weapon_Close();
    std::puts("PASS native weapon definition registry: stock defaults, checked references, capacity and cleanup");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native weapon definition: %s\n", error.what());
    return 1;
}
