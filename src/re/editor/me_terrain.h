#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_layers.h"

namespace dk { struct MeBigMap; }

namespace dk::me_terrain {

using mm_instant::Bitmap;
using mm_instant::NativePoint;
using mm_instant::NativeRect;
using mm_instant::String;
using mm_instant_ui::Mouse;
using mm_instant_ui::Object;

struct Plasma;

int BrushVariation(Object*, int event, Mouse*);
int MaskVariation(Object*, int event, Mouse*);
int BrushMode(Object*, int event, Mouse*);
void ToggleBrushMode(ME_EDITOR_PREFIX*, void*, int toggle);
void BrushModeEvent(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*);
void TerrainName(String*);
void ZoomText(String*);
int SetZoom(MeBigMap*, void*, int zoom);
void SetZoomLimit();
void ResetPlasmaSettings();
int ZoomUpdate(Object*, int event, Mouse*);
void BrushSizeText(String*);
void InitializeTerrainLayer(ME_EDITOR_PREFIX*, void*);
void ChangeTerrain(ME_EDITOR_PREFIX*, void*);
void PreviousTerrainEvent(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*);
void NextTerrainEvent(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*);
void PreviousTerrain(ME_EDITOR_PREFIX*, void*);
void NextTerrain(ME_EDITOR_PREFIX*, void*);
void ResetTerrain(ME_EDITOR_PREFIX*, void*);
int ReadTerrainNames(ME_EDITOR_PREFIX*, void*, char* directory);
const char* CurrentTerrainName() noexcept;
void ClearTerrainNames();
void BrushVariationEvent(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*);
void MaskVariationEvent(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*);
void SetTile(int x, int y, int variant);
void AutoEdge(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*);
void GenerateTerrain(ME_EDITOR_PREFIX*, void*, int grain, std::uint32_t seed, int water);
void EditGrain(Object*, int event, Mouse*);
void EditWater(Object*, int event, Mouse*);
void RandomisePlasma(Plasma*, void*);
void UpdateSeed(Plasma*, void*);
void OpenPreview(Plasma*, void*);
void ClosePreview(Plasma*, void*);
void UpdatePreview(Plasma*, void*);
void UpdatePreviewWater(Plasma*, void*);
int RandomisePlasmaEvent(Object*, int event, Mouse*);
int EditSeedEvent(Object*, int event, Mouse*);
int SlideGrain(Object*, int event, Mouse*);
int SlideWater(Object*, int event, Mouse*);
void RandomTerrainDialog(ME_EDITOR_PREFIX*, void*);
void RandomTerrainEvent(ME_EDITOR_PREFIX*, void*, Object*, int event, Mouse*);
void UpdateTerrainList(ME_EDITOR_PREFIX*, void*);
NativePoint* AddPoint(const NativePoint*, void*, NativePoint* result, const NativePoint*);
NativePoint* ScalePoint(const NativePoint*, void*, NativePoint* result, int scale);
NativePoint* ConstructPoint(NativePoint*, void*, int x, int y);
NativePoint* ConstructEmptyPoint(NativePoint*, void*);
NativeRect* ConstructRect(NativeRect*, void*, int x, int y, int width, int height);
NativeRect* ConstructRectFromPoints(NativeRect*, void*, const NativePoint*, const NativePoint*);
void SetRect(NativeRect*, void*, const NativeRect*);
void SetButtonBitmaps(Object*, void*, const Bitmap*, const Bitmap*, const Bitmap*, const Bitmap*);
void DestroyListNode(void*, void*);
void* DeleteListNode(void*, void*, unsigned flags);
const char* ObjectStat(Object*, void*);
void DestroyTreeNode(void*, void*);
void* DeleteTreeNode(void*, void*, unsigned flags);
ME_MENU_BAR* ConstructPositionMenuBar(ME_MENU_BAR*, void*, const char* name, mm_instant::LayerEvent,
                                                int* position);
void* DeleteTerrainName(void*, void*, unsigned flags);

} // namespace dk::me_terrain

// The pinned dialog passes 004E4EB0, 004E4FD0, 004E50F0 and 004E5110.
// 004E4AB0 starts the standalone update_seed body. Indexed interior matches
// must not be hooked.
// TIBitmap, default IObj operations and the non-position IOMenuBar entries
// are already bound by the shared interface and editor-control units.
