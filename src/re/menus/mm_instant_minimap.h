#pragma once

#include "menus/mm_instant_layers.h"

namespace dk::mm_instant {

struct ChatMinimap {
    Layer base;
    String title;
    InterfaceFont* font;
    Bitmap bitmap;
    bool show_bitmap;
    int center_x, center_y;
    int markers;
};

std::size_t ChatMinimapStorageSize() noexcept;

Layer* ConstructChatMinimap(Layer*, void*, const char*, LayerEvent, const NativeRect*);
Layer* DeleteChatMinimap(Layer*, void*, unsigned flags);
void DrawChatMinimap(Layer*, void*, const NativeRect*);
void DrawChatMinimapStart(Layer*, void*, int x, int y, int color, int group, const NativeRect*);
void UpdateChatMinimap(Layer*, void*, Layer** route, int event, mm_instant_ui::Mouse*);
void EnableChatMinimap(Layer*, void*);
void DisableChatMinimap(Layer*, void*);
void SetChatMinimapScenario(Layer*, void*, const Bitmap*);
void SetChatMinimapLocations(Layer*, void*, int);

} // namespace dk::mm_instant
