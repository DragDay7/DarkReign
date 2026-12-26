#pragma once

#include "core/dk_structs.h"

namespace dk {

inline constexpr unsigned display_bucket_count = 188;
inline constexpr int display_bucket_save_tag = 0x9A;

DISPLAY_ELEMENT* Sortdisp_AllocDisplayElement();
void Sortdisp_Init();
void Sortdisp_FreeList(DISPLAY_ELEMENT* head);
void Sortdisp_FreeLists();
DISPLAY_ELEMENT* Sortdisp_AddElement(SPRITE* sprite, DISPLAY_ELEMENT* related,
    unsigned team, unsigned frame, unsigned orientation, int x, int y, unsigned layer, unsigned height);
DISPLAY_ELEMENT* Sortdisp_AddElementAfter(SPRITE* sprite, DISPLAY_ELEMENT* related,
    unsigned team, unsigned frame, unsigned orientation, int x, int y, unsigned layer, unsigned height,
    unsigned copy);
DISPLAY_ELEMENT* Sortdisp_AddElementBefore(SPRITE* sprite, DISPLAY_ELEMENT* related,
    unsigned team, unsigned frame, unsigned orientation, int x, int y, unsigned layer, unsigned height,
    unsigned copy);
void Sortdisp_ShiftBefore(DISPLAY_ELEMENT* element, DISPLAY_ELEMENT* related);
void Sortdisp_ShiftAfter(DISPLAY_ELEMENT* element, DISPLAY_ELEMENT* related);
DISPLAY_ELEMENT* Sortdisp_CopySeries(DISPLAY_ELEMENT* element);
int Sortdisp_Test(const DISPLAY_ELEMENT* first, const DISPLAY_ELEMENT* second);
void Sortdisp_AdjustDisplayOrder(DISPLAY_ELEMENT* element, int y);
void Sortdisp_CutElement(DISPLAY_ELEMENT* element);
void Sortdisp_DeleteElement(DISPLAY_ELEMENT* element);
void Sortdisp_DeleteConnected(DISPLAY_ELEMENT* element);
void Sortdisp_PasteElement(DISPLAY_ELEMENT* previous, DISPLAY_ELEMENT* element,
    DISPLAY_ELEMENT* next, unsigned target_layer);
void Sortdisp_UpdateXY(DISPLAY_ELEMENT* element, int x, int y);
void Sortdisp_UpdateSprite(DISPLAY_ELEMENT* element, SPRITE* sprite);
SPRITE* Sortdisp_GetSprite(const DISPLAY_ELEMENT* element);
void Sortdisp_UpdateTeam(DISPLAY_ELEMENT* element, unsigned team);
void Sortdisp_UpdateFrame(DISPLAY_ELEMENT* element, unsigned frame);
void Sortdisp_UpdateOrientation(DISPLAY_ELEMENT* element, unsigned orientation);
void Sortdisp_UpdateRenderType(DISPLAY_ELEMENT* element, unsigned type);
void Sortdisp_UpdateLayer(DISPLAY_ELEMENT* element, unsigned target_layer);
const std::uint8_t* Sortdisp_GetPalette(const DISPLAY_ELEMENT* element);
void Sortdisp_DisplayList(DISPLAY_ELEMENT** const* layer);
void Sortdisp_DisplayListToBitmap(DISPLAY_ELEMENT** const* layer, TILE_BITMAP* target);
void Sortdisp_DisplayLists(int fog_team = -1);
void Sortdisp_GetXY(const DISPLAY_ELEMENT* element, int* x, int* y);
void Sortdisp_GetExtent(const DISPLAY_ELEMENT* element, int* left, int* top,
    int* right, int* bottom);
int Sortdisp_GetTeam(const DISPLAY_ELEMENT* element);
int Sortdisp_GetFrame(const DISPLAY_ELEMENT* element);
int Sortdisp_GetLayer(const DISPLAY_ELEMENT* element);
int Sortdisp_GetHeight(const DISPLAY_ELEMENT* element);
int Sortdisp_GetOrientation(const DISPLAY_ELEMENT* element);
int Sortdisp_GetRenderType(const DISPLAY_ELEMENT* element);
int Sortdisp_CheckOn(const DISPLAY_ELEMENT* element);
void Sortdisp_TurnOn(DISPLAY_ELEMENT* element);
void Sortdisp_TurnOff(DISPLAY_ELEMENT* element);
int Sortdisp_Connected(const DISPLAY_ELEMENT* element);
void Save_GetDisplay();

} // namespace dk

// UpdateSprite (0047C8D0) and GetSprite (0047CCC0) return after four bytes.
