#include "ui/igizone.h"

#include <cstdio>
#include <stdexcept>

namespace {
int delivered;
void record(int operation) { delivered = operation; }
void require(bool value, const char* test) {
    if (!value) throw std::runtime_error(test);
}
}

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fputs("usage: native-igi-zone-probe <gamedata>\n", stderr);
        return 2;
    }
    dk::portmaster::EnginePlatform platform(argv[1]);
    dk::IGI_InitZone();
    dk::IGI_ZoneCreate(0x17, 0, 6, 0, 54, 31, 1, record);
    dk::IGI_ZoneCreate(0x38, 0, 10, 5, 40, 20, 2, record);
    dk::IGI_UseZoneGroup(1);
    dk::IGI_ActivateZone(0x17);
    require(!dk::IGI_IsZoneActive(0x17) && dk::IGI_HandheldZoneVisibleAt(0x17, 22, 12),
            "A singleton must be focusable without modifying the legacy query");
    dk::IGI_ActiveZoneOperation(43);
    require(delivered == 43, "Dispatch through a four-byte checked callback slot");
    dk::IGI_DeActivateZone(0x17);
    require(!dk::IGI_HandheldZoneVisibleAt(0x17, 22, 12), "Deactivate singleton without retaining focusability");
    dk::IGI_UseZoneGroup(2);
    dk::IGI_ActivateZone(0x17);
    require(dk::IGI_HandheldZoneVisibleAt(0x38, 22, 12) &&
            !dk::IGI_HandheldZoneVisibleAt(0x17, 22, 12), "First active overlay owns overlapping hit");
    dk::IGI_SetZoneEnabled(0x38, 0);
    require(dk::IGI_HandheldZoneVisibleAt(0x17, 22, 12), "Disabled overlay does not own a hit");
    const auto id = dk::portmaster::load_word(&dk::igi_zones()[0x17].handler);
    bool wrong_signature = false;
    try { platform.resolve_callback<int (*)(int)>(id); }
    catch (const std::out_of_range&) { wrong_signature = true; }
    require(wrong_signature, "Wrong callback signature accepted");
    auto& memory = platform.memory();
    auto& active = *memory.get(dk::portmaster::LegacyRef<int>{0x007474A8U});
    auto& checked = *memory.get(dk::portmaster::LegacyRef<int>{0x007474B0U});
    auto& comms = dk::igi_zones()[0x45];
    active = 0;
    checked = 1;
    comms.update = 0;
    dk::IGI_SetCommsMessageBox(0, 1);
    require(checked && !comms.update, "Inactive solo Comms row changed");
    active = 1;
    dk::IGI_SetCommsMessageBox(-1, 1);
    require(!checked && comms.update, "Solo Comms accepted a multiplayer recipient or missed its redraw");
    comms.update = 0;
    dk::IGI_SetCommsMessageBox(0, 1);
    require(!checked && !comms.update, "Unchanged solo Comms row requested another redraw");
    dk::IGI_CloseZone();
    std::puts("PASS native IGI zone links, stock geometry hit order and typed callbacks");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
