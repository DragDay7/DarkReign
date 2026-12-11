#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_scrolltext.h"

namespace dk { struct ME_EDITOR_PREFIX; struct UNIT_TYPE; struct BUILDING_TYPE; struct OVERLAY_TYPE; struct SPRITE; }

namespace dk::me {
template<class Type>
struct TypePreview {
    mm_instant::ScrollBitmapObject base;
    Type* type;
};

struct TexturePreview {
    mm_instant::ScrollBitmapObject base;
    int terrain;
    int* selection;
    std::uint8_t pixels[24 * 24];
    TILE_BITMAP bitmap;
};

struct MaskPreview {
    mm_instant::ScrollBitmapObject base;
    TILE_BITMAP bitmap;
};

void ShowMapEffects();
void ShowMapAngles();
void RaiseMap();
void DesktopKeyUpdate(mm_instant::DesktopKey*, mm_instant::Mouse*);
mm_instant::NativePoint* SpriteTileOrigin(mm_instant::NativePoint*, const SPRITE*,
                                                    const mm_instant::NativePoint*);
void AddBannerText(ME_EDITOR_PREFIX*, void*, mm_instant::Layer*, const char*);
void ShowBanner(ME_EDITOR_PREFIX*, void*);
void DesktopBanner(mm_instant::Mouse*);
void DesktopUpdate(mm_instant::Mouse*);
mm_instant::ScrollBitmapObject* ConstructScrollTexture(mm_instant::ScrollBitmapObject*, void*,
                                                                  int terrain, int variation, int* selection);
mm_instant::ScrollBitmapObject* ConstructScrollMask(mm_instant::ScrollBitmapObject*, void*, int, int*);
void DestroyScrollTexture(mm_instant::ScrollBitmapObject*, void*);
void DestroyScrollMask(mm_instant::ScrollBitmapObject*, void*);
mm_instant::ScrollBitmapObject* DeleteScrollTexture(mm_instant::ScrollBitmapObject*, void*, unsigned);
mm_instant::ScrollBitmapObject* DeleteScrollMask(mm_instant::ScrollBitmapObject*, void*, unsigned);
void SelectScrollTexture(mm_instant::ScrollBitmapObject*, void*, const mm_instant::NativePoint*, int);
void DrawScrollTexture(mm_instant::ScrollBitmapObject*, void*, const mm_instant::NativePoint*,
                                  const mm_instant::NativeRect*, unsigned);
void DrawScrollMask(mm_instant::ScrollBitmapObject*, void*, const mm_instant::NativePoint*,
                               const mm_instant::NativeRect*, unsigned);
int UnitIsValidLocation(UNIT_TYPE*, int, int);
int BuildingIsValidLocation(BUILDING_TYPE*, int, int);
int BuildingIsAt(int tile_x, int tile_y);
mm_instant::ScrollBitmapObject* ConstructScrollUnit(mm_instant::ScrollBitmapObject*, void*, UNIT_TYPE*);
mm_instant::ScrollBitmapObject* ConstructScrollBuilding(mm_instant::ScrollBitmapObject*, void*, BUILDING_TYPE*);
mm_instant::ScrollBitmapObject* ConstructScrollOverlay(mm_instant::ScrollBitmapObject*, void*, OVERLAY_TYPE*);
void DrawScrollUnit(mm_instant::ScrollBitmapObject*, void*, const mm_instant::NativePoint*,
                               const mm_instant::NativeRect*, unsigned);
void DisplayScrollUnit(mm_instant::ScrollBitmapObject*, void*, mm_instant::Mouse*,
                                   const mm_instant::NativeRect*);
void PaintScrollUnit(mm_instant::ScrollBitmapObject*, void*, mm_instant::Mouse*);
void DrawScrollBuilding(mm_instant::ScrollBitmapObject*, void*, const mm_instant::NativePoint*,
                                   const mm_instant::NativeRect*, unsigned);
void DisplayScrollBuilding(mm_instant::ScrollBitmapObject*, void*, mm_instant::Mouse*,
                                      const mm_instant::NativeRect*);
void PaintScrollBuilding(mm_instant::ScrollBitmapObject*, void*, mm_instant::Mouse*);
void DrawScrollOverlay(mm_instant::ScrollBitmapObject*, void*, const mm_instant::NativePoint*,
                                  const mm_instant::NativeRect*, unsigned);
void DisplayScrollOverlay(mm_instant::ScrollBitmapObject*, void*, mm_instant::Mouse*,
                                     const mm_instant::NativeRect*);
void PaintScrollOverlay(mm_instant::ScrollBitmapObject*, void*, mm_instant::Mouse*);
const char* ScrollUnitTooltip(mm_instant::ScrollBitmapObject*, void*);
const char* ScrollBuildingTooltip(mm_instant::ScrollBitmapObject*, void*);
const char* ScrollOverlayTooltip(mm_instant::ScrollBitmapObject*, void*);
}
