#include "io/parse_it.h"
#include "io/iparse_records.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void seed_path(EnginePlatform& engine, LegacyWord slot, const char* path) {
    std::memcpy(engine.memory().resolve(slot, std::strlen(path) + 1), path, std::strlen(path) + 1);
}

void probe(EnginePlatform& engine, const char* directory, const char* filename, int period, int budget,
           double relaxation, const char* transport) {
    constexpr LegacyWord scenario_root = 0x0074E81CU, aip_root = 0x0074DFF4U;
    seed_path(engine, scenario_root, directory);
    seed_path(engine, aip_root, "$GAME\\aip");
    const std::unique_ptr<IParseDomain, decltype(&IParse_Trash_Domain)>
        domain(IParse_New_Domain(), IParse_Trash_Domain);
    auto* d = domain.get();
    const auto* path = IParse_Append_Path(d, directory);
    require(path && d->paths.count == 1 && d->paths.head.get() == path, "legacy path cell");
    require(IParse_Parse_File("not-a-stock-file.aip", d) == 10 && !d->variables, "missing-file behavior");
    require(IParse_Parse_File(filename, d) == 0 && d->word08 == 5, "parse stock file and five included schemas");
    int error = 0;
    char buffer[80]{};
    require(IParse_Get_Runtime_Int(d, "recompute_strategy_period", &error) == period && !error, "integer scalar");
    require(std::abs(IParse_Get_Runtime_Float(d, "relaxation_coefficient", &error) - relaxation) < 0.000001 &&
            !error, "floating scalar");
    const auto ratio = IParse_Get_Runtime_Double(d, "min_matching_force_ratio", &error);
    require(!error && ratio > 0, "double scalar");
    require(IParse_Get_Runtime_Double(d, "relaxation_coefficient", &error) == -1.0 && error == -1,
            "double getter must not accept float");
    require(IParse_Get_Runtime_Int(d, "UNLIMITED", &error) == -1 && !error, "included negative define");
    const int rows = IParse_Get_Struct_Array_Element_Count(d, "unit_construction_program", &error);
    require(rows == (budget >= 0 ? 3 : 1) && !error, "UCP row count");
    require(IParse_Get_Runtime_String_Field(d, "unit_construction_program[0].account_name", &error, buffer) &&
            !error && std::string_view(buffer) == "Slush_fund", "UCP string field");
    require(IParse_Get_Runtime_Int_Field(d, "unit_construction_program[0].budget", &error) == -1 && !error,
            "UCP integer field using included define");
    if (budget >= 0)
        require(IParse_Get_Runtime_Int_Field(d, "unit_construction_program[1].budget", &error) == budget &&
                !error, "second UCP row stride");
    auto* name = static_cast<char*>(IParse_Get_Runtime_Struct_Field(d, "unit_construction_program[0].account_name"));
    auto* value = static_cast<char*>(IParse_Get_Runtime_Struct_Field(d, "unit_construction_program[0].budget"));
    require(name && value == name + 80, "legacy inline strings and packed fields");
    require(IParse_Get_Runtime_Int_Field(d, "Slush_fund[0].priority", &error) == 19 && !error,
            "stock account row");
    require(IParse_Get_Runtime_Int_Field(d, "Slush_fund[0].build_type", &error) == 0 && !error,
            "account type from include");
    require(!IParse_Get_Runtime_Struct_Field(d, "unit_construction_program[20].budget") &&
            !IParse_Get_Runtime_Struct_Field(d, "unit_construction_program[-1].budget"), "reject unpopulated row");

    const int matches = IParse_Get_Struct_Array_Element_Count(d, "My_Matchings", &error);
    require(!error && matches == (budget == 40 ? 2 : budget == 20 ? 0 : 3), "matching counts include empty data");
    if (matches)
        require(std::abs(IParse_Get_Runtime_Float_Field(d, "My_Matchings[0].multiplier", &error) -
                    (budget == 40 ? 1.1 : 1.0)) < 0.000001 && !error, "matching multiplier");
    if (budget == -1)
        require(IParse_Get_Runtime_Int_Field(d, "My_Building_Matchings[11].build_pos", &error) == 2 && !error,
                "building matching position");
    auto* result = IParse_Get_Runtime_String(d, "transport", &error, buffer);
    if (transport) {
        require(result && !error && std::string_view(result) == transport, "transport string define");
    } else {
        require(!result && error == -1, "optional transport define");
    }

    auto* variables = d->variables.get();
    const auto old_count = d->word00;
    const auto* structures = d->structures.get();
    bool rejected = false;
    try { (void)IParse_Parse_File("iparse_unsupported.aip", d); }
    catch (const std::runtime_error& failure) {
        rejected = std::string_view(failure.what()).find("unsupported declaration '#if'") != std::string_view::npos;
    }
    require(rejected && d->variables.get() == variables && d->structures.get() == structures &&
            d->word00 == old_count && d->word08 == 5, "unsupported grammar must roll back published declarations");
    seed_path(engine, aip_root, "");
    rejected = false;
    try { (void)IParse_Parse_File(filename, d); }
    catch (const std::runtime_error& failure) {
        rejected = std::string_view(failure.what()).find("missing include 'aipdef.h'") != std::string_view::npos;
    }
    require(rejected && d->variables.get() == variables && d->structures.get() == structures &&
            d->word00 == old_count && d->word08 == 5, "missing include must not alter existing domain");
    std::printf("PASS stock IParse %s, five schemas and %d UCP rows\n", filename, rows);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform engine(argv[1]);
    probe(engine, "$GAME\\scenario\\FIXED\\M01F", "m01f.aip", 20, 40, .1, nullptr);
    probe(engine, "$GAME\\scenario\\FIXED\\FGX1", "fgx1shfu.aip", 40, 20, 1.0, "SHGroundTransporter");
    probe(engine, "$GAME\\scenario\\FIXED\\FGX1", "gbehave.aip", 40, -1, 1.0, "FGGroundTransporter");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native IParse AIP: %s\n", error.what());
    return 1;
}
