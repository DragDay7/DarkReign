#pragma once

#include "menus/mm_instant_layers.h"

namespace dk {
struct ME_MENU_BAR {
    mm_instant::Layer object;
    void* active;
    std::int32_t* position;
    std::int32_t toggle;
};

namespace me {
using mm_instant::Bitmap;
using mm_instant::Layer;
using mm_instant::LayerEvent;
using mm_instant::NativePoint;
using mm_instant::NativeRect;
using mm_instant_ui::Mouse;
using mm_instant_ui::Object;

struct LevelControl;
std::size_t LevelControlStorageSize() noexcept;

ME_MENU_BAR* ConstructMenuBar(ME_MENU_BAR*, void*, const char*, LayerEvent);
ME_MENU_BAR* DeleteMenuBar(ME_MENU_BAR*, void*, unsigned);
void SetMenuBarToggle(ME_MENU_BAR*, void*, int);
void UpdateMenuBarPosition(ME_MENU_BAR*, void*);
void UpdateMenuBar(ME_MENU_BAR*, void*, Object**, int, Mouse*);
void SetMenuBarActive(ME_MENU_BAR*, void*, Object*);
void RefreshMenuBar(ME_MENU_BAR*, void*);

Layer* ConstructZone(Layer*, void*, const char*, LayerEvent, const NativeRect*);
Layer* DeleteZone(Layer*, void*, unsigned);

LevelControl* ConstructLevel(LevelControl*, void*, const char*, LayerEvent);
LevelControl* ConstructBoundLevel(LevelControl*, void*, const char*, LayerEvent, const NativeRect*,
                                             const Bitmap*, const Bitmap*, const Bitmap*, const Bitmap*,
                                             int minimum, int maximum, int*, const NativePoint*, const NativePoint*);
LevelControl* DeleteLevel(LevelControl*, void*, unsigned);
void DrawLevel(LevelControl*, void*, const NativeRect*);
void InitializeLevel(LevelControl*, void*);
void MessageLevel(LevelControl*, void*, int, Mouse*, void*);
void UpdateLevel(LevelControl*, void*, Object**, int, Mouse*);
const char* LevelStatus(LevelControl*, void*);
}
}
