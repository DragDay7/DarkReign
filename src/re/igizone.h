#pragma once

#include <cstdint>

namespace dk {

using IGI_ZoneHandler = void (*)(int operation);

void IGI_ZoneCreate(int index, int kind, std::uint16_t left, std::uint16_t top,
                               std::uint16_t right, std::uint16_t bottom, std::uint16_t flags,
                               IGI_ZoneHandler handler);
void IGI_RelocateZone(int index, std::uint16_t left, std::uint16_t top,
                      std::uint16_t right, std::uint16_t bottom);
void IGI_ClearActiveZones();
void IGI_ActivateZone(int index);
void IGI_DeActivateZone(int index);
std::uint8_t IGI_IsZoneActive(int index);
int IGI_GetActiveZoneAt(int x, int y);
void IGI_DoZoneOperation(int index, int operation);
void IGI_ActiveZoneOperation(int operation);
void IGI_ActiveZoneOperationReverse(int operation);
void IGI_AllZoneOperation(int operation);
void IGI_SetZoneEnabled(int index, int enabled);
void IGI_ChangeZoneEnabled(int index, int enabled);
std::uint8_t IGI_ZoneEnabled(int index);
void IGI_SetLinkedZone(int index, int linked);
void IGI_ClearLinkedZone(int index);
void IGI_SetUpdateForAllActives();
void IGI_UseZoneGroup(int mask);
void IGI_ResetZoneData();
void IGI_InitZone();
void IGI_CloseZone();

} // namespace dk
