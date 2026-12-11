#pragma once

#include "core/dk_globals.h"
#include "menus/mm_instant_layers.h"

namespace dk {

struct MeMouse {
    mm_instant::NativePoint position;
    int motion;
    unsigned buttons;
    int modifiers;
    std::uint32_t time;
    mm_instant::NativePoint press;
};

void MeBigMap_MoveTo(MeBigMap*, void*, int x, int y);
void MeBigMap_MoveBy(MeBigMap*, void*, int dx, int dy);
int MeBigMap_EdgeScroll(MeBigMap*, void*, const MeMouse*, int top, int left, int bottom, int right);
void MeBigMap_Scroll(MeBigMap*, void*, const MeMouse*);
void MeBigMap_Draw(MeBigMap*, void*, int all, int left, int top, int right, int bottom);
void MeBigMap_ZoomUpdate(MeBigMap*, void*, int all, int left, int top, int right, int bottom);
int MeBigMap_UpdateObject(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);

mm_instant::NativePoint* Me_ScreenToMap(mm_instant::NativePoint*, const mm_instant::NativePoint*);
mm_instant::NativePoint* Me_ScreenToMapTile(mm_instant::NativePoint*, const mm_instant::NativePoint*);
mm_instant::NativePoint* Me_ScreenToMapTile2(mm_instant::NativePoint*, const mm_instant::NativePoint*);
mm_instant::NativePoint* Me_MapTile2ToScreen(mm_instant::NativePoint*, const mm_instant::NativePoint*);
mm_instant::NativePoint* Me_ScreenToMapQuarterTile(mm_instant::NativePoint*, const mm_instant::NativePoint*);
mm_instant::NativePoint* Me_MapToScreen(mm_instant::NativePoint*, const mm_instant::NativePoint*);
mm_instant::NativePoint* Me_MapTileToScreen(mm_instant::NativePoint*, const mm_instant::NativePoint*);
mm_instant::NativePoint* Me_MapQuarterTileToScreen(mm_instant::NativePoint*, const mm_instant::NativePoint*);

} // namespace dk
