#pragma once

#include "menus/mm_instant_button.h"

namespace dk::mm_instant {

// Prefix shared by IScrollObj rows; row storage and the concrete vtable
// belong to the row constructor, not to the scrollbox.
struct ScrollItem {
    const std::uintptr_t* vtable;
    ScrollItem* next;
    ScrollItem* previous;
    NativeRect rect;
    std::uint32_t flags;
    Layer* owner;
};
struct ItemList {
    ScrollItem* first;
    ScrollItem* last;
    int count;
};

struct ScrollBox {
    const std::uintptr_t* vtable;
    Layer* next;
    Layer* child;
    Layer* parent;
    NativeRect rect;
    std::uint32_t flags;
    LayerEvent event;
    String name;
    String tooltip;
    Layer* listener;
    std::uint32_t state;
    int limit;
    int selected;
    int hovered;
    int columns;
    NativePoint position;
    NativePoint extent;
    NativePoint cell;
    Layer* vertical;
    Layer* horizontal;
    ItemList auxiliary;
    ItemList items;
    ScrollItem* default_item;
};

struct TacticsScrollBox {
    ScrollBox base;
    Bitmap background;
};

using ScrollItemDelete = ScrollItem* (*)(ScrollItem*, void*, unsigned); // +0x00
using ScrollItemInit = void (*)(ScrollItem*, void*);                    // +0x04
using ScrollItemDraw = void (*)(ScrollItem*, void*, const NativePoint*, const NativeRect*, int); // +0x08
using ScrollItemMetric = int (*)(ScrollItem*, void*);                   // +0x0C height, +0x10 width
using ScrollItemSelect = void (*)(ScrollItem*, void*, const NativePoint*, int); // +0x14
using ScrollItemTooltip = const char* (*)(ScrollItem*, void*);           // +0x18
using ScrollItemCompare = int (*)(ScrollItem*, void*, ScrollItem*);      // +0x1C

inline constexpr std::size_t io_scrollbox_size = sizeof(ScrollBox);
inline constexpr std::size_t ti_scrollbox_size = sizeof(TacticsScrollBox);

Layer* ConstructIOScrollBox(Layer*, void*, const char*, LayerEvent,
                                       const NativeRect*, const ButtonPoint*, int columns,
                                       Layer* vertical, Layer* horizontal);
Layer* ConstructTIScrollBox(Layer*, void*, const char*, LayerEvent,
                                       const Bitmap*, const NativeRect*, const ButtonPoint*, int columns);
void DestroyIOScrollBox(Layer*, void*);
void DestroyTIScrollBox(Layer*, void*);
Layer* DeleteIOScrollBox(Layer*, void*, unsigned);
Layer* DeleteTIScrollBox(Layer*, void*, unsigned);
void ScrollBoxAddVerticalSlider(Layer*, void*, Layer*);
void ScrollBoxInit(Layer*, void*);
void TIScrollBoxInit(Layer*, void*);
void ScrollBoxAddItem(Layer*, void*, ScrollItem*);
void ScrollBoxInsertItem(Layer*, void*, ScrollItem*);
void ScrollBoxRemoveItem(Layer*, void*, ScrollItem*);
void ScrollBoxUnlinkItem(Layer*, void*, ScrollItem*);
void ScrollBoxClear(Layer*, void*);
int ScrollBoxClearSelected(Layer*, void*);
ScrollItem* ScrollBoxRandomSelected(Layer*, void*);
int ScrollBoxRandomSelectedIndex(Layer*, void*);
void ScrollBoxGoToEnd(Layer*, void*);
void ScrollBoxSetSelectedItem(Layer*, void*, ScrollItem*);
void ScrollBoxSetSelectedIndex(Layer*, void*, int);
void ScrollBoxSetDefault(Layer*, void*, ScrollItem*);
void ScrollBoxRefresh(Layer*, void*);
void ScrollBoxSetIndexPosition(Layer*, void*, int);
void ScrollBoxSetPosition(Layer*, void*, const NativePoint*);
NativePoint* ScrollBoxPosition(Layer*, void*);
void ScrollBoxDraw(Layer*, void*, const NativeRect*);
void ScrollBoxDrawOne(Layer*, void*, const NativeRect*, int index);
void ScrollBoxDrawBackground(Layer*, void*, const NativePoint*, const NativePoint*);
void TIScrollBoxDrawBackground(Layer*, void*, const NativePoint*, const NativePoint*);
void ScrollBoxObjectEvent(Layer*, void*, mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
const char* ScrollBoxStat(Layer*, void*);

} // namespace dk::mm_instant
