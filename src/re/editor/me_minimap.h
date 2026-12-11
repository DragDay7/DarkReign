#pragma once

#include "editor/me_bigmap.h"

namespace dk {

struct BUILDING;
struct UNIT;
struct OVERLAY;
struct MeMiniMap;

std::size_t MeMiniMapStorageSize() noexcept;
const TILE_BITMAP& MeMiniMap_Terrain(const MeMiniMap&) noexcept;

MeMiniMap* MeMiniMap_Construct(MeMiniMap*, void*, const char*, mm_instant::LayerEvent,
                                          const mm_instant::NativeRect*, MeBigMap*);
MeMiniMap* MeMiniMap_Delete(MeMiniMap*, void*, unsigned flags);
void MeMiniMap_Create(MeMiniMap*, void*);
void MeMiniMap_Destroy(MeMiniMap*, void*);
void MeMiniMap_Draw(MeMiniMap*, void*);
void MeMiniMap_UpdateAll(MeMiniMap*, void*);
void MeMiniMap_UpdateTile(MeMiniMap*, void*, int x, int y);
void MeMiniMap_UpdateArea(MeMiniMap*, void*, int left, int top, int right, int bottom);
void MeMiniMap_DrawBuilding(MeMiniMap*, void*, const BUILDING*);
void MeMiniMap_DrawUnit(MeMiniMap*, void*, const UNIT*);
void MeMiniMap_DrawOverlay(MeMiniMap*, void*, const OVERLAY*);
void MeMiniMap_Update(MeMiniMap*, void*, mm_instant_ui::Object**, int event, const MeMouse*);
void MeMiniMap_LeftDown(MeMiniMap*, void*, const MeMouse*);
void MeMiniMap_RightDown(MeMiniMap*, void*, const MeMouse*);
void MeMiniMap_RightUp(MeMiniMap*, void*, const MeMouse*);
void MeMiniMap_MouseMoved(MeMiniMap*, void*, const MeMouse*);

} // namespace dk
