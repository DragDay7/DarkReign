#pragma once

#include "core/dk_structs.h"

namespace dk {

void Ovl_DeleteAllOverlayTypes();
void Ovl_Delete(OVERLAY* overlay);
void Ovl_DeleteAllOverlays();
void Ovl_Close();
void Ovl_InitType(OVERLAY_TYPE* type, int index);
OVERLAY_TYPE* Ovl_NewType();
void Ovl_FreeType(OVERLAY_TYPE* type);
int Ovl_NrTypes();
int Ovl_FindType(const char* name);
void Ovl_Display(OVERLAY* overlay);
void Ovl_PutOverlayTypeMenuImage(int type, int x, int y, int unused);
void Ovl_SetRenderType(OVERLAY* overlay, int render_type, int team);
void Ovl_SetFrame(OVERLAY* overlay, int frame);
int Ovl_GetFrame(OVERLAY* overlay);
void Ovl_MakeVisible(OVERLAY* overlay);
void Ovl_UpdateFogOne(OVERLAY* overlay);
void Ovl_UpdateOverlayAndMiniBuildingVisibility();
void Ovl_MakeAllOverlaysVisible();
void Ovl_ProcessOverlaysOnScreen();
void Ovl_ProcessOverlay(OVERLAY* overlay, void* context);
void Ovl_UpdateDisplayFrame(OVERLAY* overlay, int frame);
int Ovl_UpdateAnimation(OVERLAY* overlay);
void Ovl_PlayAnimation(OVERLAY* overlay, int section, int mode);
OVERLAY* Ovl_NewAtPixelPos(int type, int id, int team, int level, SPRITE* sprite,
                                    int width, int height, int x, int y);
OVERLAY* Ovl_New(int type, int id, int team, int level, SPRITE* sprite,
                          int width, int height, int x, int y);
int Ovl_GetEffects(const char* name, int x, int y);
int Ovl_GetEffectsNoOverwrite(const char* name, int x, int y);
void Ovl_ReplaceEffects(const char* name, int x, int y);
OVERLAY* Ovl_IsThing(int x, int y);
void Ovl_IsThingHere(OVERLAY* overlay, void* context);
OVERLAY* Ovl_IsThingAbsolute(int x, int y);
void Ovl_DoDamage(OVERLAY* overlay, int damage);
int Ovl_CreateCraterAt(int x, int y, int size);
void Ovl_DisplayAll();
void Ovl_GetEffectsPos(OVERLAY* overlay, int* x, int* y);
void Ovl_GetEffectsPosAt(const char* name, int x, int y, int* left, int* top);
void Save_GetOvls();
void Ovl_AllOn();
void Ovl_AllOff();
void Ovl_UnHilite(OVERLAY* overlay, int render_type);
int Ovl_Hilite(OVERLAY* overlay);
void Ovl_MoveTo(OVERLAY* overlay, int x, int y);
void Ovl_MoveRel(OVERLAY* overlay, int dx, int dy);
void Ovl_RotateAll(OVERLAY* first);
int Ovl_CanBuildHere(const char* name, int x, int y, std::uint8_t* status, int ignore_effects);

// Ovl_IsThing's original match (0x00476A20) bisects its stack allocation.

} // namespace dk
