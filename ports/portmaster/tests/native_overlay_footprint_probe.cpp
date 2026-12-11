#include "render/effects.h"
#include "core/line.h"
#include "world/map.h"
#include "render/ovl.h"
#include "io/tfovl.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>

namespace dk { struct UNIT; }

namespace {
using namespace dk;
struct ProbeOccupancy {
    UNIT* occupant{};
    unsigned calls{};
} occupancy;
unsigned reconciliations{};
void probe_reconcile_building_fog() { ++reconciliations; }

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

UNIT* probe_ground_unit(int level, int x, int y) {
    require(level == 1 && x > 0 && y > 0 && x < map_width() && y < map_height(),
            "Footprint queried the wrong map layer or an outside tile");
    ++occupancy.calls;
    return x == 11 && y == 10 ? occupancy.occupant : nullptr;
}

bool all_are(const auto& values, std::uint8_t code) {
    return std::ranges::all_of(values, [code](auto actual) { return actual == code; });
}

void check_edition(bool expansion, const char* map, const char* overlay) {
    Effects_Init();
    struct Close { ~Close() { Line_Closedown(); Effects_Shutdown(); } } close;
    Map_LoadTerrainLayer(map);
    require(Textfile_LoadOvlEffects(overlay, 0), "Stock OVLEFF load");
    constexpr auto* solid = "NOCBS1L0.SPR";
    int left = 0, top = 0;
    Ovl_GetEffectsPosAt(solid, 12, 12, &left, &top);
    require(left == 10 && top == 10, "4x4 centered footprint origin");
    const auto* transparent = expansion ? "n0hal1l0.spr" : "eowcocr0.spr";
    Ovl_GetEffectsPosAt(transparent, 12, 12, &left, &top);
    require(left == (expansion ? 10 : 11) && top == left, "Odd-sized centered footprint origin");

    std::array<std::uint8_t, 16> status{};
    occupancy.calls = 0;
    require(Ovl_CanBuildHere(solid, 10, 10, status.data(), 0) && all_are(status, 1) && occupancy.calls == 16,
            "Stock in-bounds footprint should be available");
    auto& blocked = Line_GetElement(10, 10, __FILE__, __LINE__)->height_word;
    const auto previous_height = blocked;
    blocked = static_cast<std::uint16_t>(blocked & ~0x3E0U);
    auto& memory = portmaster::EnginePlatform::current().memory();
    const auto unit = memory.allocate(8);
    // Test-only opaque actor token; the production caller must bind real
    // Units_UnitAtMapLevel. The footprint only consumes the existence result.
    occupancy.occupant = reinterpret_cast<UNIT*>(memory.resolve(unit.value, 8));
    occupancy.calls = 0;
    require(!Ovl_CanBuildHere(solid, 10, 10, status.data(), 0) &&
            status[0] == 8 && status[1] == 6 &&
            std::ranges::all_of(status.begin() + 2, status.end(), [](auto code) { return code == 1; }) &&
            occupancy.calls == 15, "Collision statuses must distinguish effects from ground occupancy");
    occupancy.calls = 0;
    require(!Ovl_CanBuildHere(solid, 10, 10, nullptr, 0) && occupancy.calls == 0,
            "Boolean scan did not short-circuit on first blocking effect");
    require(!Ovl_CanBuildHere(solid, 10, 10, status.data(), 1) && status[0] == 1 && status[1] == 6,
            "Ignore-effects flag bypassed unit occupancy or failed to skip effects");
    occupancy.occupant = nullptr;
    memory.release(unit);
    blocked = previous_height;

    occupancy.calls = 0;
    require(!Ovl_CanBuildHere(solid, map_width() - 2, 10, status.data(), 0) &&
            status[0] == 1 && status[1] == 1 &&
            std::ranges::all_of(status.begin() + 2, status.end(), [](auto code) { return code == 2; }) &&
            occupancy.calls == 2, "Outside status did not remain sticky across scanlines");
    std::array<std::uint8_t, 25> across_zero;
    across_zero.fill(0xFF);
    require(!Ovl_CanBuildHere(transparent, 0, 10, across_zero.data(), 0), "Outside transparent cell did not latch");
    if (expansion) {
        require(across_zero[0] == 0 && across_zero[4] == 0 && across_zero[5] == 2 && across_zero[23] == 2 &&
                across_zero[24] == 0, "Outside status overwrote transparent cells");
    } else {
        require(std::ranges::all_of(across_zero.begin(), across_zero.begin() + 9, [](auto code) { return code == 0; }) &&
                across_zero[9] == 0xFF, "Transparent footprint or write extent changed");
    }
    bool rejected = false;
    try { Ovl_CanBuildHere("missing-probe.spr", 10, 10, nullptr, 0); }
    catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "Missing overlay footprint did not report a failure");
    if (!expansion) {
        rejected = false;
        try { Ovl_GetEffects(solid, 10, 10); }
        catch (const std::logic_error&) { rejected = true; }
        require(rejected && blocked == previous_height, "Footprint modified terrain without building fog service");
        portmaster::EnginePlatform::current().bind(0x004C65F0U, &probe_reconcile_building_fog);
    }
    auto& preserve = *reinterpret_cast<std::uint8_t*>(va_to_addr(0x0074F170U));
    preserve = 1;
    const auto* footprint = Effects_FindOvlEffect(solid);
    const auto* data = static_cast<const std::uint8_t*>(footprint->cells.get());
    const auto count = reconciliations;
    Map_SetEffects(10, 10, 0);
    Ovl_GetEffectsNoOverwrite(solid, 10, 10);
    require((blocked & 0x3E0U) == 0 && reconciliations == count + 1,
            "No-overwrite footprint replaced an active effect or skipped reconciliation");
    Ovl_GetEffects(solid, 10, 10);
    require(reconciliations == count + 2 && (blocked & 0x1FU) == (previous_height & 0x1FU),
            "Footprint changed protected altitude or skipped reconciliation");
    for (int dy = 0; dy < 4; ++dy) {
        for (int dx = 0; dx < 4; ++dx) {
            const auto tile = Line_GetElement(10 + dx, 10 + dy, __FILE__, __LINE__)->height_word;
            require(((tile >> 5U) & 31U) == data[(dy * 4 + dx) * 2], "Stock footprint effects did not apply");
        }
    }
    Ovl_ReplaceEffects(solid, 10, 10);
    require(blocked == previous_height && reconciliations == count + 2,
            "Replacing footprint effects did not restore the tile");
    preserve = 0;
    std::printf("%s: stock footprint origin, statuses and sticky bounds on %dx%d terrain\n",
                expansion ? "Expansion" : "Original", map_width(), map_height());
}
}

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    platform.bind(0x0046CC50U, &probe_ground_unit);
    check_edition(false, "dark\\scenario\\FIXED\\M01F\\M01F.map", "dark\\deftxt\\OVLEFF.TXT");
    check_edition(true, "dark\\scenario\\FIXED\\FGX1\\FGX1.map", "dark\\deftxtex\\OVLEFF.TXT");
    std::puts("PASS native overlay footprint placement checks");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
