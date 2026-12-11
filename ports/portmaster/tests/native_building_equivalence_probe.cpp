#include "sim/build.h"
#include "sim/mp_teams.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;

void require(bool condition, const char* detail) {
    if (!condition) throw std::runtime_error(detail);
}

BUILDING_TYPE* add_type(const char* symbol, unsigned placement) {
    auto* type = Build_NewType();
    require(type != nullptr, "cannot allocate building definition");
    std::strcpy(type->symbol, symbol);
    type->placement = placement;
    return type;
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    portmaster::EnginePlatform engine(argv[1]);
    Build_Init();
    MP_Teams_Init();
    struct Cleanup {
        ~Cleanup() { MP_Teams_Delete(); Build_Close(); }
    } cleanup;
    engine.bind(0x00455620U, &MP_Teams_Add_Equivalent_Buildings);
    engine.bind(0x004556C0U, &MP_Teams_Convert_Equivalents_To_Buildingtypeptrs);
    const auto add = engine.find_function<void (*)(const BUILDING_TYPE*, const char (*)[64], int)>(0x00455620U);
    const auto convert = engine.find_function<void (*)()>(0x004556C0U);
    require(add && convert, "lookup of typed building hooks failed");

    // Stock BUILD.TXT declares fu2 -> iu2 before iu2 exists; iu2 uses SetSide(1).
    const char imperial[][64]{"iu2"};
    auto* fu2 = add_type("fu2", 0);
    const int fu2_index = fu2->index;
    add(fu2, imperial, 1);
    require(MP_Teams_Get_Equivalent_Building_Type(fu2_index, 1) == -1, "unresolved row is visible");
    bool unresolved = false;
    try { convert(); }
    catch (const std::runtime_error& error) {
        unresolved = std::string_view(error.what()) == "Unknown equivalent building: iu2";
    }
    require(unresolved, "missing forward reference was not reported");

    auto* iu2 = add_type("iu2", 0x100U | 0xC0U);
    auto* source = add_type("overlay_source", 0);
    add(source, imperial, 1);
    auto* replacement = Build_FindType("overlay_source");
    require(replacement == source, "building redefinition did not keep its index");
    Build_FreeType(replacement);
    Build_InitType(replacement);
    std::strcpy(replacement->symbol, "overlay_source");
    add(replacement, nullptr, 0);
    convert();
    convert();
    require(MP_Teams_Get_Equivalent_Building_Type(fu2_index, 1) == iu2->equivalence_index &&
            MP_Teams_Get_Equivalent_Building_Type(fu2_index, 4) == -1 &&
            MP_Teams_Get_Equivalent_Building_Type(fu2_index, 6) == -1 &&
            MP_Teams_Get_Equivalent_Building_Type(200, 1) == -1 &&
            MP_Teams_Get_Equivalent_Building_Type(source->index, 1) == -1,
            "side decode, invalid lookup or zero-name overlay differed");

    MP_Teams_ResetBuildingEquivalences();
    const char bad[][64]{"not_defined"};
    add(fu2, bad, 1);
    add(fu2, imperial, 1);
    const auto saved_index = fu2->equivalence_index;
    fu2->equivalence_index = 200;
    bool invalid = false;
    try { add(fu2, nullptr, 0); }
    catch (const std::out_of_range&) { invalid = true; }
    fu2->equivalence_index = saved_index;
    convert();
    require(invalid && MP_Teams_Get_Equivalent_Building_Type(fu2_index, 1) == iu2->equivalence_index,
            "same-index overlay or checked row failed");
    MP_Teams_Delete();
    require(MP_Teams_Get_Equivalent_Building_Type(fu2_index, 1) == -1, "teardown retained building rows");
    std::puts("PASS building equivalences: fu2 -> iu2 at faction 1, deferred conversion and same-index overlays");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
