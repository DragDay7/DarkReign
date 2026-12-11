#pragma once

#include "core/dk_structs.h"

namespace dk {

struct BlipInstance;

void Blip_FreeAllTypes();
void Blip_FreeAllInstances();
void Blip_FreeSingleInstance(BlipInstance* instance);
void Blip_DeleteFinishedInstances();
BlipForm* Blip_AddNewType(int kind);
void Blip_FormCircleColor(BlipForm* form, int red, int green, int blue);
void Blip_FormCircleLife(BlipForm* form, int life);
void Blip_FormCircleSpeed(BlipForm* form, int speed);
void Blip_FormCircleRepeats(BlipForm* form, int repeats);
int Blip_NewInstance(BlipForm* form, int x, int y);
void Blip_UpdateInstances();
void Blip_DrawInstances(TILE_BITMAP* bitmap, const GRAPH_CLIP_RECT* clip,
                                   int screen_x, int screen_y, int view_x, int view_y);
int Blip_GetLastBlipXY(int* x, int* y);
void Blip_Init();
void Blip_Close();

} // namespace dk
