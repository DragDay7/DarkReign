#pragma once

#include "editor/me_brush.h"

namespace dk::me_brush_terrain {

ME_BRUSH* Construct(ME_BRUSH*, void*);
void Release(ME_BRUSH*, void*);
void Unselect(ME_BRUSH*, void*, int);
void Shutdown(ME_BRUSH*, void*);
void Initialize(ME_BRUSH*, void*);
int GetTileTexture(ME_BRUSH*, void*, int x, int y);
void SetTextureMask(ME_BRUSH*, void*, int texture);
void DisplayMask(ME_BRUSH*, void*);
void Display(ME_BRUSH*, void*, const MeMouse*);
void SetTileTexture(ME_BRUSH*, void*, int x, int y, int northwest, int northeast, int southeast, int southwest);
void SetQuarterTile(ME_BRUSH*, void*, int x, int y);
void SetTileAltitude(ME_BRUSH*, void*, int x, int y, int altitude);
void SmoothAltitude(ME_BRUSH*, void*, int x, int y, int altitude, int depth);
void Pick(ME_BRUSH*, void*, const MeMouse*);
void Draw(ME_BRUSH*, void*, const MeMouse*);
void IncreaseSize(ME_BRUSH*, void*);
void DecreaseSize(ME_BRUSH*, void*);
void NextShape(ME_BRUSH*, void*);
void PreviousShape(ME_BRUSH*, void*);
void ResetSize(ME_BRUSH*, void*);

} // namespace dk::me_brush_terrain
