#include "sim/damage.h"
#include "sim/damage_records.h"
#include "io/tfparse.h"
#include "io/tfweapon.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::damage_records;
using namespace dk::portmaster;

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

int defense_index(const char* name) {
    char buffer[64]{};
    std::strcpy(buffer, name);
    return Damage_StringToDefense(buffer);
}

int offense_index(const char* name) { return Damage_GetOffensiveClass(Damage_StringToOffense(name)); }

const Defense& defense(LegacyAddressSpace& memory, int index) {
    require(index >= 0 && index < defense_capacity, "invalid fixture defense index");
    const auto ref = load_word(memory.resolve(defense_slots_va + 4 * index, 4));
    require(ref != 0, "missing defense reference");
    return *memory.get(LegacyRef<Defense>{ref});
}

void modifier(const Defense& entry, int offense, unsigned scale, unsigned variation, unsigned immunity) {
    require(offense >= 0 && entry.modifiers, "missing offense or modifier table");
    const auto& value = entry.modifiers[offense];
    require(value.scale == scale && value.variation == variation && value.immunity == immunity,
            "wrong packed damage modifier values");
}

bool retired(LegacyAddressSpace& memory, LegacyWord reference) {
    try { memory.resolve(reference, 1); }
    catch (const std::out_of_range&) { return true; }
    return false;
}

bool read_fixture_rules(const char* rules) {
    const auto size = std::strlen(rules);
    void* buffer = dk_malloc(static_cast<std::uint32_t>(size));
    require(buffer != nullptr, "could not allocate fixture input");
    struct Cleanup { void*& slot; ~Cleanup() { dk_free(&slot); } } cleanup{buffer};
    auto* text = static_cast<char*>(std::memcpy(buffer, rules, size));
    TextfileParser parser{};
    parser.size = static_cast<std::uint32_t>(size);
    parser.buffer = buffer;
    parser.cursor = text;
    parser.last = text + size - 1;
    parser.line = 1;
    return Textfile_ReadDamageFile(&parser) != 0;
}

void check(LegacyAddressSpace& memory, bool expansion) {
    Damage_Init();
    const char* path = expansion ? "$GAME/DEFTXTEX/DAMAGE.TXT" : "$GAME/DEFTXT/damage.txt";
    require(Textfile_LoadDamageFile(path, 0), "could not load stock damage file");
    require(load_word(memory.resolve(offense_count_va, 4)) == (expansion ? 29U : 27U) &&
            load_word(memory.resolve(defense_count_va, 4)) == (expansion ? 12U : 11U),
            "wrong stock counts");
    require(offense_index("a1") == 0 && offense_index("B1") == 1 &&
            offense_index("E6") == (expansion ? 9 : -1) && offense_index("F1") == (expansion ? 11 : 9) &&
            offense_index("Z0") == (expansion ? 28 : 26) &&
            defense_index("Creature") == (expansion ? 2 : -1),
            "offense/defense registration order differs from stock");
    const int tough_index = defense_index("toughhuman");
    require(tough_index == 0, "case-insensitive stock defense lookup");
    const auto& tough = defense(memory, tough_index);
    require(tough.scale == 100 && tough.variation == 10 && tough.immunity == 0, "wrong defense defaults");
    modifier(tough, offense_index("A1"), 50, 10, 0);
    modifier(tough, offense_index("F1"), 100, 30, 0);
    modifier(tough, offense_index("G2"), 80, 10, 3);
    modifier(tough, offense_index("V1"), 100, 10, 0);
    const auto& building = defense(memory, defense_index("BuildingArmour"));
    modifier(building, offense_index("G2"), 40, 10, 3);
    const int super = defense_index("SuperArmour");
    modifier(defense(memory, super), offense_index("R2"), 100, 0, 0);
    int immune = -1;
    require(Damage_ComputeDamage(offense_index("R2"), super, 200, 100, 10, 5, &immune) == 150 &&
            !immune, "wrong stock damage result");

    // Exercise the real parser in memory; never modify either staged input.
    constexpr char malformed[] = "DeclareOffenses()\n{\nA2\n}\nDefineVulnerability(New 1 2 3)\n{\nF1 4 5 6\n";
    require(!read_fixture_rules(malformed) && offense_index("A2") == -1 && defense_index("New") == -1,
            "truncated input published changes");
    require(read_fixture_rules("DeclareOffenses(){ F1 }\nDefineVulnerability(toughhuman 1 2 3){ F 29 8 9 F1 21 4 5 }\n") &&
            tough.scale == 100 && tough.variation == 10 && tough.immunity == 0 &&
            load_word(memory.resolve(offense_count_va, 4)) == (expansion ? 29U : 27U),
            "overlay changed initial defaults or registered an existing offense twice");
    modifier(tough, offense_index("F1"), 21, 4, 5);

    std::array<LegacyWord, defense_capacity * 2> refs{};
    const auto count = load_word(memory.resolve(defense_count_va, 4));
    for (unsigned i = 0; i < count; ++i) {
        refs[2 * i] = load_word(memory.resolve(defense_slots_va + 4 * i, 4));
        refs[2 * i + 1] = load_word(&defense(memory, i).modifiers);
    }
    require(!Textfile_LoadDamageFile("$GAME/DEFTXT/no-such-damage-rule.txt", 0), "missing file reported success");
    Damage_Close();
    for (auto ref : refs)
        if (ref) require(retired(memory, ref), "damage allocation survived close");
    require(!load_word(memory.resolve(defense_count_va, 4)) && !load_word(memory.resolve(offense_count_va, 4)) &&
            offense_index("A1") == -1, "damage counters or offense survived close");
    std::printf("%s: %u defenses, %u offenses; modifiers checked and allocations retired\n",
                expansion ? "Expansion" : "Original", count, expansion ? 29U : 27U);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc < 2 || argc > 3) return 2;
    EnginePlatform platform(argv[1]);
    check(platform.memory(), false);
    check(platform.memory(), true);
    if (argc == 3) {
        Damage_Init();
        require(Textfile_LoadDamageFile("$GAME/DEFTXTEX/DAMAGE.TXT", 0) && Textfile_LoadDamageFile(argv[2], 0),
                "supplied real damage patch did not load");
        Damage_Close();
        std::printf("Loaded supplied damage patch: %s\n", argv[2]);
    }
    std::puts("PASS native stock DAMAGE rule tables");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
