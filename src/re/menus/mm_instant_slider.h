#pragma once

#include "menus/mm_instant_button.h"

namespace dk::mm_instant {

struct Slider {
    const std::uintptr_t* table;
    Layer* sibling;
    Layer* child;
    Layer* parent;
    NativeRect rect;
    unsigned flags;
    LayerEvent event;
    String name;
    String secondary_name;
    void* owner;
    int* position;
    int* total;
    int* step;
    int* page;
    int thumb_length;
    int unused_5c;
    int thumb_offset;
    std::uint8_t dragging;
    NativePoint grab;
    int minimum_thumb_delta;
    Layer* increase;
    Layer* decrease;
    int orientation;
};
inline constexpr std::size_t slider_size = sizeof(Slider);

// These x86 thiscall adapters use ECX for the object and ignore EDX.
// The four borrowed int pointers, in stack order, are position, total,
// viewport/page size, and arrow step. 005AE270 returns with RET 0x20.
Layer* ConstructTISlider(Layer*, void*, const char* name, LayerEvent,
                                   const NativeRect*, int orientation, int* position,
                                   int* total, int* page, int* step);
Layer* ConstructIOSlider(Layer*, void*, const char* name, LayerEvent,
                                   const NativeRect*, int orientation, int* position,
                                   int* total, int* page, int* step, Layer* increase, Layer* decrease);
Layer* ConstructEmptyIOSlider(Layer*, void*);

void SliderAddDecreaseButton(Layer*, void*, TIButton*); // 005A2D50
void SliderAddIncreaseButton(Layer*, void*, TIButton*); // 005A2BE0
void RecalculateSlider(Layer*, void*);
void UpdateSlider(Layer*, void*, Layer** route, int event, mm_instant_ui::Mouse*);
void SliderChildEvent(Layer*, void*, Layer* child, int event, mm_instant_ui::Mouse*);
void DrawTISlider(Layer*, void*, const NativeRect*);
void DestroyIOSlider(Layer*, void*);
Layer* DeleteIOSlider(Layer*, void*, unsigned);
Layer* DeleteTISlider(Layer*, void*, unsigned);

} // namespace dk::mm_instant
